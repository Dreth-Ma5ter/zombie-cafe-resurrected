# Changelog

All notable fixes and improvements in **Zombie Cafe Resurrected** compared to the upstream `dark-chocolate-enjoyer/zombie-cafe-revival-android` (v1.1.0) baseline.

## Bug Fixes & Stability

- **Fixed post-raid Raid Map crash (`SIGABRT` Scudo corrupted chunk header):**
  - Patched `javaMD5String` (`0x17F2FC`), `javaMD5Data` (`0x17F7C2`), and `StringUtil::stringFromUtf8` (`0x143422`) in [tool/patch_en_lib.py](tool/patch_en_lib.py) to allocate `len + 1` bytes via `malloc_z` instead of writing `buf[len] = 0` one byte past `malloc(len)` during `CCServer::SaveMyGameState` on cafe exit.
- **Fixed crash when tapping randomly generated Map cafes:**
  - Fixed `LoadingGameState::paint` `NULL` dereference (`mFont == nullptr`) in [src/lib/cpp/RandomMapCafes.cpp](src/lib/cpp/RandomMapCafes.cpp) by switching the synthetic loading state's vtable to `_ZTV16GameStateLoading + 8` and clearing `showPercent` identically to native callers (`GameStateMap::tick`, `EnemyCafeDialog::tick`).
  - Populated multiple layout groups (`>= NUM_ENEMY_LAYOUTS + 1`) in `hook_EnemyLayoutsLoad` so `GameStateRaid::init`'s random layout-group selection loop never runs past `EnemyLayouts::dataCount` (`NULL + 8` / `NULL + 12` dereference).
  - Guarded `GameStateRaid::layoutState` (`clearEnemyData_guard` and `raidCooldown_guard` in [tool/patch_en_lib.py](tool/patch_en_lib.py)) and hooked `GameStateRaid::saveData` / `GameStateRaid::init` so temporary random raids (`enemySlot >= 50`) never collide with story cafe saves or overwrite story cooldowns.
  - Fixed `syncFriendsVectorWithBatch` in [src/lib/cpp/RandomMapCafes.cpp](src/lib/cpp/RandomMapCafes.cpp) to iterate `0..lastIndex` (matching `ZombieCafe::AddFriend`'s `lastIndex` counter at `+0x2a8`) and write `uid` into `FriendData+36` instead of overwriting `uid` with `name`.
  - Fixed `playerLevel` lookup to read `ZombieCafe+0x1b0` (`432`) instead of the pointer at `+0x26c` (`620`), isolated `hook_GameStateRaid_init`/`saveData` synthetic checks solely to `enemySlot >= 50`, and guarded caller state clearing for both `GameStateMap` (`+0x1db`) and `GameStateFriendCafe` (`+0x214`).
- **Fixed crash when tapping Save Data -> Backup in Options:**
  - Replaced the erroneous `SmDev()` call in `hook_CCFacebook_Login` ([src/lib/cpp/SaveBackup.cpp](src/lib/cpp/SaveBackup.cpp)) with the live `ZombieCafe*` pointer captured from `GameStateOptions` (`+0x0c`), preventing a crash when flushing the save before opening the Export/Import menu, and explicitly registered the `SaveBackup` JNI native methods on load.
- **Fixed Cash pack icons in FreeToxin Store -> Specials:**
  - Replaced the inherited green Toxin bottle icons (`63..66`) on the 4 Store Cash bundles (`$10,000`, `$50,000`, `$250,000`, `$1,000,000 Cash`) with dedicated Cash bundle sprites in `src/assets/images/furniture/81..84.png` mapped in `hook_FurnitureData_ctor`.
- **Skipped startup EULA / disclaimer prompt:**
  - Bypassed early EULA/warning alert dialogs in `ZombieCafeAndroid.ShowAlertBox` (`src/smali/com/capcom/zombiecafeandroid/ZombieCafeAndroid.smali`) and marked EULA accepted automatically.

## Features & Gameplay

- **Working offline & story raids:**
  - Forced offline detection cleanly in [src/smali/com/capcom/zombiecafeandroid/URLManager.smali](src/smali/com/capcom/zombiecafeandroid/URLManager.smali) and `ZombieCafeAndroid` (`USEINTERNET = false`) so story cafes remain raidable without broken server calls.
- **Procedural rival cafes & dynamic Raid Map:**
  - Hooked `GameStateMap::updateList`, `GameStateRaid::init`, `GameStateRaid::saveData`, `EnemyLayouts::load`, `EnemyItems::load`, `ZombieCafe::getEnemyCafeName`, `GameStateCafe::init`, and `CCServer::*` in [src/lib/cpp/RandomMapCafes.cpp](src/lib/cpp/RandomMapCafes.cpp).
  - Generates 8 freshly shuffled rival cafes each time the Map opens and procedurally builds unique cafe floorplans (expansion sizes `7x6` up to `15x14` scaled to cafe level, themed buildable kitchens, serving counters, dining sets, wall/floor decor, realistic zombie staff, and customers) playable offline via both individual rival cafes and **Visit Random Cafe**.
- **Save Backup (Export & Import `.zip` saves):**
  - Replaced the dead offline Facebook Connect button inside **Options** (`SAVE DATA` -> `BACKUP`) with a cross-version Android Storage Access Framework (`ACTION_CREATE_DOCUMENT` / `ACTION_OPEN_DOCUMENT`) backup manager in [src/lib/cpp/SaveBackup.cpp](src/lib/cpp/SaveBackup.cpp) and [src/smali/com/capcom/zombiecafeandroid/SaveBackup.smali](src/smali/com/capcom/zombiecafeandroid/SaveBackup.smali).
  - Exports all active save files (`*.dat`, `*.caf`, `BACKUP*`) and `Options.xml` settings into a standard `.zip` archive (supports both `STORE` and `DEFLATE` on import, validates save entries & CRC-32 checksums, restores atomically, and cleanly restarts the game).
- **Two APK variants (`FreeToxin` and `Standard`):**
  - Added CMake toggle `ZCR_FREE_TOXIN` in [src/lib/cpp/CMakeLists.txt](src/lib/cpp/CMakeLists.txt) and dual-APK builds in [.github/workflows/build-apk.yml](.github/workflows/build-apk.yml).
  - **`ZombieCafe-Resurrected-FreeToxin.apk` (`ZCR_FREE_TOXIN=ON`):**
    - Enables the `+` Toxin purchase dialog (`BuyToxinDialog`), labels all 5 packs `FREE`, removes purchase cooldown checks (`ZombieCafe::isPurchaseTooFrequent`), and credits `50 / 125 / 350 / 800 / 2000` Toxin directly on tap (`BuyToxin` / `CC_Android.fromNative_BuyStuff`).
    - Restores `zc->cash` (`+0x1ac`) handling in `GameStateCafe::completeStorePurchase` and converts **Store -> Specials** `Type 10` items into free **\$10,000**, **\$50,000**, **\$250,000**, and **\$1,000,000 Cash** packs with dedicated Cash icons.
  - **`ZombieCafe-Resurrected-Standard.apk` (`ZCR_FREE_TOXIN=OFF`):**
    - Keeps `BuyToxinDialog::show()` disabled for standard progression while retaining all crash, procedural Map cafe, Save Backup, and Android compatibility improvements.

## Android Compatibility & Build Size

- **Android 14 / 15 / 16 / 17+ compatibility:**
  - Raised `targetSdkVersion` to `36` (`Android 16` / forward-compatible with `Android 17+`) in [src/apktool.yml](src/apktool.yml) and enabled `android:pageSizeCompat="enabled"` + standard `android:glEsVersion="0x00010000"` in [src/AndroidManifest.xml](src/AndroidManifest.xml).
  - Moved packaged native libraries from deprecated `lib/armeabi/` to `lib/armeabi-v7a/` across [tool/build_tool/copylist/copy_files.go](tool/build_tool/copylist/copy_files.go), [.github/workflows/build-apk.yml](.github/workflows/build-apk.yml), and `src/lib/`.
  - Added 16 KB ELF segment alignment linker flags (`-z max-page-size=16384 -z common-page-size=16384`) to [src/lib/cpp/CMakeLists.txt](src/lib/cpp/CMakeLists.txt), and updated [src/lib/cpp/Memory.cpp](src/lib/cpp/Memory.cpp) / [src/lib/cpp/ZombieCafeExtension.cpp](src/lib/cpp/ZombieCafeExtension.cpp) to use dynamic `sysconf(_SC_PAGESIZE)` page math and `RW -> RX` W^X trampoline allocation via `Memory::finalizeTrampolines()`.
  - Updated [src/smali/com/capcom/zombiecafeandroid/ZombieCafeAndroid.smali](src/smali/com/capcom/zombiecafeandroid/ZombieCafeAndroid.smali), [src/smali/com/capcom/zombiecafeandroid/AlarmReceiver.smali](src/smali/com/capcom/zombiecafeandroid/AlarmReceiver.smali), and [src/smali/com/capcom/zombiecafeandroid/y.smali](src/smali/com/capcom/zombiecafeandroid/y.smali) for API 31–36+ (`FLAG_IMMUTABLE` on `PendingIntent`, `RECEIVER_NOT_EXPORTED` on `registerReceiver`, `NotificationChannel` on API 26+, guarded `WebView` initialization, and non-blocking exception logging).
  - Updated [.github/workflows/build-apk.yml](.github/workflows/build-apk.yml) to Apktool `2.12.1` and Android Build-Tools `35.0.0`.
  - Compiled `libZombieCafeExtension.so` as Thumb-2 (`-Os -ffunction-sections -fdata-sections -mthumb -Wl,--gc-sections,-s`). *(32-bit `armeabi-v7a` hardware support or translation such as Tango remains required because `libZombieCafeAndroid.so` is a closed-source 32-bit ARM binary.)*
- **Smaller APK size & automated CI:**
  - Stripped dead third-party SDK Smali/assets (`Amazon IAP`, `Chartboost`, `Fiksu`, legacy `Capcom Billing`, `PayPal` data blobs) and updated [tool/build_tool/copylist/copy_files.go](tool/build_tool/copylist/copy_files.go).
  - Added lossless color-preserving PNG optimization (`optipng -o2 -nc -strip all`) and automated dual-APK signing (`zipalign` + `apksigner`) in [.github/workflows/build-apk.yml](.github/workflows/build-apk.yml).
