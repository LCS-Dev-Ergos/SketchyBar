#include "bar_manager.h"
#include "bar.h"
#include "bar_item.h"
#include "event.h"
#include "misc/env_vars.h"
#include "misc/helpers.h"
#include "wifi.h"
#include "volume.h"
#include "power.h"
#include "mouse.h"
#include "media.h"
#include "app_windows.h"
#include "display_reconcile.h"
#include "bar_level.h"
#include "mask.h"
#include "native_menu_windows.h"

extern void forced_front_app_event();

static CLOCK_CALLBACK(clock_handler) {
  struct event event = { NULL, SHELL_REFRESH };
  event_post(&event);
}

static CLOCK_CALLBACK(native_menu_switch_handler) {
  struct bar_manager* bar_manager = context;
  bool has_builtin_bar = false;
  for (int i = 0; i < bar_manager->bar_count; i++) {
    if (CGDisplayIsBuiltin(bar_manager->bars[i]->did)) {
      has_builtin_bar = true;
      break;
    }
  }
  if (!has_builtin_bar) return;

  CGEventRef event = CGEventCreate(NULL);
  if (!event) return;
  CGPoint cursor = CGEventGetLocation(event);
  CFRelease(event);

  double now = CFAbsoluteTimeGetCurrent();
  bool changed = false;
  for (int i = 0; i < bar_manager->bar_count; i++) {
    struct bar* bar = bar_manager->bars[i];
    if (!CGDisplayIsBuiltin(bar->did)) continue;
    CGRect bounds = CGDisplayBounds(bar->did);
    bool on_display = CGRectContainsPoint(bounds, cursor);
    double depth = cursor.y - bounds.origin.y;
    bool release_due = on_display && bar->native_menu.revealed
                       && depth >= NATIVE_MENU_EXIT_DEPTH
                       && bar->native_menu.exit_after > 0
                       && now >= bar->native_menu.exit_after;
    if (native_menu_switch_step(&bar->native_menu,
                                on_display, depth, now,
                                release_due && native_menu_popup_visible(bounds))) {
      bar_order_item_windows(bar);
      changed = true;
    }
  }
  if (changed) windows_unfreeze();
}

void bar_manager_init(struct bar_manager* bar_manager) {
  bar_manager->font_smoothing = false;
  bar_manager->any_bar_hidden = false;
  bar_manager->needs_ordering = false;
  bar_manager->bar_needs_update = false;
  bar_manager->refresh_pending = false;
  bar_manager->bars = NULL;
  bar_manager->bar_count = 0;
  bar_manager->bar_items = NULL;
  bar_manager->bar_item_count = 0;
  bar_manager->displays = DISPLAY_ALL_PATTERN;
  bar_manager->position = POSITION_TOP;
  bar_manager->shadow = false;
  bar_manager->blur_radius = 0;
  bar_manager->margin = 0;
  bar_manager->frozen = false;
  bar_manager->sleeps = false;
  bar_manager->window_level = kCGBackstopMenuLevel;
  bar_manager->topmost = false;
  bar_manager->native_menu_switch = false;
  bar_manager->native_menu_clock = NULL;
  bar_manager->notch_width = 200;
  bar_manager->notch_offset = 0;
  bar_manager->notch_display_height = 0;
  bar_manager->active_adid = display_active_display_adid();
  bar_manager->might_need_clipping = false;

  bar_manager->sticky = true;

  bar_manager->show_in_fullscreen = false;

  image_init(&bar_manager->current_artwork);
  background_init(&bar_manager->background);
  bar_manager->background.bounds.size.height = 25;
  bar_manager->background.overrides_height = true;
  bar_manager->background.padding_left = 20;
  bar_manager->background.padding_right = 20;

  color_set_hex(&bar_manager->background.border_color, 0xffff0000);
  color_set_hex(&bar_manager->background.color, 0x44000000);

  bar_item_init(&bar_manager->default_item, NULL);
  bar_item_set_name(&bar_manager->default_item, string_copy("defaults"));
  custom_events_init(&bar_manager->custom_events);

  animator_init(&bar_manager->animator);

  int shell_refresh_frequency = 1;

  bar_manager->clock = CFRunLoopTimerCreate(NULL,
                                            CFAbsoluteTimeGetCurrent()
                                            + shell_refresh_frequency,
                                            shell_refresh_frequency,
                                            0,
                                            0,
                                            clock_handler,
                                            NULL                      );

  // Lets the system join these wake-ups with others.
  CFRunLoopTimerSetTolerance(bar_manager->clock, 0.1);
  CFRunLoopAddTimer(CFRunLoopGetMain(),
                    bar_manager->clock,
                    kCFRunLoopCommonModes);
}

void bar_manager_sort(struct bar_manager* bar_manager, struct bar_item** ordering, uint32_t count) {
  int index = 0;
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    for (int j = 0; j < count; j++) {
      if (bar_manager->bar_items[i] == ordering[j]
          && bar_manager->bar_items[i] != ordering[index]) {
        bar_manager->bar_items[i] = ordering[index];
        index++;
        bar_item_needs_update(bar_manager->bar_items[i]);
        break;
      }
      else if (bar_manager->bar_items[i] == ordering[j]
               && bar_manager->bar_items[i] == ordering[index]) {
        index++;
        break;
      }
    }
  }
  bar_manager->needs_ordering = true;
}

int bar_manager_get_item_index_for_name(struct bar_manager* bar_manager, char* name) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    if (strcmp(bar_manager->bar_items[i]->name, name) == 0) {
      return i;
    }
  }
  return -1;
}

int bar_manager_get_item_index_by_address(struct bar_manager* bar_manager, struct bar_item* bar_item) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    if (bar_manager->bar_items[i] == bar_item) {
      return i;
    }
  }
  return -1;
}

