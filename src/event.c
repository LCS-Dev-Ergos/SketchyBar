#include "base/event.h"
#include "core/bar_manager.h"
#include "core/custom_events.h"
#include "core/hotload.h"
#include "core/display_reconcile.h"
#include "protocol/message.h"
#include <pthread.h>

extern int g_connection;
extern int g_space_management_mode;

static bool g_space_reconcile_pending;

static int get_wid_from_cg_event(CGEventRef event) {
  return CGEventGetIntegerValueField(event, 0x33);
}

static void event_distributed_notification(void* context) {
  bar_manager_handle_notification(&g_bar_manager, context);
}

static void event_application_front_switched(void* context) {
  bar_manager_handle_front_app_switch(&g_bar_manager, context);
}

static void event_space_changed(void* context) {
  if (g_space_reconcile_pending) return;
  g_space_reconcile_pending = true;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 16 * NSEC_PER_MSEC),
                 dispatch_get_main_queue(), ^{
    g_space_reconcile_pending = false;
    struct event event = { NULL, SPACE_RECONCILE };
    event_post(&event);
  });
}

static void event_space_reconcile(void* context) {
  bar_manager_handle_space_change(&g_bar_manager, false);
}

static void event_display_changed(void* context) {
  bar_manager_handle_display_change(&g_bar_manager);
}

static void event_display_reconfigured(void* context) {
  display_reconcile_request();
}

static void event_menu_bar_hidden_changed(void* context) {
  bar_manager_resize(&g_bar_manager);
  g_bar_manager.bar_needs_update = true;
  bar_manager_refresh(&g_bar_manager, false);
}

static void event_system_woke(void* context) {
  // Screen unlock is not a display topology change (see workspace.m).
  if (context) display_reconcile_unlock(&g_bar_manager);
  else bar_manager_handle_system_woke(&g_bar_manager);
}

static void event_display_reconcile(void* context) {
  display_reconcile_run(&g_bar_manager, false);
}

static void event_system_will_sleep(void* context) {
  bar_manager_handle_system_will_sleep(&g_bar_manager);
}

static void event_shell_refresh(void* context) {
  bar_manager_update(&g_bar_manager, false);
}

static void event_animator_refresh(void* context) {
  bar_manager_animator_refresh(&g_bar_manager, (uint64_t)context);
}

static void event_mach_message(void* context) {
  handle_message_mach(context);
}

static void event_mach_drained(void* context) {
  bar_manager_refresh_pending(&g_bar_manager);
}

static void event_mouse_up(void* context) {
  CGPoint point = CGEventGetLocation(context);
  uint32_t wid = get_wid_from_cg_event(context);
  CGEventType type = CGEventGetType(context);
  uint32_t mouse_button_code = CGEventGetIntegerValueField(context, kCGMouseEventButtonNumber);
  uint32_t modifier_keys = CGEventGetFlags(context);

  struct window* window = NULL;
  struct bar_item* bar_item = bar_manager_get_item_by_wid(&g_bar_manager,
                                                          wid,
                                                          &window        );

  if (!bar_item || bar_item->type == BAR_COMPONENT_GROUP) {
    bar_item = bar_manager_get_item_by_point(&g_bar_manager, point, &window);
  }

  struct bar* bar = bar_manager_get_bar_by_wid(&g_bar_manager, wid);
  struct popup* popup = bar_manager_get_popup_by_wid(&g_bar_manager, wid);
  if (!bar_item && !popup && !bar) return;

  CGPoint point_in_window_coords = CGPointZero;
  if (bar_item && window) {
    point_in_window_coords.x = point.x - window->origin.x;
    point_in_window_coords.y = point.y - window->origin.y;
  }

  bar_item_on_click(bar_item,
                    type,
                    mouse_button_code,
                    modifier_keys,
                    point_in_window_coords);

  if (bar_item && bar_item->needs_update)
    bar_manager_refresh(&g_bar_manager, false);
}

static void event_mouse_dragged(void* context) {
  CGPoint point = CGEventGetLocation(context);
  uint32_t wid = get_wid_from_cg_event(context);

  struct window* window = NULL;
  struct bar_item* bar_item = bar_manager_get_item_by_wid(&g_bar_manager,
                                                          wid,
                                                          &window        );

  if (!bar_item || !bar_item->has_slider) return;

  CGPoint point_in_window_coords = CGPointZero;
  if (bar_item && window) {
    point_in_window_coords.x = point.x - window->origin.x;
    point_in_window_coords.y = point.y - window->origin.y;
  }

  bar_item_on_drag(bar_item, point_in_window_coords);

  if (bar_item->needs_update)
    bar_manager_refresh(&g_bar_manager, false);
}

static bool mouse_over_any(void) {
  return bar_manager_mouse_over_any_bar(&g_bar_manager)
         || bar_manager_mouse_over_any_popup(&g_bar_manager);
}

