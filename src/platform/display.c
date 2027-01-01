#include "platform/display.h"
#include "platform/workspace.h"
#include "platform/display_nsscreen.h"
#include "base/helpers.h"

extern int g_connection;
extern int g_space_management_mode;
extern bool g_brightness_events;


float g_last_brightness = -1.f;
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

static DISPLAY_EVENT_HANDLER(display_handler) {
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

CFStringRef display_copy_uuid(uint32_t did) {
  CFUUIDRef uuid_ref = CGDisplayCreateUUIDFromDisplayID(did);
  if (!uuid_ref) return NULL;

  CFStringRef uuid_str = CFUUIDCreateString(NULL, uuid_ref);
  CFRelease(uuid_ref);

  return uuid_str;
}

CGRect display_bounds(uint32_t did) {
  return CGDisplayBounds(did);
}

uint64_t display_space_id(uint32_t did) {
  CFStringRef uuid = display_copy_uuid(did);
  if (!uuid) return 0;

  uint64_t sid = SLSManagedDisplayGetCurrentSpace(g_connection, uuid);
  CFRelease(uuid);
  return sid;
}

int display_index_in(CFArrayRef displays, CFStringRef uuid) {
  for (CFIndex i = 0; i < CFArrayGetCount(displays); i++) {
    CFTypeRef candidate = CFArrayGetValueAtIndex(displays, i);
    if (candidate && CFEqual(candidate, uuid)) return i + 1;
  }
  return 0;
}

static int display_arrangement_for_uuid(CFStringRef uuid) {
  CFArrayRef displays = SLSCopyManagedDisplays(g_connection);
  if (!displays) return 0;

  int result = display_index_in(displays, uuid);
  CFRelease(displays);
  return result;
}

int display_arrangement(uint32_t did) {
  if (display_active_display_count() == 1) {
    uint32_t result = 0;
    uint32_t count = 0;
    CGGetActiveDisplayList(1, &result, &count);
    if (did == result && count == 1) return 1;
    else return 0;
  }

  CFStringRef uuid = display_copy_uuid(did);
  if (!uuid) return 0;

  int result = display_arrangement_for_uuid(uuid);
  CFRelease(uuid);
  return result;
}

uint32_t display_main_display_id(void) {
  return CGMainDisplayID();
}

static CFStringRef display_active_display_uuid(void) {
  if (g_space_management_mode != 1) {
    CGEventRef event = CGEventCreate(NULL);
    if (!event) return NULL;
    CGPoint cursor = CGEventGetLocation(event);
    uint32_t count = 0;
    uint32_t* dids = display_active_display_list(&count);
    uint32_t mouse_did = 0;
    for (uint32_t i = 0; i < count; i++) {
      if (CGRectContainsPoint(CGDisplayBounds(dids[i]), cursor)) {
        mouse_did = dids[i];
        break;
      }
    }
    if (dids) free(dids);
    CFRelease(event);

    return display_copy_uuid(mouse_did);
  } else return SLSCopyActiveMenuBarDisplayIdentifier(g_connection);
}

// WindowServer names a display "Main" while displays share their spaces, which
// is no UUID.
static uint32_t display_id_for_uuid(CFStringRef uuid) {
  CFUUIDRef uuid_ref = CFUUIDCreateFromString(NULL, uuid);
  if (!uuid_ref) return 0;
  uint32_t result = CGDisplayGetDisplayIDFromUUID(uuid_ref);
  CFRelease(uuid_ref);
  return result;
}

uint32_t display_active_display_id(void) {
  if (display_active_display_count() == 1) {
    // Reported once: this repeats for as long as no display is active.
    static bool reported = false;
    uint32_t did = 0;
    uint32_t count = 0;
    CGGetActiveDisplayList(1, &did, &count);
    if (count != 1 && !reported)
      printf("ERROR (id): No active display detected!\n");
    reported = count != 1;
    return count == 1 ? did : 0;
  }

  CFStringRef uuid = display_active_display_uuid();
  if (!uuid) return 0;
  uint32_t result = display_id_for_uuid(uuid);
  CFRelease(uuid);
  return result;
}

uint32_t display_arrangement_display_id(int arrangement) {
  uint32_t result = 0;
  CFArrayRef displays = SLSCopyManagedDisplays(g_connection);
  if (!displays) return result;

  int displays_count = CFArrayGetCount(displays);
  for (int i = 0; i < displays_count; ++i) {
    if ((i+1) != arrangement) continue;
    result = display_id_for_uuid(CFArrayGetValueAtIndex(displays, i));
    break;
  }

  CFRelease(displays);
  return result;
}

uint32_t display_active_display_adid(void) {
  if (display_active_display_count() == 1) return 1;

  CFStringRef uuid = display_active_display_uuid();
  if (!uuid) return 0;
  int result = display_arrangement_for_uuid(uuid);
  CFRelease(uuid);
  return result;
}

bool display_menu_bar_visible(void) {
  int status = 0;
  SLSGetMenuBarAutohideEnabled(g_connection, &status);
  return !status;
}

CGRect display_menu_bar_rect(uint32_t did) {
  CGRect bounds = {};

  #ifdef __x86_64__
  SLSGetRevealedMenuBarBounds(&bounds, g_connection, display_space_id(did));
  #elif __arm64__
  int top_inset = display_nsscreen_top_inset(did);
  uint32_t menu_bar_height = 0;
  if (top_inset > 0) {
    bounds.size.height = top_inset;
  } else if (SLSGetDisplayMenubarHeight(did, &menu_bar_height) == kCGErrorSuccess
             && menu_bar_height > 0) {
    // visibleFrame reserves no space for the overlay menu bar of a
    // non-main display on Tahoe; the window server still reports its height.
    bounds.size.height = menu_bar_height;
  } else {
    int notch_height = workspace_display_notch_height(did);
    if (notch_height) {
      bounds.size.height = notch_height + 6;
    } else {
      bounds.size.height = 24;
    }
  }

  bounds.size.width = CGDisplayPixelsWide(did);
  #endif

  return bounds;
}

uint32_t display_active_display_count(void) {
  uint32_t count = 0;
  if (CGGetActiveDisplayList(0, NULL, &count) != kCGErrorSuccess) return 0;
  return count;
}

uint32_t *display_active_display_list(uint32_t *count) {
  *count = 0;
  uint32_t display_count = display_active_display_count();
  if (!display_count) return NULL;

  uint32_t *result = malloc(sizeof(uint32_t) * display_count);
  if (CGGetActiveDisplayList(display_count, result, count) != kCGErrorSuccess
      || *count > display_count) {
    *count = 0;
  }
  return result;
}

bool display_begin(void) {
  return CGDisplayRegisterReconfigurationCallback(display_handler, NULL)
          == kCGErrorSuccess;
}

bool display_end(void) {
  return CGDisplayRemoveReconfigurationCallback(display_handler, NULL)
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

void display_serialize(FILE* rsp) {
  uint32_t count = 0;
  uint32_t* display_ids = display_active_display_list(&count);
  if (!display_ids) return;

  fprintf(rsp, "[\n");
  for (uint32_t i = 0; i < count; i++) {
    fprintf(rsp, "\t{\n");

    uint32_t did = display_arrangement_display_id(i + 1);
    CFStringRef uuid_ref = display_copy_uuid(did);
    CGRect frame = CGDisplayBounds(did);
    char* uuid = NULL;
    if (uuid_ref) {
      uuid = cfstring_copy(uuid_ref);
      CFRelease(uuid_ref);
    }

    fprintf(rsp, "\t\t\"arrangement-id\":%d,\n", display_arrangement(did));
    fprintf(rsp, "\t\t\"DirectDisplayID\":%d,\n", did);
    char* escaped_uuid = escape_string(uuid);
    fprintf(rsp, "\t\t\"UUID\":\"%s\",\n", escaped_uuid ? escaped_uuid : "<unknown>");
    free(escaped_uuid);
    fprintf(rsp, "\t\t\"frame\":{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t\t}\n", frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);

    if (i == count - 1)
      fprintf(rsp, "\t}\n");
    else
      fprintf(rsp, "\t},\n");

    if (uuid) free(uuid);
  }
  fprintf(rsp, "]\n");
  free(display_ids);
}
