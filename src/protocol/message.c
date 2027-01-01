#include "protocol/message.h"
#include "protocol/protocol.h"
#include "base/mask.h"
#include "providers/app_windows.h"
#include "core/bar_manager.h"
#include "base/defines.h"
#include "core/hotload.h"
#include "base/helpers.h"
#include "providers/volume.h"
#include "providers/media.h"
#include "providers/wifi.h"
#include "providers/power.h"

ANIMATED(bar_manager_set_background_blur, struct bar_manager, uint32_t)
ANIMATED(bar_manager_set_bar_height, struct bar_manager, int)
ANIMATED(bar_manager_set_margin, struct bar_manager, int)
ANIMATED(bar_manager_set_notch_display_height, struct bar_manager, uint32_t)
ANIMATED(bar_manager_set_notch_offset, struct bar_manager, uint32_t)
ANIMATED(bar_manager_set_notch_width, struct bar_manager, uint32_t)
ANIMATED(bar_manager_set_y_offset, struct bar_manager, int)

extern struct bar_manager g_bar_manager;

static struct bar_item** get_bar_items_for_regex(struct token reg, FILE* rsp, uint32_t* count) {
  struct bar_item** bar_items = NULL;

  char* regstring = malloc(sizeof(char)*(reg.length - 1));
  memcpy(regstring, &reg.text[1], reg.length - 2);
  regstring[reg.length - 2] = '\0';
  regex_t regex;
  int reti;
  reti = regcomp(&regex, regstring, 0);
  free(regstring);
  if (reti) {
    respond(rsp, "[!] Regex: Could not compile regex '%s'\n", reg.text);
    return NULL;
  }

  for (uint32_t i = 0; i < g_bar_manager.bar_item_count; i++) {
    struct bar_item* bar_item = g_bar_manager.bar_items[i];

    reti = regexec(&regex, bar_item->name, 0, NULL, 0);
    if (!reti) {
      ++*count;
      bar_items = realloc(bar_items, sizeof(struct bar_item*)* *count);
      bar_items[*count - 1] = bar_item;
    }
    else if (reti != REG_NOMATCH) {
      char buf[1024];
      regerror(reti, &regex, buf, sizeof(buf));
      respond(rsp, "[!] Regex: Regex match failed '%s'\n", buf);
      free(bar_items);
      regfree(&regex);
      return NULL;
    }
  }
  if (!bar_items) {
    respond(rsp, "[?] Regex: No match found for regex '%s'\n", reg.text);
  }
  regfree(&regex);
  return bar_items;
}

static bool handle_subscribe(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token name = get_token(&message);

  int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                name.text    );
  if (item_index_for_name < 0) {
    respond(rsp, "[!] Subscribe: Item not found '%s'\n", name.text);
    return false;
  }
  struct bar_item* bar_item = g_bar_manager.bar_items[item_index_for_name];

  bar_item_parse_subscribe_message(bar_item, message, rsp);
  return false;
}

static bool handle_trigger(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token event = get_token(&message);
  struct env_vars env_vars;
  env_vars_init(&env_vars);
  struct token token = get_token(&message);
  while (token.text && token.length > 0) {
    struct key_value_pair key_value_pair = get_key_value_pair(token.text, '=');

    if (key_value_pair.key && key_value_pair.value) {
      env_vars_set(&env_vars,
                   string_copy(key_value_pair.key),
                   string_copy(key_value_pair.value));
    }

    token = get_token(&message);
  }

  if (token_equals(event, COMMAND_SUBSCRIBE_SPACE_CHANGE)) {
    bar_manager_handle_space_change(&g_bar_manager, true);
  } else if (token_equals(event, COMMAND_SUBSCRIBE_DISPLAY_CHANGE)) {
    bar_manager_handle_display_change(&g_bar_manager);
  } else if (token_equals(event, COMMAND_SUBSCRIBE_SPACE_WINDOWS_CHANGE)) {
    forced_space_windows_event();
  } else if (token_equals(event, COMMAND_SUBSCRIBE_VOLUME_CHANGE)) {
    forced_volume_event();
  } else if (token_equals(event, COMMAND_SUBSCRIBE_MEDIA_CHANGE)) {
    forced_media_change_event();
  } else if (token_equals(event, COMMAND_SUBSCRIBE_WIFI_CHANGE)) {
    forced_network_event();
  } else if (token_equals(event, COMMAND_SUBSCRIBE_POWER_SOURCE_CHANGE)) {
    forced_power_event();
  } else {
    bar_manager_custom_events_trigger(&g_bar_manager, event.text, &env_vars);
  }
  env_vars_destroy(&env_vars);
  return false;
}

