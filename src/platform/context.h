#pragma once
#include <CoreGraphics/CoreGraphics.h>

extern bool g_font_smoothing;

CGContextRef context_create(CGSize size, CGFloat scale);
