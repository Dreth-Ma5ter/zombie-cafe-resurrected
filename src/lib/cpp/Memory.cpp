#include "Memory.h"
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdlib.h>
#include <cstdint>
#include <cstring>
#include <android/log.h>

#define LOGI(...) \
  ((void)__android_log_print(ANDROID_LOG_INFO, "zombieCafeExtension Memory::", __VA_ARGS__))

namespace Memory {

    namespace {
        uint8_t* g_trampPage = nullptr;
        size_t g_trampPageSize = 0;
        size_t g_trampOffset = 0;
        bool g_trampFinalized = false;

        size_t getPageSize() {
            static const size_t kPageSize = []() {
                long ps = sysconf(_SC_PAGESIZE);
                return (ps > 0) ? static_cast<size_t>(ps) : static_cast<size_t>(4096);
            }();
            return kPageSize;
        }
    }

    void* getBaseAddress() {
        void* handle = dlopen("libZombieCafeAndroid.so", RTLD_LAZY);
        void* p_onLoad = dlsym(handle, "JNI_OnLoad");
        Dl_info info;

        dladdr(p_onLoad, &info);
        return info.dli_fbase;
    }

    bool setProtection(void* address, size_t length, int protection) {
        if (length == 0) return true;
        const size_t pageSize = getPageSize();
        const uintptr_t start = reinterpret_cast<uintptr_t>(address);
        const uintptr_t pageStart = start & ~static_cast<uintptr_t>(pageSize - 1u);
        const uintptr_t pageEnd = (start + length - 1u) & ~static_cast<uintptr_t>(pageSize - 1u);
        const size_t pageLen = static_cast<size_t>(pageEnd - pageStart) + pageSize;
        int ret = mprotect(reinterpret_cast<void*>(pageStart), pageLen, protection);
        if (ret != 0) {
            LOGI("mprotect(0x%08x, 0x%x, %d) failed", static_cast<unsigned>(pageStart),
                 static_cast<unsigned>(pageLen), protection);
        }
        return ret == 0;
    }

    bool setNop(void* address, size_t length) {
        uint8_t* buf = static_cast<uint8_t*>(malloc(length));
        if (!buf) return false;
        for (size_t i = 0; i < length; ++i) {
            buf[i] = (i % 2 == 0) ? 0x00 : 0xBF;
        }
        if (!setProtection(address, length, PROT_READ | PROT_WRITE | PROT_EXEC)) {
            free(buf);
            return false;
        }
        std::memcpy(address, buf, length);
        __builtin___clear_cache(static_cast<char*>(address), static_cast<char*>(address) + length);
        free(buf);
        return true;
    }

    void* memcpyProtected(void* to, const void* from, size_t len) {
        if (!setProtection(to, len, PROT_READ | PROT_WRITE | PROT_EXEC)) {
            return nullptr;
        }
        void* res = std::memcpy(to, from, len);
        __builtin___clear_cache(static_cast<char*>(to), static_cast<char*>(to) + len);
        return res;
    }

    uint8_t* allocTrampoline(size_t bytes) {
        if (!g_trampPage) {
            g_trampPageSize = getPageSize();
            g_trampPage = static_cast<uint8_t*>(mmap(
                nullptr, g_trampPageSize, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
            if (g_trampPage == MAP_FAILED) {
                g_trampPage = nullptr;
                g_trampPageSize = 0;
                return nullptr;
            }
            g_trampFinalized = false;
        } else if (g_trampFinalized) {
            if (mprotect(g_trampPage, g_trampPageSize, PROT_READ | PROT_WRITE) != 0) {
                return nullptr;
            }
            g_trampFinalized = false;
        }
        size_t aligned = (bytes + 3u) & ~3u;
        if (g_trampOffset + aligned > g_trampPageSize) return nullptr;
        uint8_t* ptr = g_trampPage + g_trampOffset;
        g_trampOffset += aligned;
        return ptr;
    }

    bool finalizeTrampolines() {
        if (!g_trampPage || g_trampOffset == 0) return true;
        __builtin___clear_cache(reinterpret_cast<char*>(g_trampPage),
                                reinterpret_cast<char*>(g_trampPage + g_trampOffset));
        if (mprotect(g_trampPage, g_trampPageSize, PROT_READ | PROT_EXEC) != 0) {
            LOGI("finalizeTrampolines mprotect(RX) failed; trying RWX fallback");
            if (mprotect(g_trampPage, g_trampPageSize,
                         PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
                return false;
            }
        }
        g_trampFinalized = true;
        return true;
    }

    bool writeThumbJump8(uintptr_t targetAddr, uintptr_t hookPtr) {
        if ((targetAddr & 3u) != 0) {
            LOGI("Refusing unaligned jump target: 0x%08x", static_cast<unsigned>(targetAddr));
            return false;
        }
        if (!setProtection(reinterpret_cast<void*>(targetAddr), 12,
                           PROT_READ | PROT_WRITE | PROT_EXEC)) {
            return false;
        }
        uint8_t* p = reinterpret_cast<uint8_t*>(targetAddr);
        p[0] = 0xdf;
        p[1] = 0xf8;
        p[2] = 0x00;
        p[3] = 0xf0;
        uint32_t addr = static_cast<uint32_t>(hookPtr);
        std::memcpy(p + 4, &addr, sizeof(addr));
        __builtin___clear_cache(reinterpret_cast<char*>(p), reinterpret_cast<char*>(p + 8));
        return true;
    }

    bool redirectThumb8(uintptr_t targetAddr, const void* hookFn) {
        return writeThumbJump8(targetAddr, reinterpret_cast<uintptr_t>(hookFn));
    }

    bool hookThumb12Raw(uintptr_t targetAddr, const void* hookFn, void** origOut) {
        if ((targetAddr & 3u) != 0) {
            LOGI("Refusing unaligned hook12 target: 0x%08x", static_cast<unsigned>(targetAddr));
            return false;
        }
        uint8_t* tramp = allocTrampoline(20);
        if (!tramp) return false;

        const uint8_t* src = reinterpret_cast<const uint8_t*>(targetAddr);
        std::memcpy(tramp, src, 12);
        tramp[12] = 0xdf;
        tramp[13] = 0xf8;
        tramp[14] = 0x00;
        tramp[15] = 0xf0;
        uint32_t resumeThumb = static_cast<uint32_t>((targetAddr + 12u) | 1u);
        std::memcpy(tramp + 16, &resumeThumb, sizeof(resumeThumb));
        __builtin___clear_cache(reinterpret_cast<char*>(tramp), reinterpret_cast<char*>(tramp + 20));

        *origOut = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(tramp) | 1u);
        return writeThumbJump8(targetAddr, reinterpret_cast<uintptr_t>(hookFn));
    }
}