static bool handle_push(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token name = get_token(&message);

  int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                name.text    );

  if (item_index_for_name < 0) {
    respond(rsp, "[!] Push: Item '%s' not found\n", name.text);
    return false;
  }
  struct bar_item* bar_item = g_bar_manager.bar_items[item_index_for_name];
  if (bar_item->type != BAR_COMPONENT_GRAPH) {
    respond(rsp, "[!] Push: Item '%s' not a graph\n", name.text);
    return false;
  }
  struct token y = get_token(&message);
  while (y.text && y.length > 0) {
    graph_push_back(&bar_item->graph, token_to_float(y));
    y = get_token(&message);
  }
  bar_item_needs_update(bar_item);
  return false;
}

static bool handle_rename(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token old_name  = get_token(&message);
  struct token new_name  = get_token(&message);
  int item_index_for_old_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                    old_name.text);
  int item_index_for_new_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                    new_name.text);
  if (item_index_for_old_name < 0 || item_index_for_new_name >= 0) {
    respond(rsp, "[!] Rename: Failed to rename item: %s -> %s\n", old_name.text,
                                                                  new_name.text);
    return false;
  }
  bar_item_set_name(g_bar_manager.bar_items[item_index_for_old_name],
                    token_to_string(new_name)                        );
  return false;
}

static bool handle_clone(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token name = get_token(&message);
  struct token parent = get_token(&message);
  struct token modifier = get_token(&message);
  struct bar_item* parent_item = NULL;

  int parent_index = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                         parent.text    );

  if (parent_index >= 0)
    parent_item = g_bar_manager.bar_items[parent_index];
  else {
    respond(rsp, "[!] Clone: Parent Item '%s' not found\n", parent.text);
    return false;
  }

  if (bar_manager_get_item_index_for_name(&g_bar_manager, name.text) >= 0) {
    respond(rsp, "[?] Clone: Item '%s' already exists\n", name.text);
    return false;
  }
  struct bar_item* bar_item = bar_manager_create_item(&g_bar_manager);
  bar_item_inherit_from_item(bar_item, parent_item);
  bar_item_set_name(bar_item, token_to_string(name));
  if (token_equals(modifier, ARGUMENT_COMMON_VAL_BEFORE))
    bar_manager_move_item(&g_bar_manager, bar_item, parent_item, true);
  else if (token_equals(modifier, ARGUMENT_COMMON_VAL_AFTER))
    bar_manager_move_item(&g_bar_manager, bar_item, parent_item, false);
  bar_item_needs_update(bar_item);
  return false;
}

