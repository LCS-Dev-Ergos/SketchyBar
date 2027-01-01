#include "platform/workspace.h"
#include "base/helpers.h"

#include <AppKit/AppKit.h>

float workspace_get_scale(void) {
  @autoreleasepool {
    float scale = 1.f;
    NSArray* screens = [NSScreen screens];
    for (NSUInteger i = 0; i < [screens count]; i++) {
      NSScreen* screen = screens[i];
      float screen_scale = [screen backingScaleFactor]; 
      if (screen_scale > scale) scale = screen_scale;
    }
    return scale;
  }
}

int workspace_display_notch_height(uint32_t did)
{
  if (!CGDisplayIsBuiltin(did)) return 0;

  int height = 0;
  #if __MAC_OS_X_VERSION_MAX_ALLOWED >= 120000
  if (__builtin_available(macos 12.0, *)) {
    @autoreleasepool {
      for (NSScreen *screen in [NSScreen screens]) {
        if ([[[screen deviceDescription] objectForKey:@"NSScreenNumber"] unsignedIntValue] == did) {
            height = screen.safeAreaInsets.top;
        }
      }
    }
  }
  #endif

  return height;
}

char* workspace_copy_app_name_for_pid(pid_t pid) {
  @autoreleasepool {
    NSRunningApplication* app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    const char* result = [[app localizedName] UTF8String];
    return result ? string_copy((char*)result) : NULL;
  }
}

CGImageRef workspace_icon_for_app(char* app) {
  @autoreleasepool {
    NSString* ns_app = [NSString stringWithUTF8String:app];
    if (!ns_app) return NULL;
    NSURL* path = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:ns_app];
    if (!path) {
      NSArray* running_apps = [[NSWorkspace sharedWorkspace] runningApplications];
      for (NSRunningApplication* running_app in running_apps) {
        if ([[running_app localizedName] isEqualToString:ns_app]) {
          ns_app = [running_app bundleIdentifier];
          if (ns_app)
            path = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:ns_app];
          break;
        }
      }
      if (!path) return NULL;
    }

    NSImage* image = [[NSWorkspace sharedWorkspace] iconForFile:path.path];
    if (!image) return NULL;

    float scale = workspace_get_scale();
    NSRect rect = NSMakeRect( 0, 0, 32 * scale, 32 * scale);
    return CGImageRetain([image CGImageForProposedRect: &rect
                                               context: NULL
                                                 hints: NULL]);
  }
}
