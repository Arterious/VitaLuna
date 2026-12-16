#pragma once
#include <cstdint>
using SceOff = int64_t;
struct SceAppUtilInitParam { int unused; };
struct SceAppUtilBootParam { int unused; };
int sceAppUtilInit(SceAppUtilInitParam *, SceAppUtilBootParam *);
int sceAppUtilShutdown();
int sceAppUtilLoadSafeMemory(void *, uint32_t, SceOff);
int sceAppUtilSaveSafeMemory(void *, uint32_t, SceOff);
