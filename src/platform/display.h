#pragma once
#include "base/helpers.h"

uint32_t display_main_display_id(void);
uint32_t display_active_display_id(void);
uint32_t display_active_display_adid(void);
uint32_t display_arrangement_display_id(int arrangement);
bool display_menu_bar_visible(void);
CGRect display_menu_bar_rect(uint32_t did);
uint32_t display_active_display_count(void);
uint32_t* display_active_display_list(uint32_t* count);

CFStringRef display_copy_uuid(uint32_t did);
CGRect display_bounds(uint32_t did);
uint64_t display_space_id(uint32_t did);
int display_arrangement(uint32_t did);

// The place of a display in the answer of SLSCopyManagedDisplays, counted from
// 1, or 0.
int display_index_in(CFArrayRef displays, CFStringRef uuid);

void display_serialize(FILE* rsp);
