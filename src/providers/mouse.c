#include <Carbon/Carbon.h>
#include "providers/mouse.h"
#include "base/event.h"
#include "base/strings.h"

static const EventTypeSpec mouse_events [] = {
    { kEventClassMouse, kEventMouseUp },
    { kEventClassMouse, kEventMouseDragged },
    { kEventClassMouse, kEventMouseEntered },
    { kEventClassMouse, kEventMouseExited },
    { kEventClassMouse, kEventMouseWheelMoved },
    { kEventClassMouse, kEventMouseScroll }
};

static int carbon_event_translation[] = {
  [kEventMouseUp] = MOUSE_UP,
  [kEventMouseDragged] = MOUSE_DRAGGED,
  [kEventMouseEntered] = MOUSE_ENTERED,
  [kEventMouseExited]  = MOUSE_EXITED,
  [kEventMouseWheelMoved] = MOUSE_SCROLLED,
  [kEventMouseScroll] = MOUSE_SCROLLED
};

static pascal OSStatus mouse_handler(EventHandlerCallRef next, EventRef e, void *data) {
  enum event_type event_type = carbon_event_translation[GetEventKind(e)];

  CGEventRef cg_event = CopyEventCGEvent(e);
  if (!cg_event) return CallNextEventHandler(next, e);
  struct event event = { (void *) cg_event, event_type };
  event_post(&event);
  CFRelease(cg_event);

  return CallNextEventHandler(next, e);
}

void mouse_begin(void) {
  InstallEventHandler(GetEventDispatcherTarget(),
                      NewEventHandlerUPP(mouse_handler),
                      GetEventTypeCount(mouse_events),
                      mouse_events, 0, 0);
}

void mouse_scroll_env_vars(struct env_vars* env_vars, int delta, uint32_t modifier, bool continuous) {
  char info[256];
  char delta_str[32];
  char* name = get_modifier_description(modifier);
  snprintf(info, sizeof(info), "{\n"
                               "\t\"delta\": %d,\n"
                               "\t\"modifier\": \"%s\",\n"
                               "\t\"modfier_code\": %u,\n"
                               "\t\"continuous\": %s\n"
                               "}\n",
           delta, name, modifier, continuous ? "true" : "false");
  snprintf(delta_str, sizeof(delta_str), "%d", delta);

  env_vars_init(env_vars);
  env_vars_set(env_vars, string_copy("INFO"), string_copy(info));
  env_vars_set(env_vars, string_copy("SCROLL_DELTA"), string_copy(delta_str));
  env_vars_set(env_vars, string_copy("MODIFIER"), string_copy(name));
}

char* get_type_description(uint32_t type, uint32_t mouse_button_code) {
  switch (type) {
    case kCGEventLeftMouseUp:
      return "left";
    case kCGEventRightMouseUp:
      return "right";
    case kCGEventOtherMouseUp:
      return mouse_button_code == kCGMouseButtonCenter ? "middle" : "other";
    default:
      return "other";
  }
}

char* get_modifier_description(uint32_t modifier) {
    static char description[64];
    description[0] = '\0';

    if (modifier & kCGEventFlagMaskShift)
        strcat(description, "shift,");
    if (modifier & kCGEventFlagMaskControl)
        strcat(description, "ctrl,");
    if (modifier & kCGEventFlagMaskAlternate)
        strcat(description, "alt,");
    if (modifier & kCGEventFlagMaskCommand)
        strcat(description, "cmd,");
    if (modifier & kCGEventFlagMaskSecondaryFn)
        strcat(description, "fn,");

    int len = strlen(description);
    if (len > 0 && description[len - 1] == ',') {
        description[len - 1] = '\0';
    }

    return description[0] ? description : "none";
}
