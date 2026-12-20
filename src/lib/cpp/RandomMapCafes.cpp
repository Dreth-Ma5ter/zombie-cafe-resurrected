#include "RandomMapCafes.h"
#include "Memory.h"

#include <android/log.h>
#include <sys/mman.h>
#include <unistd.h>
#include <ctime>
#include <cstring>
#include <vector>

#define LOGI(...) \
  ((void)__android_log_print(ANDROID_LOG_INFO, "zombieCafeExtension RandomMap::", __VA_ARGS__))

namespace {

constexpr int kNumRandomCafes = 8;
constexpr int kFirstSyntheticFriendId = 1001;
constexpr int kFirstSyntheticRaidSlot = 50;
constexpr int kNumRaidThemes = 14;
constexpr size_t kFriendDataStride = 92;
constexpr size_t kZombieCafePlayerLevelOffset = 432;  // 0x1b0
constexpr size_t kGameStateRaidSize = 348;
constexpr size_t kLoadingGameStateSize = 44;
constexpr uintptr_t kGameStateMapVtableOff = 0x1d4250u;
constexpr uintptr_t kGameStateFriendCafeVtableOff = 0x1d40d0u;

// Capcom String is 8 bytes on armeabi; PlacementRecord is 20 bytes; ItemSet is 136 bytes.
struct PlacementRecord {
  uint8_t typeStr[8];
  int32_t a;
  int32_t b;
  int32_t c;
};
static_assert(sizeof(PlacementRecord) == 20, "PlacementRecord must be 20 bytes");

struct ItemSetRecord {
  uint8_t name[8];
  uint8_t slots[16][8];
};
static_assert(sizeof(ItemSetRecord) == 136, "ItemSetRecord must be 136 bytes");

struct SyntheticCafe {
  int id;
  int theme;
  int level;
  int rank;
  float rating;
  uint32_t seed;
  char uid[24];
  char name[48];
};

SyntheticCafe g_cafes[kNumRandomCafes];
bool g_cafesInitialized = false;
uintptr_t g_baseAddr = 0;

int g_activeRaidSlot = -1;
int g_activeRaidTheme = 0;
int g_activeRaidLevel = 1;
uint32_t g_activeRaidSeed = 0;
char g_activeRaidName[48] = {0};
bool g_generatingSyntheticRaid = false;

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

uint32_t stepSeed(uint32_t* s) {
  uint32_t x = *s;
  if (x == 0) x = 0x6D2B79F5u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *s = x;
  return x;
}

int randRange(uint32_t* s, int lo, int hi) {
  if (hi <= lo) return lo;
  return lo + static_cast<int>(stepSeed(s) % static_cast<uint32_t>(hi - lo + 1));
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
using OpNewArrayFn = void* (*)(uint32_t size);
using StringDefaultCtorFn = void* (*)(void* strObj);
using StringCtorFn = void* (*)(void* strObj, const char* s);
using StringAssignFn = void* (*)(void* strObj, const char* s);
using StringAssignStrFn = void* (*)(void* dstObj, const void* srcObj);
using AddFriendFn = void (*)(void* zc, int friendId, const char* uid, const char* name);
using HaveZombiesFn = bool (*)(void* zc);
using GameStateRaidCtorFn = void (*)(void* raid, int themeSeed, int layoutIdx);
using LoadingGameStateCtorFn = void (*)(void* loading, void* targetState, void* font, int flags);
using SetNextStateFn = void (*)(void* zc, void* nextState);
using VoidFn = void (*)();

OpNewFn g_opNew = nullptr;
OpNewArrayFn g_opNewArray = nullptr;
StringDefaultCtorFn g_stringDefaultCtor = nullptr;
StringCtorFn g_stringCtor = nullptr;
StringAssignFn g_stringAssign = nullptr;
StringAssignStrFn g_stringAssignStr = nullptr;
AddFriendFn g_addFriend = nullptr;
HaveZombiesFn g_haveZombies = nullptr;
GameStateRaidCtorFn g_raidCtor = nullptr;
LoadingGameStateCtorFn g_loadingCtor = nullptr;
SetNextStateFn g_setNextState = nullptr;
VoidFn g_enemyLayoutsUnload = nullptr;

// Originals preserved via Thumb-2 RXW trampolines
using MapUpdateListFn = void (*)(void* map);
using RaidInitFn = void (*)(void* raid);
using RaidSaveDataFn = void (*)(void* raid);
using GetEnemyCafeNameFn = void* (*)(void* outStr, void* zc, int idx);
using CafeInitFn = void (*)(void* cafeState);
using FurnitureDataCtorFn = void* (*)(void* fd, void* stream, int idx, void* imgs, void* map);

MapUpdateListFn g_origMapUpdateList = nullptr;
RaidInitFn g_origRaidInit = nullptr;
RaidSaveDataFn g_origRaidSaveData = nullptr;
GetEnemyCafeNameFn g_origGetEnemyCafeName = nullptr;
CafeInitFn g_origCafeInit = nullptr;
FurnitureDataCtorFn g_origFurnitureDataCtor = nullptr;
VoidFn g_origEnemyLayoutsLoad = nullptr;
VoidFn g_origEnemyItemsLoad = nullptr;

// Custom hooks delegate trampoline management to Memory::
bool hookLoadWithStrTramp(uintptr_t targetAddr, uintptr_t strAddr, uintptr_t resumeThumb,
                          VoidFn hookFn, VoidFn* origOut) {
  if ((targetAddr & 3u) != 0) return false;
  uint8_t* tramp = Memory::allocTrampoline(24);
  if (!tramp) return false;

  // tramp must be 4-byte aligned (allocTrampoline enforces this).
  // 0x00: b570       push {r4, r5, r6, lr}
  // 0x02: b084       sub  sp, #16
  // 0x04: ac02       add  r4, sp, #8
  // 0x06: 4902       ldr  r1, [pc, #8]   -> loads [tramp + 0x10] = strAddr
  // 0x08: 1c20       movs r0, r4
  // 0x0a: 46c0       nop
  // 0x0c: f8df f004  ldr.w pc, [pc, #4] -> loads [tramp + 0x14] = resumeThumb
  static const uint16_t kCode[8] = {
      0xb570, 0xb084, 0xac02, 0x4902, 0x1c20, 0x46c0, 0xf8df, 0xf004};
  std::memcpy(tramp, kCode, sizeof(kCode));
  uint32_t s = static_cast<uint32_t>(strAddr);
  uint32_t r = static_cast<uint32_t>(resumeThumb | 1u);
  std::memcpy(tramp + 16, &s, sizeof(s));
  std::memcpy(tramp + 20, &r, sizeof(r));
  __builtin___clear_cache(reinterpret_cast<char*>(tramp), reinterpret_cast<char*>(tramp + 24));

  *origOut = reinterpret_cast<VoidFn>(reinterpret_cast<uintptr_t>(tramp) | 1u);
  return Memory::writeThumbJump8(targetAddr, reinterpret_cast<uintptr_t>(hookFn));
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

  static const int kLevelOffsets[kNumRandomCafes] = {-2, -1, 0, 0, 1, 2, 3, 5};

  for (int i = 0; i < kNumRandomCafes; ++i) {
    SyntheticCafe& c = g_cafes[i];
    c.id = kFirstSyntheticFriendId + i;
    c.theme = static_cast<int>(nextRand() % static_cast<uint32_t>(kNumRaidThemes));
    int jitter = static_cast<int>(nextRand() % 3u) - 1;
    c.level = clampInt(playerLevel + kLevelOffsets[i] + jitter, 1, 99);
    c.rank = 1 + static_cast<int>(nextRand() % 450u);
    c.rating = 2.5f + static_cast<float>(nextRand() % 26u) * 0.1f;
    c.seed = nextRand() | 1u;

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

int readPlayerLevel(const void* zc) {
  if (!zc) return 1;
  int lvl = *reinterpret_cast<const int32_t*>(
      static_cast<const uint8_t*>(zc) + kZombieCafePlayerLevelOffset);
  return clampInt(lvl, 1, 99);
}

void syncFriendsVectorWithBatch(void* zc) {
  if (!zc) return;

  for (int i = 0; i < kNumRandomCafes; ++i) {
    // zc+680 (0x2a8) stores lastIndex (-1 when empty, count - 1 otherwise).
    int lastIndex = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 680);
    uint8_t* arr = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(zc) + 684);
    bool found = false;
    if (arr && lastIndex >= 0) {
      for (int s = 0; s <= lastIndex; ++s) {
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

  int lastIndex = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(zc) + 680);
  uint8_t* arr = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(zc) + 684);
  if (!arr || lastIndex < 0) return;

  for (int s = 0; s <= lastIndex; ++s) {
    uint8_t* entry = arr + static_cast<size_t>(s) * kFriendDataStride;
    int slotId = *reinterpret_cast<int32_t*>(entry + 24);
    const SyntheticCafe* cafe = findCafeById(static_cast<uint32_t>(slotId));
    if (!cafe) continue;

    if (g_stringAssign) {
      g_stringAssign(entry + 0, cafe->uid);
      g_stringAssign(entry + 36, cafe->uid);
      g_stringAssign(entry + 44, cafe->name);
    }
    *reinterpret_cast<int32_t*>(entry + 64) = cafe->level;
    *reinterpret_cast<float*>(entry + 68) = cafe->rating;
    *reinterpret_cast<int32_t*>(entry + 72) = cafe->rank;
    *(entry + 77) = 0;  // hasProfileImage = false (offline)
  }

  *(static_cast<uint8_t*>(zc) + 688) = 1;
}

// --- Realistic Procedural Layout Builder ---

struct PendingPlacement {
  const char* type;
  int32_t orient;
  int32_t x;
  int32_t y;
};

struct LayoutBuilder {
  int w = 9;
  int h = 8;
  bool floorUsed[16][16] = {{false}};
  bool wall0Used[16] = {false};  // y == 0 (orient = 0)
  bool wall1Used[16] = {false};  // x == w - 1 (orient = 1)
  PendingPlacement items[160];
  int count = 0;

  void addRaw(const char* type, int orient, int x, int y) {
    if (count < 160) {
      items[count++] = {type, orient, x, y};
    }
  }

  bool canPlaceFloor(int x, int y) const {
    if (x < 0 || y < 0 || x >= w || y >= h) return false;
    // Keep front-right door entrance tiles clear for customers and raiders
    if (x == w - 1 && y >= h - 2) return false;
    if (x >= w - 2 && y == h - 1) return false;
    return !floorUsed[x][y];
  }

  bool tryPlaceFloor(const char* type, int orient, int x, int y) {
    if (!canPlaceFloor(x, y)) return false;
    floorUsed[x][y] = true;
    addRaw(type, orient, x, y);
    return true;
  }

  bool tryPlaceWall(const char* type, int wallIdx, int pos) {
    if (wallIdx == 0) {
      if (pos < 0 || pos >= w || wall0Used[pos]) return false;
      wall0Used[pos] = true;
      addRaw(type, 0, pos, 0);
      return true;
    }
    if (pos < 0 || pos >= h - 1 || wall1Used[pos]) return false;
    wall1Used[pos] = true;
    addRaw(type, 1, w - 1, pos);
    return true;
  }

  void placeTableWithChairs(int tx, int ty, int style, uint32_t* rng) {
    if (!tryPlaceFloor("T", 0, tx, ty)) return;
    // Orientations verified against enemyLayouts.bin.mid:
    // A=0 at (tx, ty-1), A=1 at (tx+1, ty), A=2 at (tx, ty+1), A=3 at (tx-1, ty)
    static const int dx[4] = {0, 1, 0, -1};
    static const int dy[4] = {-1, 0, 1, 0};
    if (style == 0) {
      // Opposite pair along Y
      tryPlaceFloor("H", 0, tx + dx[0], ty + dy[0]);
      if ((stepSeed(rng) % 3u) != 0u) tryPlaceFloor("H", 2, tx + dx[2], ty + dy[2]);
    } else if (style == 1) {
      // Opposite pair along X
      tryPlaceFloor("H", 3, tx + dx[3], ty + dy[3]);
      if ((stepSeed(rng) % 3u) != 0u) tryPlaceFloor("H", 1, tx + dx[1], ty + dy[1]);
    } else {
      // 2-3 chairs around booth/table
      int skip = randRange(rng, 0, 3);
      for (int d = 0; d < 4; ++d) {
        if (d != skip) {
          tryPlaceFloor("H", d, tx + dx[d], ty + dy[d]);
        }
      }
    }
  }
};

void pickRealisticCafeSize(int level, uint32_t* rng, int* outW, int* outH) {
  // Matches real in-game expansion steps (starter 7x6 up to max 15x14).
  struct SizeTier { int w; int h; };
  static const SizeTier kTiers[] = {
      {7, 6}, {8, 7}, {9, 8}, {10, 9}, {11, 10}, {12, 11}, {13, 12}, {14, 13}, {15, 14}};
  int tier = 0;
  if (level >= 42) tier = 8;
  else if (level >= 32) tier = 7;
  else if (level >= 24) tier = 6;
  else if (level >= 18) tier = 5;
  else if (level >= 13) tier = 4;
  else if (level >= 8) tier = 3;
  else if (level >= 4) tier = 2;
  else if (level >= 2) tier = 1;

  int jitter = randRange(rng, -1, 0);
  tier = clampInt(tier + jitter, 0, 8);
  *outW = kTiers[tier].w;
  *outH = kTiers[tier].h;
}

void buildProceduralLayout(int level, uint32_t seed, LayoutBuilder* b) {
  uint32_t rng = seed | 1u;
  pickRealisticCafeSize(level, &rng, &b->w, &b->h);
  const int W = b->w;
  const int H = b->h;

  // Target realistic item counts proportional to cafe size & player progression
  int targetStoves = clampInt(2 + level / 9, 2, 5);
  int targetCounters = clampInt(2 + W / 3, 3, 6);
  int archetype = randRange(&rng, 0, 2);

  if (archetype == 0) {
    // Archetype 0: Back-right kitchen along x = W - 1, serving counter line at x = W - 3 with walkway gap
    int kx = W - 1;
    int stovesPlaced = 0;
    for (int y = 0; y < H - 3 && stovesPlaced < targetStoves; ++y) {
      if (b->tryPlaceFloor("S", 1, kx, y)) ++stovesPlaced;
    }
    if (!b->tryPlaceFloor("F", 1, kx, stovesPlaced)) b->tryPlaceFloor("F", 1, kx - 1, 0);
    b->tryPlaceFloor("G", 1, kx, stovesPlaced + 1);

    int cx = W - 3;
    int aisleY = H / 2;
    int countersPlaced = 0;
    for (int y = 0; y < H - 1 && countersPlaced < targetCounters; ++y) {
      if (y == aisleY) continue;  // Open kitchen pass-through
      if (b->tryPlaceFloor("C", 1, cx, y)) ++countersPlaced;
    }

    // Dining tables on left side (x = 0 .. cx - 2) with clear aisles
    for (int tx = 1; tx <= cx - 2; tx += 3) {
      for (int ty = 1; ty <= H - 2; ty += 3) {
        if ((stepSeed(&rng) % 5u) != 0u) {
          b->placeTableWithChairs(tx, ty, randRange(&rng, 0, 2), &rng);
        }
      }
    }
  } else if (archetype == 1) {
    // Archetype 1: Back-wall kitchen along y = 0, serving counter bar at y = 2 with center gap
    int stovesPlaced = 0;
    int startX = clampInt(W - 5, 1, W - 2);
    for (int x = startX; x < W - 1 && stovesPlaced < targetStoves; ++x) {
      if (b->tryPlaceFloor("S", 0, x, 0)) ++stovesPlaced;
    }
    b->tryPlaceFloor("F", 0, 0, 0);
    b->tryPlaceFloor("G", 0, 1, 0);

    int aisleX = W / 2;
    int countersPlaced = 0;
    for (int x = 0; x < W - 1 && countersPlaced < targetCounters; ++x) {
      if (x == aisleX) continue;
      if (b->tryPlaceFloor("C", 0, x, 2)) ++countersPlaced;
    }

    // Dining tables from y = 4 .. H - 1
    for (int tx = 1; tx <= W - 3; tx += 3) {
      for (int ty = 4; ty <= H - 2; ty += 3) {
        b->placeTableWithChairs(tx, ty, randRange(&rng, 0, 2), &rng);
      }
    }
  } else {
    // Archetype 2: Corner kitchen (top-left) + L-counter + open cafe dining hall
    int stovesPlaced = 0;
    for (int x = 0; x < 3 && stovesPlaced < targetStoves; ++x) {
      if (b->tryPlaceFloor("S", 0, x, 0)) ++stovesPlaced;
    }
    if (stovesPlaced < targetStoves) b->tryPlaceFloor("S", 3, 0, 1);
    b->tryPlaceFloor("F", 0, 3, 0);
    b->tryPlaceFloor("G", 3, 0, 2);

    int countersPlaced = 0;
    for (int y = 0; y <= 2 && countersPlaced < targetCounters; ++y) {
      if (b->tryPlaceFloor("C", 1, 4, y)) ++countersPlaced;
    }
    for (int x = 1; x <= 3 && countersPlaced < targetCounters; ++x) {
      if (b->tryPlaceFloor("C", 0, x, 3)) ++countersPlaced;
    }

    for (int tx = 6; tx <= W - 2; tx += 3) {
      for (int ty = 1; ty <= H - 2; ty += 3) {
        b->placeTableWithChairs(tx, ty, randRange(&rng, 0, 2), &rng);
      }
    }
    for (int tx = 1; tx <= 4 && tx <= W - 3; tx += 3) {
      if (H >= 7) b->placeTableWithChairs(tx, H - 2, randRange(&rng, 0, 1), &rng);
    }
  }

  // Realistic perimeter extras: plants (P), ATM/trash bin (B), lamp/TV/arcade (I)
  static const char* const kDecorTypes[3] = {"P", "B", "I"};
  int decorTarget = clampInt(2 + W / 3, 2, 6);
  for (int attempt = 0; attempt < 24 && decorTarget > 0; ++attempt) {
    int px = (attempt % 2 == 0) ? randRange(&rng, 0, W - 2) : 0;
    int py = (attempt % 2 == 1) ? randRange(&rng, 1, H - 1) : (H - 1);
    if (b->tryPlaceFloor(kDecorTypes[attempt % 3], 0, px, py)) {
      --decorTarget;
    }
  }

  // Back wall decorations on y == 0 (wall 0) and x == W - 1 (wall 1)
  static const char* const kWallTypes[3] = {"W", "L", "A"};
  for (int x = 1; x < W - 1; x += 2) {
    if ((stepSeed(&rng) % 3u) != 0u) {
      b->tryPlaceWall(kWallTypes[x % 3], 0, x);
    }
  }
  for (int y = 1; y < H - 2; y += 2) {
    if ((stepSeed(&rng) % 2u) == 0u) {
      b->tryPlaceWall(kWallTypes[(y + 1) % 3], 1, y);
    }
  }
}

void hook_EnemyLayoutsLoad() {
  if (g_origEnemyLayoutsLoad) {
    g_origEnemyLayoutsLoad();
  }
  if (!g_generatingSyntheticRaid || !g_baseAddr || !g_opNewArray || !g_stringDefaultCtor ||
      !g_stringAssign || !g_enemyLayoutsUnload) {
    return;
  }

  // GameStateRaid::init advances `r1` groups across EnemyLayouts::data using NUM_ENEMY_LAYOUTS
  // (up to 4 jumps, or 4 when theme == 13). Populate kNumLayoutGroups (> NUM_ENEMY_LAYOUTS) so
  // the group-skip loop never runs past EnemyLayouts::dataCount and dereferences NULL.
  int numEngineLayouts = *reinterpret_cast<int32_t*>(g_baseAddr + 0x1dc598);
  int numGroups = clampInt(numEngineLayouts + 1, 6, 8);

  std::vector<LayoutBuilder> groups(numGroups);
  int totalRecords = 0;
  for (int g = 0; g < numGroups; ++g) {
    buildProceduralLayout(
        g_activeRaidLevel,
        g_activeRaidSeed ^ (static_cast<uint32_t>(g + 1) * 0x9E3779B9u),
        &groups[g]);
    totalRecords += 1 + groups[g].count;
  }

  g_enemyLayoutsUnload();

  uint8_t* mem = static_cast<uint8_t*>(g_opNewArray(static_cast<uint32_t>(8 + totalRecords * 20)));
  if (!mem) return;

  *reinterpret_cast<uint32_t*>(mem) = 20u;
  *reinterpret_cast<uint32_t*>(mem + 4) = static_cast<uint32_t>(totalRecords);
  PlacementRecord* recs = reinterpret_cast<PlacementRecord*>(mem + 8);

  for (int i = 0; i < totalRecords; ++i) {
    g_stringDefaultCtor(recs[i].typeStr);
  }

  int cursor = 0;
  for (int g = 0; g < numGroups; ++g) {
    g_stringAssign(recs[cursor].typeStr, "");
    recs[cursor].a = groups[g].count;
    recs[cursor].b = groups[g].w;
    recs[cursor].c = groups[g].h;
    ++cursor;

    for (int i = 0; i < groups[g].count; ++i) {
      g_stringAssign(recs[cursor].typeStr, groups[g].items[i].type);
      recs[cursor].a = groups[g].items[i].orient;
      recs[cursor].b = groups[g].items[i].x;
      recs[cursor].c = groups[g].items[i].y;
      ++cursor;
    }
  }

  *reinterpret_cast<PlacementRecord**>(g_baseAddr + 0x1dd230) = recs;
  *reinterpret_cast<int16_t*>(g_baseAddr + 0x1dd22c) = static_cast<int16_t>(totalRecords);
  LOGI("Generated %d procedural raid layouts (%d total recs) for lv %d theme %d",
       numGroups, totalRecords, g_activeRaidLevel, g_activeRaidTheme);
}

void hook_EnemyItemsLoad() {
  if (g_origEnemyItemsLoad) {
    g_origEnemyItemsLoad();
  }
  if (!g_generatingSyntheticRaid || !g_baseAddr || !g_stringAssignStr) return;

  int16_t count = *reinterpret_cast<int16_t*>(g_baseAddr + 0x1dd224);
  ItemSetRecord* items = *reinterpret_cast<ItemSetRecord**>(g_baseAddr + 0x1dd228);
  if (!items || count <= 1) return;

  int theme = clampInt(g_activeRaidTheme, 0, static_cast<int>(count) - 1);
  if (theme != 0) {
    g_stringAssignStr(items[0].name, items[theme].name);
    for (int s = 0; s < 16; ++s) {
      g_stringAssignStr(items[0].slots[s], items[theme].slots[s]);
    }
  }
}

void launchSyntheticRaid(void* zc, int theme, const char* cafeName, int cafeLevel, uint32_t seed) {
  if (!zc || !g_opNew || !g_raidCtor || !g_loadingCtor || !g_setNextState) return;
  if (g_haveZombies && !g_haveZombies(zc)) return;

  int clampedTheme = clampInt(theme, 0, kNumRaidThemes - 1);
  int level = clampInt(cafeLevel, 1, 99);
  int raidSlot = kFirstSyntheticRaidSlot + clampedTheme;

  g_activeRaidSlot = raidSlot;
  g_activeRaidTheme = clampedTheme;
  g_activeRaidLevel = level;
  g_activeRaidSeed = seed ? seed : (nextRand() | 1u);
  std::strncpy(g_activeRaidName, cafeName ? cafeName : "Rival Cafe", sizeof(g_activeRaidName) - 1);
  g_activeRaidName[sizeof(g_activeRaidName) - 1] = '\0';

  void* raid = g_opNew(kGameStateRaidSize);
  if (!raid) return;
  std::memset(raid, 0, kGameStateRaidSize);
  // arg1 = cafe difficulty level (clamped inside ctor by NUM_LEVEL_OPTIONS), arg2 = layoutIdx 0
  g_raidCtor(raid, level, 0);

  // Assign synthetic enemySlot >= 50 so clearEnemyData_guard & saveData skip story cafe slots
  *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(raid) + 52) = raidSlot;

  void* loading = g_opNew(kLoadingGameStateSize);
  if (!loading) return;
  std::memset(loading, 0, kLoadingGameStateSize);
  g_loadingCtor(loading, raid, nullptr, 0);

  // CRITICAL: Switch vtable from LoadingGameState to GameStateLoading (+8) just like
  // GameStateMap::tick & EnemyCafeDialog::tick so LoadingGameState::paint never
  // dereferences null CapcomFont* mFont.
  if (g_baseAddr) {
    uintptr_t gameLoadingVptr = *reinterpret_cast<uintptr_t*>(g_baseAddr + 0x1d5d48);
    if (gameLoadingVptr) {
      *reinterpret_cast<uintptr_t*>(loading) = gameLoadingVptr + 8u;
    }
  }
  *(static_cast<uint8_t*>(loading) + 0x14) = 0;

  g_setNextState(zc, loading);
}

// --- Hook Functions ---

void clearCallerPendingFlag(void* callerState) {
  if (!callerState || !g_baseAddr) return;
  uintptr_t vptr = *reinterpret_cast<uintptr_t*>(callerState);
  if (vptr == g_baseAddr + kGameStateMapVtableOff + 8u) {
    *(static_cast<uint8_t*>(callerState) + 0x1db) = 0;
  } else if (vptr == g_baseAddr + kGameStateFriendCafeVtableOff + 8u) {
    *(static_cast<uint8_t*>(callerState) + 0x214) = 0;
  }
}

void hook_GameStateMap_updateList(void* map) {
  if (map) {
    void* zc = *reinterpret_cast<void**>(static_cast<uint8_t*>(map) + 12);
    if (zc) {
      generateFreshCafeBatch(readPlayerLevel(zc));
      syncFriendsVectorWithBatch(zc);
      *(static_cast<uint8_t*>(zc) + 224) = 0;
    }
    clearCallerPendingFlag(map);
  }
  if (g_origMapUpdateList) {
    g_origMapUpdateList(map);
  }
}

void hook_GameStateRaid_init(void* raid) {
  bool isSynthetic = false;
  if (raid) {
    int slot = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(raid) + 52);
    if (slot >= kFirstSyntheticRaidSlot) {
      isSynthetic = true;
      *(static_cast<uint8_t*>(raid) + 0x12) = 0;
      *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(raid) + 56) = 0;  // layoutIdx = 0 (not BOSS_THEME 13)
    }
  }
  g_generatingSyntheticRaid = isSynthetic;
  if (g_origRaidInit) {
    g_origRaidInit(raid);
  }
  g_generatingSyntheticRaid = false;
}

