#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>
#include <string>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <sys/mman.h>
#include "Memory.h"
#include "RandomMapCafes.h"
#include "SaveBackup.h"

#ifndef ZCR_FREE_TOXIN
#define ZCR_FREE_TOXIN 1
#endif

#define LOGI(...) \
  ((void)__android_log_print(ANDROID_LOG_INFO, "zombieCafeExtension::", __VA_ARGS__))


typedef jint (*jni_OnLoad)(JavaVM* vm, void* reserved);
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
  LOGI("Zombie Cafe Extension Loaded!");
  uintptr_t base = reinterpret_cast<uintptr_t>(Memory::getBaseAddress()); 
  
  const char* infoStr = "ZCR - %s\0";
  Memory::memcpyProtected((void*)(base + 0x1a14dc), infoStr, strlen(infoStr) + 1);

                          //http://zombiecafe.capcomcanada.com/updater/%s
  const char* updaterUrl = "https://zc.airyz.xyz/v1/updater/%s\0";
  Memory::memcpyProtected((void*)(base + 0x1a6610), updaterUrl, strlen(updaterUrl) + 1);

                    //http://zombiecafe.capcomcanada.com/x
  const char* xUrl = "https://zc.airyz.xyz/v1/x\0";
  Memory::memcpyProtected((void*)(base + 0x1a839c), xUrl, strlen(xUrl) + 1);

                      //http://zombiecafe.capcomcanada.com/zca
  const char* zcaUrl = "https://zc.airyz.xyz/v1/zca\0";
  Memory::memcpyProtected((void*)(base + 0x1a842c), zcaUrl, strlen(zcaUrl) + 1);


#if ZCR_FREE_TOXIN
  {
    const uint8_t retZero[4] = {0x00, 0x20, 0x70, 0x47};  // movs r0, #0; bx lr
    Memory::memcpyProtected((void*)(base + 0x121f20), retZero, sizeof(retZero));
    __builtin___clear_cache((char*)(base + 0x121f20), (char*)(base + 0x121f24));

    Memory::setNop((void*)(base + 0x0600a8), 4);  // BuyToxinDialog::tick skip state switch
    __builtin___clear_cache((char*)(base + 0x0600a8), (char*)(base + 0x0600ac));

    const uint8_t branchInlinePrice[2] = {0x2c, 0xe0};  // b 0x06141c for rows 0..4
    Memory::memcpyProtected((void*)(base + 0x0613c0), branchInlinePrice, sizeof(branchInlinePrice));
    __builtin___clear_cache((char*)(base + 0x0613c0), (char*)(base + 0x0613c2));

    const uint32_t freeWord = 0x45455246u;  // "FREE"
    const uint32_t zeroWord = 0x00000000u;
    Memory::memcpyProtected((void*)(base + 0x0617f0), &freeWord, sizeof(freeWord));
    Memory::memcpyProtected((void*)(base + 0x0617f8), &zeroWord, sizeof(zeroWord));
  }
#else
  Memory::setNop((void*)(base + 0x9dee8), 4);
  {
    const uint8_t bxLr[2] = {0x70, 0x47};  // bx lr in BuyToxinDialog::show()
    Memory::memcpyProtected((void*)(base + 0x05fb3c), bxLr, sizeof(bxLr));
    __builtin___clear_cache((char*)(base + 0x05fb3c), (char*)(base + 0x05fb3e));
  }
#endif
  
  //Nop delete texture (this will cause memory leak, fix this!!!)
  Memory::setNop((void*)(base + 0x13d530), 4);
  Memory::setNop((void*)(base + 0x13d550), 4);
  Memory::setNop((void*)(base + 0x13d9e8), 4);
  Memory::setNop((void*)(base + 0x13d9ee), 4);


  /*  Fix crash when releasing texture reference also causes memory leak :( 
    #05 pc 0002eca7  /apex/com.android.runtime/lib/bionic/libc.so (scudo_free+18) (BuildId: 9e5101d790f828ae8b754029c778f7e2)
    #06 lib/arm/libZombieCafeAndroid.so (CFTextureRef::~CFTextureRef()+12)
    #07 lib/arm/libZombieCafeAndroid.so (CFTexture::releaseRef()+34)
    #08 lib/arm/libZombieCafeAndroid.so (CFTexture::~CFTexture()+4)
  */
  Memory::setNop((void*)(base + 0x0013d3ae), 4);
  Memory::setNop((void*)(base + 0x0013d3b4), 4);


#if ZCR_FREE_TOXIN
  // Keep 0x000ab018 intact so Type==10 Store Cash packs credit zc->cash (0x1ac)
  installFreeCashStore(base);
#else
  /* Patch to change Money Buy to Toxin Buy
    000ab018  d623       movs    r3, #0xd6    <-- change this offset to 0xb8
    000ab01a  5b00       lsls    r3, r3, #1   <-- prevent this leftshift
  */
  Memory::setProtection((void*)(base + 0xab018), 50, PROT_READ | PROT_WRITE | PROT_EXEC);
  *(char*)(base + 0x000ab018) = 0xb8;
  Memory::setNop((char*)(base + 0x000ab01a), 2);
  __builtin___clear_cache((char*)(base + 0x000ab018), (char*)(base + 0x000ab01c));
#endif
  __builtin___clear_cache((char*)(base + 0x0013d3ae), (char*)(base + 0x0013d3b8));
  __builtin___clear_cache((char*)(base + 0x13d530), (char*)(base + 0x13d9f2));
  installRandomMapCafes(base);
  installSaveBackup(base, vm);
  Memory::finalizeTrampolines();
  return JNI_VERSION_1_4;
}