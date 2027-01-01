// Moves the pointer through a bar whose items cover it from edge to edge, so
// that only item windows report a crossing. The global mouse events must fire
// once when the pointer enters or leaves, and never while it moves between an
// item, the bar and a popup. Window frames and the pointer are simulated.
#include <assert.h>
#include <stdio.h>

#include "base/event.h"
#include "core/bar.h"
#include "harness.h"

#define SEND(...) free(harness_send(__VA_ARGS__, NULL))

enum { BAR = 1, CLOCK, POPUP, ENTRY };

static uint32_t g_wid;
static CGPoint g_point;

int64_t CGEventGetIntegerValueField(CGEventRef event, CGEventField field) { return g_wid; }
CGPoint CGEventGetLocation(CGEventRef event) { return g_point; }

static void cross(enum event_type type, uint32_t wid, float y) {
  CGEventRef cg_event = CGEventCreate(NULL);
  assert(cg_event);
  g_wid = wid;
  g_point = (CGPoint){ 50, y };
  struct event event = { cg_event, type };
  event_post(&event);
  CFRelease(cg_event);
}

static void place(struct window* window, uint32_t wid, float y, float height) {
  window->id = wid;
  window->origin = (CGPoint){ 0, y };
  window->frame = (CGRect){ { 0, 0 }, { 100, height } };
}

static int count(const char* path, const char* sender) {
  FILE* file = fopen(path, "r");
  assert(file);
  char line[64];
  int lines = 0;
  while (fgets(line, sizeof(line), file)) lines += !strncmp(line, sender, strlen(sender));
  fclose(file);
  return lines;
}

// The listener notes each global event in a file from a script, which a slow
// machine may run late: wait for the expected events, then for a surplus one.
static void expect(const char* path, int entered, int exited) {
  for (int i = 0; i < 1000; i++) {
    if (count(path, "mouse.entered.global") >= entered
        && count(path, "mouse.exited.global") >= exited) break;
    usleep(10000);
  }
  usleep(200000);
  assert(count(path, "mouse.entered.global") == entered);
  assert(count(path, "mouse.exited.global") == exited);
}

int main(void) {
  char path[] = "/tmp/sketchybar-mouse-tests.XXXXXX";
  int handle = mkstemp(path);
  assert(handle >= 0);
  close(handle);
  char script[128];
  snprintf(script, sizeof(script), "script=echo $SENDER >> %s", path);

  harness_begin();
  SEND("--add", "item", "clock", "left", "--set", "clock", "popup.drawing=on");
  SEND("--add", "item", "entry", "popup.clock");
  SEND("--add", "item", "listener", "left",
       "--set", "listener", "drawing=off", "updates=on", script,
       "--subscribe", "listener", "mouse.entered.global", "mouse.exited.global");

  struct bar* bar = bar_create(0);
  bar->adid = 1;
  g_bar_manager.bars = malloc(sizeof(struct bar*));
  g_bar_manager.bars[0] = bar;
  g_bar_manager.bar_count = 1;
  struct bar_item* clock = g_bar_manager.bar_items[0];
  struct bar_item* entry = g_bar_manager.bar_items[1];
  clock->popup.adid = 1;
  place(&bar->window, BAR, 0, 40);
  place(bar_item_get_window(clock, 1), CLOCK, 0, 40);
  place(&clock->popup.window, POPUP, 44, 30);
  place(bar_item_get_window(entry, 1), ENTRY, 44, 30);

  // In and out through an item.
  cross(MOUSE_ENTERED, CLOCK, 20);
  cross(MOUSE_EXITED, CLOCK, 80);
  expect(path, 1, 1);

  // From the item over the gap into the popup, and out through its row.
  cross(MOUSE_ENTERED, CLOCK, 20);
  cross(MOUSE_EXITED, CLOCK, 42);
  cross(MOUSE_ENTERED, ENTRY, 50);
  expect(path, 2, 1);
  cross(MOUSE_EXITED, ENTRY, 80);
  expect(path, 2, 2);

  // A second round still reports the entry: no window kept a stale state.
  cross(MOUSE_ENTERED, CLOCK, 20);
  cross(MOUSE_EXITED, CLOCK, 10);
  expect(path, 3, 2);

  unlink(path);
  printf("global mouse events: passed\n");
  return 0;
}