void bar_manager_move_item(struct bar_manager* bar_manager, struct bar_item* item, struct bar_item* reference, bool before) {
  // Moving an item relative to itself would leave a slot of the list unset.
  if (bar_manager->bar_item_count <= 0 || item == reference) return;
  struct bar_item* tmp[bar_manager->bar_item_count];
  int count = 0;
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    if (bar_manager->bar_items[i] == item) continue;
    if (bar_manager->bar_items[i] == reference && before) {
      tmp[count++] = item;
      tmp[count++] = bar_manager->bar_items[i];
      continue;
    } else if (bar_manager->bar_items[i] == reference && !before) {
      tmp[count++] = bar_manager->bar_items[i];
      tmp[count++] = item;
      continue;
    }
    tmp[count++] = bar_manager->bar_items[i];
  }

  // Without the reference in the list, one slot would stay unset as well.
  if (count != bar_manager->bar_item_count) return;

  bar_manager->bar_items = realloc(
                        bar_manager->bar_items,
                        sizeof(struct bar_item*)*bar_manager->bar_item_count);

  memcpy(bar_manager->bar_items,
         tmp,
         sizeof(struct bar_item*)*bar_manager->bar_item_count);

  bar_manager->needs_ordering = true;
}

void bar_manager_remove_item(struct bar_manager* bar_manager, struct bar_item* bar_item) {
  if (bar_manager->bar_item_count <= 0 || !bar_item
      || bar_manager_get_item_index_by_address(bar_manager, bar_item) < 0) {
    return;
  }

  if (bar_item->position == POSITION_POPUP) {
    for (int i = 0; i < bar_manager->bar_item_count; i++) {
      popup_remove_item(&bar_manager->bar_items[i]->popup, bar_item);
    }
  }
  // An item may belong to several brackets, but only refers to the last one.
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bracket = bar_manager->bar_items[i];
    if (bracket != bar_item && bracket->type == BAR_COMPONENT_GROUP)
      group_remove_member(bracket->group, bar_item);
  }
  if (bar_manager->bar_item_count == 1) {
    free(bar_manager->bar_items);
    bar_manager->bar_items = NULL;
    bar_manager->bar_item_count = 0;
  } else {
    struct bar_item* tmp[bar_manager->bar_item_count - 1];
    int count = 0;
    for (int i = 0; i < bar_manager->bar_item_count; i++) {
      if (bar_manager->bar_items[i] == bar_item) continue;
      tmp[count++] = bar_manager->bar_items[i];
    }
    bar_manager->bar_item_count--;
    bar_manager->bar_items = realloc(
                         bar_manager->bar_items,
                         sizeof(struct bar_item*)*bar_manager->bar_item_count);

    memcpy(bar_manager->bar_items,
           tmp,
           sizeof(struct bar_item*)*bar_manager->bar_item_count);
  }

  animator_cancel_within(&bar_manager->animator, bar_item, sizeof(struct bar_item));
  bar_item_destroy(bar_item, true);
}

bool bar_manager_set_margin(struct bar_manager* bar_manager, int margin) {
  if (bar_manager->margin == margin) return false;
  bar_manager->margin = margin;
  bar_manager->bar_needs_resize = true;
  return true;
}

bool bar_manager_set_y_offset(struct bar_manager* bar_manager, int y_offset) {
  if (bar_manager->background.y_offset == y_offset) return false;
  bar_manager->background.y_offset = y_offset;
  bar_manager->bar_needs_resize = true;
  return true;
}

bool bar_manager_set_bar_height(struct bar_manager* bar_manager, int height) {
  bar_manager->bar_needs_resize |= background_set_height(&bar_manager->background, height);
  return bar_manager->bar_needs_resize;
}

bool bar_manager_set_background_blur(struct bar_manager* bar_manager, uint32_t radius) {
  if (bar_manager->blur_radius == radius) return false;
  bar_manager->blur_radius = radius;
  for (int i = 0; i < bar_manager->bar_count; i++) {
    window_set_blur_radius(&bar_manager->bars[i]->window, radius);
  }
  return false;
}

bool bar_manager_set_position(struct bar_manager* bar_manager, char pos) {
  if (bar_manager->position == pos) return false;
  bar_manager->position = pos;
  bar_manager->bar_needs_resize = true;
  return true;
}

bool bar_manager_set_displays(struct bar_manager* bar_manager, uint32_t displays) {
  if (bar_manager->displays == displays) return false;
  bar_manager->displays = displays;

  bar_manager_reset(bar_manager);
  return true;
}

bool bar_manager_set_shadow(struct bar_manager* bar_manager, bool shadow) {
  if (bar_manager->shadow == shadow) return false;
  bar_manager->shadow = shadow;
  bar_manager_reset(bar_manager);
  return true;
}

bool bar_manager_set_notch_width(struct bar_manager* bar_manager, uint32_t width) {
  if (bar_manager->notch_width == width) return false;

  bar_manager->notch_width = width;
  return true;
}

bool bar_manager_set_notch_offset(struct bar_manager* bar_manager, uint32_t offset) {
  if (bar_manager->notch_offset == offset) return false;

  bar_manager->notch_offset = offset;
  bar_manager->bar_needs_resize = true;
  return true;
}

bool bar_manager_set_notch_display_height(struct bar_manager* bar_manager, uint32_t offset) {
  if (bar_manager->notch_display_height == offset) return false;

  bar_manager->notch_display_height = offset;
  bar_manager->bar_needs_resize = true;
  return true;
}

bool bar_manager_set_font_smoothing(struct bar_manager* bar_manager, bool smoothing) {
  if (bar_manager->font_smoothing == smoothing) return false;
  bar_manager->font_smoothing = smoothing;
  return true;
}

bool bar_manager_set_show_in_fullscreen(struct bar_manager* bar_manager, bool show_in_fullscreen) {
    if (bar_manager->show_in_fullscreen == show_in_fullscreen) return false;
    bar_manager->show_in_fullscreen = show_in_fullscreen;
    return true;
}

