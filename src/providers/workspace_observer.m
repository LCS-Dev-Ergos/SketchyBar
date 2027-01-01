#include "providers/workspace_observer.h"
#include "base/event.h"
#include "base/helpers.h"

#include <AppKit/AppKit.h>

@interface workspace_context : NSObject {
  NSMutableSet<NSString *> *_customNames;
}
- (id)init;
- (void)addCustomObserver:(NSString *)name;
@end

void workspace_event_handler_init(void **context) {
    workspace_context *ws_context = [workspace_context alloc];
    *context = ws_context;
}

void workspace_event_handler_begin(void **context) {
    workspace_context *ws_context = *context;
    [ws_context init];
}

void workspace_event_handler_end(void *context) {
    workspace_context *ws_context = (workspace_context *) context;
    [ws_context dealloc];
}

void workspace_create_custom_observer (void **context, char* notification) {
    workspace_context *ws_context = *context;
    // Without a name the observer would receive every notification.
    NSString* name = [NSString stringWithUTF8String:notification];
    if (name) [ws_context addCustomObserver:name];
}

void forced_front_app_event(void) {
  @autoreleasepool {
    NSString* name = [[[NSWorkspace sharedWorkspace] frontmostApplication] localizedName];
    if (name) {
      const char* front_app = [name cStringUsingEncoding:NSUTF8StringEncoding];

      if (front_app) {
        struct event event = { string_copy((char*)front_app),
                               APPLICATION_FRONT_SWITCHED    };
        event_post(&event);
      }
    }
  }
}

@implementation workspace_context
- (id)init {
    if ((self = [super init])) {
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
                selector:@selector(activeDisplayDidChange:)
                name:@"NSWorkspaceActiveDisplayDidChangeNotification"
                object:nil];
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
                selector:@selector(activeSpaceDidChange:)
                name:NSWorkspaceActiveSpaceDidChangeNotification
                object:nil];
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
                selector:@selector(appSwitched:)
                name:NSWorkspaceDidActivateApplicationNotification
                object:nil];
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
                selector:@selector(willSleep:)
                name:NSWorkspaceWillSleepNotification
                object:nil];
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
                selector:@selector(didWake:)
                name:NSWorkspaceDidWakeNotification
                object:nil];
        [[NSDistributedNotificationCenter defaultCenter] addObserver:self
                selector:@selector(didChangeMenuBarHiding:)
                name:@"AppleInterfaceMenuBarHidingChangedNotification"
                object:nil];
        [[NSDistributedNotificationCenter defaultCenter] addObserver:self
                selector:@selector(didWake:)
                name:@"com.apple.screenIsUnlocked"
                object:nil];
    }

    return self;
}

- (void)addCustomObserver:(NSString *)name {
  // A reload adds the events of the configuration again, while this observer
  // stays: a second registration would deliver each notification twice.
  if ([_customNames containsObject:name]) return;
  if (!_customNames) _customNames = [[NSMutableSet alloc] init];
  [_customNames addObject:name];

  [[NSDistributedNotificationCenter defaultCenter] addObserver:self
                                                  selector:@selector(allDistributedNotifications:)
                                                  name:name
                                                  object:nil];
}

- (void)dealloc {
    [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:self];
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    [[NSDistributedNotificationCenter defaultCenter] removeObserver:self];
    [_customNames release];
    [super dealloc];
}

- (void) allDistributedNotifications:(NSNotification *)note {
  @autoreleasepool {
    struct notification* notification = notification_create();
    notification->name = string_copy((char*)[[note name] UTF8String]);
    if (note.userInfo && [NSJSONSerialization isValidJSONObject:note.userInfo]) {
      NSData* data = [NSJSONSerialization dataWithJSONObject:note.userInfo options:NSJSONWritingPrettyPrinted error:NULL];
      if (data && [data length] > 0) {
        char* info = malloc([data length] + 1);
        memcpy(info, [data bytes], [data length]);
        info[[data length]] = '\0';
        notification->info = info;
      }
    }

    struct event event = { notification, DISTRIBUTED_NOTIFICATION };
    event_post(&event);
  }
}

- (void)willSleep:(NSNotification *)notification {
    struct event event = { NULL, SYSTEM_WILL_SLEEP };
    event_post(&event);
}

- (void)didWake:(NSNotification *)notification {
    // Screen unlock is not a display topology change.
    bool unlocked = [notification.name isEqualToString:@"com.apple.screenIsUnlocked"];
    struct event event = { (void*)(intptr_t)unlocked, SYSTEM_WOKE };
    event_post(&event);
}

- (void)appSwitched:(NSNotification *)notification {
    @autoreleasepool {
      char* name = NULL;
      if (notification && notification.userInfo) {
        NSRunningApplication* app = [notification.userInfo objectForKey:NSWorkspaceApplicationKey];
        if (app) {
          char* app_name_tmp = (char*)[[app localizedName] UTF8String];
          if (app_name_tmp) name = string_copy(app_name_tmp);
        }
      }
      struct event event = { name, APPLICATION_FRONT_SWITCHED };
      event_post(&event);
    }
}

- (void)didChangeMenuBarHiding:(NSNotification *)notification {
    struct event event = { NULL, MENU_BAR_HIDDEN_CHANGED };
    event_post(&event);
}

- (void)activeDisplayDidChange:(NSNotification *)notification {
    struct event event = { NULL, DISPLAY_CHANGED };
    event_post(&event);
}

- (void)activeSpaceDidChange:(NSNotification *)notification {
    struct event event = { NULL, SPACE_CHANGED };
    event_post(&event);
}

@end
