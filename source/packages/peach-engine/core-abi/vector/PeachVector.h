#pragma once
#import <QuartzCore/QuartzCore.h>
#include "../peach_core_vector.h"

void peachVectorDraw(CGContextRef context, const double* words, size_t count, CGSize size);
void peachVectorShow(CALayer* parent, peach_core* core, peach_node node, CGSize size, CGFloat scale);
