#include "RandomMapCafes.h"
#include "Memory.h"

#include <android/log.h>
#include <sys/mman.h>
#include <unistd.h>
#include <ctime>
#include <cstring>

#define LOGI(...) \
  ((void)__android_log_print(ANDROID_LOG_INFO, "zombieCafeExtension RandomMap::", __VA_ARGS__))

namespace {

constexpr int kNumRandomCafes = 8;
constexpr int kFirstSyntheticFriendId = 1001;
constexpr int kFirstSyntheticRaidSlot = 50;
constexpr int kNumRaidThemes = 14;
constexpr size_t kFriendDataStride = 92;
constexpr size_t kGameStateRaidSize = 348;
constexpr size_t kLoadingGameStateSize = 44;

struct SyntheticCafe {
  int id;
  int theme;
  int level;
  int rank;
  float rating;
  char uid[24];
  char name[48];
};

SyntheticCafe g_cafes[kNumRandomCafes];
bool g_cafesInitialized = false;
int g_activeRaidSlot = -1;
char g_activeRaidName[48] = {0};

uint32_t g_rngState = 0;

void seedRngIfNeeded() {
  if (g_rngState != 0) return;
  uint32_t t = static_cast<uint32_t>(std::time(nullptr));
  uint32_t p = static_cast<uint32_t>(getpid());
  g_rngState = (t ^ (p << 16) ^ 0x9E3779B9u) | 1u;
}

uint32_t nextRand() {
  seedRngIfNeeded();
  uint32_t x = g_rngState;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  g_rngState = x;
  return x;
}

const char* const kCafeNames[] = {
    "Brain Bistro",
    "Rotting Roast",
    "Crypt Kitchen",
    "Tombstone Tacos",
    "Undead Diner",
    "Ghoul Grill",
    "Zombie Zest",
    "Bone Broth Bar",
    "Morgue Mocha",
    "Cryptic Crepes",
    "Haunt & Hound",
    "Cemetery Sushi",
    "Deadbeat Deli",
    "Bite Club",
    "Skelly Skewers",
    "Phantasm Pho",
    "Spook Shack",
    "Skull & Scone",
    "Decay Donut",
    "Flesh Fondue",
    "Nightshade Noodle",
    "R.I.P. Cafe",
    "Zombrew House",
    "Graveyard Grub",
    "Eerie Espresso",
    "Coffin Curry",
};
constexpr int kNumCafeNames = sizeof(kCafeNames) / sizeof(kCafeNames[0]);

const char* const kRandomTitles[] = {
    "Midnight Morgue",
    "Shambler Street",
    "Biohazard Bistro",
    "Outbreak Oven",
    "Moonlight Mausoleum",
    "Infected Inn",
    "Cadaver Cantina",
    "Ghoulish Gourmet",
};
constexpr int kNumRandomTitles = sizeof(kRandomTitles) / sizeof(kRandomTitles[0]);

// Function pointers into libZombieCafeAndroid.so (Thumb bit applied in installRandomMapCafes)
using OpNewFn = void* (*)(uint32_t size);
using StringCtorFn = void* (*)(void* strObj, const char* s);
using StringAssignFn = void* (*)(void* strObj, const char* s);
using AddFriendFn = void (*)(void* zc, int friendId, const char* uid, const char* name);
using HaveZombiesFn = bool (*)(void* zc);
using GameStateRaidCtorFn = void (*)(void* raid, int themeSeed, int level);
using LoadingGameStateCtorFn = void (*)(void* loading, void* targetState);
using SetNextStateFn = void (*)(void* zc, void* nextState);

OpNewFn g_opNew = nullptr;
StringCtorFn g_stringCtor = nullptr;
StringAssignFn g_stringAssign = nullptr;
AddFriendFn g_addFriend = nullptr;
HaveZombiesFn g_haveZombies = nullptr;
GameStateRaidCtorFn g_raidCtor = nullptr;
LoadingGameStateCtorFn g_loadingCtor = nullptr;
SetNextStateFn g_setNextState = nullptr;

// Originals preserved via Thumb-2 RXW trampolines
using MapUpdateListFn = void (*)(void* map);
using RaidInitFn = void (*)(void* raid);
using RaidSaveDataFn = void (*)(void* raid);
using GetEnemyCafeNameFn = void* (*)(void* outStr, void* zc, int idx);
using CafeInitFn = void (*)(void* cafeState);

MapUpdateListFn g_origMapUpdateList = nullptr;
RaidInitFn g_origRaidInit = nullptr;
RaidSaveDataFn g_origRaidSaveData = nullptr;
GetEnemyCafeNameFn g_origGetEnemyCafeName = nullptr;
CafeInitFn g_origCafeInit = nullptr;

// Trampoline allocator (single RXW page holds up to 128 32-byte trampolines)
uint8_t* g_trampPage = nullptr;
size_t g_trampOffset = 0;

uint8_t* allocTrampoline(size_t bytes) {
  if (!g_trampPage) {
    g_trampPage = static_cast<uint8_t*>(mmap(
        nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC,
        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (g_trampPage == MAP_FAILED) {
      g_trampPage = nullptr;
      return nullptr;
    }
  }
  size_t aligned = (bytes + 3u) & ~3u;
  if (g_trampOffset + aligned > 4096u) return nullptr;
  uint8_t* ptr = g_trampPage + g_trampOffset;
  g_trampOffset += aligned;
  return ptr;
}

bool writeThumbJump8(uintptr_t targetAddr, uintptr_t hookPtr) {
  if ((targetAddr & 3u) != 0) {
    LOGI("Refusing unaligned jump target: 0x%08x", static_cast<unsigned>(targetAddr));
    return false;
  }
  if (!Memory::setProtection(reinterpret_cast<void*>(targetAddr), 12,
                             PROT_READ | PROT_WRITE | PROT_EXEC)) {
    return false;
  }
  uint8_t* p = reinterpret_cast<uint8_t*>(targetAddr);
  // ldr.w pc, [pc, #0] -> loads [targetAddr + 4] when targetAddr % 4 == 0
  p[0] = 0xdf;
  p[1] = 0xf8;
  p[2] = 0x00;
  p[3] = 0xf0;
  uint32_t addr = static_cast<uint32_t>(hookPtr);
  std::memcpy(p + 4, &addr, sizeof(addr));
  __builtin___clear_cache(reinterpret_cast<char*>(p), reinterpret_cast<char*>(p + 8));
  return true;
}

template <typename FnPtr>
bool hookThumb12(uintptr_t targetAddr, FnPtr hookFn, FnPtr* origOut) {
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

  *origOut = reinterpret_cast<FnPtr>(reinterpret_cast<uintptr_t>(tramp) | 1u);
  return writeThumbJump8(targetAddr, reinterpret_cast<uintptr_t>(hookFn));
}

template <typename FnPtr>
bool redirectThumb8(uintptr_t targetAddr, FnPtr hookFn) {
  return writeThumbJump8(targetAddr, reinterpret_cast<uintptr_t>(hookFn));
}

int clampInt(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

void generateFreshCafeBatch(int playerLevel) {
  int nameIndices[kNumCafeNames];
  for (int i = 0; i < kNumCafeNames; ++i) nameIndices[i] = i;
  for (int i = kNumCafeNames - 1; i > 0; --i) {
    int j = static_cast<int>(nextRand() % static_cast<uint32_t>(i + 1));
    int tmp = nameIndices[i];
    nameIndices[i] = nameIndices[j];
    nameIndices[j] = tmp;
  }

  static const int kLevelOffsets[kNumRandomCafes] = {-2, -1, 0, 0, 1, 2, 3, 4};

  for (int i = 0; i < kNumRandomCafes; ++i) {
    SyntheticCafe& c = g_cafes[i];
    c.id = kFirstSyntheticFriendId + i;
    c.theme = static_cast<int>(nextRand() % static_cast<uint32_t>(kNumRaidThemes));
    int jitter = static_cast<int>(nextRand() % 3u) - 1;
    c.level = clampInt(playerLevel + kLevelOffsets[i] + jitter, 1, 99);
    c.rank = 1 + static_cast<int>(nextRand() % 450u);
    c.rating = 2.5f + static_cast<float>(nextRand() % 26u) * 0.1f;

    // uid: "zcr_cafe_<index>"
    c.uid[0] = 'z'; c.uid[1] = 'c'; c.uid[2] = 'r'; c.uid[3] = '_';
    c.uid[4] = 'c'; c.uid[5] = 'a'; c.uid[6] = 'f'; c.uid[7] = 'e';
    c.uid[8] = '_'; c.uid[9] = static_cast<char>('0' + i); c.uid[10] = '\0';

    const char* picked = kCafeNames[nameIndices[i]];
    std::strncpy(c.name, picked, sizeof(c.name) - 1);
    c.name[sizeof(c.name) - 1] = '\0';
  }
  g_cafesInitialized = true;
}

const SyntheticCafe* findCafeById(uint32_t friendId) {
  for (int i = 0; i < kNumRandomCafes; ++i) {
    if (static_cast<uint32_t>(g_cafes[i].id) == friendId) return &g_cafes[i];
  }
  return nullptr;
}

const SyntheticCafe* findCafeByUid(const char* uid) {
  if (!uid) return nullptr;
  for (int i = 0; i < kNumRandomCafes; ++i) {
    if (std::strcmp(g_cafes[i].uid, uid) == 0) return &g_cafes[i];
  }
  return nullptr;
}

void syncFriendsVectorWithBatch(void* zc) {
  if (!zc) return;

  // Ensure all kNumRandomCafes synthetic entries exist in ZombieCafe's FriendData vector
  for (int i = 0; i < kNumRandomCafes; ++i) {
    int count = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 680);
    uint8_t* arr = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(zc) + 684);
    bool found = false;
    if (arr && count > 0) {
      for (int s = 0; s < count; ++s) {
        int slotId = *reinterpret_cast<int32_t*>(arr + static_cast<size_t>(s) * kFriendDataStride + 24);
        if (slotId == g_cafes[i].id) {
          found = true;
          break;
        }
      }
    }
    if (!found && g_addFriend) {
      g_addFriend(zc, g_cafes[i].id, g_cafes[i].uid, g_cafes[i].name);
    }
  }

  // Update each synthetic FriendData entry in place with refreshed batch fields
  int count = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 680);
  uint8_t* arr = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(zc) + 684);
  if (!arr || count <= 0) return;

