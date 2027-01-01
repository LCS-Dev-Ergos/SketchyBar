#include <assert.h>
#include <stdio.h>

#include "providers/app_windows.h"
#include "../../src/providers/app_windows.c"

int g_connection;
pid_t g_pid;
static int registrations;
static int space_reads;
static int events;
static uint32_t available_displays = 1;

uint32_t* display_active_display_list(uint32_t* count) {
  *count = available_displays;
  if (!available_displays) return NULL;
  uint32_t* displays = malloc(sizeof(uint32_t));
  *displays = 1;
  return displays;
}

CFStringRef display_copy_uuid(uint32_t did) {
  assert(did == 1);
  return CFRetain(CFSTR("display"));
}

// One display with 11 spaces.
CFArrayRef SLSCopyManagedDisplaySpaces(int cid) {
  space_reads++;
  CFMutableArrayRef spaces = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
  for (int64_t id = 1; id <= 11; id++) {
    CFNumberRef number = CFNumberCreate(NULL, kCFNumberSInt64Type, &id);
    const void* key = CFSTR("id64");
    CFDictionaryRef space = CFDictionaryCreate(NULL, &key, (const void**)&number, 1,
                                               &kCFTypeDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    CFArrayAppendValue(spaces, space);
    CFRelease(space);
    CFRelease(number);
  }
  const void* keys[] = { CFSTR("Display Identifier"), CFSTR("Spaces") };
  const void* values[] = { CFSTR("display"), spaces };
  CFDictionaryRef display = CFDictionaryCreate(NULL, keys, values, 2,
                                               &kCFTypeDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
  CFArrayRef displays = CFArrayCreate(NULL, (const void**)&display, 1, &kCFTypeArrayCallBacks);
  CFRelease(display);
  CFRelease(spaces);
  return displays;
}

CFArrayRef SLSCopyWindowsWithOptionsAndTags(int cid,
                                             uint32_t owner,
                                             CFArrayRef spaces,
                                             uint32_t options,
                                             uint64_t* set_tags,
                                             uint64_t* clear_tags) {
  return NULL;
}

CGError SLSRequestNotificationsForWindows(int cid,
                                           uint32_t* windows,
                                           uint32_t count) {
  registrations++;
  assert(count == 1);
  assert(windows[0] == 42);
  return kCGErrorSuccess;
}

char* workspace_copy_app_name_for_pid(pid_t pid) {
  return NULL;
}

void event_post(struct event* event) {
  events++;
  char space[32];
  snprintf(space, sizeof(space), "\"space\": %d,", events);
  assert(strstr(event->context, space));
}

int main(void) {
  // A full scan must replace the notification list once, after every space
  // has contributed its windows. The previous implementation did it 11 times.
  struct app_window known = { .wid = 42, .sid = 99, .pid = 1 };
  g_windows.windows = &known;
  g_windows.num_windows = 1;
  update_all_spaces(&g_windows, true);
  assert(registrations == 1);
  assert(space_reads == 1 && events == 0);

  // Every space reports its place, from the same single answer.
  update_all_spaces(&g_windows, false);
  assert(space_reads == 2 && events == 11 && registrations == 2);

  available_displays = 0;
  update_all_spaces(&g_windows, true);
  assert(registrations == 2);
  puts("app window registration: passed");
  return 0;
}