struct bar* bar_manager_get_bar_by_adid(struct bar_manager* bar_manager, uint32_t adid) {
  for (int i = 0; i < bar_manager->bar_count; i++) {
    if (bar_manager->bars[i]->adid == adid) return bar_manager->bars[i];
  }
  return NULL;
}

// Hides or shows the bar of one display, or every bar for a display of 0.
bool bar_manager_set_hidden(struct bar_manager *bar_manager, uint32_t adid, bool hidden) {
  bar_manager->any_bar_hidden = false;
  for (int i = 0; i < bar_manager->bar_count; i++) {
    struct bar* bar = bar_manager->bars[i];
    if (adid == 0 || bar->adid == adid) bar_set_hidden(bar, hidden);
    bar_manager->any_bar_hidden |= bar->hidden;
  }

  if (hidden) {
    for (int i = 0; i < bar_manager->bar_item_count; i++) {
      popup_set_drawing(&bar_manager->bar_items[i]->popup, false);
    }
  }

  bar_manager->bar_needs_update = true;
  return true;
}

bool bar_manager_set_topmost(struct bar_manager *bar_manager, char level, bool topmost) {
  if (topmost) {
    if (level == TOPMOST_LEVEL_WINDOW) {
      bar_manager->window_level = kCGFloatingWindowLevel;
    } else if (level == TOPMOST_LEVEL_ALL) {
      bar_manager->window_level = BAR_TOPMOST_ITEM_LEVEL;
    }
  } else {
    bar_manager->window_level = kCGBackstopMenuLevel;
  }

  bar_manager_reset(bar_manager);
  bar_manager->topmost = topmost;
  return true;
}

bool bar_manager_set_native_menu_switch(struct bar_manager* bar_manager, bool enabled) {
  if (bar_manager->native_menu_switch == enabled) return false;

  if (enabled) {
    CFRunLoopTimerContext context = { 0, bar_manager, NULL, NULL, NULL };
    bar_manager->native_menu_clock = CFRunLoopTimerCreate(
      NULL, CFAbsoluteTimeGetCurrent() + 0.04, 0.04, 0, 0,
      native_menu_switch_handler, &context);
    if (!bar_manager->native_menu_clock) return false;
    CFRunLoopTimerSetTolerance(bar_manager->native_menu_clock, 0.01);
    CFRunLoopAddTimer(CFRunLoopGetMain(), bar_manager->native_menu_clock,
                      kCFRunLoopCommonModes);
  } else {
    CFRunLoopTimerInvalidate(bar_manager->native_menu_clock);
    CFRelease(bar_manager->native_menu_clock);
    bar_manager->native_menu_clock = NULL;
  }
  bar_manager->native_menu_switch = enabled;

  for (int i = 0; i < bar_manager->bar_count; i++) {
    struct bar* bar = bar_manager->bars[i];
    if (!CGDisplayIsBuiltin(bar->did)) continue;
    if (!enabled) bar->native_menu = (struct native_menu_switch) { 0 };
    bar_order_item_windows(bar);
  }
  return false;
}

bool bar_manager_set_sticky(struct bar_manager *bar_manager, bool sticky) {
  if (sticky == bar_manager->sticky) return false;

  bar_manager->sticky = sticky;
  bar_manager_reset(bar_manager);
  return true;
}

void bar_manager_freeze(struct bar_manager *bar_manager) {
  bar_manager->frozen = true;
}

void bar_manager_unfreeze(struct bar_manager *bar_manager) {
  bar_manager->frozen = false;
}

uint32_t bar_manager_length_for_bar_side(struct bar_manager* bar_manager, struct bar* bar, char side) {
  uint32_t total_length = 0;
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (bar_item->position == side
        && bar_item->type != BAR_COMPONENT_GROUP
        && bar_draws_item(bar, bar_item)        ) {
      int item_length = (bar_manager->position == POSITION_LEFT
                         || bar_manager->position == POSITION_RIGHT)
                        ? bar_item_get_height(bar_item)
                        : bar_item_get_length(bar_item, false);

      total_length += item_length + (bar_item->has_const_width
                                     ? 0
                                     : bar_item->background.padding_left
                                       + bar_item->background.padding_right);
    }
  }
  return total_length;
}

bool bar_manager_bar_needs_redraw(struct bar_manager* bar_manager, struct bar* bar) {
  if (bar_manager->bar_needs_update) return true;

  uint32_t bar_mask = mask_bit(bar->adid);
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    bool draws_item = bar_draws_item(bar, bar_item);

    bool regular_update = bar_item->needs_update
                          && draws_item;

    if (regular_update) return true;

    bool disabled_item_drawn_on_bar = !bar_item->drawing
                                      && (bar_item->associated_bar != 0);

    if (disabled_item_drawn_on_bar) return true;

    if (bar_item->ignore_association) continue;

    bool not_drawn_on_associated_display =
      (draws_item
       && (bar_item->associated_display > 0)
       && (bar_item->associated_display & bar_mask)
       && !(((bar_item->associated_bar << 1) & bar_mask)))
      || (draws_item
          && bar_item->associated_to_active_display
          && bar_manager->active_adid == bar->adid
          && !((bar_item->associated_bar << 1) & bar_mask));

    if (not_drawn_on_associated_display) return true;

    bool drawn_on_non_associated_display =
      (!bar_item->associated_to_active_display
       && (bar_item->associated_display > 0)
       && !(bar_item->associated_display & bar_mask)
       && (((bar_item->associated_bar << 1) & bar_mask)))
      || (bar_item->drawing
       && bar_item->associated_to_active_display
       && (((bar_item->associated_bar << 1) & bar_mask))
       && (bar->adid != bar_manager->active_adid));

    if (drawn_on_non_associated_display) return true;

    if (bar_item->type == BAR_COMPONENT_SPACE) continue;

    bool drawn_on_non_associated_space = bar_item->associated_space > 0
                                         && !(bar_item->associated_space
                                              & space_bit(bar->sid))
                                         && ((bar_item->associated_bar << 1)
                                             & bar_mask);

    if (drawn_on_non_associated_space) return true;

    bool not_drawn_on_associated_space = draws_item
                                         && bar_item->associated_space > 0
                                         && (bar_item->associated_space
                                             & space_bit(bar->sid))
                                         && !((bar_item->associated_bar << 1)
                                              & bar_mask);

    if (not_drawn_on_associated_space) return true;

  }
  return false;
}

