#pragma once

namespace peach_glass_author {

struct FrameInput {
    double epoch = 0;
    double canvas = 0;
    double surface = 0;
    double dpr = 1;
    double damage = 0;
    double realize = 0;
};
inline FrameInput frameInput;

struct FrameInputScope {
    FrameInput previous = frameInput;
    ~FrameInputScope() { frameInput = previous; }
};

}
