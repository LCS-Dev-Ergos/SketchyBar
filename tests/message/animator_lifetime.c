// Destroys the bar manager before the first frame, as a reload right after
// startup does. The display link kept its thread running without an owner.
// The display link is stubbed: no thread starts, and the test does not need
// an active display.
#include <assert.h>
#include <stdio.h>

#include "harness.h"

#define SEND(...) free(harness_send(__VA_ARGS__, NULL))

static int g_links;

CVReturn CVDisplayLinkCreateWithActiveCGDisplays(CVDisplayLinkRef* link) {
  g_links++;
  *link = (CVDisplayLinkRef)&g_links;
  return kCVReturnSuccess;
}

CVReturn CVDisplayLinkSetOutputCallback(CVDisplayLinkRef link, CVDisplayLinkOutputCallback callback, void* context) {
  return kCVReturnSuccess;
}

CVReturn CVDisplayLinkStart(CVDisplayLinkRef link) { return kCVReturnSuccess; }
CVReturn CVDisplayLinkStop(CVDisplayLinkRef link) { return kCVReturnSuccess; }
void CVDisplayLinkRelease(CVDisplayLinkRef link) { if (link) g_links--; }

int main(void) {
  for (int i = 0; i < 3; i++) {
    harness_begin();
    assert(g_links == 1);
    assert(g_bar_manager.animator.animation_count == 0);
    bar_manager_destroy(&g_bar_manager);
    assert(g_links == 0);
  }

  // Removing the items must not reach the animations freed just before.
  harness_begin();
  SEND("--add", "item", "clock", "left");
  SEND("--animate", "linear", "30", "--set", "clock", "width=100");
  assert(g_bar_manager.animator.animation_count > 0);
  bar_manager_destroy(&g_bar_manager);
  assert(g_links == 0);

  printf("animator destruction: passed\n");
  return 0;
}
