#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <stdint.h>
#include <sys/types.h>

int workspace_display_notch_height(uint32_t did);
float workspace_get_scale(void);

CGImageRef workspace_icon_for_app(char* app);
char* workspace_copy_app_name_for_pid(pid_t pid);