void bar_manager_clear_needs_update(struct bar_manager* bar_manager) {
  for (int i = 0; i < bar_manager->bar_item_count; i++)
    bar_manager->bar_items[i]->needs_update = false;

  bar_manager->needs_ordering = false;
  bar_manager->bar_needs_update = false;
}

void bar_manager_reset_bar_association(struct bar_manager* bar_manager) {
  for (int i = 0; i < bar_manager->bar_item_count; i++)
    bar_item_reset_associated_bar(bar_manager->bar_items[i]);
}

void bar_manager_refresh(struct bar_manager* bar_manager, bool forced) {
  if (bar_manager->frozen) return;
  bar_manager->refresh_pending = false;
  if (forced) {
    bar_manager_reset_bar_association(bar_manager);
    for (int j = 0; j < bar_manager->bar_item_count; j++) {
      bar_item_needs_update(bar_manager->bar_items[j]);
    }
  }

  if (forced || bar_manager->bar_needs_resize) bar_manager_resize(bar_manager);

  for (int i = 0; i < bar_manager->bar_count; ++i) {
    if (forced
        || bar_manager_bar_needs_redraw(bar_manager, bar_manager->bars[i])) {
      bar_calculate_bounds(bar_manager->bars[i]);
      bar_draw(bar_manager->bars[i], false);
      if (bar_manager->needs_ordering) {
        bar_order_item_windows(bar_manager->bars[i]);
      }
    }
  }

  bar_manager_clear_needs_update(bar_manager);
}

// Draws what the messages handled so far changed. Several messages that arrive
// together share one refresh.
void bar_manager_refresh_pending(struct bar_manager* bar_manager) {
  if (bar_manager->refresh_pending) bar_manager_refresh(bar_manager, false);
}

void bar_manager_resize(struct bar_manager* bar_manager) {
  for (int i = 0; i < bar_manager->bar_count; ++i)
    bar_resize(bar_manager->bars[i]);

  bar_manager->bar_needs_resize = false;
}

struct bar_item* bar_manager_create_item(struct bar_manager* bar_manager) {
  bar_manager->bar_items = (struct bar_item**) realloc(
                 bar_manager->bar_items,
                 sizeof(struct bar_item*) * (bar_manager->bar_item_count + 1));

  bar_manager->bar_item_count += 1;
  struct bar_item* bar_item = bar_item_create();
  bar_item_init(bar_item, &bar_manager->default_item);
  bar_manager->bar_items[bar_manager->bar_item_count - 1] = bar_item;
  bar_manager->needs_ordering = true;
  return bar_item;
}

void bar_manager_update_alias_components(struct bar_manager* bar_manager, bool forced) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    if ((!bar_item_is_shown(bar_manager->bar_items[i]) && !forced)
        || bar_manager->bar_items[i]->type != BAR_COMPONENT_ALIAS ) {
      continue;
    }

    alias_update(&bar_manager->bar_items[i]->alias, forced);
  }
}

static CFArrayRef bar_manager_copy_managed_spaces(void) {
  CFArrayRef display_spaces = SLSCopyManagedDisplaySpaces(g_connection);
  if (!display_spaces) return NULL;
  if (CFGetTypeID(display_spaces) != CFArrayGetTypeID()) {
    CFRelease(display_spaces);
    return NULL;
  }
  return display_spaces;
}

static int bar_manager_space_index(CFArrayRef display_spaces, uint64_t dsid) {
  if (!display_spaces) return 0;

  int index = 1;
  for (CFIndex i = 0; i < CFArrayGetCount(display_spaces); i++) {
    CFDictionaryRef display = CFArrayGetValueAtIndex(display_spaces, i);
    if (!display || CFGetTypeID(display) != CFDictionaryGetTypeID()) continue;
    CFArrayRef spaces = CFDictionaryGetValue(display, CFSTR("Spaces"));
    if (!spaces || CFGetTypeID(spaces) != CFArrayGetTypeID()) continue;

    for (CFIndex j = 0; j < CFArrayGetCount(spaces); j++) {
      CFDictionaryRef space = CFArrayGetValueAtIndex(spaces, j);
      if (!space || CFGetTypeID(space) != CFDictionaryGetTypeID()) continue;
      CFNumberRef sid = CFDictionaryGetValue(space, CFSTR("id64"));
      if (!sid || CFGetTypeID(sid) != CFNumberGetTypeID()) continue;
      int64_t value = 0;
      if (!CFNumberGetValue(sid, kCFNumberSInt64Type, &value)) continue;
      if ((uint64_t)value == dsid) return index;
      index++;
    }
  }
  return 0;
}

