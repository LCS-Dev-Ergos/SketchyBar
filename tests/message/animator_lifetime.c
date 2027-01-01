// Destroys the bar manager before the first frame, as a reload right after
// startup does. The display link kept its thread running without an owner.
// In between, animates whole and fractional properties to their end.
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

  // The last frame of an animation sets the exact final values.
  harness_begin();
  SEND("--add", "item", "clock", "left");
  struct bar_item* clock = g_bar_manager.bar_items[0];
  uint64_t second = CVGetHostClockFrequency();
  SEND("--animate", "linear", "60", "--set", "clock", "background.clip=0.5", "y_offset=10", "background.color=0xff102030");
  animator_update(&g_bar_manager.animator, second);
  animator_update(&g_bar_manager.animator, second + second / 2);
  assert(clock->background.clip > 0.2f && clock->background.clip < 0.3f);
  assert(clock->y_offset > 3 && clock->y_offset < 7);
  animator_update(&g_bar_manager.animator, 3 * second);
  assert(clock->background.clip == 0.5f);
  assert(clock->y_offset == 10);
  assert(clock->background.color.hex == 0xff102030);
  assert(g_bar_manager.animator.animation_count == 0);

  // Setting an animated fraction at once jumps to the end of its animation,
  // which passed the bits of the fraction as an integer, and then to the new
  // value. Only the new value remains, and the animation is gone.
  SEND("--animate", "linear", "60", "--set", "clock", "background.clip=0.25");
  struct animation* animation = g_bar_manager.animator.animations[0];
  assert(animator_cancel(&g_bar_manager.animator, animation->target, animation->update_function));
  assert(clock->background.clip == 0.25f);
  bar_manager_destroy(&g_bar_manager);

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
