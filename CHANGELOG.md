# Changelog

All notable fixes and improvements in **Zombie Cafe Resurrected** compared to the upstream `dark-chocolate-enjoyer/zombie-cafe-revival-android` (v1.1.0) baseline.

## Bug Fixes & Stability

- **Fixed post-raid Raid Map crash (`SIGABRT` Scudo corrupted chunk header):**
  - Patched `javaMD5String` (`0x17F2FC`), `javaMD5Data` (`0x17F7C2`), and `StringUtil::stringFromUtf8` (`0x143422`) in [tool/patch_en_lib.py](tool/patch_en_lib.py) to allocate `len + 1` bytes via `malloc_z` instead of writing `buf[len] = 0` one byte past `malloc(len)` during `CCServer::SaveMyGameState` on cafe exit.
- **Fixed crash when tapping generated cafes on the Map:**
  - Switched synthetic raid launch in [src/lib/cpp/RandomMapCafes.cpp](src/lib/cpp/RandomMapCafes.cpp) to the 3-argument `LoadingGameState(GameState*, CapcomFont*, int)` constructor (`flags = 0`) instead of `LoadingGameState(GameState*)` (which rendered with a `NULL` font pointer).
  - Bounded `GameStateRaid`'s `EnemyLayouts` slot parameter to `0..13` so higher-level saves never index out of bounds during `GameStateRaid::init`.
  - Guarded `GameStateRaid::layoutState` (`clearEnemyData_guard` and `raidCooldown_guard` in [tool/patch_en_lib.py](tool/patch_en_lib.py)) and hooked `GameStateRaid::saveData` so temporary random raids (`enemySlot >= 50`) never overwrite story cafe cooldowns, story slots (`0..13`), or `raidCafe*.dat`.
- **Skipped startup EULA / disclaimer prompt:**
  - Bypassed early EULA/warning alert dialogs in `ZombieCafeAndroid.ShowAlertBox` (`src/smali/com/capcom/zombiecafeandroid/ZombieCafeAndroid.smali`) and marked EULA accepted automatically.

## Features & Gameplay

- **Working offline & story raids:**
  - Forced offline detection cleanly in [src/smali/com/capcom/zombiecafeandroid/URLManager.smali](src/smali/com/capcom/zombiecafeandroid/URLManager.smali) and `ZombieCafeAndroid` (`USEINTERNET = false`) so story cafes remain raidable without broken server calls.
- **Dynamic randomly generated Map cafes (refreshed every Map open):**
  - Hooked `GameStateMap::updateList`, `GameStateRaid::init`, `GameStateRaid::saveData`, `ZombieCafe::getEnemyCafeName`, `GameStateCafe::init`, `CCServer::IsFriendBanned`, `CCServer::GetFriendUniqueId`, `CCServer::RetrieveGameStateForUniqueId`, and `CCServer::RetrieveRandomGameState` in [src/lib/cpp/RandomMapCafes.cpp](src/lib/cpp/RandomMapCafes.cpp).
  - Generates 8 freshly shuffled rival cafes with scaled levels and random themes each time the Map opens, and makes both individual rival cafes and **Visit Random Cafe** playable offline as raids.
- **Two APK variants (`FreeToxin` and `Standard`):**
  - Added CMake toggle `ZCR_FREE_TOXIN` in [src/lib/cpp/CMakeLists.txt](src/lib/cpp/CMakeLists.txt) and dual-APK builds in [.github/workflows/build-apk.yml](.github/workflows/build-apk.yml).
  - **`ZombieCafe-Resurrected-FreeToxin.apk` (`ZCR_FREE_TOXIN=ON`):**
    - Enables the `+` Toxin purchase dialog (`BuyToxinDialog`), labels all 5 packs `FREE`, removes purchase cooldown checks (`ZombieCafe::isPurchaseTooFrequent`), and credits `50 / 125 / 350 / 800 / 2000` Toxin directly on tap without leaving the cafe (`BuyToxin` / `CC_Android.fromNative_BuyStuff`).
    - Restores `zc->cash` (`+0x1ac`) handling in `GameStateCafe::completeStorePurchase` and hooks `FurnitureData` (`0x06435c`) via `installFreeCashStore` so **Store -> Specials** offers **\$10,000**, **\$50,000**, **\$250,000**, and **\$1,000,000 Cash** packs for `5 / 15 / 50 / 150` Toxin.
  - **`ZombieCafe-Resurrected-Standard.apk` (`ZCR_FREE_TOXIN=OFF`):**
    - Keeps `BuyToxinDialog::show()` disabled for standard progression while retaining all crash, offline raid, random Map cafe, and Android compatibility fixes.

## Android Compatibility & Build Size

- **Android 14 / 15 / 16 / 17 compatibility:**
  - Updated [src/AndroidManifest.xml](src/AndroidManifest.xml) (`android:exported="true"` on main activity, `android:exported="false"` on `AlarmReceiver`, removed stale billing/ad/tracking receivers and `READ_PHONE_STATE` / `BILLING` permissions, added optional `org.apache.http.legacy`).
  - Updated [src/smali/com/capcom/zombiecafeandroid/AlarmReceiver.smali](src/smali/com/capcom/zombiecafeandroid/AlarmReceiver.smali) to use `Notification.Builder` on API 23+ instead of removed legacy `setLatestEventInfo`.
  - Compiled `libZombieCafeExtension.so` as Thumb-2 (`-Os -ffunction-sections -fdata-sections -mthumb -Wl,--gc-sections,-s`). *(ARM32 `armeabi` remains required because `libZombieCafeAndroid.so` is a closed-source 32-bit ARM binary.)*
- **Smaller APK size & automated CI:**
  - Stripped dead third-party SDK Smali/assets (`Amazon IAP`, `Chartboost`, `Fiksu`, legacy `Capcom Billing`, `PayPal` data blobs) and updated [tool/build_tool/copylist/copy_files.go](tool/build_tool/copylist/copy_files.go).
  - Added lossless color-preserving PNG optimization (`optipng -o2 -nc -strip all`) and automated dual-APK signing (`zipalign` + `apksigner`) in [.github/workflows/build-apk.yml](.github/workflows/build-apk.yml).
