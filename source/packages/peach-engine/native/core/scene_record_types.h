#ifndef PEACH_CORE_SCENE_RECORD_TYPES_H_
#define PEACH_CORE_SCENE_RECORD_TYPES_H_

#include <stdint.h>

typedef enum peach_scene_record_op {
  PEACH_SCENE_NODE = 0,
  PEACH_SCENE_CHILDREN = 1,
  PEACH_SCENE_FRAME = 2,
  PEACH_SCENE_STYLE = 3,
  PEACH_SCENE_TEXT = 4,
  PEACH_SCENE_RELEASE = 5,
  PEACH_SCENE_SCROLL = 6,
  PEACH_SCENE_IMAGE = 8,
  PEACH_SCENE_TEXT_PAINT = 9,
  PEACH_SCENE_PAINT_STATE = 10,
  PEACH_SCENE_PAINT_PROPS = 11,
  PEACH_SCENE_LANES = 12,
  PEACH_SCENE_PAINT_STYLE = 13,
  PEACH_SCENE_GLASS_PROGRAM = 14,
  PEACH_SCENE_SCROLL_PAINT = 15,
  PEACH_SCENE_SVG_PICTURE = 16,
  PEACH_SCENE_BACKDROP_GROUP = 17,
  PEACH_SCENE_CARET = 18,
  PEACH_SCENE_GLASS_CONTENT = 19,
  PEACH_SCENE_STACKING = 20,
  PEACH_SCENE_HIT = 21,
  PEACH_SCENE_SCROLL_POSITION = 22,
  PEACH_SCENE_GUEST_VIEW = 23,
  PEACH_SCENE_CENTERED = 24,
  PEACH_SCENE_LAYOUT_PLACEMENT = 25,
  PEACH_SCENE_SHARED_LAYOUT = 26,
  PEACH_SCENE_ONE_TRANSFORM = 27,
  PEACH_SCENE_CSS_PAINT_PARENT = 28,
  PEACH_SCENE_FLEX_TRANSFORM = 29,
  PEACH_SCENE_GLASS_GLOW = 30,
  PEACH_SCENE_FOREGROUND_MIX = 31,
  PEACH_SCENE_ANIM_STYLE_BATCH = 32,
  // a node entering, moving, exiting or sharing layout (peach_scene_layout_transition_record)
  PEACH_SCENE_LAYOUT_TRANSITION = 34,
  // a layout animation configuration a transition names, on the batch root
  PEACH_SCENE_LAYOUT_ANIMATION_CONFIG = 35,
  // an animated graph presenting on a node, begun, updated or ended
  PEACH_SCENE_GRAPH_PRESENTATION = 36,
  // a lottie leaf's playback intent, one record per intent in issue order
  PEACH_SCENE_MEDIA_INTENT = 37,
  PEACH_SCENE_CONTROLLER_LAYOUT = 38,
  PEACH_SCENE_BACKGROUND_IMAGES = 39,
  PEACH_SCENE_TEXT_FADE = 40,
  PEACH_SCENE_LIST_ROW_PRESENTATION = 41,
  PEACH_SCENE_LAYER_SHADER = 42,
  PEACH_SCENE_EDIT_MENU = 43,
  PEACH_SCENE_CONTROLLER_ACCESSIBILITY = 44,
  PEACH_SCENE_HOST_METADATA = 45,
  // the accessibility record a One element committed, in One's own wire form
  PEACH_SCENE_ONE_ACCESSIBILITY = 46,
} peach_scene_record_op;

typedef struct peach_scene_flex_transform_record {
  double pose[4];
} peach_scene_flex_transform_record;

typedef struct peach_scene_glass_glow_record {
  double opacity, littleOpacity, scale, x, y, cornerRadius;
} peach_scene_glass_glow_record;

// a positioned css box's paint host and containing block, as node handles, and
// its zero-stacking reasons. an empty record clears them.
typedef struct peach_scene_css_paint_parent_record {
  uint64_t host, containing;
  uint32_t zeroStacking, reserved;
} peach_scene_css_paint_parent_record;

typedef struct peach_scene_centered_record {
  uint64_t leading, trailing;
  double margin, width, gap;
} peach_scene_centered_record;

