#pragma once

#include <cstddef>
#include <cstdint>
#include <unistd.h>

namespace Memory {
    void* getBaseAddress();
    bool setProtection(void* address, size_t length, int protection);
    bool setNop(void* address, size_t length);
    void* memcpyProtected(void* to, const void* from, size_t len);

    uint8_t* allocTrampoline(size_t bytes);
    bool finalizeTrampolines();
    bool writeThumbJump8(uintptr_t targetAddr, uintptr_t hookPtr);
    bool redirectThumb8(uintptr_t targetAddr, const void* hookFn);
    bool hookThumb12Raw(uintptr_t targetAddr, const void* hookFn, void** origOut);

    template <typename FnPtr>
    inline bool hookThumb12(uintptr_t targetAddr, FnPtr hookFn, FnPtr* origOut) {
        return hookThumb12Raw(targetAddr, reinterpret_cast<const void*>(hookFn),
                              reinterpret_cast<void**>(origOut));
    }

    template <typename FnPtr>
    inline bool redirectThumb8Fn(uintptr_t targetAddr, FnPtr hookFn) {
        return redirectThumb8(targetAddr, reinterpret_cast<const void*>(hookFn));
    }
}
