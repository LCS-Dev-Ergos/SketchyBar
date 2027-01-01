// Registers the same distributed notification again, as a reload does with the
// events of the configuration, and expects one event for one notification.
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#import <Foundation/Foundation.h>

#include "base/event.h"
#include "base/helpers.h"
#include "providers/workspace_observer.h"

static int g_custom;

void event_post(struct event* event) {
  if (event->type != DISTRIBUTED_NOTIFICATION) return;
  g_custom++;
  notification_destroy(event->context);
}

static void run_loop(double seconds) {
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false);
}

int main(void) {
  @autoreleasepool {
    char name[64];
    snprintf(name, sizeof(name), "sketchybar.tests.observer.%d", getpid());

    void* context;
    workspace_event_handler_init(&context);
    workspace_event_handler_begin(&context);
    for (int i = 0; i < 3; i++) workspace_create_custom_observer(&context, name);

    [[NSDistributedNotificationCenter defaultCenter]
        postNotificationName:[NSString stringWithUTF8String:name]
                      object:nil
                    userInfo:nil
          deliverImmediately:YES];
    for (int i = 0; i < 50 && !g_custom; i++) run_loop(0.1);
    run_loop(0.3);
    printf("workspace observer: %d event(s) for one notification\n", g_custom);
    assert(g_custom == 1);

    workspace_event_handler_end(context);
  }
  return 0;
}