static void event_mouse_entered(void* context) {
  uint32_t wid = get_wid_from_cg_event(context);

  struct bar* bar = bar_manager_get_bar_by_wid(&g_bar_manager, wid);
  if (bar) {
    // Handle global mouse entered event
    if (!bar->mouse_over
        && !bar_manager_mouse_over_any_popup(&g_bar_manager)) {
      bar->mouse_over = true;
      bar_manager_handle_mouse_entered_global(&g_bar_manager);
    }
    return;
  }

  struct popup* popup = bar_manager_get_popup_by_wid(&g_bar_manager, wid);
  if (popup) {
    // Handle global mouse entered event
    if (!popup->mouse_over
        && !bar_manager_mouse_over_any_bar(&g_bar_manager)) {
      popup->mouse_over = true;
      bar_manager_handle_mouse_entered_global(&g_bar_manager);
    }
    return;
  }

  struct bar_item* bar_item = bar_manager_get_item_by_wid(&g_bar_manager,
                                                          wid,
                                                          NULL          );

  // The bar or popup below the item saw no crossing.
  if (bar_item && !mouse_over_any()) {
    CGPoint point = CGEventGetLocation(context);
    struct popup* popup_below = bar_manager_get_popup_by_point(&g_bar_manager,
                                                               point          );
    struct bar* bar_below = bar_manager_get_bar_by_point(&g_bar_manager, point);
    if (popup_below) popup_below->mouse_over = true;
    else if (bar_below) bar_below->mouse_over = true;
    if (popup_below || bar_below)
      bar_manager_handle_mouse_entered_global(&g_bar_manager);
  }

  bar_manager_handle_mouse_entered(&g_bar_manager, bar_item);
}

static void event_mouse_exited(void* context) {
  uint32_t wid = get_wid_from_cg_event(context);

  struct bar* bar = NULL,* bar_target = NULL;
  struct popup* popup = NULL,* popup_target = NULL;
  struct window* origin_window = NULL;
  bool over_target = false;

  CGPoint point = CGEventGetLocation(context);
  if ((bar = bar_manager_get_bar_by_wid(&g_bar_manager, wid))) {
    origin_window = &bar->window;
    popup_target = bar_manager_get_popup_by_point(&g_bar_manager,
                                                  point          );
    over_target = (popup_target != NULL);
  }
  else if ((popup = bar_manager_get_popup_by_wid(&g_bar_manager, wid))) {
    origin_window = &popup->window;
    bar_target = bar_manager_get_bar_by_point(&g_bar_manager, point);
    over_target = (bar_target != NULL);
  }

  if (bar || popup) {
    // Handle global mouse exited event
    CGRect frame = origin_window->frame;
    frame.origin = origin_window->origin;
    frame = CGRectInset(frame, 1, 1);

    bool over_origin = CGRectContainsPoint(frame, point);

    if (!over_origin && !over_target) {
      if (bar) bar->mouse_over = false;
      else if (popup) popup->mouse_over = false;
      bar_manager_handle_mouse_exited_global(&g_bar_manager);
    } else if (!over_origin && over_target) {
      if (bar) {
        bar->mouse_over = false;
        if (popup_target) popup_target->mouse_over = true;
      }
      else {
        if (bar_target) bar_target->mouse_over = true;
        if (popup) {
          popup->mouse_over = false;
          bool has_complex_mask
                  = popup->host->update_mask & (UPDATE_MOUSE_EXITED
                                                | UPDATE_EXITED_GLOBAL);
          if (has_complex_mask
              && bar_manager_get_item_by_point(&g_bar_manager, point, NULL)
                  != popup->host) {
            bar_manager_handle_mouse_exited(&g_bar_manager, popup->host);
          }
        }
      }
    }
    return;
  }

  struct window* window = NULL;
  struct bar_item* bar_item = bar_manager_get_item_by_wid(&g_bar_manager,
                                                          wid,
                                                          &window        );

  // As above, and the global exit already tells every item.
  if (bar_item
      && mouse_over_any()
      && !bar_manager_contains_point(&g_bar_manager, point)) {
    bar_manager_handle_mouse_exited_global(&g_bar_manager);
    return;
  }

  if (bar_item
      && bar_item->update_mask & UPDATE_EXITED_GLOBAL
      && bar_manager_get_popup_by_point(&g_bar_manager, point)
         == &bar_item->popup) {
    return;
  }
  if (bar_item) bar_manager_handle_mouse_exited(&g_bar_manager, bar_item);
}

#define SCROLL_TIMEOUT 150000000
static struct scroll_info {
  uint64_t timestamp;
  int delta_y;
  CGPoint point;
  uint32_t wid;
  uint32_t modifier;
} g_scroll_info[2];

