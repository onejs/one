#pragma once

#include "../core/peach_core.h"

extern "C" {

struct YogaPassInput {
  double width, height, surfaceWidth, surfaceHeight, scale, font;
  double direction, flags, textFlags, fontManager;
};

void peach_layout_set_frame_text(int surface, double fontManager, double flags);
YogaPassInput* peach_yoga_pass_input();
int peach_yoga_compute(peach_node root, int mode);

}

namespace peach_layout {

enum YogaPassMode { kLayoutPass, kFrameRoot, kReuseClean };
bool layoutPassActive();

struct YogaPassAdmission {
  uint64_t fonts;
  uint64_t typography;
  double measurements;
  double direction, flags, textFlags, fontManager;
  bool operator==(const YogaPassAdmission&) const = default;
};

bool canReuseYogaPass(peach_node root, const YogaPassInput&, const YogaPassAdmission&);
void rememberYogaPass(peach_node root, const YogaPassAdmission&);
int runLayoutPass(peach_node root, const YogaPassInput& input, int mode = kLayoutPass);

}
