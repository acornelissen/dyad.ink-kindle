#pragma once

#include <cstdint>

namespace hash_mix {

// murmur3's finaliser: every bit of `h` reaches every bit of the result.
constexpr uint32_t mix(uint32_t h) {
  h ^= h >> 16;
  h *= 0x85EBCA6Bu;
  h ^= h >> 13;
  h *= 0xC2B2AE35u;
  h ^= h >> 16;
  return h;
}

}  // namespace hash_mix
