// Commands that corrupted memory before: --move of an item relative to itself
// left an unset slot in the item list, an image path starting with ~ was read
// after it was freed, and a clone shared the graph samples and alias names of
// its parent, which removing both freed twice. An item that left a popup, or a
// clone of one inside it, kept a pointer to the host after its removal. Hiding
// one bar took its display for its place in the list of bars. ASan reports all
// but the first. A clone of a space also reported the display as its space.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "harness.h"

#define SEND(...) free(harness_send(__VA_ARGS__, NULL))

static struct bar_item* item(const char* name) {
  int index = bar_manager_get_item_index_for_name(&g_bar_manager, (char*)name);
  assert(index >= 0);
  return g_bar_manager.bar_items[index];
}

int main(void) {
  harness_begin();
  SEND("--add", "item", "a", "left");
  SEND("--add", "item", "b", "left");
  SEND("--add", "item", "c", "left");

  // Moving an item relative to itself keeps the list as it is.
  struct bar_item* a = item("a");
  struct bar_item* b = item("b");
  struct bar_item* c = item("c");
  SEND("--move", "b", "before", "b");
  SEND("--move", "b", "after", "b");
  assert(g_bar_manager.bar_item_count == 3);
  assert(g_bar_manager.bar_items[0] == a);
  assert(g_bar_manager.bar_items[1] == b);
  assert(g_bar_manager.bar_items[2] == c);

  // Moving relative to another item still works.
  SEND("--move", "a", "after", "c");
  assert(g_bar_manager.bar_items[0] == b);
  assert(g_bar_manager.bar_items[1] == c);
  assert(g_bar_manager.bar_items[2] == a);

  // A missing image in the home directory is reported with its full path.
  char* response = harness_send("--set", "a", "background.image=~/sketchybar-tests-missing.png", NULL);
  char expected[1024];
  snprintf(expected, sizeof(expected), "'%s/sketchybar-tests-missing.png' not found", getenv("HOME"));
  assert(strstr(response, expected));
  free(response);

  // A clone of a graph gets its own samples, with the values of its parent.
  SEND("--add", "graph", "load", "left", "4");
  SEND("--push", "load", "0.5", "0.25");
  SEND("--clone", "load.copy", "load");
  struct bar_item* load = item("load");
  struct bar_item* copy = item("load.copy");
  assert(copy->graph.y && copy->graph.y != load->graph.y);
  assert(copy->graph.width == 4);
  assert(memcmp(copy->graph.y, load->graph.y, 4 * sizeof(float)) == 0);
  SEND("--remove", "load");
  SEND("--remove", "load.copy");

  // A clone of an alias gets its own names.
  SEND("--add", "alias", "SketchyBarTests,Missing", "right");
  SEND("--clone", "alias.copy", "SketchyBarTests,Missing");
  struct bar_item* alias = item("SketchyBarTests,Missing");
  struct bar_item* alias_copy = item("alias.copy");
  assert(alias_copy->alias.owner && alias_copy->alias.owner != alias->alias.owner);
  assert(strcmp(alias_copy->alias.owner, alias->alias.owner) == 0);
  SEND("--remove", "SketchyBarTests,Missing");
  SEND("--remove", "alias.copy");

  assert(g_bar_manager.bar_item_count == 3);

  // A clone of a space reports the space of its parent.
  SEND("--add", "space", "desk", "left");
  SEND("--set", "desk", "associated_space=43");
  SEND("--clone", "desk.copy", "desk");
  char* sid = env_vars_get_value_for_key(&item("desk.copy")->signal_args.env_vars, "SID");
  assert(sid && strcmp(sid, "43") == 0);
  SEND("--remove", "desk");
  SEND("--remove", "desk.copy");

  // Messages that wait together share one refresh, but a query comes after it.
  harness_queued = true;
  SEND("--set", "a", "label=1");
  SEND("--set", "a", "label=2");
  assert(g_bar_manager.refresh_pending && g_bar_manager.bar_items[2]->needs_update);
  g_bar_manager.bar_needs_update = true;
  SEND("--query", "bar");
  assert(!g_bar_manager.bar_needs_update);
  harness_queued = false;
  bar_manager_refresh_pending(&g_bar_manager);
  assert(!g_bar_manager.refresh_pending);

  // A background that clips the bar has the bar drawn again, once.
  harness_queued = true;
  SEND("--set", "a", "background.clip=0.5");
  assert(g_clipping.used && g_clipping.changed);
  harness_queued = false;
  bar_manager_refresh_pending(&g_bar_manager);
  assert(g_clipping.used && !g_clipping.changed);

  // Every image of the artwork shares the one of the playing media.
  SEND("--set", "a", "background.image=media.artwork");
  assert(g_bar_manager.bar_items[2]->background.image.link == &g_artwork.image);

  // Bars on displays 1 and 3: the second one is that of display 3, and display
  // 2 has none.
  struct bar first = { .adid = 1, .hidden = true };
  struct bar second = { .adid = 3, .hidden = false };
  struct bar** bars = malloc(2 * sizeof(struct bar*));
  bars[0] = &first;
  bars[1] = &second;
  g_bar_manager.bars = bars;
  g_bar_manager.bar_count = 2;
  assert(bar_manager_get_bar_by_adid(&g_bar_manager, 3) == &second);
  assert(!bar_manager_get_bar_by_adid(&g_bar_manager, 2));
  bar_manager_set_hidden(&g_bar_manager, 3, false);
  assert(g_bar_manager.any_bar_hidden);
  g_bar_manager.any_bar_hidden = false;
  g_bar_manager.bars = NULL;
  g_bar_manager.bar_count = 0;
  free(bars);

  // Neither an item that left the popup nor a clone refers to the host.
  SEND("--add", "item", "host", "left");
  SEND("--add", "item", "entry", "popup.host");
  SEND("--clone", "entry.copy", "entry");
  SEND("--set", "entry", "position=left");
  SEND("--remove", "host");
  SEND("--set", "entry", "position=right");
  SEND("--set", "entry.copy", "position=right");
  assert(!item("entry")->parent && !item("entry.copy")->parent);
  assert(g_bar_manager.bar_item_count == 5);

  printf("message memory: passed\n");
  return 0;
}
