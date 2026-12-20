#import <AppKit/AppKit.h>

#include <vector>

@class Browser;

struct LibraryTab {
    NSString *identifier;
    NSString *title;
    NSString *offlineReason = nil;
};

@interface LibraryBar : NSStackView
- (instancetype)initWithTarget:(Browser *)browser buttons:(NSArray<NSButton *> *)buttons;
- (void)displayTabs:(const std::vector<LibraryTab> &)items selected:(NSInteger)selected;
@end