static void event_deliver_scroll(struct scroll_info* scroll, bool continuous) {
  uint32_t wid = scroll->wid;
  int scroll_delta = scroll->delta_y;
  uint32_t modifier_keys = scroll->modifier;
  scroll->delta_y = 0;
  struct bar_item* bar_item = bar_manager_get_item_by_wid(&g_bar_manager,
                                                          wid,
                                                          NULL           );

  if (!bar_item || bar_item->type == BAR_COMPONENT_GROUP) {
    bar_item = bar_manager_get_item_by_point(&g_bar_manager, scroll->point, NULL);
  }

  if (!bar_item) {
    struct bar* bar = bar_manager_get_bar_by_wid(&g_bar_manager, wid);
    if (bar) {
      // Handle global mouse scrolled event
      if (bar->mouse_over
          && !bar_manager_mouse_over_any_popup(&g_bar_manager)) {
        bar_manager_handle_mouse_scrolled_global(&g_bar_manager,
                                                 scroll_delta,
                                                 bar->adid,
                                                 modifier_keys,
                                                 continuous              );
      }

      return;
    }

    struct popup* popup = bar_manager_get_popup_by_wid(&g_bar_manager, wid);
    if (popup) {
      // Handle global mouse scrolled event
      if (popup->mouse_over
          && !bar_manager_mouse_over_any_bar(&g_bar_manager)) {
        bar_manager_handle_mouse_scrolled_global(&g_bar_manager,
                                                 scroll_delta,
                                                 popup->adid,
                                                 modifier_keys,
                                                 continuous              );
      }

      return;
    }
  }

  bar_item_on_scroll(bar_item, scroll_delta, modifier_keys, continuous);

  if (bar_item && bar_item->needs_update)
    bar_manager_refresh(&g_bar_manager, false);
}

static void event_mouse_scrolled(void* context) {
  int scroll_delta = CGEventGetIntegerValueField(context,
                       kCGScrollWheelEventDeltaAxis1);
  // Continuous means pixel-based scrolling, not necessarily trackpad hardware.
  bool continuous = CGEventGetIntegerValueField(context,
                      kCGScrollWheelEventIsContinuous) != 0;
  uint64_t event_time = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW_APPROX);
  struct scroll_info* other = &g_scroll_info[!continuous];

  // A mode that stops producing events must not strand an eligible batch.
  if (other->timestamp + 2*SCROLL_TIMEOUT < event_time) {
    other->delta_y = 0;
  } else if (other->delta_y
             && other->timestamp + SCROLL_TIMEOUT <= event_time) {
    event_deliver_scroll(other, !continuous);
    other->timestamp = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW_APPROX);
  }

  struct scroll_info* current = &g_scroll_info[continuous];
  if (current->timestamp + 2*SCROLL_TIMEOUT < event_time)
    current->delta_y = 0;

  // Another mode may flush this batch after the pointer has moved.
  current->point = CGEventGetLocation(context);
  current->wid = get_wid_from_cg_event(context);
  current->modifier = CGEventGetFlags(context);
  current->delta_y += scroll_delta;
  if (current->timestamp + SCROLL_TIMEOUT > event_time) return;

  current->timestamp = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW_APPROX);
  event_deliver_scroll(current, continuous);
}


static void event_volume_changed(void* context) {
  bar_manager_handle_volume_change(&g_bar_manager, *(float*)context);
}

static void event_wifi_changed(void* context) {
  bar_manager_handle_wifi_change(&g_bar_manager, (char*)context);
}

static void event_brightness_changed(void* context) {
  bar_manager_handle_brightness_change(&g_bar_manager, *(float*)context);
}

static void event_power_source_changed(void* context) {
  bar_manager_handle_power_source_change(&g_bar_manager, (char*)context);
}

static void event_media_changed(void* context) {
  bar_manager_handle_media_change(&g_bar_manager, (char*)context);
}

static void event_cover_changed(void* context) {
  bar_manager_handle_media_cover_change(&g_bar_manager, (CGImageRef)context);
}

static void event_space_windows_changed(void* context) {
  bar_manager_handle_space_windows_change(&g_bar_manager, (char*)context);
}

static void event_hotload(void* context) {
  hotload_request();
}

// What the context of an event is, which decides how an event posted on a
// foreign thread keeps it until the main thread handles it.
enum payload {
  PAYLOAD_VALUE,     // A value, or a pointer that the handler takes over.
  PAYLOAD_FLOAT,     // A pointer to a float.
  PAYLOAD_STRING,    // A C string.
  PAYLOAD_OBJECT,    // A CoreFoundation object.
  PAYLOAD_BORROWED,  // Storage of the caller: only the main thread posts it.
};

