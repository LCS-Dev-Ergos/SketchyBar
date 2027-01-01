#pragma once

#include <regex.h>
#include "render/alias.h"
#include "render/background.h"
#include "core/bar_item.h"
#include "core/bar_manager.h"
#include "platform/display.h"
#include "core/group.h"
#include "render/slider.h"
#include "ipc/mach.h"
#include "events/event.h"
#include "base/helpers.h"
#include "base/defines.h"


MACH_HANDLER(mach_message_handler);
void handle_message_mach(struct mach_buffer* buffer);
void mach_messages_drained(void);
