#include "SaveBackup.h"
#include "Memory.h"

#include <android/log.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#define LOGI(...) \
  ((void)__android_log_print(ANDROID_LOG_INFO, "zombieCafeExtension SaveBackup::", __VA_ARGS__))

namespace {

using OptionsInitFn = void (*)(void* options);
using BitmapTextSetTextFn = void (*)(void* elem, const void* strObj);
using StringCtorFn = void* (*)(void* strObj, const char* s);
using StringDtorFn = void (*)(void* strObj);
using SaveGameStateFn = void (*)(void* zc);

OptionsInitFn g_origOptionsInit = nullptr;
BitmapTextSetTextFn g_bitmapSetText = nullptr;
StringCtorFn g_stringCtor = nullptr;
StringDtorFn g_stringDtor = nullptr;
SaveGameStateFn g_saveGameState = nullptr;
void* g_zc = nullptr;

JavaVM* g_vm = nullptr;
jclass g_saveBackupClass = nullptr;
jmethodID g_openMenuMethod = nullptr;

void setBitmapText(void* elem, const char* text) {
  if (!elem || !text || !g_bitmapSetText || !g_stringCtor || !g_stringDtor) return;
  uint8_t strObj[8] = {0};
  g_stringCtor(strObj, text);
  g_bitmapSetText(elem, strObj);
  g_stringDtor(strObj);
}

void hook_GameStateOptions_init(void* options) {
  if (g_origOptionsInit) {
    g_origOptionsInit(options);
  }
  if (!options) return;
  uint8_t* p = static_cast<uint8_t*>(options);
  g_zc = *reinterpret_cast<void**>(p + 0x0c);
  void* headingElem = *reinterpret_cast<void**>(p + 0x3c);
  void* loginElem = *reinterpret_cast<void**>(p + 0x64);
  void* logoutElem = *reinterpret_cast<void**>(p + 0x68);
  setBitmapText(headingElem, "SAVE DATA");
  setBitmapText(loginElem, "BACKUP");
  setBitmapText(logoutElem, "BACKUP");
}

int hook_CCFacebook_IsLoggedIn(void* /*fb*/) {
  return 0;
}

void hook_CCFacebook_Login(void* /*fb*/) {
  // Flush active save to disk using the ZombieCafe* captured from GameStateOptions
  if (g_zc && g_saveGameState) {
    if (*reinterpret_cast<void**>(static_cast<uint8_t*>(g_zc) + 0xb4) != nullptr) {
      g_saveGameState(g_zc);
    }
  }

  if (!g_vm || !g_saveBackupClass || !g_openMenuMethod) {
    LOGI("SaveBackup JNI bridge not ready");
    return;
  }

  JNIEnv* env = nullptr;
  bool attached = false;
  jint res = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_4);
  if (res == JNI_EDETACHED) {
    if (g_vm->AttachCurrentThread(&env, nullptr) == 0 && env) {
      attached = true;
    } else {
      return;
    }
  } else if (res != JNI_OK || !env) {
    return;
  }

  env->CallStaticVoidMethod(g_saveBackupClass, g_openMenuMethod);
  if (env->ExceptionCheck()) {
    env->ExceptionClear();
  }
  if (attached) {
    g_vm->DetachCurrentThread();
  }
}

// --- Minimal ZIP (STORE write, STORE + DEFLATE read) Helpers ---

constexpr size_t kMaxImportZipBytes = 16u * 1024u * 1024u;
constexpr size_t kMaxEntryBytes = 8u * 1024u * 1024u;

void appendLe16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>(v & 0xffu));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
}

void appendLe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>(v & 0xffu));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
}

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

bool writeAllFd(int fd, const uint8_t* data, size_t len) {
  size_t off = 0;
  while (off < len) {
    ssize_t n = write(fd, data + off, len - off);
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    off += static_cast<size_t>(n);
  }
  return true;
}