  for (int s = 0; s < count; ++s) {
    uint8_t* entry = arr + static_cast<size_t>(s) * kFriendDataStride;
    int slotId = *reinterpret_cast<int32_t*>(entry + 24);
    const SyntheticCafe* cafe = findCafeById(static_cast<uint32_t>(slotId));
    if (!cafe) continue;

    if (g_stringAssign) {
      g_stringAssign(entry + 36, cafe->name);
    }
    *reinterpret_cast<int32_t*>(entry + 64) = cafe->level;
    *reinterpret_cast<float*>(entry + 68) = cafe->rating;
    *reinterpret_cast<int32_t*>(entry + 72) = cafe->rank;
    *(entry + 77) = 0;  // hasProfileImage = false (offline)
  }

  // ZombieCafe::friendsDirty (+688)
  *(static_cast<uint8_t*>(zc) + 688) = 1;
}

void launchSyntheticRaid(void* zc, int theme, int level, const char* cafeName) {
  if (!zc || !g_opNew || !g_raidCtor || !g_loadingCtor || !g_setNextState) return;
  if (g_haveZombies && !g_haveZombies(zc)) return;

  int clampedTheme = clampInt(theme, 0, kNumRaidThemes - 1);
  int clampedLevel = clampInt(level, 1, 99);
  int raidSlot = kFirstSyntheticRaidSlot + clampedTheme;

  g_activeRaidSlot = raidSlot;
  std::strncpy(g_activeRaidName, cafeName ? cafeName : "Rival Cafe", sizeof(g_activeRaidName) - 1);
  g_activeRaidName[sizeof(g_activeRaidName) - 1] = '\0';

  void* raid = g_opNew(kGameStateRaidSize);
  if (!raid) return;
  std::memset(raid, 0, kGameStateRaidSize);
  g_raidCtor(raid, clampedTheme, clampedLevel);

  // Assign synthetic enemySlot >= 50 so clearEnemyData_guard & saveData skip story cafe slots
  *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(raid) + 52) = raidSlot;

  void* loading = g_opNew(kLoadingGameStateSize);
  if (!loading) return;
  std::memset(loading, 0, kLoadingGameStateSize);
  g_loadingCtor(loading, raid);

  g_setNextState(zc, loading);
}