static void bar_manager_space_display_masks(uint32_t masks[SPACE_MASK_BITS], CFArrayRef display_spaces) {
  for (int i = 0; i < SPACE_MASK_BITS; i++) masks[i] = mask_bit(30);
  if (!display_spaces) return;

  CFArrayRef displays = SLSCopyManagedDisplays(g_connection);
  if (!displays) return;
  if (CFGetTypeID(displays) != CFArrayGetTypeID()) {
    CFRelease(displays);
    return;
  }

  int space_index = 1;
  for (CFIndex i = 0; i < CFArrayGetCount(display_spaces) && space_index < SPACE_MASK_BITS; i++) {
    CFDictionaryRef display = CFArrayGetValueAtIndex(display_spaces, i);
    if (!display || CFGetTypeID(display) != CFDictionaryGetTypeID()) continue;

    CFStringRef identifier = CFDictionaryGetValue(display, CFSTR("Display Identifier"));
    CFArrayRef spaces = CFDictionaryGetValue(display, CFSTR("Spaces"));
    if (!spaces || CFGetTypeID(spaces) != CFArrayGetTypeID()) continue;

    uint32_t display_mask = mask_bit(30);
    if (identifier) {
      for (CFIndex j = 0; j < CFArrayGetCount(displays); j++) {
        CFTypeRef candidate = CFArrayGetValueAtIndex(displays, j);
        if (candidate && CFEqual(identifier, candidate)) {
          uint32_t bit = mask_bit(j + 1);
          if (bit) display_mask = bit;
          break;
        }
      }
    }

    for (CFIndex j = 0; j < CFArrayGetCount(spaces) && space_index < SPACE_MASK_BITS; j++) {
      CFDictionaryRef space = CFArrayGetValueAtIndex(spaces, j);
      if (!space || CFGetTypeID(space) != CFDictionaryGetTypeID()) continue;
      CFNumberRef sid = CFDictionaryGetValue(space, CFSTR("id64"));
      if (!sid || CFGetTypeID(sid) != CFNumberGetTypeID()) continue;
      masks[space_index++] = display_mask;
    }
  }

  CFRelease(displays);
}

static void bar_manager_update_space_components_with_snapshot(struct bar_manager* bar_manager,
                                                              bool forced,
                                                              CFArrayRef display_spaces) {
  uint32_t display_masks[SPACE_MASK_BITS];
  bool have_display_masks = false;

  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (bar_item->type != BAR_COMPONENT_SPACE) continue;

    if (!bar_item->overrides_association) {
      if (!have_display_masks) {
        bar_manager_space_display_masks(display_masks, display_spaces);
        have_display_masks = true;
      }
      uint32_t space = get_set_bit_position(bar_item->associated_space);
      bar_item->associated_display = space < SPACE_MASK_BITS ? display_masks[space] : mask_bit(30);
    }
    for (int j = 0; j < bar_manager->bar_count; j++) {
      struct bar* bar = bar_manager->bars[j];
      uint32_t did = bar->adid;

      if (mask_bit(did) & bar_item->associated_display) {
        uint32_t sid = bar->sid;
        if (sid == 0) continue;
        if ((!bar_item->selected || forced)
            && bar_item->associated_space & space_bit(sid)) {
          bar_item->selected = true;
          bar_item->updates = true;
          env_vars_set(&bar_item->signal_args.env_vars,
                       string_copy("SELECTED"),
                       string_copy("true")             );
        }
        else if ((bar_item->selected || forced)
                 && !(bar_item->associated_space & space_bit(sid))) {
          bar_item->selected = false;
          bar_item->updates = true;
          env_vars_set(&bar_item->signal_args.env_vars,
                       string_copy("SELECTED"),
                       string_copy("false")            );
        }
        else {
          bar_item->updates = false;
        }
      }
    }
  }
}

void bar_manager_update_space_components(struct bar_manager* bar_manager, bool forced) {
  bool needs_snapshot = false;
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* item = bar_manager->bar_items[i];
    if (item->type == BAR_COMPONENT_SPACE && !item->overrides_association) {
      needs_snapshot = true;
      break;
    }
  }

  CFArrayRef display_spaces = needs_snapshot ? bar_manager_copy_managed_spaces() : NULL;
  bar_manager_update_space_components_with_snapshot(bar_manager, forced, display_spaces);
  if (display_spaces) CFRelease(display_spaces);
}

void bar_manager_animator_refresh(struct bar_manager* bar_manager, uint64_t time) {
  bar_manager_freeze(bar_manager);
  if (animator_update(&bar_manager->animator, time)) {
    bar_manager_unfreeze(bar_manager);

    if (bar_manager->bar_needs_resize) bar_manager_resize(bar_manager);
    bar_manager_refresh(bar_manager, false);
  }
  bar_manager_unfreeze(bar_manager);
}

void bar_manager_update(struct bar_manager* bar_manager, bool forced) {
  if ((bar_manager->frozen && !forced) || bar_manager->sleeps) return;

  if (forced) {
    bar_manager_handle_space_change(bar_manager, true);
    forced_network_event();
    forced_volume_event();
    forced_brightness_event();
    forced_power_event();
    forced_front_app_event();
    forced_media_change_event();
    forced_space_windows_event();
  }

  bool needs_refresh = false;
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    needs_refresh |= bar_item_update(bar_item, NULL, forced, NULL);

    if (bar_item->has_alias
        && bar_item_is_shown(bar_item)
        && alias_update(&bar_item->alias, false)) {
      bar_item_needs_update(bar_item);
      needs_refresh = true;
    }
  }

  if (needs_refresh || forced) bar_manager_refresh(bar_manager, forced);
}

void bar_manager_reset(struct bar_manager* bar_manager) {
  bar_manager_reset_bar_association(bar_manager);
  for (int i = 0; i < bar_manager->bar_count; i++) {
    for (int j = 0; j < bar_manager->bar_item_count; j++) {
      struct bar_item* bar_item = bar_manager->bar_items[j];
      bar_item_remove_window(bar_item, bar_manager->bars[i]->adid);
    }

    bar_destroy(bar_manager->bars[i]);
    bar_manager->bars[i] = NULL;
  }
  bar_manager->bar_count = 0;

  bar_manager_begin(bar_manager);
}

