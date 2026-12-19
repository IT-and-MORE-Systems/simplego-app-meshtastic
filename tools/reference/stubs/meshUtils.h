// Reference harness stub (SimpleGo, AGPL-3.0).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
bool memfll(const uint8_t *mem, uint8_t find, size_t numbytes);
inline uint32_t pow_of_2(uint32_t n) { return 1u << n; }
