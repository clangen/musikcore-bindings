#import <AppKit/AppKit.h>

@class Browser;

@interface LibraryBar : NSStackView
- (instancetype)initWithTarget:(Browser *)browser buttons:(NSArray<NSButton *> *)buttons;
- (void)displayTabs:(NSArray<NSString *> *)labels selected:(NSInteger)selected;
@end