void bar_manager_begin(struct bar_manager* bar_manager) {
  if (bar_manager->displays == DISPLAY_MAIN_PATTERN) {
    uint32_t did = display_main_display_id();
    bar_manager->bar_count = 1;
    bar_manager->bars = (struct bar **) realloc(
                                bar_manager->bars,
                                sizeof(struct bar *) * bar_manager->bar_count);

    memset(bar_manager->bars, 0, sizeof(struct bar*) * bar_manager->bar_count);
    bar_manager->bars[0] = bar_create(did);
    bar_manager->bars[0]->adid = display_arrangement(did);
    if (bar_manager->any_bar_hidden)
      bar_set_hidden(bar_manager->bars[0], true);
  }
  else {
    uint32_t display_count = display_active_display_count();
    uint32_t bar_count = 0;
    for (uint32_t index = 1; index <= display_count; index++) {
      if (!(bar_manager->displays & mask_bit(index - 1))) continue;
      bar_count++;
    }

    bar_manager->bar_count = bar_count;
    bar_manager->bars = (struct bar **) realloc(
                                bar_manager->bars,
                                sizeof(struct bar *) * bar_manager->bar_count);

    memset(bar_manager->bars, 0, sizeof(struct bar*) * bar_manager->bar_count);

    uint32_t bar_index = 0;
    for (uint32_t index = 1; index <= display_count; index++) {
      if (!(bar_manager->displays & mask_bit(index - 1))) continue;
      uint32_t did = display_arrangement_display_id(index);
      bar_manager->bars[bar_index] = bar_create(did);
      bar_manager->bars[bar_index]->adid = index;
      if (bar_manager->any_bar_hidden)
        bar_set_hidden(bar_manager->bars[bar_index], true);

      bar_index++;
    }
  }

  display_reconcile_remember();
  bar_manager->active_displays = 0;
  for (int i = 0; i < bar_manager->bar_count; i++) {
    bar_manager->active_displays |= mask_bit(bar_manager->bars[i]->adid);
  }

  bar_manager->active_adid = display_active_display_adid();
  bar_manager->needs_ordering = true;
}

static bool cgrect_contains_point(CGRect* r, CGPoint* p) {
  return p->x >= r->origin.x && p->x <= r->origin.x + r->size.width &&
         p->y >= r->origin.y && p->y <= r->origin.y + r->size.height;
}

struct bar_item* bar_manager_get_item_by_point(struct bar_manager* bar_manager, CGPoint point, struct window** window_out) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (!bar_item->drawing) continue;

    for (int adid = 1; adid <= bar_item->num_windows; adid++) {
      struct window* window = bar_item_get_window(bar_item, adid);
      if (!window) continue;

      CGRect frame = window->frame;
      frame.origin = window->origin;
      if (cgrect_contains_point(&frame, &point)) {
        if (window_out) *window_out = window;
        return bar_item;
      }
    }
  }
  return NULL;
}

struct bar_item* bar_manager_get_item_by_wid(struct bar_manager* bar_manager, uint32_t wid, struct window** window_out) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (!bar_item->drawing) continue;

    for (int adid = 1; adid <= bar_item->num_windows; adid++) {
      struct window* window = bar_item_get_window(bar_item, adid);
      if (!window) continue;

      if (window->id == wid) {
        if (window_out) *window_out = window;
        return bar_item;
      }
    }
  }
  return NULL;
}

struct bar* bar_manager_get_bar_by_wid(struct bar_manager* bar_manager, uint32_t wid) {
  for (int i = 0; i < bar_manager->bar_count; i++) {
    if (bar_manager->bars[i]->window.id == wid) {
      return bar_manager->bars[i];
    }
  }
  return NULL;
}

bool bar_manager_mouse_over_any_bar(struct bar_manager* bar_manager) {
  for (int i = 0; i < bar_manager->bar_count; i++) {
    if (bar_manager->bars[i]->mouse_over) return true;
  }
  return false;
}

struct popup* bar_manager_get_popup_by_wid(struct bar_manager* bar_manager, uint32_t wid) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (!bar_item->drawing || !bar_item->popup.drawing) {
      continue;
    }

    struct window* window = &bar_item->popup.window;

    if (window->id == wid) {
      return &bar_item->popup;
    }
  }
  return NULL;
}

struct popup* bar_manager_get_popup_by_point(struct bar_manager* bar_manager, CGPoint point) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (!bar_item->drawing || !bar_item->popup.drawing) {
      continue;
    }

    struct window* window = &bar_item->popup.window;

    CGRect frame = window->frame;
    frame.origin = window->origin;

    if (CGRectContainsPoint(frame, point)) return &bar_item->popup;
  }
  return NULL;

}

struct bar* bar_manager_get_bar_by_point(struct bar_manager* bar_manager, CGPoint point) {
  for (int i = 0; i < bar_manager->bar_count; i++) {
    struct window* window = &bar_manager->bars[i]->window;

    CGRect frame = window->frame;
    frame.origin = window->origin;

    if (CGRectContainsPoint(frame, point)) return bar_manager->bars[i];
  }
  return NULL;
}

bool bar_manager_mouse_over_any_popup(struct bar_manager* bar_manager) {
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (!bar_item->drawing || !bar_item->popup.drawing) {
      continue;
    }
    if (bar_item->popup.mouse_over) return true;
  }
  return false;
}

void bar_manager_custom_events_trigger(struct bar_manager* bar_manager, char* name, struct env_vars* env_vars) {
  uint64_t flag = custom_events_get_flag_for_name(&bar_manager->custom_events,
                                                  name                       );

  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    if (bar_item->update_mask & flag)
      bar_item_update(bar_item, name, false, env_vars);
  }
}

void bar_manager_display_resized(struct bar_manager* bar_manager, uint32_t did) {
  display_reconcile_request();
}

void bar_manager_display_moved(struct bar_manager* bar_manager, uint32_t did) {
  display_reconcile_request();
}

void bar_manager_display_removed(struct bar_manager* bar_manager, uint32_t did) {
  display_reconcile_request();
}

void bar_manager_display_added(struct bar_manager* bar_manager, uint32_t did) {
  display_reconcile_request();
}

