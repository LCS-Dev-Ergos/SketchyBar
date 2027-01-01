#pragma once
#include <stdint.h>

// The bit of an index in a 32-bit mask of displays or bars. An index
// the mask cannot hold, such as a user value of 32 or more or a display of 0
// less one, selects no bit instead of an undefined shift.
static inline uint32_t mask_bit(unsigned long index) {
  return index < 32 ? (uint32_t)1 << index : 0;
}

// The same for a mask of spaces, which several displays share.
#define SPACE_MASK_BITS 64

static inline uint64_t space_bit(unsigned long index) {
  return index < SPACE_MASK_BITS ? (uint64_t)1 << index : 0;
}

static inline uint32_t get_set_bit_position(uint64_t mask) {
  if (mask == 0) return UINT32_MAX;
  uint32_t pos = 0;
  while (!(mask & 1)) {
    mask >>= 1;
    pos++;
  }
  return pos;
}