static bool handle_add(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token command  = get_token(&message);

  if (token_equals(command, COMMAND_ADD_EVENT)) {
    struct token event = get_token(&message);
    char* notification = *message ? token_to_string(get_token(&message)) : NULL;
    if (!custom_events_append(&g_bar_manager.custom_events,
                              token_to_string(event),
                              notification                  )) {
      respond(rsp, "[!] Add: Event limit reached, cannot add '%s'\n", event.text);
    }
    return false;
  }

  struct token name = get_token(&message);
  struct token position = get_token(&message);

  if (bar_manager_get_item_index_for_name(&g_bar_manager, name.text) >= 0) {
    respond(rsp, "[?] Add: Item '%s' already exists\n", name.text);
    return false;
  }
  struct bar_item* bar_item = bar_manager_create_item(&g_bar_manager);

  if (!bar_item_set_type(bar_item, command.text)) {
    respond(rsp, "[?] Add %s: Invalid type '%s', assuming 'item'\n",
                 name.text,
                 command.text                                           );
  }

  if (bar_item->type != BAR_COMPONENT_GROUP &&
      !bar_item_set_position(bar_item, position.text)) {
    respond(rsp, "[!] Add %s: Illegal position '%s'\n", name.text,
                                                        position.text);
    bar_manager_remove_item(&g_bar_manager, bar_item);
    return false;
  }

  if (!bar_item_set_name(bar_item, token_to_string(name))) {
    respond(rsp, "[!] Add: Illegal name '%s'\n", name.text);
    bar_manager_remove_item(&g_bar_manager, bar_item);
    return false;
  }

  if (token_equals(command, COMMAND_ADD_ITEM)) {
  } else if (command.length > 0) {
    if (bar_item->type == BAR_COMPONENT_GRAPH) {
      struct token width = get_token(&message);
      graph_setup(&bar_item->graph, token_to_uint32t(width));
    }
    else if (bar_item->type == BAR_COMPONENT_SLIDER) {
      struct token width = get_token(&message);
      slider_setup(&bar_item->slider, token_to_uint32t(width));
    }
    else if (bar_item->type == BAR_COMPONENT_ALIAS) {
      char* tmp_name = string_copy(name.text);
      struct key_value_pair key_value_pair = get_key_value_pair(tmp_name, ',');
      if (!key_value_pair.key || !key_value_pair.value)
        alias_setup(&bar_item->alias, token_to_string(name), NULL);
      else
        alias_setup(&bar_item->alias,
                    string_copy(key_value_pair.key),
                    string_copy(key_value_pair.value));

      free(tmp_name);
    }
    else if (bar_item->type == BAR_COMPONENT_GROUP) {
      struct token member = position;
      bool first = true;
      while (member.text && member.length > 0) {

        uint32_t count = 0;
        struct bar_item** bar_items = NULL;

        if (member.length > 1 && member.text[0] == REGEX_DELIMITER
            && member.text[member.length - 1] == REGEX_DELIMITER  ) {
          bar_items = get_bar_items_for_regex(member, rsp, &count);
        }
        else {
          int index = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                          member.text    );

          if (index >= 0) {
            bar_items = realloc(bar_items, sizeof(struct bar_item*));
            bar_items[0] = g_bar_manager.bar_items[index];
            count = 1;
          }
          else {
            respond(rsp, "[?] Add (Group) %s: Failed to add member '%s', item not found\n", bar_item->name, member.text);
          }
        }

        if (bar_items && count > 0) {
          for (uint32_t i = 0; i < count; i++) {
            if (first) {
              if (bar_items[i]->position == POSITION_POPUP
                  && bar_items[i]->parent                  ) {
                popup_add_item(&bar_items[i]->parent->popup, bar_item);
                bar_item->position = POSITION_POPUP;
              }
              first = false;
            }
            group_add_member(bar_item->group, bar_items[i]);
          }
          free(bar_items);
        } else if (first) {
          bar_manager_remove_item(&g_bar_manager, bar_item);
          return false;
        }
        member = get_token(&message);
      }
    }
  }

  // The token after the name of a bracket is its first member.
  if (bar_item->type != BAR_COMPONENT_GROUP
      && position.text[0] == POSITION_POPUP) {
    char* pair = string_copy(position.text);
    struct key_value_pair key_value_pair = get_key_value_pair(pair, '.');
    if (key_value_pair.key && key_value_pair.value) {
      int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                    key_value_pair.value);
      if (item_index_for_name < 0) {
        respond(rsp,
                "[!] Add (Popup) %s: Item '%s' is not a valid popup host\n",
                bar_item->name,
                key_value_pair.value);

        free(pair);
        bar_manager_remove_item(&g_bar_manager, bar_item);
        return false;
      }
      struct bar_item* target_item = g_bar_manager.bar_items[item_index_for_name];
      popup_add_item(&target_item->popup, bar_item);
    }
    free(pair);
  }

  bar_item_needs_update(bar_item);
  return false;
}