// a layer shader record: header followed by wgslBytes utf-8 and uniformBytes
// float uniforms. flags: bit 0 = animated, bit 1 = effectActive. empty clears.
typedef struct peach_scene_layer_shader_record {
  uint64_t contentNode;
  uint32_t sampling, flags, wgslBytes, uniformBytes;
} peach_scene_layer_shader_record;

typedef struct peach_scene_shared_layout_record {
  uint32_t slotPlusOne;
  int32_t textRevision;
} peach_scene_shared_layout_record;

typedef struct peach_scene_guest_view_record {
  uint32_t propsBytes, styleBytes;
} peach_scene_guest_view_record;

// a layout hook's placed edges: left, right, top, width and height, one mask
// bit each. an empty record clears the placement.
typedef struct peach_scene_layout_placement_record {
  double values[5];
  uint32_t mask, reserved;
} peach_scene_layout_placement_record;

enum {
  PEACH_SCROLL_INDICATOR_HORIZONTAL = 1,
  PEACH_SCROLL_INDICATOR_WHITE = 2,
  PEACH_SCROLL_INDICATOR_RTL = 4,
  PEACH_SCROLL_FADING_HORIZONTAL = 8,
};

typedef struct peach_scene_scroll_position_record {
  // slotBase: the worklet slots the compositor reads the offset from, 0 for none
  double x, y, displacementY, shiftX, shiftY, slotBase;
} peach_scene_scroll_position_record;

typedef struct peach_scene_scroll_paint_record {
  double pos, length, alpha, thickness, margin, radius, fadingLength;
  uint32_t flags, fadingEdges;
} peach_scene_scroll_paint_record;

enum {
  PEACH_SCENE_PICTURE_TEXT = 1,
  PEACH_SCENE_PICTURE_ENCODED_IMAGES = 2,
  // its images are shared scene rasters the receiving scene resolves
  PEACH_SCENE_PICTURE_SHARED_IMAGES = 4,
};

typedef struct peach_scene_svg_picture_record {
  double dpr;
  uint32_t bytes, drawnNodes, flags, contentsOnly;
} peach_scene_svg_picture_record;

typedef struct peach_scene_glass_content_record {
  double extent[4];
  uint32_t mode, bytes;
} peach_scene_glass_content_record;

