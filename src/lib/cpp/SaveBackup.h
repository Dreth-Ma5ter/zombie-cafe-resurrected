#pragma once

#include <jni.h>
#include <cstdint>

void installSaveBackup(uintptr_t base, JavaVM* vm);
