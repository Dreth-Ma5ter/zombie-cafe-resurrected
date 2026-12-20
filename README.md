![Zombie Cafe Resurrected banner](src/assets/images/banner.png)

# Zombie Cafe Resurrected

Maintained Android port, bug-fix, offline raid, and compatibility release of Capcom's *Zombie Cafe*, built from `zombie-cafe-revival-android` with automated dual-APK GitHub Actions builds.

See [CHANGELOG.md](CHANGELOG.md) for the full list of fixes and changes from the original repository.

## APK Variants

Download prebuilt APKs from the [Releases](https://github.com/Dreth-Ma5ter/zombie-cafe-resurrected/releases) page (or `ZombieCafe-Resurrected-APKs` CI artifact). GitHub Actions builds two signed `armeabi-v7a` APK variants:

| Variant | Artifact File | Differences |
| --- | --- | --- |
| **Free Toxin + Cash** | `ZombieCafe-Resurrected-FreeToxin.apk` | Opens the Toxin purchase menu (`+`) with all 5 packs marked `FREE`, no cooldown, and converts **Store -> Specials** `Type 10` bundles into free **\$10,000 – \$1,000,000 Cash** packs with dedicated Cash icons |
| **Standard** | `ZombieCafe-Resurrected-Standard.apk` | Keeps `BuyToxinDialog` disabled for normal progression while including all stability, procedural raid, Save Backup, and Android compatibility fixes |

## Key Fixes Over Upstream

- **Post-raid & Map crashes fixed:** Patched 1-byte heap overflows in `javaMD5String`, `javaMD5Data`, and `StringUtil::stringFromUtf8` that triggered Android Scudo chunk-header `SIGABRT` crashes on leaving the cafe, and fixed `LoadingGameState` `mFont` `NULL` dereference when tapping rival Map cafes.
- **Working offline & story raids:** Story cafes remain raidable offline without hanging on dead server endpoints, and the startup EULA/disclaimer popup is skipped automatically.
- **Procedural rival Map cafes:** Opening the Raid Map refreshes 8 rival cafes scaled near your cafe level (plus **Visit Random Cafe**) with procedurally generated realistic interiors (`7x6`–`15x14`), themed furniture, cooking dishes, and zombie staff, isolated from story cafe saves (`raidCafe*.dat`).
- **Save Backup (Export / Import `.zip`):** Added **Options -> Save Data -> Backup** using Android Storage Access Framework (`ACTION_CREATE_DOCUMENT` / `ACTION_OPEN_DOCUMENT`) so saves (`*.dat`, `*.caf`, `BACKUP*`, `Options.xml`) can be backed up and restored across devices on Android 5–17.
- **Android 14–17 compatibility & smaller APK:** Updated manifest `exported` flags and `AlarmReceiver` notifications (`Notification.Builder` on API 23+), stripped dead third-party ad/IAP SDKs (`Amazon`, `Chartboost`, `Fiksu`, `Billing`, `PayPal` data blobs), preserved indexed PNG color palettes with `optipng -nc`, and added automated CI builds.

## Repository Map

| Path | Contents |
| --- | --- |
| `src/` | Decoded Android manifest, Smali application layer, native libraries (`libZombieCafeAndroid.so`, C++ `ZombieCafeExtension`), game data, and assets |
| `tool/` | Go resource packers, binary codecs, `patch_en_lib.py` native binary patches, and build tooling |
| `docs/` | Compatibility investigations, balance records, release notes, and implementation reports |
| `.github/workflows/` | Automated dual-APK (`FreeToxin` and `Standard`) NDK + Go + Apktool + `apksigner` CI pipeline |

## Building

Requires Go 1.23, CMake, Android NDK, JDK 17, Android Build-Tools (`zipalign`, `apksigner`), `apktool`, and Python 3 (plus `optipng` if running PNG optimization):

```bash
# Build either ON (FreeToxin) or OFF (Standard)
cmake -S src/lib/cpp -B src/lib/cpp/build \
  -DCMAKE_TOOLCHAIN_FILE="$NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=armeabi-v7a \
  -DANDROID_PLATFORM=android-21 \
  -DCMAKE_BUILD_TYPE=Release \
  -DZCR_FREE_TOXIN=ON
cmake --build src/lib/cpp/build

go run ./tool/build_tool/ -i src/ -o build/
python3 tool/patch_en_lib.py build/lib/armeabi-v7a/libZombieCafeAndroid.so build/lib/armeabi-v7a/libZombieCafeAndroid.so
cp src/lib/cpp/build/libZombieCafeExtension.so build/lib/armeabi-v7a/libZombieCafeExtension.so

apktool b build -o build/out/unsigned.apk
zipalign -p -f 4 build/out/unsigned.apk build/out/aligned.apk
apksigner sign --ks debug.keystore --ks-pass pass:zombiecafe --key-pass pass:zombiecafe --ks-key-alias alias_name --out build/out/ZombieCafe-Resurrected.apk build/out/aligned.apk
```

*Note: `libZombieCafeAndroid.so` is a prebuilt 32-bit ARM shared object, so 32-bit ARM support (`armeabi-v7a` hardware support or Android translator such as Tango) is required.*

## Contributors

- **dark-chocolate-enjoyer** — Upstream [zombie-cafe-revival-android](https://github.com/dark-chocolate-enjoyer/zombie-cafe-revival-android) baseline (`DT_TEXTREL` compatibility patch, audio/music repair, character & food balance rework, tooling, and documentation)
- **Airyzz** — Original [zombie-cafe-revival](https://github.com/Airyzz/zombie-cafe-revival) reverse-engineering and Android revival foundation
