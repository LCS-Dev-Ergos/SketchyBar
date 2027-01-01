#pragma once
#include "render/image.h"

struct background {
  bool enabled;
  float clip;
  bool overrides_height;

  int padding_left;
  int padding_right;
  int x_offset;
  int y_offset;
  uint32_t border_width;
  uint32_t corner_radius;

  CGRect bounds;
  struct image image;
  struct shadow shadow;
  struct color color;
  struct color border_color;

  struct background** clips;
  uint32_t num_clips;
};

struct surface;

// Backgrounds that cut their shape out of the bar. Once one is used, the bar
// looks for them; after a change it is drawn again at the next refresh.
struct clipping {
  bool used;
  bool changed;
};

extern struct clipping g_clipping;

void background_init(struct background* background);
void background_calculate_bounds(struct background* background, uint32_t x, uint32_t y, uint32_t width, uint32_t height);

bool background_set_enabled(struct background* background, bool enabled);
bool background_set_color(struct background* background, uint32_t color);
bool background_set_height(struct background* background, uint32_t height);
bool background_set_padding_left(struct background* background, int pad);
bool background_set_padding_left_animated(void* object, int value);
bool background_set_padding_right(struct background* background, int pad);
bool background_set_padding_right_animated(void* object, int value);

void background_draw(struct background* background, CGContextRef context);

struct background* background_get_clip(struct background* background, uint32_t adid);
void background_clip_bar(struct background* background, int offset, uint32_t adid, struct surface* surface);
bool background_clip_needs_update(struct background* background, uint32_t adid);
bool background_clips_bar(struct background* background);

void background_clear_pointers(struct background* background);
void background_destroy(struct background* background);

void background_serialize(struct background* background, char* indent, FILE* rsp, bool detailed);
bool background_parse_sub_domain(struct background* background, FILE* rsp, struct token property, char* message);
