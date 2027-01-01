#pragma once

#define array_count(a) (sizeof((a)) / sizeof(*(a)))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define clamp(x, l, u) (min(max(x, l), u))
