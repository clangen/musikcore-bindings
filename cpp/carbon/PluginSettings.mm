#import "Browser.h"
#include <cmath>

@interface PluginSettingsView : NSStackView {
    api::Context *context;
    std::vector<api::PluginInfo> plugins;
    std::vector<api::SettingField> fields;
    NSPopUpButton *picker;
    NSButton *enabled;
    NSScrollView *scroll;
    NSLayoutConstraint *scrollHeight;
    NSGridView *grid;
    NSTextField *feedback;
}
- (instancetype)initWithContext:(api::Context &)runtime;
@end

static constexpr CGFloat formWidth = 540;
static constexpr CGFloat maxFormHeight = 260;

static NSString *settingTitle(const std::string &key) {
    static NSDictionary *spellings = @{
        @"http" : @"HTTP",
        @"websocket" : @"WebSocket",
        @"ipv6" : @"IPv6",
        @"m3u" : @"M3U",
        @"secs" : @"(seconds)"
    };
    NSMutableArray *words = [NSMutableArray array];
    for (NSString *word in [Text(key) componentsSeparatedByString:@"_"]) {
        [words addObject:spellings[word] ?: (words.count ? word : word.capitalizedString)];
    }
    return [words componentsJoinedByString:@" "];
}

/* allow unfinished numbers during editing. Set and Return validate the complete value and range. */
@interface PluginNumberFormatter : NSFormatter
@property(nonatomic) BOOL negative;
@property(nonatomic) BOOL fractional;
@end

@implementation PluginNumberFormatter
- (NSString *)stringForObjectValue:(id)value {
    return [value description];
}
- (BOOL)getObjectValue:(id *)value forString:(NSString *)text errorDescription:(NSString **)error {
    if (value) {
        *value = text;
    }
    return YES;
}
- (BOOL)isPartialStringValid:(NSString *)text
            newEditingString:(NSString **)replacement
            errorDescription:(NSString **)error {
    bool point = false;
    for (NSUInteger i = 0; i < text.length; ++i) {
        unichar c = [text characterAtIndex:i];
        if (c == '-' && i == 0 && self.negative) {
            continue;
        }
        if (c == '.' && self.fractional && !point) {
            point = true;
        } else if (c < '0' || c > '9') {
            return NO;
        }
    }
    return YES;
}
@end

static void displayValue(NSControl *editor, const api::SettingField &field) {
    if (auto flag = std::get_if<bool>(&field.value)) {
        ((NSButton *)editor).state = *flag ? NSControlStateValueOn : NSControlStateValueOff;
    } else if (auto integer = std::get_if<int32_t>(&field.value)) {
        editor.stringValue = Text(std::to_string(*integer));
    } else if (auto number = std::get_if<double>(&field.value)) {
        editor.stringValue = [NSString stringWithFormat:@"%.*f", std::clamp(field.precision, 0, 15), *number];
    } else {
        NSString *text = Text(std::get<std::string>(field.value));
        if (field.choices.empty()) {
            editor.stringValue = text;
        } else {
            [(NSPopUpButton *)editor selectItemAtIndex:[(NSPopUpButton *)editor indexOfItemWithTitle:text]];
        }
    }
}

