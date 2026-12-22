#pragma once
#include <cstdint>

struct SmokeService {
    uint32_t Size = sizeof(SmokeService);
    int (*Twice)(int value);
};