void hook_GameStateRaid_saveData(void* raid) {
  if (raid) {
    int slot = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(raid) + 52);
    if (slot >= kFirstSyntheticRaidSlot) {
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
  g_generatingSyntheticRaid = false;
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
  clearCallerPendingFlag(map);
  if (zc) *(static_cast<uint8_t*>(zc) + 224) = 0;
  if (!zc) return;

  if (!g_cafesInitialized) {
    generateFreshCafeBatch(readPlayerLevel(zc));
  }

  const SyntheticCafe* cafe = findCafeByUid(uid);
  if (!cafe) cafe = findCafeById(friendId);
  if (!cafe) cafe = &g_cafes[nextRand() % static_cast<uint32_t>(kNumRandomCafes)];

  launchSyntheticRaid(zc, cafe->theme, cafe->name, cafe->level, cafe->seed);
}

void hook_CCServer_RetrieveRandomGameState(
    void* /*ccServer*/, void* /*onOk*/, void* /*onFail*/, void* callerState, int /*arg4*/) {
  if (!callerState) return;
  void* zc = *reinterpret_cast<void**>(static_cast<uint8_t*>(callerState) + 12);
  clearCallerPendingFlag(callerState);
  if (zc) *(static_cast<uint8_t*>(zc) + 224) = 0;
  if (!zc) return;

  int baseLvl = readPlayerLevel(zc);
  int level = clampInt(baseLvl + static_cast<int>(nextRand() % 5u) - 1, 1, 99);
  int theme = static_cast<int>(nextRand() % static_cast<uint32_t>(kNumRaidThemes));
  const char* title = kRandomTitles[nextRand() % static_cast<uint32_t>(kNumRandomTitles)];

  launchSyntheticRaid(zc, theme, title, level, nextRand() | 1u);
}

void* hook_FurnitureData_ctor(void* fd, void* stream, int idx, void* imgs, void* map) {
  if (g_origFurnitureDataCtor) {
    g_origFurnitureDataCtor(fd, stream, idx, imgs, map);
  }
  if (!fd) return fd;
  uint8_t* p = static_cast<uint8_t*>(fd);
  if (*(p + 0x44) == 10) {
    int16_t origImg = *reinterpret_cast<int16_t*>(p + 0x3c);
    int tier = 0;
    const char* name = "$10,000 Cash";
    const char* desc = "Buy $10,000 Cash for Free!";
    int32_t priceToxin = 0;
    int32_t cashAmt = 10000;
    if (origImg == 64) {
      tier = 1;
      name = "$50,000 Cash";
      desc = "Buy $50,000 Cash for Free!";
      cashAmt = 50000;
    } else if (origImg == 65) {
      tier = 2;
      name = "$250,000 Cash";
      desc = "Buy $250,000 Cash for Free!";
      cashAmt = 250000;
    } else if (origImg == 66) {
      tier = 3;
      name = "$1,000,000 Cash";
      desc = "Buy $1,000,000 Cash for Free!";
      cashAmt = 1000000;
    }

    static const int16_t kCashImgIndices[4] = {81, 82, 83, 84};
    int16_t cashIcon = kCashImgIndices[tier];
    *reinterpret_cast<int16_t*>(p + 0x3c) = cashIcon;
    *reinterpret_cast<int16_t*>(p + 0x3e) = cashIcon;
    *reinterpret_cast<int16_t*>(p + 0x40) = cashIcon;
    *reinterpret_cast<int16_t*>(p + 0x42) = cashIcon;
    *(p + 0x58) = 0;  // furniture pack 0

    *(p + 0x28) = 0;
    *reinterpret_cast<int32_t*>(p + 0x34) = priceToxin;
    *(p + 0x38) = 1;
    *(p + 0x45) = 5;
    *reinterpret_cast<int32_t*>(p + 0x54) = cashAmt;
    if (g_stringAssign) {
      g_stringAssign(p + 0x2c, name);
      g_stringAssign(p + 0x60, desc);
    }
  }
  return fd;
}

}  // namespace

