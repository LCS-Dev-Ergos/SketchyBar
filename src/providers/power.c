#include "providers/power.h"
#include "events/event.h"

uint32_t g_power_source = 0;

static void power_handler(void* context) {
  CFTypeRef info = IOPSCopyPowerSourcesInfo();
  if (!info) return;
  CFStringRef type = IOPSGetProvidingPowerSourceType(info);
  if (!type) {
    CFRelease(info);
    return;
  }

  if (CFStringCompare(type, POWER_AC_KEY, 0) == 0) {
    if (g_power_source != POWER_AC) {
      g_power_source = POWER_AC;
      char source[8];
      snprintf(source, 8, "AC");
      struct event event = { (void*) source, POWER_SOURCE_CHANGED };
      event_post(&event);
    }
  } else if (CFStringCompare(type, POWER_BATTERY_KEY, 0) == 0) {
    if (g_power_source != POWER_BATTERY) {
      g_power_source = POWER_BATTERY;
      char source[8];
      snprintf(source, 8, "BATTERY");

      struct event event = { (void*) source, POWER_SOURCE_CHANGED };
      event_post(&event);
    }
  }
  CFRelease(info);
}

void forced_power_event(void) {
  g_power_source = 0;
  power_handler(NULL);
}

void begin_receiving_power_events(void) {
  CFRunLoopSourceRef source = IOPSNotificationCreateRunLoopSource(power_handler, NULL);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
}
