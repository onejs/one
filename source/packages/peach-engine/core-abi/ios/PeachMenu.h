#import "PeachContainer.h"
#include "../../native/core/containers/context_menu_record.h"
#include "../../native/core/containers/native_menu_record.h"

UIMenuOptions PeachMenuOptions(bool singleSelection, bool displayAsPalette, bool displayInline, bool destructive);
UIMenuElementAttributes PeachMenuAttributes(bool disabled, bool destructive, bool hidden, bool keepsMenuPresented);
UIMenuElementSize PeachMenuPreferredSize(uint8_t size);

// a record's UIMenu tree (menu_record.h). fire hears an action's path of child
// indexes and its identifier; image resolves each element's image. deferred
// children build when the menu first opens
typedef void (^PeachMenuFire)(NSArray<NSNumber*>* path, NSString* identifier);
typedef UIImage* (^PeachMenuImage)(const peach_container::BarImage& image);
UIMenuElement* PeachRecordMenuElement(const peach_container::MenuElement& element, NSArray<NSNumber*>* path,
                                      PeachMenuFire fire, PeachMenuImage image, BOOL deferChildren);

@interface PeachMenu : NSObject <PeachContainer>
@end

@interface PeachContextMenu : NSObject <PeachContainer, UIContextMenuInteractionDelegate>
+ (PeachContextMenu*)menuForView:(UIView*)view inTable:(UITableView*)table;
+ (PeachContextMenu*)menuForConfiguration:(UIContextMenuConfiguration*)configuration;
// whether holding `point` opens a context menu, which then takes the hold from the text there
+ (BOOL)opensFrom:(UIView*)hit in:(UIView*)view at:(CGPoint)point;
// a context menu opens from view or one of its ancestors
- (void)configureMenu:(const peach_container::ContextMenu&)spec emit:(PeachContainerEmit)emit;
- (void)attachToView:(UIView*)view table:(UITableView*)table;
- (UIContextMenuConfiguration*)tableConfigurationFrom:(UIView*)hit at:(CGPoint)point;
- (UITargetedPreview*)preview;
- (void)unmount;
+ (BOOL)hasSettlingPress;
- (void)settlePress;
@end

@interface PeachPresentation : NSObject
- (instancetype)initWithRoot:(UIView*)root;
- (void)share:(NSDictionary*)options emit:(void (^)(NSDictionary*))emit;
- (void)actionSheet:(NSDictionary*)options emit:(void (^)(NSDictionary*))emit;
- (void)dismissActionSheet;
@end
