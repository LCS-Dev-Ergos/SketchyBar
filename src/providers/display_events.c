#include "providers/display_events.h"
#include "base/event.h"
#include "platform/display.h"
#include "platform/extern.h"
#include <dispatch/dispatch.h>
#include <stdlib.h>

extern bool g_brightness_events;

static float g_last_brightness = -1.f;
static void brightness_update(float brightness) {
  if (g_last_brightness < brightness - 1e-2
     || g_last_brightness > brightness + 1e-2) {
    g_last_brightness = brightness;
    struct event event = { (void*) &brightness, BRIGHTNESS_CHANGED };
    event_post(&event);
  }
}

// DisplayServices may call this on its own thread, which must not wait for the
// main thread.
static void brightness_handler(void* notification_center, uint32_t did, void* name, const void* sender, CFDictionaryRef info) {
  float brightness = 0;
  DisplayServicesGetBrightness(did, &brightness);
  dispatch_async(dispatch_get_main_queue(), ^{
    brightness_update(brightness);
  });
}

static void display_handler(uint32_t did, CGDisplayChangeSummaryFlags flags, void* context) {
  if (flags & kCGDisplayAddFlag) {
    struct event event = { (void *)(intptr_t) did, DISPLAY_ADDED };
    event_post(&event);

    if (g_brightness_events && DisplayServicesCanChangeBrightness(did))
      DisplayServicesRegisterForBrightnessChangeNotifications(did, did, (void*)brightness_handler);
  } else if (flags & kCGDisplayRemoveFlag) {
    struct event event = { (void *)(intptr_t) did, DISPLAY_REMOVED };
    event_post(&event);

    if (g_brightness_events && DisplayServicesCanChangeBrightness(did))
      DisplayServicesUnregisterForBrightnessChangeNotifications(did, did);
  } else if (flags & kCGDisplayMovedFlag) {
    struct event event = { (void *)(intptr_t) did, DISPLAY_MOVED };
    event_post(&event);
  } else if (flags & kCGDisplayDesktopShapeChangedFlag) {
    struct event event = { (void *)(intptr_t) did, DISPLAY_RESIZED };
    event_post(&event);
  }
}

bool display_begin(void) {
  return CGDisplayRegisterReconfigurationCallback(display_handler, NULL)
          == kCGErrorSuccess;
}

void forced_brightness_event(void) {
  g_last_brightness = -1.f;
  float brightness = 0;
  DisplayServicesGetBrightness(display_active_display_id(), &brightness);
  brightness_update(brightness);
}

void begin_receiving_brightness_events(void) {
  if (g_brightness_events) return;
  g_brightness_events = true;
  uint32_t count = 0;
  uint32_t* result = display_active_display_list(&count);
  for (uint32_t i = 0; result && i < count; i++) {
    uint32_t did = *(result + i);
    if (DisplayServicesCanChangeBrightness(did)) {
      DisplayServicesRegisterForBrightnessChangeNotifications(did, did, (void*)brightness_handler);
    }
  }
  free(result);
}
