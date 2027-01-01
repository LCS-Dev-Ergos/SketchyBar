#pragma once
#include "platform/surface.h"

#define kCGSExposeFadeTagBit         (1ULL <<  1)
#define kCGSPreventsActivationTagBit (1ULL <<  16)

#define W_ABOVE  1
#define W_OUT    0
#define W_BELOW  -1

extern CFTypeRef g_transaction;

struct window_deferred_update;

struct window {
  struct window* parent;
  int order_mode;
  bool needs_move;
  bool needs_resize;
  bool shadow;

  uint32_t id;
  int32_t refc;
  struct window_deferred_update* deferred_update;

  CGRect frame;
  CGPoint origin;
  CGContextRef context;
  struct surface* surface;
};

// Whether new windows belong to a space of their own, which every space shows.
extern bool g_windows_sticky;

struct window* window_create(void);
void window_destroy(struct window* window);

void window_init(struct window* window);
void window_open(struct window* window, CGRect frame);
bool window_reopen(struct window* window);
void window_close(struct window* window);
void window_clear(struct window* window);
void window_flush(struct window* window);

void window_move(struct window* window, CGPoint point);
void window_set_frame(struct window* window, CGRect frame);
bool window_apply_frame(struct window* window, bool forced);
void window_send_to_space(struct window* window, uint64_t dsid);

void window_set_blur_radius(struct window* window, uint32_t blur_radius);
void window_disable_shadow(struct window* window);
void window_set_level(struct window* window, uint32_t level);
void window_order(struct window* window, struct window* parent, int mode);
void window_assign_mouse_tracking_area(struct window* window, CGRect rect);

CGImageRef window_capture(struct window* window, bool* disabled);

void windows_freeze(void);
void windows_unfreeze(void);