static bool bar_parse_property(FILE *rsp, char *message) {
  struct token command  = get_token(&message);
  bool needs_refresh = false;

  if (token_equals(command, PROPERTY_MARGIN)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_margin,
            &g_bar_manager,
            g_bar_manager.margin,
            token_to_int(token)    );

  } else if (token_equals(command, PROPERTY_YOFFSET)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_y_offset,
            &g_bar_manager,
            g_bar_manager.background.y_offset,
            token_to_int(token)      );

  } else if (token_equals(command, PROPERTY_BLUR_RADIUS)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_background_blur,
            &g_bar_manager,
            g_bar_manager.blur_radius,
            token_to_int(token)             );

  } else if (token_equals(command, PROPERTY_FONT_SMOOTHING)) {
    struct token state = get_token(&message);
    needs_refresh = bar_manager_set_font_smoothing(&g_bar_manager,
                                                   evaluate_boolean_state(state,
                                                                          g_bar_manager.font_smoothing));
  } else if (token_equals(command, PROPERTY_SHADOW)) {
    struct token state = get_token(&message);
    needs_refresh = bar_manager_set_shadow(&g_bar_manager,
                                           evaluate_boolean_state(state,
                                                                  g_bar_manager.shadow));
  } else if (token_equals(command, PROPERTY_NOTCH_WIDTH)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_notch_width,
            &g_bar_manager,
            g_bar_manager.notch_width,
            token_to_int(token)         );

  } else if (token_equals(command, PROPERTY_NOTCH_OFFSET)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_notch_offset,
            &g_bar_manager,
            g_bar_manager.notch_offset,
            token_to_int(token)         );
  } else if (token_equals(command, PROPERTY_NOTCH_DISPLAY_HEIGHT)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_notch_display_height,
            &g_bar_manager,
            g_bar_manager.notch_display_height,
            token_to_int(token)         );
  } else if (token_equals(command, PROPERTY_HIDDEN)) {
    struct token state = get_token(&message);
    uint32_t adid = 0;
    if (token_equals(state, "current")) {
      adid = display_active_display_adid();
      struct bar* bar = bar_manager_get_bar_by_adid(&g_bar_manager, adid);

      if (bar)
        needs_refresh = bar_manager_set_hidden(&g_bar_manager,
                                               adid,
                                               !bar->hidden   );
      else
        printf("No bar on display %u \n", adid);
    } else needs_refresh = bar_manager_set_hidden(&g_bar_manager,
                                                  adid,
                                                  evaluate_boolean_state(state,
                                                                         g_bar_manager.any_bar_hidden));
  } else if (token_equals(command, PROPERTY_TOPMOST)) {
    struct token token = get_token(&message);
    if (token_equals(token, ARGUMENT_WINDOW)) {
      needs_refresh = bar_manager_set_topmost(&g_bar_manager,
                                              TOPMOST_LEVEL_WINDOW,
                                              true                 );
    } else {
      needs_refresh = bar_manager_set_topmost(&g_bar_manager,
                                              TOPMOST_LEVEL_ALL,
                                              evaluate_boolean_state(token,
                                                                     g_bar_manager.topmost));
    }
  } else if (token_equals(command, PROPERTY_NATIVE_MENU_SWITCH)) {
    struct token token = get_token(&message);
    needs_refresh = bar_manager_set_native_menu_switch(
      &g_bar_manager,
      evaluate_boolean_state(token, g_bar_manager.native_menu_switch));
  } else if (token_equals(command, PROPERTY_STICKY)) {
    struct token token = get_token(&message);
    needs_refresh = bar_manager_set_sticky(&g_bar_manager,
                                           evaluate_boolean_state(token,
                                                                  g_bar_manager.sticky));
  } else if (token_equals(command, PROPERTY_DISPLAY)) {
    struct token display = get_token(&message);

    uint32_t display_pattern = 0;
    uint32_t count;
    char** list = token_split(display, ',', &count);
    if (list && count > 0) {
      for (uint32_t i = 0; i < count; i++) {
        if (strcmp(list[i], ARGUMENT_DISPLAY_ALL) == 0) {
          display_pattern = DISPLAY_ALL_PATTERN;
        } else if (strcmp(list[i], ARGUMENT_DISPLAY_MAIN) == 0) {
          display_pattern = DISPLAY_MAIN_PATTERN;
        }
        else {
          display_pattern |= mask_bit(strtoul(list[i], NULL, 0) - 1);
        }
      }
      free(list);
    }
    needs_refresh = bar_manager_set_displays(&g_bar_manager, display_pattern);
  } else if (token_equals(command, PROPERTY_POSITION)) {
    struct token position = get_token(&message);
    if (position.length > 0)
      needs_refresh = bar_manager_set_position(&g_bar_manager, position.text[0]);
  } else if (token_equals(command, PROPERTY_CLIP)) {
    respond(rsp, "[!] Bar: Invalid property 'clip'\n");
  } else if (token_equals(command, PROPERTY_HEIGHT)) {
    struct token token = get_token(&message);
    ANIMATE(bar_manager_set_bar_height,
            &g_bar_manager,
            g_bar_manager.background.bounds.size.height,
            token_to_int(token)                         );
  } else if (token_equals(command, PROPERTY_SHOW_IN_FULLSCREEN)) {
      struct token token = get_token(&message);

      needs_refresh = bar_manager_set_show_in_fullscreen(&g_bar_manager,
          evaluate_boolean_state(token, g_bar_manager.show_in_fullscreen));
  } else
    needs_refresh = background_parse_sub_domain(&g_bar_manager.background, rsp, command, message);

  return needs_refresh;
}

