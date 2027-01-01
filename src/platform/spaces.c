#include "platform/spaces.h"
#include "platform/extern.h"
#include <stdlib.h>

extern int g_connection;

// The value of a key when it has the expected type, otherwise NULL.
static CFTypeRef dictionary_get(CFDictionaryRef dictionary, CFStringRef key, CFTypeID type) {
  CFTypeRef value = CFDictionaryGetValue(dictionary, key);
  return value && CFGetTypeID(value) == type ? value : NULL;
}

static CFDictionaryRef array_get_dictionary(CFArrayRef array, CFIndex index) {
  CFTypeRef value = CFArrayGetValueAtIndex(array, index);
  return value && CFGetTypeID(value) == CFDictionaryGetTypeID() ? value : NULL;
}

void spaces_read(struct spaces* spaces) {
  *spaces = (struct spaces) { 0 };
  spaces->source = SLSCopyManagedDisplaySpaces(g_connection);
  if (!spaces->source || CFGetTypeID(spaces->source) != CFArrayGetTypeID()) return;

  for (CFIndex i = 0; i < CFArrayGetCount(spaces->source); i++) {
    CFDictionaryRef display = array_get_dictionary(spaces->source, i);
    if (!display) continue;
    CFArrayRef list = dictionary_get(display, CFSTR("Spaces"), CFArrayGetTypeID());
    if (!list || CFArrayGetCount(list) == 0) continue;

    spaces->list = realloc(spaces->list,
                           sizeof(struct space) * (spaces->count + CFArrayGetCount(list)));
    for (CFIndex j = 0; j < CFArrayGetCount(list); j++) {
      CFDictionaryRef space = array_get_dictionary(list, j);
      if (!space) continue;
      CFNumberRef number = dictionary_get(space, CFSTR("id64"), CFNumberGetTypeID());
      int64_t id = 0;
      if (!number || !CFNumberGetValue(number, kCFNumberSInt64Type, &id)) continue;
      spaces->list[spaces->count++] = (struct space) {
        .id = id,
        .display = dictionary_get(display,
                                  CFSTR("Display Identifier"),
                                  CFStringGetTypeID()         )
      };
    }
  }
}

void spaces_destroy(struct spaces* spaces) {
  free(spaces->list);
  if (spaces->source) CFRelease(spaces->source);
  *spaces = (struct spaces) { 0 };
}

uint32_t spaces_index_of(const struct spaces* spaces, uint64_t id) {
  for (uint32_t i = 0; i < spaces->count; i++) {
    if (spaces->list[i].id == id) return i + 1;
  }
  return 0;
}

uint64_t spaces_id_at(const struct spaces* spaces, uint32_t index) {
  return index > 0 && index <= spaces->count ? spaces->list[index - 1].id : 0;
}