void bar_manager_display_changed(struct bar_manager* bar_manager) {
  bar_manager->active_adid = display_active_display_adid();

  bar_manager_freeze(bar_manager);
  bar_manager_reset(bar_manager);
  bar_manager_unfreeze(bar_manager);
  bar_manager_refresh(bar_manager, true);

  bar_manager_handle_display_change(bar_manager);
  bar_manager_handle_space_change(bar_manager, true);
  animator_renew_display_link(&bar_manager->animator);
}

void bar_manager_cancel_drag(struct bar_manager* bar_manager) {
  for (uint32_t i = 0; i < bar_manager->bar_item_count; i++) {
    bar_item_cancel_drag(bar_manager->bar_items[i]);
  }
}

void bar_manager_handle_mouse_entered_global(struct bar_manager* bar_manager) {
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_MOUSE_ENTERED_GLOBAL,
                                    NULL                                   );
}

void bar_manager_handle_mouse_exited_global(struct bar_manager* bar_manager) {
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_MOUSE_EXITED_GLOBAL,
                                    NULL                                  );

  bar_manager_handle_mouse_exited(bar_manager, NULL);
}

void bar_manager_handle_mouse_scrolled_global(struct bar_manager* bar_manager, int scroll_delta, uint32_t adid, uint32_t modifier, bool continuous) {
  struct env_vars env_vars;
  mouse_scroll_env_vars(&env_vars, scroll_delta, modifier, continuous);
  char adid_str[32];
  snprintf(adid_str, 32, "%u", adid);
  env_vars_set(&env_vars,
               string_copy("DID"),
               string_copy(adid_str));

  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_MOUSE_SCROLLED_GLOBAL,
                                    &env_vars                               );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_mouse_entered(struct bar_manager* bar_manager, struct bar_item* bar_item) {
  if (!bar_item) return;
  bar_item_mouse_entered(bar_item);
}

void bar_manager_handle_mouse_exited(struct bar_manager* bar_manager, struct bar_item* bar_item) {
  if (!bar_item) {
    for (int i = 0; i < bar_manager->bar_item_count; i++)
      bar_item_mouse_exited(bar_manager->bar_items[i]);
  } else {
    bar_item_mouse_exited(bar_item);
  }
}

void bar_manager_handle_volume_change(struct bar_manager* bar_manager, float volume) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  char volume_str[16];
  snprintf(volume_str, 16, "%d", (int)(volume*100. + 0.5));
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(volume_str));
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_VOLUME_CHANGE,
                                    &env_vars                       );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_wifi_change(struct bar_manager* bar_manager, char* ssid) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(ssid));
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_WIFI_CHANGE,
                                    &env_vars                     );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_brightness_change(struct bar_manager* bar_manager, float brightness) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  char brightness_str[16];
  snprintf(brightness_str, 16, "%d", (int)(brightness*100. + 0.5));
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(brightness_str));
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_BRIGHTNESS_CHANGE,
                                    &env_vars                           );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_power_source_change(struct bar_manager* bar_manager, char* state) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(state));
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_POWER_SOURCE_CHANGE,
                                    &env_vars                             );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_media_change(struct bar_manager* bar_manager, char* info) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(info));
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_MEDIA_CHANGE,
                                    &env_vars                      );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_media_cover_change(struct bar_manager* bar_manager, CGImageRef image) {
  bool needs_refresh = false;
  if (image_set_image(&bar_manager->current_artwork, image, CGRectNull, false)){
    for (int i = 0; i < bar_manager->bar_item_count; i++) {
      struct bar_item* bar_item = bar_manager->bar_items[i];
      needs_refresh |= bar_item_set_media_cover(bar_item,
                                                &bar_manager->current_artwork);
    }
  }

  if (needs_refresh) bar_manager_refresh(bar_manager, false);
}

void bar_manager_handle_front_app_switch(struct bar_manager* bar_manager, char* info) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  if (info) env_vars_set(&env_vars, string_copy("INFO"), info);
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_FRONT_APP_SWITCHED,
                                    &env_vars                            );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_space_windows_change(struct bar_manager* bar_manager, char* info) {
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  if (info) env_vars_set(&env_vars, string_copy("INFO"), string_copy(info));
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_SPACE_WINDOWS_CHANGE,
                                    &env_vars                              );
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_space_change(struct bar_manager* bar_manager, bool forced) {
  CFArrayRef display_spaces = bar_manager_copy_managed_spaces();
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  char info[19 * bar_manager->bar_count + 4];
  info[0] = '{';
  info[1] = '\n';
  uint32_t cursor = 2;
  char separator[] = ",";
  bar_manager_freeze(bar_manager);
  bool force_refresh = false;
  for (int i = 0; i < bar_manager->bar_count; i++) {
    uint64_t dsid = display_space_id(bar_manager->bars[i]->did);
    bar_manager->bars[i]->sid = bar_manager_space_index(display_spaces, dsid);

    bool was_shown = bar_manager->bars[i]->shown;
    bar_manager->bars[i]->shown = SLSSpaceGetType(g_connection, dsid) != 4 || bar_manager->show_in_fullscreen;

    bar_manager->needs_ordering |= !was_shown && bar_manager->bars[i]->shown;
    force_refresh |= !was_shown && bar_manager->bars[i]->shown;
    force_refresh |= !bar_manager->bars[i]->shown && was_shown;

    if (bar_manager->bars[i]->dsid != dsid) {
      bar_manager->bars[i]->dsid = dsid;
      if (!bar_manager->sticky && bar_manager->bars[i]->shown)
        bar_change_space(bar_manager->bars[i], dsid);
    }
    if (i == bar_manager->bar_count - 1)
      separator[0] = '\0';

    snprintf(info + cursor, 19 * bar_manager->bar_count + 4 - cursor,
                            "\t\"display-%d\": %d%s\n",
                            bar_manager->bars[i]->adid,
                            bar_manager->bars[i]->sid,
                            separator                                );
    cursor = strlen(info);
  }

  info[cursor] = '}';
  info[cursor + 1] = '\0';
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(info));

  bar_manager_update_space_components_with_snapshot(bar_manager, forced, display_spaces);
  if (display_spaces) CFRelease(display_spaces);
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_SPACE_CHANGE,
                                    &env_vars                      );


  bar_manager_unfreeze(bar_manager);
  bar_manager_refresh(bar_manager, force_refresh);
  env_vars_destroy(&env_vars);
}