static char* reformat_batch_key_value_pair(struct token token) {
  struct key_value_pair key_value_pair = get_key_value_pair(token.text, '=');
  if (!key_value_pair.key) return NULL;
  char* rbr_msg = malloc((strlen(key_value_pair.key) + (key_value_pair.value
                                                        ? strlen(key_value_pair.value)
                                                        : 0)
                          + 3) * sizeof(char)                                         );

  pack_key_value_pair(rbr_msg, &key_value_pair);
  return rbr_msg;
}

static bool handle_query(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token token = get_token(&message);

  if (token_equals(token, COMMAND_QUERY_DEFAULT_ITEMS)) {
    print_all_menu_items(rsp);
  } else if (token_equals(token, COMMAND_QUERY_ITEM)) {
    struct token name  = get_token(&message);
    int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                  name.text      );
    if (item_index_for_name < 0) {
      respond(rsp, "[!] Query: Item '%s' not found\n", name.text);
      return false;
    }
    bar_item_serialize(g_bar_manager.bar_items[item_index_for_name], rsp);
  } else if (token_equals(token, COMMAND_QUERY_BAR)) {
    bar_manager_serialize(&g_bar_manager, rsp);
  } else if (token_equals(token, COMMAND_QUERY_DEFAULTS)) {
    bar_item_serialize(&g_bar_manager.default_item, rsp);
  } else if (token_equals(token, COMMAND_QUERY_EVENTS)) {
    custom_events_serialize(&g_bar_manager.custom_events, rsp);
  } else if (token_equals(token, COMMAND_QUERY_DISPLAYS)) {
    display_serialize(rsp);
  } else {
    struct token name = token;
    int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                  name.text      );
    if (item_index_for_name < 0) {
      respond(rsp, "[!] Query: Invalid query, or item '%s' not found \n", name.text);
      return false;
    }
    bar_item_serialize(g_bar_manager.bar_items[item_index_for_name], rsp);
  }
  return false;
}

static bool handle_remove(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token name = get_token(&message);
  uint32_t count = 0;
  struct bar_item** bar_items = NULL;

  if (name.length > 1 && name.text[0] == REGEX_DELIMITER
      && name.text[name.length - 1] == REGEX_DELIMITER  ) {
    bar_items = get_bar_items_for_regex(name, rsp, &count);
  }
  else {
    int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager,
                                                                  name.text      );
    if (item_index_for_name < 0) {
      respond(rsp, "[!] Remove: Item '%s' not found\n", name.text);
      return true;
    }
    bar_items = realloc(bar_items, sizeof(struct bar_item*));
    bar_items[0] = g_bar_manager.bar_items[item_index_for_name];
    count = 1;
  }
  if (!bar_items || count == 0) return true;

  for (uint32_t i = 0; i < count; i++) {
    bar_manager_remove_item(&g_bar_manager, bar_items[i]);
  }

  if (bar_items) free(bar_items);
  return true;
}

static bool handle_move(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token name = get_token(&message);
  struct token direction = get_token(&message);
  struct token reference = get_token(&message);

  int item_index = bar_manager_get_item_index_for_name(&g_bar_manager, name.text);
  int reference_item_index = bar_manager_get_item_index_for_name(&g_bar_manager, reference.text);
  if (item_index < 0 || reference_item_index < 0) {
      respond(rsp, "[!] Move: Item '%s' or '%s' not found\n", name.text, reference.text);
      return false;
  }

  bar_manager_move_item(&g_bar_manager,
                        g_bar_manager.bar_items[item_index],
                        g_bar_manager.bar_items[reference_item_index],
                        token_equals(direction, ARGUMENT_COMMON_VAL_BEFORE));

  bar_item_needs_update(g_bar_manager.bar_items[item_index]);
  return false;
}