bool readFileBytes(const std::string& path, std::vector<uint8_t>* out) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  struct stat st {};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
      static_cast<uint64_t>(st.st_size) > kMaxEntryBytes) {
    close(fd);
    return false;
  }
  out->resize(static_cast<size_t>(st.st_size));
  size_t off = 0;
  while (off < out->size()) {
    ssize_t n = read(fd, out->data() + off, out->size() - off);
    if (n < 0) {
      if (errno == EINTR) continue;
      close(fd);
      return false;
    }
    if (n == 0) break;
    off += static_cast<size_t>(n);
  }
  out->resize(off);
  close(fd);
  return true;
}

bool readAllFd(int fd, std::vector<uint8_t>* out) {
  uint8_t buf[16384];
  out->clear();
  for (;;) {
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (n == 0) break;
    if (out->size() + static_cast<size_t>(n) > kMaxImportZipBytes) {
      return false;
    }
    out->insert(out->end(), buf, buf + n);
  }
  return !out->empty();
}

bool writeAtomicFile(const std::string& path, const std::vector<uint8_t>& data) {
  std::string tmp = path + ".zctmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return false;
  bool ok = writeAllFd(fd, data.data(), data.size());
  close(fd);
  if (!ok) {
    unlink(tmp.c_str());
    return false;
  }
  if (rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}

bool isValidSafeFilename(const std::string& name) {
  if (name.empty() || name[0] == '.') return false;
  for (char ch : name) {
    if (ch == '/' || ch == '\\' || ch == '\0') return false;
  }
  return name.find("..") == std::string::npos;
}

bool isSaveFileName(const std::string& name) {
  if (name.size() >= 4) {
    std::string tail = name.substr(name.size() - 4);
    if (tail == ".dat" || tail == ".caf") return true;
  }
  return name.compare(0, 6, "BACKUP") == 0;
}

bool inflateRaw(const uint8_t* src, size_t srcLen, uint32_t expectedSize, std::vector<uint8_t>* dst) {
  if (expectedSize > kMaxEntryBytes) return false;
  dst->resize(expectedSize);
  if (expectedSize == 0) return true;

  z_stream zs {};
  zs.next_in = const_cast<Bytef*>(src);
  zs.avail_in = static_cast<uInt>(srcLen);
  if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;

  zs.next_out = dst->data();
  zs.avail_out = static_cast<uInt>(dst->size());
  int rc = inflate(&zs, Z_FINISH);
  uLong total = zs.total_out;
  inflateEnd(&zs);
  return rc == Z_STREAM_END && total == expectedSize;
}

struct ZipEntry {
  std::string name;
  std::vector<uint8_t> data;
};

bool buildZipArchive(const std::vector<ZipEntry>& entries, std::vector<uint8_t>* outZip) {
  outZip->clear();
  std::vector<uint8_t> centralDir;
  std::vector<uint32_t> localOffsets;
  localOffsets.reserve(entries.size());

  for (const auto& e : entries) {
    if (e.name.size() > 65535u || e.data.size() > 0xffffffffu) return false;
    uint32_t offset = static_cast<uint32_t>(outZip->size());
    localOffsets.push_back(offset);

    uint32_t crc = static_cast<uint32_t>(crc32(0L, e.data.data(), static_cast<uInt>(e.data.size())));
    uint32_t sz = static_cast<uint32_t>(e.data.size());
    uint16_t nameLen = static_cast<uint16_t>(e.name.size());

    // Local file header
    appendLe32(*outZip, 0x04034b50u);
    appendLe16(*outZip, 20);
    appendLe16(*outZip, 0);
    appendLe16(*outZip, 0);  // STORE
    appendLe16(*outZip, 0);
    appendLe16(*outZip, 0);
    appendLe32(*outZip, crc);
    appendLe32(*outZip, sz);
    appendLe32(*outZip, sz);
    appendLe16(*outZip, nameLen);
    appendLe16(*outZip, 0);
    outZip->insert(outZip->end(), e.name.begin(), e.name.end());
    outZip->insert(outZip->end(), e.data.begin(), e.data.end());

    // Central directory header
    appendLe32(centralDir, 0x02014b50u);
    appendLe16(centralDir, 20);
    appendLe16(centralDir, 20);
    appendLe16(centralDir, 0);
    appendLe16(centralDir, 0);
    appendLe16(centralDir, 0);
    appendLe16(centralDir, 0);
    appendLe32(centralDir, crc);
    appendLe32(centralDir, sz);
    appendLe32(centralDir, sz);
    appendLe16(centralDir, nameLen);
    appendLe16(centralDir, 0);
    appendLe16(centralDir, 0);
    appendLe16(centralDir, 0);
    appendLe16(centralDir, 0);
    appendLe32(centralDir, 0);
    appendLe32(centralDir, offset);
    centralDir.insert(centralDir.end(), e.name.begin(), e.name.end());
  }

  uint32_t cdOffset = static_cast<uint32_t>(outZip->size());
  uint32_t cdSize = static_cast<uint32_t>(centralDir.size());
  outZip->insert(outZip->end(), centralDir.begin(), centralDir.end());

  // End of central directory
  appendLe32(*outZip, 0x06054b50u);
  appendLe16(*outZip, 0);
  appendLe16(*outZip, 0);
  appendLe16(*outZip, static_cast<uint16_t>(entries.size()));
  appendLe16(*outZip, static_cast<uint16_t>(entries.size()));
  appendLe32(*outZip, cdSize);
  appendLe32(*outZip, cdOffset);
  appendLe16(*outZip, 0);
  return true;
}

bool parseZipArchive(const std::vector<uint8_t>& raw, std::vector<ZipEntry>* outEntries) {
  if (raw.size() < 22) return false;
  // Scan backwards for EOCD signature PK\x05\x06
  size_t minPos = (raw.size() > 65557u) ? (raw.size() - 65557u) : 0;
  size_t eocdPos = std::string::npos;
  for (size_t i = raw.size() - 22;; --i) {
    if (readLe32(raw.data() + i) == 0x06054b50u) {
      eocdPos = i;
      break;
    }
    if (i == minPos) break;
  }
  if (eocdPos == std::string::npos) return false;

  uint16_t totalEntries = readLe16(raw.data() + eocdPos + 10);
  uint32_t cdSize = readLe32(raw.data() + eocdPos + 12);
  uint32_t cdOffset = readLe32(raw.data() + eocdPos + 16);
  if (totalEntries == 0 || cdOffset > raw.size() || cdSize > raw.size() - cdOffset) return false;

  outEntries->clear();
  size_t pos = cdOffset;
  for (uint16_t idx = 0; idx < totalEntries; ++idx) {
    if (pos + 46 > cdOffset + cdSize) return false;
    const uint8_t* cd = raw.data() + pos;
    if (readLe32(cd) != 0x02014b50u) return false;

    uint16_t flags = readLe16(cd + 8);
    uint16_t method = readLe16(cd + 10);
    uint32_t crcExpected = readLe32(cd + 16);
    uint32_t compSize = readLe32(cd + 20);
    uint32_t uncompSize = readLe32(cd + 24);
    uint16_t nameLen = readLe16(cd + 28);
    uint16_t extraLen = readLe16(cd + 30);
    uint16_t commentLen = readLe16(cd + 32);
    uint32_t localOff = readLe32(cd + 42);
    if (pos + 46 + nameLen + extraLen + commentLen > cdOffset + cdSize) return false;

    std::string name(reinterpret_cast<const char*>(cd + 46), nameLen);
    pos += 46 + nameLen + extraLen + commentLen;

    // Skip directories and encrypted entries
    if (!name.empty() && name.back() == '/') continue;
    if ((flags & 1u) != 0) return false;

    if (localOff + 30 > raw.size()) return false;
    const uint8_t* lfh = raw.data() + localOff;
    if (readLe32(lfh) != 0x04034b50u) return false;
    uint16_t lNameLen = readLe16(lfh + 26);
    uint16_t lExtraLen = readLe16(lfh + 28);
    size_t dataStart = static_cast<size_t>(localOff) + 30 + lNameLen + lExtraLen;
    if (dataStart > raw.size() || compSize > raw.size() - dataStart) return false;
    if (uncompSize > kMaxEntryBytes) return false;

    ZipEntry entry;
    entry.name = name;
    if (method == 0) {
      if (compSize != uncompSize) return false;
      entry.data.assign(raw.data() + dataStart, raw.data() + dataStart + uncompSize);
    } else if (method == 8) {
      if (!inflateRaw(raw.data() + dataStart, compSize, uncompSize, &entry.data)) {
        return false;
      }
    } else {
      return false;
    }

    uint32_t crcActual = static_cast<uint32_t>(
        crc32(0L, entry.data.data(), static_cast<uInt>(entry.data.size())));
    if (crcActual != crcExpected) return false;

    outEntries->push_back(std::move(entry));
  }
  return !outEntries->empty();
}

}  // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_com_capcom_zombiecafeandroid_SaveBackup_nativeExportSave(
    JNIEnv* env, jclass /*clazz*/, jint fd, jstring jFilesDir, jstring jDataDir) {
  if (fd < 0 || !jFilesDir) {
    if (fd >= 0) close(fd);
    return JNI_FALSE;
  }

  const char* filesCStr = env->GetStringUTFChars(jFilesDir, nullptr);
  const char* dataCStr = jDataDir ? env->GetStringUTFChars(jDataDir, nullptr) : nullptr;
  std::string filesDir = filesCStr ? filesCStr : "";
  std::string dataDir = dataCStr ? dataCStr : "";
  if (filesCStr) env->ReleaseStringUTFChars(jFilesDir, filesCStr);
  if (dataCStr) env->ReleaseStringUTFChars(jDataDir, dataCStr);

  std::vector<ZipEntry> entries;
  DIR* dir = opendir(filesDir.c_str());
  if (dir) {
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
      std::string fname = ent->d_name;
      if (!isValidSafeFilename(fname)) continue;
      if (fname.size() > 6 && fname.substr(fname.size() - 6) == ".zctmp") continue;
      std::string full = filesDir + "/" + fname;
      std::vector<uint8_t> bytes;
      if (readFileBytes(full, &bytes)) {
        entries.push_back({"files/" + fname, std::move(bytes)});
      }
    }
    closedir(dir);
  }

  if (!dataDir.empty()) {
    std::string prefsPath = dataDir + "/shared_prefs/Options.xml";
    std::vector<uint8_t> prefsBytes;
    if (readFileBytes(prefsPath, &prefsBytes)) {
      entries.push_back({"shared_prefs/Options.xml", std::move(prefsBytes)});
    }
  }

  if (entries.empty()) {
    close(fd);
    return JNI_FALSE;
  }

  std::vector<uint8_t> zipBytes;
  bool ok = buildZipArchive(entries, &zipBytes) && writeAllFd(fd, zipBytes.data(), zipBytes.size());
  close(fd);
  LOGI("Exported %zu entries (%zu bytes): %s", entries.size(), zipBytes.size(), ok ? "OK" : "FAIL");
  return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_capcom_zombiecafeandroid_SaveBackup_nativeImportSave(
    JNIEnv* env, jclass /*clazz*/, jint fd, jstring jFilesDir, jstring jDataDir) {
  if (fd < 0 || !jFilesDir) {
    if (fd >= 0) close(fd);
    return JNI_FALSE;
  }

  const char* filesCStr = env->GetStringUTFChars(jFilesDir, nullptr);
  const char* dataCStr = jDataDir ? env->GetStringUTFChars(jDataDir, nullptr) : nullptr;
  std::string filesDir = filesCStr ? filesCStr : "";
  std::string dataDir = dataCStr ? dataCStr : "";
  if (filesCStr) env->ReleaseStringUTFChars(jFilesDir, filesCStr);
  if (dataCStr) env->ReleaseStringUTFChars(jDataDir, dataCStr);

  std::vector<uint8_t> raw;
  bool readOk = readAllFd(fd, &raw);
  close(fd);
  if (!readOk) return JNI_FALSE;

  std::vector<ZipEntry> entries;
  if (!parseZipArchive(raw, &entries)) {
    LOGI("Import rejected: invalid or corrupt ZIP");
    return JNI_FALSE;
  }

  std::vector<ZipEntry> filesToWrite;
  const ZipEntry* prefsEntry = nullptr;
  bool hasCoreSave = false;

  for (const auto& e : entries) {
    if (e.name == "shared_prefs/Options.xml" || e.name == "Options.xml") {
      prefsEntry = &e;
      continue;
    }
    std::string rel = e.name;
    if (rel.compare(0, 6, "files/") == 0) {
      rel = rel.substr(6);
    }
    if (!isValidSafeFilename(rel)) continue;
    if (isSaveFileName(rel)) {
      hasCoreSave = true;
    }
    filesToWrite.push_back({rel, e.data});
  }

  if (!hasCoreSave || filesToWrite.empty()) {
    LOGI("Import rejected: archive contains no Zombie Cafe save files");
    return JNI_FALSE;
  }

  // Clear existing save files so stale raid/backup/cafe files don't linger across backups
  DIR* dir = opendir(filesDir.c_str());
  if (dir) {
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
      std::string fname = ent->d_name;
      if (isValidSafeFilename(fname) && isSaveFileName(fname)) {
        unlink((filesDir + "/" + fname).c_str());
      }
    }
    closedir(dir);
  }

  bool ok = true;
  for (const auto& f : filesToWrite) {
    ok &= writeAtomicFile(filesDir + "/" + f.name, f.data);
  }
  if (ok && prefsEntry && !dataDir.empty()) {
    std::string prefsDir = dataDir + "/shared_prefs";
    mkdir(prefsDir.c_str(), 0700);
    writeAtomicFile(prefsDir + "/Options.xml", prefsEntry->data);
  }

  LOGI("Imported %zu save files: %s", filesToWrite.size(), ok ? "OK" : "PARTIAL");
  return ok ? JNI_TRUE : JNI_FALSE;
}