void bar_manager_poll_active_display(struct bar_manager* bar_manager) {
  uint32_t aadid = display_active_display_adid();
  if (aadid != bar_manager->active_adid) {
    bar_manager_handle_display_change(bar_manager);
  }
}

void bar_manager_handle_display_change(struct bar_manager* bar_manager) {
  bar_manager->active_adid = display_active_display_adid();
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  char adid_str[3];
  snprintf(adid_str, 3, "%d", bar_manager->active_adid);
  env_vars_set(&env_vars, string_copy("INFO"), string_copy(adid_str));

  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_DISPLAY_CHANGE,
                                    &env_vars                        );

  bar_manager_refresh(bar_manager, false);
  env_vars_destroy(&env_vars);
}

void bar_manager_handle_system_will_sleep(struct bar_manager* bar_manager) {
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_SYSTEM_WILL_SLEEP,
                                    NULL                                );
  animator_destroy_display_link(&bar_manager->animator);
  bar_manager->sleeps = true;
}

void bar_manager_handle_system_woke(struct bar_manager* bar_manager) {
  display_reconcile_wake(bar_manager);
  bar_manager_custom_events_trigger(bar_manager,
                                    COMMAND_SUBSCRIBE_SYSTEM_WOKE,
                                    NULL                          );
}

void bar_manager_handle_notification(struct bar_manager* bar_manager, struct notification* notification) {
  char* name = custom_events_get_name_for_notification(&bar_manager->custom_events, notification->name);
  if (!name) {
    notification_destroy(notification);
    return;
  }

  struct env_vars env_vars;
  env_vars_init(&env_vars);
  if (notification->info) env_vars_set(&env_vars,
                                       string_copy("INFO"),
                                       string_copy(notification->info));

  bar_manager_custom_events_trigger(bar_manager, name, &env_vars);
  env_vars_destroy(&env_vars);
  notification_destroy(notification);
}

void bar_manager_destroy(struct bar_manager* bar_manager) {
  if (bar_manager->native_menu_clock) {
    CFRunLoopTimerInvalidate(bar_manager->native_menu_clock);
    CFRelease(bar_manager->native_menu_clock);
    bar_manager->native_menu_clock = NULL;
  }
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    struct bar_item* bar_item = bar_manager->bar_items[i];
    mach_port_t port = bar_item->event_port;
    if (!port) continue;
    bool sent = false;
    for (int j = 0; j < i; j++) {
      if (bar_manager->bar_items[j]->event_port == port) {
        sent = true;
        break;
      }
    }
    if (!sent) mach_send_message(port, "k", 2, false);
  }

  animator_destroy(&bar_manager->animator);

  while (bar_manager->bar_item_count > 0) {
    bar_manager_remove_item(bar_manager, bar_manager->bar_items[0]);
  }

  if (bar_manager->bar_items) free(bar_manager->bar_items);
  for (int i = 0; i < bar_manager->bar_count; i++) {
    bar_destroy(bar_manager->bars[i]);
  }

  bar_item_destroy(&bar_manager->default_item, false);
  custom_events_destroy(&bar_manager->custom_events);
  background_destroy(&bar_manager->background);

  if (bar_manager->bars) free(bar_manager->bars);
  CFRunLoopRemoveTimer(CFRunLoopGetMain(),
                       bar_manager->clock,
                       kCFRunLoopCommonModes);

  CFRunLoopTimerInvalidate(bar_manager->clock);
  CFRelease(bar_manager->clock);
  image_destroy(&bar_manager->current_artwork);
}

void bar_manager_serialize(struct bar_manager* bar_manager, FILE* rsp) {
  char indent[] = { "\t" };
  fprintf(rsp, "{\n"
               "%s\"position\": \"%s\",\n"
               "%s\"topmost\": \"%s\",\n"
               "%s\"native_menu_switch\": \"%s\",\n"
               "%s\"sticky\": \"%s\",\n"
               "%s\"hidden\": \"%s\",\n"
               "%s\"shadow\": \"%s\",\n"
               "%s\"font_smoothing\": \"%s\",\n"
               "%s\"show_in_fullscreen\": \"%s\",\n"
               "%s\"blur_radius\": %u,\n"
               "%s\"margin\": %d,\n",
               indent, bar_manager->position == POSITION_BOTTOM
                                              ? "bottom" : "top",
               indent, format_bool(bar_manager->topmost),
               indent, format_bool(bar_manager->native_menu_switch),
               indent, format_bool(bar_manager->sticky),
               indent, format_bool(bar_manager->any_bar_hidden),
               indent, format_bool(bar_manager->shadow),
               indent, format_bool(bar_manager->font_smoothing),
               indent, format_bool(bar_manager->show_in_fullscreen),
               indent, bar_manager->blur_radius,
               indent, bar_manager->margin         );

  background_serialize(&bar_manager->background, indent, rsp, false);

  fprintf(rsp, ",\n%s\"items\": [\n", indent);
  for (int i = 0; i < bar_manager->bar_item_count; i++) {
    char* escaped_name = escape_string(bar_manager->bar_items[i]->name);
    fprintf(rsp, "%s\t \"%s\"", indent, escaped_name ? escaped_name : "(null)");
    free(escaped_name);
    if (i < bar_manager->bar_item_count - 1) fprintf(rsp, ",\n");
  }
  fprintf(rsp, "\n%s]\n}\n", indent);
}