static bool handle_order(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  // An array of length 0 is undefined, and a --reorder without items only
  // reports the names it cannot find.
  struct bar_item* ordering[max(g_bar_manager.bar_item_count, 1)];
  memset(ordering, 0, sizeof(ordering));

  uint32_t count = 0;
  struct token name = get_token(&message);
  while (name.text && name.length > 0) {
    int index = bar_manager_get_item_index_for_name(&g_bar_manager, name.text);
    if (index < 0) {
      respond(rsp, "[!] Order: Item '%s' not found\n", name.text);
      name = get_token(&message);
      continue;
    }

    // An item named twice keeps its first position; the list holds each
    // item once, so it cannot outgrow the item count.
    struct bar_item* bar_item = g_bar_manager.bar_items[index];
    bool listed = false;
    for (uint32_t i = 0; i < count; i++) {
      if (ordering[i] == bar_item) listed = true;
    }

    if (!listed) {
      ordering[count] = bar_item;
      count++;
    }

    name = get_token(&message);
  }

  bar_manager_sort(&g_bar_manager, ordering, count);
  bar_manager_refresh(&g_bar_manager, false);
  return false;
}

static bool handle_set(struct request* request, FILE* rsp) {
  struct token name = request->words[0];
  uint32_t count = 0;
  struct bar_item** bar_items = NULL;

  if (name.length > 1 && name.text[0] == REGEX_DELIMITER
      && name.text[name.length - 1] == REGEX_DELIMITER  ) {
    bar_items = get_bar_items_for_regex(name, rsp, &count);
  }
  else {
    int item_index_for_name = bar_manager_get_item_index_for_name(&g_bar_manager, name.text);
    if (item_index_for_name < 0) {
      respond(rsp, "[!] Set: Item not found '%s'\n", name.text);
    } else {
      bar_items = realloc(bar_items, sizeof(struct bar_item*));
      bar_items[0] = g_bar_manager.bar_items[item_index_for_name];
      count = 1;
    }
  }
  if (!bar_items) return false;

  char* message = request->arguments;
  struct token token = get_token(&message);
  while (token.text && token.length > 0) {
    for (uint32_t i = 0; i < count; i++) {
      struct token tmp = {string_copy(token.text), token.length};
      char* rbr_msg = reformat_batch_key_value_pair(tmp);
      free(tmp.text);
      if (!rbr_msg) {
        respond(rsp, "[!] Set (%s): Expected <key>=<value> pair, but got: '%s'\n", bar_items[i]->name, token.text);
        break;
      }
      bar_item_parse_set_message(bar_items[i], rbr_msg, rsp);
      free(rbr_msg);
    }
    token = get_token(&message);
  }
  free(bar_items);
  return false;
}

static bool handle_default(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token token = get_token(&message);
  while (token.text && token.length > 0) {
    char* rbr_msg = reformat_batch_key_value_pair(token);
    if (!rbr_msg) {
      respond(rsp, "[!] Set (default): Expected <key>=<value> pair, but got: '%s'\n", token.text);
      break;
    }
    bar_item_parse_set_message(&g_bar_manager.default_item, rbr_msg, rsp);
    free(rbr_msg);
    token = get_token(&message);
  }
  return false;
}

static bool handle_bar(struct request* request, FILE* rsp) {
  bool needs_refresh = false;
  char* message = request->arguments;
  struct token token = get_token(&message);
  while (token.text && token.length > 0) {
    char* rbr_msg = reformat_batch_key_value_pair(token);
    if (!rbr_msg) {
      respond(rsp, "[!] Bar: Expected <key>=<value> pair, but got: '%s'\n", token.text);
      break;
    }
    needs_refresh |= bar_parse_property(rsp, rbr_msg);
    free(rbr_msg);
    token = get_token(&message);
  }
  return needs_refresh;
}

static bool handle_animate(struct request* request, FILE* rsp) {
  g_bar_manager.animator.interp_function = request->words[0].text[0];
  g_bar_manager.animator.duration = token_to_uint32t(request->words[1]);
  return false;
}

static bool handle_update(struct request* request, FILE* rsp) {
  bar_manager_update(&g_bar_manager, true);
  return true;
}

