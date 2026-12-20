#import <AppKit/AppKit.h>

@class Browser;

@interface LibraryBar : NSStackView
- (instancetype)initWithTarget:(Browser *)browser buttons:(NSArray<NSButton *> *)buttons;
- (void)displayTabs:(NSArray<NSString *> *)labels
     offlineReasons:(NSDictionary<NSNumber *, NSString *> *)reasons
           selected:(NSInteger)selected;
@end
