#import "PeachViewPool.h"
#include "../../native/core/peach_core_text.h"
#include "../peach_core_mount.h"
#include <span>
namespace peach_text { struct WordFadeSpan; }
#include <vector>

// posted on main when a font family finishes loading, before its load settles
extern NSNotificationName const PeachFontFamilyLoaded;
namespace peach_vector { struct VectorText; class GlyphOutline; }
NSTextAlignment PeachTextAlignment(uint32_t align);
void PeachTextOutline(const peach_vector::VectorText&, peach_vector::GlyphOutline&);

// one paragraph laid out by TextKit in a container of one size
@interface PeachTextLayout : NSObject
@property(nonatomic, readonly) CGSize size;
@end

@class PeachParagraphView;
@class PeachPassiveParagraphLayer;

@interface PeachTextLinkView : UITextView
@end

// the core's text shaper on iOS: React Native's RCTTextLayoutManager over the
// core's attributed records, and the font each descriptor resolves to
@interface PeachText : NSObject
- (instancetype)initWithCore:(peach_core*)core;
// the record laid out at its content size, reusing the measured layout when
// it is the same
- (PeachTextLayout*)layout:(const peach_text_record*)record size:(CGSize)size;
- (void)queueParagraph:(PeachParagraphView*)view record:(const peach_text_record*)record;
- (BOOL)showLinksInParagraph:(PeachParagraphView*)view record:(const peach_text_record*)record;
- (void)queuePassiveParagraph:(PeachPassiveParagraphLayer*)layer node:(const peach_mount_node*)node
                       record:(const peach_text_record*)record core:(peach_core*)core scale:(CGFloat)scale
                     tintColor:(UIColor*)tintColor lifetime:(id)lifetime;
- (void)flushParagraphs;
- (BOOL)prepareParagraphRastersForRow:(peach_node)row nodes:(std::span<const peach_node>)nodes;
- (BOOL)rasterPreparedParagraphsForRow:(peach_node)row deadline:(CFTimeInterval)deadline;
- (void)publishPreparedParagraphRastersForRow:(peach_node)row;
- (void)discardPreparedParagraphRastersForRow:(peach_node)row;
// the attributes a run resolves to, as RCTNSTextAttributesFromTextAttributes builds them;
// TextInput takes its default text attributes from here
- (NSDictionary<NSAttributedStringKey, id>*)attributes:(const peach_text_run*)run
                                             paragraph:(const peach_paragraph_props*)paragraph;
- (void)prepareMeasurements:(const std::vector<const peach_text_record*>&)records width:(double)width;
- (void)forget:(peach_node)node;
@end

void PeachTextSetBodyScale(peach_core* core, CGFloat scale);
void PeachDiscardTextRasters(CALayer* layer);
BOOL PeachTextHasLinks(peach_core* core, const peach_text_record* record);

@interface PeachParagraphView : PeachBoxView
@property(nonatomic, strong) PeachTextLayout* layout;
@property(nonatomic) UIEdgeInsets contentInsets;
// ParagraphProps accessible; NO exposes no accessibility elements
@property(nonatomic) BOOL accessible;
@property(nonatomic, copy) NSString* paragraphAccessibilityIdentifier;
// react native's <Text selectable>: a long press shows Copy for the whole paragraph. text that
// selects a range has no view of its own for it (PeachTextSelection)
@property(nonatomic, getter=isSelectable) BOOL selectable;
@property(nonatomic, readonly, getter=isFading) BOOL fading;
- (void)mountInkSeparately:(BOOL)separate;
- (BOOL)showInlineText:(const peach_mount_node*)node core:(peach_core*)core decorated:(BOOL)decorated text:(PeachText*)text;
- (void)showDocumentSelection:(peach_node)node core:(peach_core*)core;
- (CALayer*)inlineInkMask:(uint64_t*)revision;
- (void)setInlineInkColor:(UIColor*)color;
- (void)suppressInlineInk:(BOOL)suppressed;
- (void)applyFades:(std::span<const peach_text::WordFadeSpan>)fades;
@end

// a selectable paragraph's long press; once a range press (selectsRange) begins the core's pointers
// for its touch are cancelled, as for a focused text input's gestures
@interface PeachTextSelectionPress : UILongPressGestureRecognizer
@property(nonatomic, readonly) BOOL selectsRange;
@end

@interface PeachPassiveParagraphLayer : CALayer
@property(nonatomic, readonly) BOOL hasRasterLayout;
@property(nonatomic, readonly) BOOL hasInk;
- (BOOL)retintInlineInk:(peach_node)node core:(peach_core*)core scale:(CGFloat)scale;
- (UIAccessibilityElement*)accessibilityElementInView:(UIView*)view;
- (UIAccessibilityElement*)accessibilityElementInView:(UIView*)view
                                       ancestorHidden:(BOOL)ancestorHidden
                                        ancestorClips:(const CGRect*)clips
                                            clipCount:(size_t)clipCount;
@end