// --- Hook Functions ---

void hook_GameStateMap_updateList(void* map) {
  if (map) {
    void* zc = *reinterpret_cast<void**>(static_cast<uint8_t*>(map) + 12);
    if (zc) {
      int playerLevel = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 620);
      generateFreshCafeBatch(playerLevel > 0 ? playerLevel : 1);
      syncFriendsVectorWithBatch(zc);
      *(static_cast<uint8_t*>(zc) + 224) = 0;
    }
    *(static_cast<uint8_t*>(map) + 0x1db) = 0;
  }
  if (g_origMapUpdateList) {
    g_origMapUpdateList(map);
  }
}

void hook_GameStateRaid_init(void* raid) {
  if (g_origRaidInit) {
    g_origRaidInit(raid);
  }
}

void hook_GameStateRaid_saveData(void* raid) {
  if (raid) {
    int slot = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(raid) + 52);
    if (slot >= kFirstSyntheticRaidSlot || g_activeRaidSlot >= kFirstSyntheticRaidSlot) {
      return;
    }
  }
  if (g_origRaidSaveData) {
    g_origRaidSaveData(raid);
  }
}

extern "C" void* hook_ZombieCafe_getEnemyCafeName(void* outStr, void* zc, int idx) {
  if (idx >= kFirstSyntheticRaidSlot && g_stringCtor) {
    const char* name = (g_activeRaidName[0] != '\0') ? g_activeRaidName : "Rival Cafe";
    g_stringCtor(outStr, name);
    return outStr;
  }
  if (g_origGetEnemyCafeName) {
    return g_origGetEnemyCafeName(outStr, zc, idx);
  }
  if (g_stringCtor) {
    g_stringCtor(outStr, "Rival Cafe");
  }
  return outStr;
}

