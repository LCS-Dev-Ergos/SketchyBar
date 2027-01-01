// Brackets whose members are missing, shared or removed. A missing first
// member left the freed bracket in use, and removing an item that belonged to
// two brackets left it in the first one. ASan reports both.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "core/group.h"
#include "harness.h"

#define SEND(...) free(harness_send(__VA_ARGS__, NULL))

static struct bar_item* item(const char* name) {
  int index = bar_manager_get_item_index_for_name(&g_bar_manager, (char*)name);
  return index >= 0 ? g_bar_manager.bar_items[index] : NULL;
}

int main(void) {
  harness_begin();

  // Without a first member the bracket is removed and reported.
  char* response = harness_send("--add", "bracket", "empty", "missing", NULL);
  assert(strstr(response, "Failed to add member 'missing'"));
  free(response);
  assert(!item("empty"));

  SEND("--add", "item", "a", "left");
  SEND("--add", "item", "b", "left");

  // An item in two brackets leaves both when it is removed.
  SEND("--add", "bracket", "inner", "a", "b");
  SEND("--add", "bracket", "outer", "a", "b");
  assert(item("inner")->group->num_members == 3);
  assert(item("outer")->group->num_members == 3);
  SEND("--remove", "a");
  assert(item("inner")->group->num_members == 2);
  assert(item("outer")->group->num_members == 2);

  // It stays in the other bracket when one of them is removed.
  SEND("--remove", "outer");
  SEND("--remove", "b");
  assert(item("inner")->group->num_members == 1);
  SEND("--remove", "inner");
  assert(g_bar_manager.bar_item_count == 0);

  // A clone of a bracket has the members of its parent, but its own group.
  SEND("--add", "item", "c", "left");
  SEND("--add", "bracket", "parent", "c");
  SEND("--clone", "copy", "parent");
  assert(item("copy")->group && item("copy")->group != item("parent")->group);
  assert(item("copy")->group->num_members == 2);
  SEND("--remove", "parent");
  SEND("--remove", "c");
  assert(item("copy")->group->num_members == 1);
  SEND("--remove", "copy");

  // The first member is a name, even where it reads like a popup position.
  SEND("--add", "item", "power.icon", "left");
  SEND("--add", "bracket", "power", "power.icon");
  assert(item("power"));
  assert(item("power")->group->num_members == 2);

  // An item in a popup without a host has no popup to share.
  SEND("--add", "item", "orphan", "popup");
  SEND("--add", "bracket", "orphans", "orphan");

  bar_manager_destroy(&g_bar_manager);
  printf("brackets: passed\n");
  return 0;
}