static std::optional<api::SettingValue> readValue(NSControl *editor, const api::SettingField &field) {
    if (std::holds_alternative<bool>(field.value)) {
        return ((NSButton *)editor).state == NSControlStateValueOn;
    }
    if (!field.choices.empty()) {
        NSInteger index = ((NSPopUpButton *)editor).indexOfSelectedItem;
        if (index < 0 || size_t(index) >= field.choices.size()) {
            return std::nullopt;
        }
        return field.choices[index];
    }
    NSString *text = editor.stringValue;
    if (std::holds_alternative<std::string>(field.value)) {
        if (!text.length && !field.allowEmpty) {
            return std::nullopt;
        }
        return std::string(text.UTF8String, [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    }
    NSScanner *scanner = [NSScanner scannerWithString:text];
    scanner.charactersToBeSkipped = nil;
    if (std::holds_alternative<int32_t>(field.value)) {
        long long value;
        if ([scanner scanLongLong:&value] && scanner.isAtEnd && value >= field.minimum &&
            value <= field.maximum) {
            return int32_t(value);
        }
    } else {
        double value;
        if ([scanner scanDouble:&value] && scanner.isAtEnd && std::isfinite(value) && value >= field.minimum &&
            value <= field.maximum) {
            return value;
        }
    }
    return std::nullopt;
}

@implementation PluginSettingsView
- (instancetype)initWithContext:(api::Context &)runtime {
    self = [super initWithFrame:NSZeroRect];
    if (!self) {
        return nil;
    }
    context = &runtime;
    plugins = api::ListPlugins(runtime);
    self.orientation = NSUserInterfaceLayoutOrientationVertical;
    self.alignment = NSLayoutAttributeLeading;
    self.spacing = 12;
    picker = [NSPopUpButton new];
    picker.target = self;
    picker.action = @selector(loadPlugin:);
    picker.identifier = @"pluginPicker";
    [picker setAccessibilityLabel:@"Plugin"];
    for (const auto &plugin : plugins) {
        /* menu items preserve distinct entries with the same display name. */
        NSMenuItem *item =
            [picker.menu addItemWithTitle:Text(plugin.name.empty() ? plugin.filename : plugin.name)
                                   action:nil
                            keyEquivalent:@""];
        item.toolTip = Text(plugin.filename);
    }
    enabled = [NSButton checkboxWithTitle:@"Enable on next launch" target:self action:@selector(togglePlugin:)];
    enabled.identifier = @"pluginEnabled";
    NSStackView *header = [NSStackView stackViewWithViews:@[ picker, enabled ]];
    header.spacing = 16;
    [self addArrangedSubview:header];

    scroll = [NSScrollView new];
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.borderType = NSBezelBorder;
    scrollHeight = [scroll.heightAnchor constraintEqualToConstant:maxFormHeight];
    [self addArrangedSubview:scroll];
    feedback = [NSTextField labelWithString:@""];
    feedback.textColor = NSColor.systemRedColor;
    feedback.identifier = @"pluginError";
    feedback.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    feedback.lineBreakMode = NSLineBreakByTruncatingTail;
    [self addArrangedSubview:feedback];
    [NSLayoutConstraint activateConstraints:@[
        [scroll.widthAnchor constraintEqualToConstant:formWidth], scrollHeight,
        [header.widthAnchor constraintEqualToAnchor:scroll.widthAnchor],
        [feedback.widthAnchor constraintEqualToConstant:formWidth]
    ]];
    [picker setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [picker setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    if (plugins.empty()) {
        [picker addItemWithTitle:@"No plugins installed"];
        picker.enabled = enabled.enabled = NO;
    }
    [picker selectItemAtIndex:0];
    [self loadPlugin:nil];
    return self;
}
- (void)showError:(NSString *)text {
    feedback.stringValue = text ?: @"";
    feedback.toolTip = text;
    feedback.hidden = !text.length;
    FitSettingsPanel(self, self.window);
}
- (void)togglePlugin:(NSButton *)sender {
    auto &plugin = plugins.at(picker.indexOfSelectedItem);
    bool selected = sender.state == NSControlStateValueOn;
    auto result = api::SetPluginEnabled(*context, plugin.filename, selected);
    if (result == MC_OK) {
        plugin.enabled = selected;
        [self showError:nil];
    } else {
        sender.state = plugin.enabled;
        [self showError:Text(api::Error(result).what())];
    }
}
- (NSGridView *)form {
    NSMutableArray *rows = [NSMutableArray array];
    for (const auto &field : fields) {
        NSString *name = settingTitle(field.key);
        if (std::holds_alternative<bool>(field.value)) {
            NSButton *box = [NSButton checkboxWithTitle:name target:self action:@selector(save:)];
            box.tag = rows.count;
            box.identifier = box.toolTip = Text(field.key);
            box.lineBreakMode = NSLineBreakByTruncatingTail;
            [box.widthAnchor constraintLessThanOrEqualToConstant:formWidth - 48].active = YES;
            displayValue(box, field);
            [rows addObject:@[ box, NSGridCell.emptyContentView, NSGridCell.emptyContentView ]];
            continue;
        }
        NSTextField *label = [NSTextField labelWithString:name];
        label.lineBreakMode = NSLineBreakByTruncatingTail;
        label.toolTip = Text(field.key);
        [label.widthAnchor constraintEqualToConstant:248].active = YES;
        NSControl *editor;
        NSView *submit = NSGridCell.emptyContentView;
        if (!field.choices.empty()) {
            auto popup = [NSPopUpButton new];
            popup.target = self;
            popup.action = @selector(save:);
            for (const auto &choice : field.choices) {
                [popup.menu addItemWithTitle:Text(choice) action:nil keyEquivalent:@""];
            }
            editor = popup;
        } else {
            NSTextField *input = [Text(field.key) localizedCaseInsensitiveContainsString:@"password"]
                                     ? [NSSecureTextField new]
                                     : [NSTextField new];
            if (!std::holds_alternative<std::string>(field.value)) {
                PluginNumberFormatter *format = [PluginNumberFormatter new];
                format.negative = field.minimum < 0;
                format.fractional = std::holds_alternative<double>(field.value);
                input.formatter = format;
            }
            input.usesSingleLineMode = YES;
            input.target = self;
            input.action = @selector(save:);
            editor = input;
            NSButton *button = [NSButton buttonWithTitle:@"Set" target:self action:@selector(save:)];
            button.tag = rows.count;
            button.identifier = [@"set." stringByAppendingString:Text(field.key)];
            [button setAccessibilityLabel:[@"Set " stringByAppendingString:name]];
            submit = button;
        }
        editor.identifier = Text(field.key);
        editor.tag = rows.count;
        [editor setAccessibilityLabel:name];
        [editor.widthAnchor constraintEqualToConstant:170].active = YES;
        displayValue(editor, field);
        [rows addObject:@[ label, editor, submit ]];
    }
    NSGridView *form = [NSGridView gridViewWithViews:rows];
    for (NSInteger i = 0; i < form.numberOfRows; ++i) {
        if (std::holds_alternative<bool>(fields[i].value)) {
            [[form rowAtIndex:i] mergeCellsInRange:NSMakeRange(0, 3)];
        }
    }
    form.xPlacement = NSGridCellPlacementLeading;
    form.rowSpacing = 10;
    form.columnSpacing = 10;
    form.yPlacement = NSGridCellPlacementCenter;
    return form;
}
- (void)loadPlugin:(id)sender {
    fields.clear();
    feedback.hidden = YES;
    NSString *empty = @"This plugin has no configurable settings.";
    if (!plugins.empty()) {
        const auto &plugin = plugins.at(picker.indexOfSelectedItem);
        enabled.state = plugin.enabled;
        if (plugin.id.empty()) {
            empty = @"Enable this plugin and reopen musikcube to load its settings.";
        } else {
            try {
                if (auto settings = api::ReadPluginSettings(*context, plugin.id)) {
                    fields = std::move(*settings);
                }
            } catch (const std::exception &error) {
                empty = [@"Could not load settings. " stringByAppendingString:Text(error.what())];
            }
        }
    }
    NSView *document = [NSView new];
    grid = fields.empty() ? nil : [self form];
    NSView *body = grid;
    if (!grid) {
        NSTextField *label = [NSTextField labelWithString:empty];
        label.textColor = NSColor.secondaryLabelColor;
        body = label;
    }
    NSSize size = body.fittingSize;
    CGFloat height = ceil(size.height) + 24;
    CGFloat width = formWidth - 20;
    document.frame = NSMakeRect(0, 0, width, height);
    body.frame = NSMakeRect(grid ? 12 : (width - size.width) / 2, 12, size.width, size.height);
    [document addSubview:body];
    scroll.documentView = document;
    scrollHeight.constant = std::min(maxFormHeight, height + 2);
    if (self.window) {
        FitSettingsPanel(self, self.window);
        [self.window layoutIfNeeded];
    }
    [document scrollPoint:NSMakePoint(0, NSHeight(document.bounds))];
}
- (void)save:(NSControl *)sender {
    auto &field = fields.at(sender.tag);
    NSInteger column = std::holds_alternative<bool>(field.value) ? 0 : 1;
    NSControl *editor = (NSControl *)[grid cellAtColumnIndex:column rowIndex:sender.tag].contentView;
    auto value = readValue(editor, field);
    if (!value) {
        displayValue(editor, field);
        NSString *message = [@"Invalid value for " stringByAppendingString:settingTitle(field.key)];
        if (std::holds_alternative<int32_t>(field.value)) {
            message = [NSString
                stringWithFormat:@"Enter a whole number from %.0f to %.0f.", field.minimum, field.maximum];
        } else if (std::holds_alternative<std::string>(field.value) && !field.allowEmpty) {
            message = [settingTitle(field.key) stringByAppendingString:@" requires a value."];
        }
        [self showError:message];
        return;
    }
    const auto &plugin = plugins.at(picker.indexOfSelectedItem);
    auto result = api::WritePluginSetting(*context, plugin.id, field.key, *value);
    if (result != MC_OK) {
        displayValue(editor, field);
        [self showError:Text(api::Error(result).what())];
        return;
    }
    field.value = std::move(*value);
    displayValue(editor, field);
    result = api::ApplyPluginSettings(*context, plugin.id);
    if (result == MC_OK) {
        [self showError:nil];
    } else {
        [self showError:[@"Saved, but could not apply changes. "
                            stringByAppendingString:Text(api::Error(result).what())]];
    }
}
@end

@implementation Browser (PluginSettings)
- (void)plugins:(id)sender {
    try {
        [self settings:@"Plugin" view:[[PluginSettingsView alloc] initWithContext:*core]];
    } catch (const std::exception &error) {
        [self presentError:Text(error.what())];
    }
}
@end