void hook_GameStateCafe_init(void* cafeState) {
  g_activeRaidSlot = -1;
  g_activeRaidName[0] = '\0';
  if (g_origCafeInit) {
    g_origCafeInit(cafeState);
  }
}

int hook_CCServer_IsFriendBanned(void* /*ccServer*/, uint32_t /*friendId*/) {
  return 0;
}

const char* hook_CCServer_GetFriendUniqueId(void* /*ccServer*/, uint32_t friendId) {
  if (!g_cafesInitialized) {
    generateFreshCafeBatch(1);
  }
  const SyntheticCafe* c = findCafeById(friendId);
  if (c) return c->uid;
  return g_cafes[friendId % static_cast<uint32_t>(kNumRandomCafes)].uid;
}

void hook_CCServer_RetrieveGameStateForUniqueId(
    void* /*ccServer*/, const char* uid, void* /*onOk*/, void* /*onFail*/,
    void* map, uint32_t friendId) {
  if (!map) return;
  void* zc = *reinterpret_cast<void**>(static_cast<uint8_t*>(map) + 12);
  *(static_cast<uint8_t*>(map) + 0x1db) = 0;
  if (zc) *(static_cast<uint8_t*>(zc) + 224) = 0;
  if (!zc) return;

  if (!g_cafesInitialized) {
    int playerLevel = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 620);
    generateFreshCafeBatch(playerLevel > 0 ? playerLevel : 1);
  }

  const SyntheticCafe* cafe = findCafeByUid(uid);
  if (!cafe) cafe = findCafeById(friendId);
  if (!cafe) cafe = &g_cafes[nextRand() % static_cast<uint32_t>(kNumRandomCafes)];

  launchSyntheticRaid(zc, cafe->theme, cafe->level, cafe->name);
}

