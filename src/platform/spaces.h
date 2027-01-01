#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <stdint.h>

// The spaces of all displays in the order of Mission Control, as WindowServer
// reported them once. Whoever handles a notification reads them once and passes
// them on, so that all of its answers describe the same moment.
struct space {
  uint64_t id;
  // The UUID of the display, or "Main" while displays share their spaces. The
  // snapshot owns it; it may be NULL.
  CFStringRef display;
};

struct spaces {
  CFArrayRef source;
  struct space* list;
  uint32_t count;
};

// Empty when WindowServer answers nothing, as it does while it reconfigures
// displays or wakes.
void spaces_read(struct spaces* spaces);
void spaces_destroy(struct spaces* spaces);

// The place of a space, counted from 1, and its inverse. Both return 0 for an
// unknown space.
uint32_t spaces_index_of(const struct spaces* spaces, uint64_t id);
uint64_t spaces_id_at(const struct spaces* spaces, uint32_t index);
