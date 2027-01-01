// Draws a bar, an item and a popup while WindowServer refuses every window, as
// it may during a wake. Drawing read the missing surfaces before. Each draw
// asks for the windows again.
#include <assert.h>
#include <stdio.h>

#include "core/bar.h"
#include "harness.h"

#define SEND(...) free(harness_send(__VA_ARGS__, NULL))

static int g_requests;

CGError SLSNewWindowWithOpaqueShapeAndContext(int cid, int type, CFTypeRef region, CFTypeRef opaque_shape, int options, uint64_t* tags, float x, float y, int tag_size, uint32_t* wid, void* context) {
  g_requests++;
  return kCGErrorFailure;
}

int main(void) {
  harness_begin();
  struct bar* bar = bar_create(0);
  bar->shown = true;
  bar->sid = 1;
  bar->adid = 1;
  g_bar_manager.bars = malloc(sizeof(struct bar*));
  g_bar_manager.bars[0] = bar;
  g_bar_manager.bar_count = 1;
  g_bar_manager.active_adid = 1;

  SEND("--add", "item", "clock", "left",
       "--set", "clock", "label=12:00", "background.drawing=on",
       "background.clip=1", "background.height=20", "popup.drawing=on");
  SEND("--add", "item", "entry", "popup.clock",
       "--set", "entry", "label=Entry");
  SEND("--bar", "height=30", "blur_radius=10");

  int requests = g_requests;
  bar_manager_refresh(&g_bar_manager, true);
  assert(g_requests > requests);
  assert(!bar->window.id && !bar->window.surface);

  windows_unfreeze();
  bar_manager_destroy(&g_bar_manager);
  printf("refused windows: passed\n");
  return 0;
}
