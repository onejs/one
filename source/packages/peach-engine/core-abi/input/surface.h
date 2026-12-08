#ifndef PEACH_CORE_INPUT_SURFACE_H_
#define PEACH_CORE_INPUT_SURFACE_H_

// reads G lines from stdin and prints each event's offset; nonzero on failure
int peach_input_surface_replay();
// reads gesture-parity.ts's scenario lines from stdin and prints each
// scenario's gesture events through the core abi; nonzero on failure
int peach_input_gesture_replay();

#endif
