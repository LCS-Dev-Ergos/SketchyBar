#pragma once
#include <CoreVideo/CoreVideo.h>
#include "base/helpers.h"

extern struct bar_manager g_bar_manager;

static inline int float_to_bits(float value) {
  int bits;
  memcpy(&bits, &value, sizeof(bits));
  return bits;
}

static inline float float_from_bits(int bits) {
  float value;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

// The animator calls every setter through one function type. Each setter that
// ANIMATE names needs one of these adapters, which also identifies its
// animations: a setter used in several files needs an adapter that is not
// static.
#define ANIMATED(f, object_type, value_type) \
  static bool f##_animated(void* object, int value) { \
    return f((object_type*)object, (value_type)value); \
  }

#define ANIMATED_FLOAT(f, object_type) \
  static bool f##_animated(void* object, int value) { \
    return f((object_type*)object, float_from_bits(value)); \
  }

#define ANIMATE(f, o, p, t) \
{\
  if (g_bar_manager.animator.duration > 0) { \
    animator_cancel_locked(&g_bar_manager.animator, (void*)o, f##_animated); \
    struct animation* animation = animation_create(); \
    animation_setup(animation, \
                    (void*)o, \
                    f##_animated, \
                    p, \
                    t, \
                    g_bar_manager.animator.duration, \
                    g_bar_manager.animator.interp_function ); \
    animator_add(&g_bar_manager.animator, animation); \
  } else { \
    needs_refresh = animator_cancel(&g_bar_manager.animator, (void*)o, f##_animated); \
    needs_refresh |= f(o, t); \
  } \
}

#define ANIMATE_FLOAT(f, o, p, t) \
{\
  if (g_bar_manager.animator.duration > 0) { \
    animator_cancel_locked(&g_bar_manager.animator, (void*)o, f##_animated); \
    struct animation* animation = animation_create(); \
    float initial_value = p; \
    float final_value = t; \
    animation_setup(animation, \
                    (void*)o, \
                    f##_animated, \
                    float_to_bits(initial_value), \
                    float_to_bits(final_value), \
                    g_bar_manager.animator.duration, \
                    g_bar_manager.animator.interp_function ); \
    animation->as_float = true; \
    animator_add(&g_bar_manager.animator, animation); \
  } else { \
    needs_refresh = animator_cancel(&g_bar_manager.animator, (void*)o, f##_animated); \
    needs_refresh |= f(o, t); \
  } \
}

#define ANIMATE_BYTES(f, o, p, t) \
{\
  if (g_bar_manager.animator.duration > 0) { \
    animator_cancel_locked(&g_bar_manager.animator, (void*)o, f##_animated); \
    struct animation* animation = animation_create(); \
    animation_setup(animation, \
                    (void*)o, \
                    f##_animated, \
                    p, \
                    t, \
                    g_bar_manager.animator.duration, \
                    g_bar_manager.animator.interp_function ); \
    animation->separate_bytes = true; \
    animator_add(&g_bar_manager.animator, animation); \
  } else { \
    needs_refresh = animator_cancel(&g_bar_manager.animator, (void*)o, f##_animated); \
    needs_refresh |= f(o, t); \
  } \
}

#define ANIMATOR_FUNCTION(name) bool name(void* target, int value);
typedef ANIMATOR_FUNCTION(animator_function);

#define ANIMATION_FUNCTION(name) double name(double x);
typedef ANIMATION_FUNCTION(animation_function);

#define INTERP_FUNCTION_LINEAR    'l'
#define INTERP_FUNCTION_QUADRATIC 'q'
#define INTERP_FUNCTION_SIN       's'
#define INTERP_FUNCTION_TANH      't'
#define INTERP_FUNCTION_CIRC      'c'
#define INTERP_FUNCTION_BOUNCE    'b'
#define INTERP_FUNCTION_EXP       'e'
#define INTERP_FUNCTION_OVERSHOOT 'o'


struct animation {
  bool separate_bytes;
  bool as_float;
  bool locked;
  bool finished;
  bool waiting;

  uint64_t initial_time;
  double duration;

  int initial_value;
  int final_value;
  animation_function* interp_function;

  void* target;
  animator_function* update_function;

  struct animation* next;
  struct animation* previous;
};

struct animation* animation_create(void);
void animation_setup(struct animation* animation, void* target, animator_function* update_function, int initial_value, int final_value, uint32_t duration, char interp_function);

struct animator {
  CVDisplayLinkRef display_link;

  double clock;
  uint32_t interp_function;
  uint32_t duration;
  struct animation** animations;
  uint32_t animation_count;
};

void animator_init(struct animator* animator);
void animator_add(struct animator* animator, struct animation* animation);
void animator_cancel_within(struct animator* animator, void* start, size_t size);

bool animator_cancel(struct animator* animator, void* target, animator_function* function);
void animator_cancel_locked(struct animator* animator, void* target, animator_function* function);

bool animator_update(struct animator* animator, uint64_t time);
void animator_lock(struct animator* animator);
void animator_destroy(struct animator* animator);

void animator_renew_display_link(struct animator* animator);
void animator_destroy_display_link(struct animator* animator);
