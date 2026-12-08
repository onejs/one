#ifndef PEACH_CORE_LEAF_H_
#define PEACH_CORE_LEAF_H_
#include "../native/core/peach_core_text.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct peach_leaf_measurer {
  void* user;
  peach_status (*measure)(void* user, peach_node node, double width, peach_measure_mode width_mode,
      double height, peach_measure_mode height_mode, double* out_width, double* out_height);
  // the host can measure content-sized DOM textareas through its leaf measurer
  uint32_t measures_dom_text;
  // returns zero for text roots that are not backed by a native multiline input
  uint32_t (*measure_text_input)(void* user, peach_node node, double width,
      peach_measure_mode width_mode, double* out_height);
} peach_leaf_measurer;

// install before the surface has a root; runs synchronously on the core thread
peach_status peach_core_set_leaf_measurer(peach_core* core, const peach_leaf_measurer* measurer);
// native leaf or multiline input content changed; the next layout asks the host again
peach_status peach_leaf_invalidate(peach_core* core, peach_node node);

#ifdef __cplusplus
}
#endif
#endif
