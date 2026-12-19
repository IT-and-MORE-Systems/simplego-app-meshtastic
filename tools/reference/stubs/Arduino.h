// Reference harness stub (SimpleGo, AGPL-3.0): the few Arduino names the pinned firmware files use on a PC.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
uint32_t millis();
long random();
long random(long howbig);
long random(long howsmall, long howbig);
inline long map(long x, long in_min, long in_max, long out_min, long out_max)
{
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}
using std::max;
using std::min;