void hook_CCServer_RetrieveRandomGameState(
    void* /*ccServer*/, void* /*onOk*/, void* /*onFail*/, void* map, int /*arg4*/) {
  if (!map) return;
  void* zc = *reinterpret_cast<void**>(static_cast<uint8_t*>(map) + 12);
  *(static_cast<uint8_t*>(map) + 0x1db) = 0;
  if (zc) *(static_cast<uint8_t*>(zc) + 224) = 0;
  if (!zc) return;

  int playerLevel = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 620);
  int level = clampInt((playerLevel > 0 ? playerLevel : 1) + static_cast<int>(nextRand() % 7u) - 2, 1, 99);
  int theme = static_cast<int>(nextRand() % static_cast<uint32_t>(kNumRaidThemes));
  const char* title = kRandomTitles[nextRand() % static_cast<uint32_t>(kNumRandomTitles)];

  launchSyntheticRaid(zc, theme, level, title);
}

}  // namespace

void installRandomMapCafes(uintptr_t base) {
  g_opNew = reinterpret_cast<OpNewFn>((base + 0x138eac) | 1u);
  g_stringCtor = reinterpret_cast<StringCtorFn>((base + 0x141f1c) | 1u);
  g_stringAssign = reinterpret_cast<StringAssignFn>((base + 0x142418) | 1u);
  g_addFriend = reinterpret_cast<AddFriendFn>((base + 0x12d588) | 1u);
  g_haveZombies = reinterpret_cast<HaveZombiesFn>((base + 0x11fe10) | 1u);
  g_raidCtor = reinterpret_cast<GameStateRaidCtorFn>((base + 0x0ce594) | 1u);
  g_loadingCtor = reinterpret_cast<LoadingGameStateCtorFn>((base + 0x13f628) | 1u);
  g_setNextState = reinterpret_cast<SetNextStateFn>((base + 0x139934) | 1u);

  bool ok = true;
  ok &= hookThumb12(base + 0x0c4cb0, &hook_GameStateMap_updateList, &g_origMapUpdateList);
  ok &= hookThumb12(base + 0x0cf824, &hook_GameStateRaid_init, &g_origRaidInit);
  ok &= hookThumb12(base + 0x0cbbe8, &hook_GameStateRaid_saveData, &g_origRaidSaveData);
  ok &= hookThumb12(base + 0x123388, &hook_ZombieCafe_getEnemyCafeName, &g_origGetEnemyCafeName);
  ok &= hookThumb12(base + 0x0a88d0, &hook_GameStateCafe_init, &g_origCafeInit);

  ok &= redirectThumb8(base + 0x18a3dc, &hook_CCServer_IsFriendBanned);
  ok &= redirectThumb8(base + 0x18919c, &hook_CCServer_GetFriendUniqueId);
  ok &= redirectThumb8(base + 0x1893c8, &hook_CCServer_RetrieveGameStateForUniqueId);
  ok &= redirectThumb8(base + 0x18928c, &hook_CCServer_RetrieveRandomGameState);

  LOGI("RandomMapCafes hooks installed: %s", ok ? "OK" : "PARTIAL/FAILED");
}
