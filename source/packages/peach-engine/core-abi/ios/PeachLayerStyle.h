#import <QuartzCore/QuartzCore.h>
#include "include/core/SkImage.h"
#include "../../native/composite/layer_tree.h"
@class UIBezierPath;
@class PeachGPU;
struct peach_core;
@class PeachImage;
namespace peach_paint {
struct CssBackdropCache;
}
void PeachApplyLayerStyle(CALayer* layer, const peach_composite::LayerModel& model, CGFloat scale,
                          PeachImage* images, UIBezierPath* ancestorClip = nil, BOOL groupsBackdrop = NO,
                          CALayer* scrollClip = nil, const double* scrollBorder = nullptr);
void PeachSetIosProjectedPath(CALayer* host, CGPathRef path);
bool PeachUpdateLayerFill(CALayer* layer, const std::vector<double>& paint, CGFloat scale);
void PeachResetLayerStyle(CALayer* layer);
BOOL PeachApplyCssBackdrop(CALayer* layer, peach_core* core, int slot, CGRect screenPixels,
                           peach_paint::CssBackdropCache& cache);
BOOL PeachApplyCssForeground(CALayer* layer, peach_core* core, int slot, CGFloat scale, PeachGPU* gpu,
                             void (^retry)(void));
BOOL PeachHasCurrentCssForeground(CALayer* layer, peach_core* core, int slot, CGFloat scale, CGSize size);
void PeachCoverCssFilteredLayer(CALayer* layer, BOOL covered);
