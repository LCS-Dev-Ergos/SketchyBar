#pragma once
#include "base/env_vars.h"
#include <stdbool.h>

void mouse_begin(void);
char* get_type_description(uint32_t type, uint32_t mouse_button_code);
char* get_modifier_description(uint32_t modifier);
void mouse_scroll_env_vars(struct env_vars* env_vars, int delta, uint32_t modifier, bool continuous);