static bool handle_exit(struct request* request, FILE* rsp) {
  bar_manager_destroy(&g_bar_manager);
  exit(0);
}

static bool handle_hotload(struct request* request, FILE* rsp) {
  hotload_set_state(evaluate_boolean_state(request->words[0], hotload_get_state()));
  return false;
}

static bool handle_add_font(struct request* request, FILE* rsp) {
  font_register(token_to_string(request->words[0]));
  return false;
}

static bool handle_reload(struct request* request, FILE* rsp) {
  char* message = request->arguments;
  struct token path = get_token(&message);
  if (path.length > 0 && !set_config_file_path(path.text)) {
    respond(rsp, "[?] Reload: Invalid config path '%s'\n", path.text);
    return false;
  }

  struct event event = { NULL, HOTLOAD };
  event_post(&event);
  return false;
}

static bool handle_unknown(struct request* request, FILE* rsp) {
  respond(rsp, "[!] Unknown domain '%s'\n", request->domain.text);
  return false;
}

// Applies a request to the bar. Returns whether the bar itself needs a refresh.
typedef bool request_handler(struct request* request, FILE* rsp);
static request_handler* const g_request_handlers[REQUEST_TYPE_COUNT] = {
  [REQUEST_UNKNOWN]   = handle_unknown,
  [REQUEST_SET]       = handle_set,
  [REQUEST_DEFAULT]   = handle_default,
  [REQUEST_ANIMATE]   = handle_animate,
  [REQUEST_BAR]       = handle_bar,
  [REQUEST_ADD]       = handle_add,
  [REQUEST_CLONE]     = handle_clone,
  [REQUEST_SUBSCRIBE] = handle_subscribe,
  [REQUEST_PUSH]      = handle_push,
  [REQUEST_UPDATE]    = handle_update,
  [REQUEST_TRIGGER]   = handle_trigger,
  [REQUEST_QUERY]     = handle_query,
  [REQUEST_REORDER]   = handle_order,
  [REQUEST_MOVE]      = handle_move,
  [REQUEST_REMOVE]    = handle_remove,
  [REQUEST_RENAME]    = handle_rename,
  [REQUEST_EXIT]      = handle_exit,
  [REQUEST_HOTLOAD]   = handle_hotload,
  [REQUEST_ADD_FONT]  = handle_add_font,
  [REQUEST_RELOAD]    = handle_reload,
};

void handle_message_mach(struct mach_buffer* buffer) {
  if (!buffer->message.descriptor.address) return;
  char* message = buffer->message.descriptor.address;
  char* response = NULL;
  size_t length = 0;
  FILE* rsp = open_memstream(&response, &length);
  if (!rsp) return;
  fprintf(rsp, "");

  g_bar_manager.animator.interp_function = '\0';
  g_bar_manager.animator.duration = 0;
  bar_manager_freeze(&g_bar_manager);
  bool bar_needs_refresh = false;
  struct request request;
  while (request_next(&message, &request)) {
    // These read the layout, which earlier messages may have changed.
    if (g_bar_manager.refresh_pending
        && (request.type == REQUEST_QUERY || request.type == REQUEST_ANIMATE)) {
      bar_manager_unfreeze(&g_bar_manager);
      bar_manager_refresh_pending(&g_bar_manager);
      bar_manager_freeze(&g_bar_manager);
    }

    bar_needs_refresh |= g_request_handlers[request.type](&request, rsp);
    request_destroy(&request);
  }

  if (bar_needs_refresh) {
    if (g_bar_manager.bar_needs_resize) bar_manager_resize(&g_bar_manager);

    g_bar_manager.bar_needs_update = true;
  }

  animator_lock(&g_bar_manager.animator);
  bar_manager_unfreeze(&g_bar_manager);
  g_bar_manager.refresh_pending = true;

  fclose(rsp);

  response[length] = '\0';
  mach_send_message(buffer->message.header.msgh_remote_port, response,
                                                             length + 1,
                                                             false      );
  if (response) free(response);
}

MACH_HANDLER(mach_message_handler) {
  struct event event = { message, MACH_MESSAGE };
  event_post(&event);
}

void mach_messages_drained(void) {
  struct event event = { NULL, MACH_DRAINED };
  event_post(&event);
}