void installSaveBackup(uintptr_t base, JavaVM* vm) {
  g_vm = vm;
  if (vm) {
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_4) == JNI_OK && env) {
      jclass localCls = env->FindClass("com/capcom/zombiecafeandroid/SaveBackup");
      if (localCls) {
        g_saveBackupClass = reinterpret_cast<jclass>(env->NewGlobalRef(localCls));
        g_openMenuMethod = env->GetStaticMethodID(g_saveBackupClass, "openMenu", "()V");
        static const JNINativeMethod kMethods[] = {
            {"nativeExportSave", "(ILjava/lang/String;Ljava/lang/String;)Z",
             reinterpret_cast<void*>(&Java_com_capcom_zombiecafeandroid_SaveBackup_nativeExportSave)},
            {"nativeImportSave", "(ILjava/lang/String;Ljava/lang/String;)Z",
             reinterpret_cast<void*>(&Java_com_capcom_zombiecafeandroid_SaveBackup_nativeImportSave)},
        };
        env->RegisterNatives(g_saveBackupClass, kMethods, 2);
        env->DeleteLocalRef(localCls);
      }
      if (env->ExceptionCheck()) env->ExceptionClear();
    }
  }

  g_bitmapSetText = reinterpret_cast<BitmapTextSetTextFn>((base + 0x143940) | 1u);
  g_stringCtor = reinterpret_cast<StringCtorFn>((base + 0x141f1c) | 1u);
  g_stringDtor = reinterpret_cast<StringDtorFn>((base + 0x142470) | 1u);
  g_saveGameState = reinterpret_cast<SaveGameStateFn>((base + 0x12ebb4) | 1u);

  bool ok = true;
  ok &= Memory::hookThumb12(base + 0x0cabc0, &hook_GameStateOptions_init, &g_origOptionsInit);
  ok &= Memory::redirectThumb8Fn(base + 0x18c7b4, &hook_CCFacebook_IsLoggedIn);
  ok &= Memory::redirectThumb8Fn(base + 0x18c730, &hook_CCFacebook_Login);

  // Bypass offline javaIsConnected() check in GameStateOptions::tick when tapping Save Backup
  const uint8_t forceConnected[4] = {0x01, 0x20, 0x00, 0xbf};  // movs r0, #1; nop
  Memory::memcpyProtected(reinterpret_cast<void*>(base + 0x0c9fb4), forceConnected,
                          sizeof(forceConnected));

  LOGI("SaveBackup hooks installed: %s (jni=%s)",
       ok ? "OK" : "FAILED",
       (g_saveBackupClass && g_openMenuMethod) ? "OK" : "FAILED");
}
