// Posts events from a foreign thread while the main thread waits for it, as it
// may inside a system framework. Each event must own its data, because the
// caller returns before the main thread handles it. Posting waited for the
// main thread before, which hangs here until CTest stops the test.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "events/event.h"
#include "harness.h"

#define SEND(...) free(harness_send(__VA_ARGS__, NULL))

extern int g_space_management_mode;
static mach_port_t g_port;

static void* post(void* unused) {
  char network[] = "network";
  float brightness = 0.25f;
  struct event wifi = { network, WIFI_CHANGED };
  struct event light = { &brightness, BRIGHTNESS_CHANGED };
  event_post(&wifi);
  event_post(&light);

  // The caller may reuse its storage at once.
  memset(network, 'x', sizeof(network) - 1);
  brightness = 0.75f;
  return NULL;
}

// Waits for the next event sent to the item and checks its INFO variable.
static void expect_info(const char* info) {
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
  struct mach_buffer buffer = { 0 };
  assert(mach_msg(&buffer.message.header, MACH_RCV_MSG | MACH_RCV_TIMEOUT,
                  0, sizeof(buffer), g_port, 1000, MACH_PORT_NULL) == MACH_MSG_SUCCESS);
  const char* data = buffer.message.descriptor.address;
  size_t size = buffer.message.descriptor.size;
  assert(memmem(data, size, "INFO", 5));
  assert(memmem(data, size, info, strlen(info) + 1));
  mach_msg_destroy(&buffer.message.header);
}

int main(void) {
  harness_begin();
  g_space_management_mode = 1;
  SEND("--add", "item", "observer", "left");
  SEND("--subscribe", "observer", "wifi_change", "brightness_change");

  mach_port_t task = mach_task_self();
  assert(mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &g_port) == KERN_SUCCESS);
  assert(mach_port_insert_right(task, g_port, g_port, MACH_MSG_TYPE_MAKE_SEND) == KERN_SUCCESS);
  g_bar_manager.bar_items[0]->event_port = g_port;

  pthread_t thread;
  assert(pthread_create(&thread, NULL, post, NULL) == 0);
  assert(pthread_join(thread, NULL) == 0);
  expect_info("network");
  expect_info("25");

  puts("event threads: passed");
  return 0;
}