typedef void callback_type(void*);
static const struct {
  callback_type* handler;
  enum payload payload;
} g_events[EVENT_TYPE_COUNT] = {
  [APPLICATION_FRONT_SWITCHED] = { event_application_front_switched, PAYLOAD_VALUE },
  [SPACE_CHANGED]              = { event_space_changed, PAYLOAD_VALUE },
  [DISPLAY_ADDED]              = { event_display_reconfigured, PAYLOAD_VALUE },
  [DISPLAY_REMOVED]            = { event_display_reconfigured, PAYLOAD_VALUE },
  [DISPLAY_MOVED]              = { event_display_reconfigured, PAYLOAD_VALUE },
  [DISPLAY_RESIZED]            = { event_display_reconfigured, PAYLOAD_VALUE },
  [DISPLAY_CHANGED]            = { event_display_changed, PAYLOAD_VALUE },
  [MOUSE_UP]                   = { event_mouse_up, PAYLOAD_OBJECT },
  [MOUSE_DRAGGED]              = { event_mouse_dragged, PAYLOAD_OBJECT },
  [MOUSE_ENTERED]              = { event_mouse_entered, PAYLOAD_OBJECT },
  [MOUSE_EXITED]               = { event_mouse_exited, PAYLOAD_OBJECT },
  [MOUSE_SCROLLED]             = { event_mouse_scrolled, PAYLOAD_OBJECT },
  [VOLUME_CHANGED]             = { event_volume_changed, PAYLOAD_FLOAT },
  [WIFI_CHANGED]               = { event_wifi_changed, PAYLOAD_STRING },
  [BRIGHTNESS_CHANGED]         = { event_brightness_changed, PAYLOAD_FLOAT },
  [POWER_SOURCE_CHANGED]       = { event_power_source_changed, PAYLOAD_STRING },
  [MEDIA_CHANGED]              = { event_media_changed, PAYLOAD_STRING },
  [COVER_CHANGED]              = { event_cover_changed, PAYLOAD_VALUE },
  [DISTRIBUTED_NOTIFICATION]   = { event_distributed_notification, PAYLOAD_VALUE },
  [MENU_BAR_HIDDEN_CHANGED]    = { event_menu_bar_hidden_changed, PAYLOAD_VALUE },
  [SYSTEM_WOKE]                = { event_system_woke, PAYLOAD_VALUE },
  [SYSTEM_WILL_SLEEP]          = { event_system_will_sleep, PAYLOAD_VALUE },
  [DISPLAY_RECONCILE]          = { event_display_reconcile, PAYLOAD_VALUE },
  [SPACE_RECONCILE]            = { event_space_reconcile, PAYLOAD_VALUE },
  [SHELL_REFRESH]              = { event_shell_refresh, PAYLOAD_VALUE },
  [ANIMATOR_REFRESH]           = { event_animator_refresh, PAYLOAD_VALUE },
  [MACH_MESSAGE]               = { event_mach_message, PAYLOAD_BORROWED },
  [MACH_DRAINED]               = { event_mach_drained, PAYLOAD_VALUE },
  [HOTLOAD]                    = { event_hotload, PAYLOAD_VALUE },
  [SPACE_WINDOWS_CHANGED]      = { event_space_windows_changed, PAYLOAD_STRING },
};

static void event_execute(struct event* event) {
  if (g_space_management_mode != 1 && event->type != SPACE_CHANGED) {
    bar_manager_poll_active_display(&g_bar_manager);
  }
  g_events[event->type].handler(event->context);
  windows_unfreeze();
}

static void* event_copy_context(struct event* event) {
  if (!event->context) return NULL;
  switch (g_events[event->type].payload) {
    case PAYLOAD_FLOAT: {
      float* copy = malloc(sizeof(float));
      *copy = *(float*)event->context;
      return copy;
    }
    case PAYLOAD_STRING:
      return string_copy(event->context);
    case PAYLOAD_OBJECT:
      return (void*)CFRetain(event->context);
    case PAYLOAD_BORROWED:
      assert(!"This event is posted on the main thread only");
    case PAYLOAD_VALUE:
      break;
  }
  return event->context;
}

static void event_release_context(struct event* event) {
  if (!event->context) return;
  enum payload payload = g_events[event->type].payload;
  if (payload == PAYLOAD_FLOAT || payload == PAYLOAD_STRING)
    free(event->context);
  else if (payload == PAYLOAD_OBJECT)
    CFRelease(event->context);
}

// Handles an event at once on the main thread. A foreign thread hands over a
// copy and continues, because the main thread may be waiting for it.
void event_post(struct event* event) {
  if (event->type == EVENT_TYPE_UNKNOWN) return;
  if (pthread_main_np()) {
    event_execute(event);
    return;
  }

  struct event copy = { event_copy_context(event), event->type };
  dispatch_async(dispatch_get_main_queue(), ^{
    struct event owned = copy;
    event_execute(&owned);
    event_release_context(&owned);
  });
}