enum {
  PEACH_LAYOUT_TRANSITION_ENTER = 1,
  PEACH_LAYOUT_TRANSITION_LAYOUT = 2,
  // the node stays in the scene, detached from layout, until its exit ends; the
  // producer releases it then
  PEACH_LAYOUT_TRANSITION_EXIT = 3,
  PEACH_LAYOUT_TRANSITION_SHARED = 4,
  // set beside the phase when startMs counts from the moment the record was sent, for a reader
  // on another frame clock
  PEACH_LAYOUT_TRANSITION_SAMPLED = 0x100,
};
// rects are x, y, width and height in the surface; partner names the other
// node of a shared transition, else 0
typedef struct peach_scene_layout_transition_record {
  uint32_t phase, configId;
  double from[4], to[4];
  double startMs;
  uint64_t partner;
} peach_scene_layout_transition_record;
// a layout animation is a set of tracks, each animating one property of a
// node through one phase (PEACH_LAYOUT_TRANSITION_ENTER, _LAYOUT or _EXIT) the
// way react native LayoutAnimation's phases compute them. the reader samples
// tracks.
enum {
  PEACH_LAYOUT_ANIMATION_PROPERTY_OPACITY = 1,
  PEACH_LAYOUT_ANIMATION_PROPERTY_SCALE_X = 2,
  PEACH_LAYOUT_ANIMATION_PROPERTY_SCALE_Y = 3,
  PEACH_LAYOUT_ANIMATION_PROPERTY_SCALE = 4,
  PEACH_LAYOUT_ANIMATION_PROPERTY_TRANSLATE_X = 5,
  PEACH_LAYOUT_ANIMATION_PROPERTY_TRANSLATE_Y = 6,
  // radians
  PEACH_LAYOUT_ANIMATION_PROPERTY_ROTATE = 7,
  PEACH_LAYOUT_ANIMATION_PROPERTY_ORIGIN_X = 8,
  PEACH_LAYOUT_ANIMATION_PROPERTY_ORIGIN_Y = 9,
  PEACH_LAYOUT_ANIMATION_PROPERTY_WIDTH = 10,
  PEACH_LAYOUT_ANIMATION_PROPERTY_HEIGHT = 11,
  // the node's frame from the transition's from rect to its to rect; from and
  // to are progress, 0 to 1
  PEACH_LAYOUT_ANIMATION_PROPERTY_FRAME = 12,
};
enum {
  // duration with a cubic bezier easing
  PEACH_LAYOUT_ANIMATION_TRACK_TIMING = 1,
  // a physical spring: damping, stiffness, mass, overshootClamping,
  // restDisplacement and restSpeed; duration is its resolved settle time
  PEACH_LAYOUT_ANIMATION_TRACK_SPRING = 2,
  // react native LayoutAnimation's spring over duration: damping is its
  // springDamping and initialVelocity its initialVelocity
  PEACH_LAYOUT_ANIMATION_TRACK_DURATION_SPRING = 3,
};
// easing is x1, y1, x2, y2; linear is 0, 0, 1, 1. keyframeCount keyframes from
// keyframeFirst in the record's keyframe list replace from and to
typedef struct peach_scene_layout_animation_track {
  uint32_t phase, property, kind, overshootClamping;
  double from, to, delay, duration;
  double easing[4];
  double damping, stiffness, mass, restDisplacement, restSpeed, initialVelocity;
  uint32_t keyframeFirst, keyframeCount;
} peach_scene_layout_animation_track;
// offset is 0 to 1 of the track's duration; easing runs from the previous keyframe
typedef struct peach_scene_layout_animation_keyframe {
  double offset, value;
  double easing[4];
} peach_scene_layout_animation_keyframe;
// trackCount tracks follow the record, then keyframeCount keyframes
typedef struct peach_scene_layout_animation_config_record {
  uint32_t configId, trackCount, keyframeCount, reserved;
} peach_scene_layout_animation_config_record;
enum {
  PEACH_GRAPH_PRESENTATION_ACTIVE = 1,
  PEACH_GRAPH_PRESENTATION_ENDED = 2,
};
// the node's presentation template follows the record: templateBytes of
// float64 words (graph_presentation.h), padded to eight bytes. the compositor
// plays it on its frame clock; other realms only accept the record. an ended
// record carries no template
typedef struct peach_scene_graph_presentation_record {
  uint32_t state, templateBytes, reserved[2];
} peach_scene_graph_presentation_record;
enum {
  PEACH_LOTTIE_PLAY = 1,
  PEACH_LOTTIE_PAUSE = 2,
  PEACH_LOTTIE_RESUME = 3,
  PEACH_LOTTIE_RESET = 4,
  PEACH_LOTTIE_SEEK_FRAME = 5,
  PEACH_LOTTIE_SEGMENT = 6,
  PEACH_LOTTIE_SPEED = 7,
  PEACH_LOTTIE_LOOP = 8,
  PEACH_LOTTIE_PLAY_MODE = 9,
  PEACH_LOTTIE_METRICS = 10,
  PEACH_LOTTIE_FREEZE = 11,
  PEACH_LOTTIE_UNFREEZE = 12,
  PEACH_LOTTIE_MARKER = 13,
  PEACH_LOTTIE_ANIMATION = 14,
  PEACH_LOTTIE_RESIZE = 15,
};
// which optional fields an intent carries
enum {
  PEACH_LOTTIE_HAS_START = 1u << 0,
  PEACH_LOTTIE_HAS_END = 1u << 1,
  PEACH_LOTTIE_HAS_FRAME = 1u << 2,
  PEACH_LOTTIE_HAS_SPEED = 1u << 3,
  PEACH_LOTTIE_HAS_LOOP = 1u << 4,
  PEACH_LOTTIE_HAS_MODE = 1u << 5,
  PEACH_LOTTIE_HAS_NAME = 1u << 6,
  PEACH_LOTTIE_HAS_SIZE = 1u << 7,
};
// frames, never milliseconds. sourceGen names the decode it was issued
// against and intentSeq rises per node; the presenter drops a stale or
// replayed intent. a marker name follows as nameBytes of utf-8, padded to
// eight bytes
typedef struct peach_scene_media_intent_record {
  uint32_t kind, sourceGen, intentSeq, present;
  double startFrame, endFrame, frame, speed, width, height;
  uint32_t loop, mode, nameBytes, reserved;
} peach_scene_media_intent_record;
#endif