void installRandomMapCafes(uintptr_t base) {
  g_baseAddr = base;
  g_opNew = reinterpret_cast<OpNewFn>((base + 0x138eac) | 1u);
  g_opNewArray = reinterpret_cast<OpNewArrayFn>((base + 0x138ea4) | 1u);
  g_stringDefaultCtor = reinterpret_cast<StringDefaultCtorFn>((base + 0x141b90) | 1u);
  g_stringCtor = reinterpret_cast<StringCtorFn>((base + 0x141f1c) | 1u);
  g_stringAssign = reinterpret_cast<StringAssignFn>((base + 0x142418) | 1u);
  g_stringAssignStr = reinterpret_cast<StringAssignStrFn>((base + 0x1423f4) | 1u);
  g_addFriend = reinterpret_cast<AddFriendFn>((base + 0x12d588) | 1u);
  g_haveZombies = reinterpret_cast<HaveZombiesFn>((base + 0x11fe10) | 1u);
  g_raidCtor = reinterpret_cast<GameStateRaidCtorFn>((base + 0x0ce594) | 1u);
  g_loadingCtor = reinterpret_cast<LoadingGameStateCtorFn>((base + 0x13f590) | 1u);
  g_setNextState = reinterpret_cast<SetNextStateFn>((base + 0x139934) | 1u);
  g_enemyLayoutsUnload = reinterpret_cast<VoidFn>((base + 0x085394) | 1u);

  bool ok = true;
  ok &= Memory::hookThumb12(base + 0x0c4cb0, &hook_GameStateMap_updateList, &g_origMapUpdateList);
  ok &= Memory::hookThumb12(base + 0x0cf824, &hook_GameStateRaid_init, &g_origRaidInit);
  ok &= Memory::hookThumb12(base + 0x0cbbe8, &hook_GameStateRaid_saveData, &g_origRaidSaveData);
  ok &= Memory::hookThumb12(base + 0x123388, &hook_ZombieCafe_getEnemyCafeName, &g_origGetEnemyCafeName);
  ok &= Memory::hookThumb12(base + 0x0a88d0, &hook_GameStateCafe_init, &g_origCafeInit);

  ok &= hookLoadWithStrTramp(base + 0x0854fc, base + 0x19f150, base + 0x085508,
                             &hook_EnemyLayoutsLoad, &g_origEnemyLayoutsLoad);
  ok &= hookLoadWithStrTramp(base + 0x0852f8, base + 0x19f138, base + 0x085304,
                             &hook_EnemyItemsLoad, &g_origEnemyItemsLoad);

  ok &= Memory::redirectThumb8Fn(base + 0x18a3dc, &hook_CCServer_IsFriendBanned);
  ok &= Memory::redirectThumb8Fn(base + 0x18919c, &hook_CCServer_GetFriendUniqueId);
  ok &= Memory::redirectThumb8Fn(base + 0x1893c8, &hook_CCServer_RetrieveGameStateForUniqueId);
  ok &= Memory::redirectThumb8Fn(base + 0x18928c, &hook_CCServer_RetrieveRandomGameState);

  LOGI("RandomMapCafes hooks installed: %s", ok ? "OK" : "PARTIAL/FAILED");
}

void installFreeCashStore(uintptr_t base) {
  g_baseAddr = base;
  g_stringAssign = reinterpret_cast<StringAssignFn>((base + 0x142418) | 1u);
  bool ok = Memory::hookThumb12(base + 0x06435c, &hook_FurnitureData_ctor, &g_origFurnitureDataCtor);
  LOGI("FreeCashStore hook installed: %s", ok ? "OK" : "FAILED");
}
