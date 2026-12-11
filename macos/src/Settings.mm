// Phase 2 C: the macOS Settings window, built programmatically in AppKit.
#import <ApplicationServices/ApplicationServices.h>
#import <Cocoa/Cocoa.h>

#include "Update.h"
#include "app.h"
#include "heatmap.h"
#include "typing_stats.h"

#include <algorithm>
#include <memory>
#include <utility>

using namespace vietki;
using namespace vietki::mac;

@interface HotkeyField : NSTextField
@end

@implementation HotkeyField

- (BOOL)acceptsFirstResponder {
  return YES;
}

- (BOOL)canBecomeKeyView {
  return YES;
}

- (void)mouseDown:(NSEvent *)event {
  [self.window makeFirstResponder:self];
}

- (BOOL)becomeFirstResponder {
  self.backgroundColor = [NSColor selectedControlColor];
  [self setNeedsDisplay:YES];
  return YES;
}

- (BOOL)resignFirstResponder {
  self.backgroundColor = [NSColor controlBackgroundColor];
  [self setNeedsDisplay:YES];
  return YES;
}

- (void)keyDown:(NSEvent *)event {
  unsigned short keycode = event.keyCode;
  if (keycode == 51 || keycode == 117) { // 51 is Backspace, 117 is Delete
    self.stringValue = @"";
    if (self.target && self.action) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
      [self.target performSelector:self.action withObject:self];
#pragma clang diagnostic pop
    }
    return;
  }
  std::string name = keyNameFromKeycode(keycode);
  if (!name.empty()) {
    self.stringValue = @(name.c_str());
    if (self.target && self.action) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
      [self.target performSelector:self.action withObject:self];
#pragma clang diagnostic pop
    }
  } else {
    NSBeep();
  }
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
  if (self.window.firstResponder == self) {
    unsigned short keycode = event.keyCode;
    if (keycode == 48 || keycode == 53) { // 48 is Tab, 53 is Escape
      return NO;
    }
    [self keyDown:event];
    return YES;
  }
  return [super performKeyEquivalent:event];
}

@end

// Draws the keyboard heat map. The layout table and the tally come from
// heatmap.h; the colour ramp and the logarithmic scale come from core, so this
// view is only geometry and NSBezierPath.
@interface VietKiHeatmapView : NSView
// Re-read the tally and repaint.
- (void)reload;
@end

@implementation VietKiHeatmapView {
  vietki::mac::KeyHeatmapSnapshot _snap;
}

- (instancetype)initWithFrame:(NSRect)frame {
  if ((self = [super initWithFrame:frame])) {
    // Since macOS 10.14 clipsToBounds defaults to NO, so anything this view
    // paints outside its frame lands on the tab strip above it.
    self.clipsToBounds = YES;
  }
  return self;
}

- (void)reload {
  _snap = vietki::mac::keyHeatmapSnapshot();
  self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirty {
  [NSColor.controlBackgroundColor set];
  // The dirty rect can be bigger than the view (an ancestor redrawing in full
  // passes its own rect down), so clamp before filling.
  NSRectFill(NSIntersectionRect(dirty, self.bounds));

  int rowCount = 0;
  double rowUnits = 0;
  const vietki::mac::HeatKeyRow *rows =
      vietki::mac::keyHeatmapRows(rowCount, rowUnits);
  if (rowCount <= 0 || rowUnits <= 0) return;

  const NSRect b = self.bounds;
  const CGFloat gap = 2;
  const CGFloat unit = (b.size.width - gap) / rowUnits;
  const CGFloat keyH = (b.size.height - gap * rowCount) / rowCount;
  const long long busiest = _snap.counts.busiest();

  NSMutableParagraphStyle *centred =
      [[NSMutableParagraphStyle alloc] init];
  centred.alignment = NSTextAlignmentCenter;
  NSFont *font = [NSFont systemFontOfSize:MAX(9.0, keyH / 3.0)
                                   weight:NSFontWeightSemibold];

  for (int r = 0; r < rowCount; ++r) {
    const vietki::mac::HeatKeyRow &row = rows[r];
    // Cocoa's origin is bottom-left, so row 0 (the number row) draws at the top.
    const CGFloat y = b.size.height - (CGFloat)(r + 1) * keyH;
    CGFloat x = row.indent * unit;
    for (int i = 0; i < row.count; ++i) {
      const vietki::mac::HeatKeyCap &cap = row.keys[i];
      const NSRect keyRect =
          NSMakeRect(x, y + gap, cap.units * unit - gap, keyH - gap);

      const vietki::HeatColor hc = vietki::heatColorFor(
          vietki::keyIntensity(_snap.counts.counts[cap.keycode], busiest));
      [[NSColor colorWithSRGBRed:hc.r / 255.0
                           green:hc.g / 255.0
                            blue:hc.b / 255.0
                           alpha:1.0] set];
      [[NSBezierPath bezierPathWithRoundedRect:keyRect xRadius:3 yRadius:3] fill];

      NSDictionary *attrs = @{
        NSFontAttributeName : font,
        NSForegroundColorAttributeName :
            (hc.dark ? NSColor.whiteColor
                     : [NSColor colorWithSRGBRed:0.19
                                           green:0.20
                                            blue:0.23
                                           alpha:1.0]),
        NSParagraphStyleAttributeName : centred,
      };
      NSString *label = @(cap.label);
      const NSSize size = [label sizeWithAttributes:attrs];
      NSRect textRect = keyRect;
      textRect.origin.y += (keyRect.size.height - size.height) / 2.0;
      textRect.size.height = size.height;
      [label drawInRect:textRect withAttributes:attrs];

      x += cap.units * unit;
    }
  }
}

@end

@interface VietKiSettingsController
    : NSObject <NSWindowDelegate, NSTableViewDataSource, NSTableViewDelegate,
                NSTextFieldDelegate, NSTabViewDelegate>
@property(strong) NSWindow *window;
@property(strong) NSTabView *tabView;
@property(strong) NSTableView *excludedTable;
@property(strong) NSPopUpButton *runningApps;
@property(strong) NSTextField *statusLabel;
@property(strong) NSPopUpButton *methodPopup;
@property(strong) NSPopUpButton *tonePopup;
@property(strong) NSButton *autostartCheck;
@property(strong) NSButton *exclusionCheck;
@property(strong) NSButton *revertCheck;
@property(strong) NSButton *spellCheckBox;
@property(strong) NSButton *lockCancelBox;
@property(strong) NSButton *restoreAfterSpaceBox;
@property(strong) NSButton *autocompleteCheckBox;
@property(strong) NSPopover *helpPopover;
@property(strong) NSButton *soundGlobalCheck;
@property(strong) NSButton *soundExcludedCheck;
@property(strong) NSButton *masterHotkeyCheck;
@property(strong) NSArray<NSButton *> *masterMods;
@property(strong) NSTextField *masterKey;
@property(strong) NSButton *overrideHotkeyCheck;
@property(strong) NSArray<NSButton *> *overrideMods;
@property(strong) NSTextField *overrideKey;

// Gaming settings properties
@property(strong) NSPopUpButton *gamingPolicyPopup;
@property(strong) NSTextField *gamingTriggerKey;
@property(strong) NSButton *soundGamingCheck;
@property(strong) NSButton *gamingOverlayCheck;
@property(strong) NSPopUpButton *gamingOverlayCornerPopup;
@property(strong) NSTableView *gamingTable;
@property(strong) NSTableView *gamingPasteTable;
@property(strong) NSPopUpButton *gamingRunningApps;

// Button properties for dynamic enable/disable
@property(strong) NSButton *removeButton;
@property(strong) NSButton *removeGameButton;
@property(strong) NSButton *removePasteButton;

// Phase 6 section 7: "Thống kê" (typing stats) tab.
@property(strong) NSButton *typingStatsCheck;
@property(strong) NSTextField *statsSummaryLabel;
@property(strong) NSTableView *statsWordsTable;

// "Bản đồ nhiệt" tab.
@property(strong) NSButton *heatmapCheck;
@property(strong) VietKiHeatmapView *heatmapView;
@property(strong) NSTextField *heatmapSummaryLabel;

// "Gõ tắt" tab.
@property(strong) NSButton *macroCheck;
@property(strong) NSTableView *macroTable;
@property(strong) NSTextField *macroKeyField;
@property(strong) NSTextField *macroValueField;
@property(strong) NSButton *removeMacroButton;
@end

static VietKiSettingsController *g_settings = nil;

static NSImage *appIconImage() {
  NSString *path = [[NSBundle mainBundle] pathForResource:@"icon2"
                                                   ofType:@"png"];
  return path ? [[NSImage alloc] initWithContentsOfFile:path] : nil;
}

@implementation VietKiSettingsController {
  std::vector<vietki::mac::WordCount> _statsWords;
  // "Gõ tắt" rows, mirrored from macro.txt so table indices stay stable while
  // editing. Keys are already lower-cased, the way MacroTable stores them.
  std::vector<std::pair<std::u32string, std::u32string>> _macroRows;
}

- (NSButton *)checkbox:(NSString *)title at:(NSRect)f action:(SEL)sel {
  NSButton *b = [[NSButton alloc] initWithFrame:f];
  [b setButtonType:NSButtonTypeSwitch];
  b.title = title;
  b.target = self;
  b.action = sel;
  return b;
}

- (NSButton *)helpButtonAt:(NSRect)f action:(SEL)sel {
  NSButton *b = [[NSButton alloc] initWithFrame:f];
  b.bezelStyle = NSBezelStyleHelpButton;
  b.title = @"";
  b.target = self;
  b.action = sel;
  b.toolTip = @"Giải thích tuỳ chọn";
  return b;
}

- (void)showHelpTitle:(NSString *)title
                 body:(NSString *)body
           relativeTo:(NSView *)anchor {
  NSMutableParagraphStyle *ps = [[NSMutableParagraphStyle alloc] init];
  ps.lineBreakMode = NSLineBreakByWordWrapping;
  ps.paragraphSpacing = 6;
  NSMutableAttributedString *s = [[NSMutableAttributedString alloc] init];
  [s appendAttributedString:
          [[NSAttributedString alloc]
              initWithString:[title stringByAppendingString:@"\n"]
                  attributes:@{
                    NSFontAttributeName : [NSFont boldSystemFontOfSize:13],
                    NSParagraphStyleAttributeName : ps
                  }]];
  [s appendAttributedString:[[NSAttributedString alloc]
                                initWithString:body
                                    attributes:@{
                                      NSFontAttributeName :
                                          [NSFont systemFontOfSize:12],
                                      NSParagraphStyleAttributeName : ps
                                    }]];

  const CGFloat width = 320, pad = 16;
  NSTextField *text = [[NSTextField alloc]
      initWithFrame:NSMakeRect(pad, pad, width - 2 * pad, 10)];
  text.editable = NO;
  text.bordered = NO;
  text.drawsBackground = NO;
  text.attributedStringValue = s;
  text.preferredMaxLayoutWidth = width - 2 * pad;
  NSSize sz =
      [text.cell cellSizeForBounds:NSMakeRect(0, 0, width - 2 * pad, 10000)];
  text.frame = NSMakeRect(pad, pad, width - 2 * pad, sz.height);

  NSView *content = [[NSView alloc]
      initWithFrame:NSMakeRect(0, 0, width, sz.height + 2 * pad)];
  [content addSubview:text];
  NSViewController *vc = [[NSViewController alloc] init];
  vc.view = content;

  if (!self.helpPopover)
    self.helpPopover = [[NSPopover alloc] init];
  self.helpPopover.contentViewController = vc;
  self.helpPopover.contentSize = content.frame.size;
  self.helpPopover.behavior = NSPopoverBehaviorTransient;
  [self.helpPopover showRelativeToRect:anchor.bounds
                                ofView:anchor
                         preferredEdge:NSRectEdgeMaxX];
}

- (void)onSpellHelp:(id)sender {
  [self
      showHelpTitle:@"Kiểm tra và khôi phục từ không phải tiếng Việt"
               body:
                   @"VietKi kiểm tra cấu trúc âm tiết, không dùng từ điển. Nếu "
                   @"một "
                   @"chuỗi chắc chắn không thể là âm tiết tiếng Việt, VietKi "
                   @"trả "
                   @"lại đúng các phím đã gõ và giữ phần còn lại của từ ở dạng "
                   @"thường.\n\nVí dụ:  override → override\n\nMột số chuỗi "
                   @"vẫn "
                   @"mơ hồ. “test” là cách gõ Telex hợp lệ của “tét”; để gõ từ "
                   @"tiếng Anh, hãy gõ “tesst” để chủ động hủy dấu."
         relativeTo:sender];
}
- (void)onLockHelp:(id)sender {
  [self
      showHelpTitle:@"Giữ nguyên phần còn lại của từ sau khi hủy dấu"
               body:
                   @"Khi bạn gõ lại cùng một phím dấu để hủy, VietKi hiểu rằng "
                   @"bạn "
                   @"muốn gõ từ ở dạng thường. Các phím còn lại sẽ không tiếp "
                   @"tục "
                   @"tạo dấu cho đến khi kết thúc từ.\n\nBật:  offf → off, "
                   @"tesst → test\n\nTắt: chỉ lần hủy hiện tại có hiệu lực; "
                   @"phím "
                   @"sau có thể tạo dấu lại, nên “offf” → “òf”. Hữu ích khi gõ "
                   @"chuỗi đặc biệt như “đượợợợợc”."
         relativeTo:sender];
}

- (void)onRestoreAfterSpaceHelp:(id)sender {
  [self showHelpTitle:@"Tiếp tục sửa từ sau khi xóa dấu cách"
                 body:@"Khi bạn nhấn dấu cách, VietKi chốt từ vừa gõ lại. Nếu "
                      @"bấm Backspace ngay sau đó, VietKi khôi phục từ đó để "
                      @"bạn gõ tiếp dấu thay vì phải gõ lại cả từ.\n\nVí dụ: "
                      @"nguyen [cách][xóa]x → nguyên\n\nChỉ khôi phục cho đúng "
                      @"một lần dấu cách + một lần Backspace liên tiếp. Gõ "
                      @"tiếp, click chuột, đổi cửa sổ hoặc di chuyển con trỏ "
                      @"sẽ hủy khôi phục."
           relativeTo:sender];
}

- (void)onAutocompleteHelp:(id)sender {
  [self showHelpTitle:@"Sửa lỗi dấu gợi ý (autocomplete)"
                 body:@"Khi bật, thay vì gửi Backspace, VietKi bôi đen đúng số "
                      @"ký tự cần sửa "
                      @"(Shift+Trái) rồi gõ đè — nuốt luôn đoạn gợi ý nên dấu "
                      @"không bị nhảy.\n\n"
                      @"Chỉ áp dụng cho nhóm app trong cấu hình (mặc định: "
                      @"Chrome, Safari, Firefox).\n\n"
                      @"Hãy TẮT nếu thấy ký tự bị nhân đôi khi gõ."
           relativeTo:sender];
}

- (void)onTypingStatsHelp:(id)sender {
  [self
      showHelpTitle:@"Thống kê gõ phím"
               body:@"Đếm số từ đã gõ, ước tính tốc độ gõ (WPM) và tỷ lệ dùng "
                    @"Backspace, để bạn tự theo dõi thói quen gõ của mình."
                    @"\n\nDữ liệu chỉ lưu trong tệp typing_stats.dat trong "
                    @"~/Library/Application Support/VietKi. Không gửi đi đâu, "
                    @"không kèm trong config.ini, không dùng cho quảng cáo."
                    @"\n\nBấm “Xoá toàn bộ dữ liệu” để xoá sạch bất cứ lúc nào."
         relativeTo:sender];
}

- (NSTextField *)label:(NSString *)title at:(NSRect)f {
  NSTextField *l = [[NSTextField alloc] initWithFrame:f];
  l.editable = NO;
  l.bordered = NO;
  l.drawsBackground = NO;
  l.stringValue = title;
  return l;
}

- (NSTextField *)keyEditAt:(NSRect)f {
  HotkeyField *t = [[HotkeyField alloc] initWithFrame:f];
  t.editable = NO;
  t.selectable = NO;
  t.drawsBackground = YES;
  t.backgroundColor = [NSColor controlBackgroundColor];
  t.bezeled = YES;
  t.bezelStyle = NSTextFieldSquareBezel;
  t.alignment = NSTextAlignmentCenter;
  t.target = self;
  t.action = @selector(onHotkeyChanged);
  t.placeholderString = @"Space";
  return t;
}

- (NSArray<NSButton *> *)modifierChecksAtY:(CGFloat)y
                                    inView:(NSView *)parentView {
  NSArray *titles = @[ @"Ctrl", @"Option", @"Shift", @"Command" ];
  NSMutableArray<NSButton *> *buttons = [NSMutableArray array];
  CGFloat x = 164;
  CGFloat widths[] = {55, 70, 60, 90};
  for (NSUInteger i = 0; i < titles.count; ++i) {
    NSButton *b = [self checkbox:titles[i]
                              at:NSMakeRect(x, y, widths[i], 20)
                          action:@selector(onHotkeyChanged)];
    [buttons addObject:b];
    [parentView addSubview:b];
    x += widths[i] + 8;
  }
  return buttons;
}

- (void)setHotkey:(Hotkey)h
             mods:(NSArray<NSButton *> *)buttons
              key:(NSTextField *)key {
  uint64_t mods = h.mods;
  buttons[0].state = (mods & kCGEventFlagMaskControl) ? NSControlStateValueOn
                                                      : NSControlStateValueOff;
  buttons[1].state = (mods & kCGEventFlagMaskAlternate)
                         ? NSControlStateValueOn
                         : NSControlStateValueOff;
  buttons[2].state = (mods & kCGEventFlagMaskShift) ? NSControlStateValueOn
                                                    : NSControlStateValueOff;
  buttons[3].state = (mods & kCGEventFlagMaskCommand) ? NSControlStateValueOn
                                                      : NSControlStateValueOff;
  key.stringValue = @(keyNameFromKeycode(h.keycode).c_str());
}

- (Hotkey)hotkeyFromMods:(NSArray<NSButton *> *)buttons
                     key:(NSTextField *)key
       allowModifierOnly:(BOOL)allowModifierOnly
                fallback:(const char *)fallback {
  std::string s;
  auto add = [&](const char *part) {
    if (!s.empty())
      s += "+";
    s += part;
  };
  if (buttons[0].state == NSControlStateValueOn)
    add("Ctrl");
  if (buttons[1].state == NSControlStateValueOn)
    add("Option");
  if (buttons[2].state == NSControlStateValueOn)
    add("Shift");
  if (buttons[3].state == NSControlStateValueOn)
    add("Command");

  NSString *keyText = [key.stringValue
      stringByTrimmingCharactersInSet:[NSCharacterSet
                                          whitespaceAndNewlineCharacterSet]];
  if (keyText.length) {
    if (!s.empty())
      s += "+";
    s += keyText.UTF8String;
  }
  Hotkey h = hotkeyFromString(s);
  if (!allowModifierOnly && h.keycode == 0)
    return {};
  if (!h.bound() && fallback)
    h = hotkeyFromString(fallback);
  return h;
}

- (void)build {
  NSRect frame = NSMakeRect(0, 0, 580, 600);
  self.window = [[NSWindow alloc]
      initWithContentRect:frame
                styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                  backing:NSBackingStoreBuffered
                    defer:NO];
  self.window.title = @"VietKi — Cài đặt";
  self.window.delegate = self;
  self.window.releasedWhenClosed = NO;
  NSImage *icon = appIconImage();
  if (icon) {
    self.window.miniwindowImage = icon;
    [NSApp setApplicationIconImage:icon];
  }
  NSView *v = self.window.contentView;

  self.statusLabel =
      [[NSTextField alloc] initWithFrame:NSMakeRect(16, 568, 548, 20)];
  self.statusLabel.editable = NO;
  self.statusLabel.bordered = NO;
  self.statusLabel.drawsBackground = NO;
  [v addSubview:self.statusLabel];

  // Create NSTabView
  self.tabView = [[NSTabView alloc] initWithFrame:NSMakeRect(10, 42, 560, 520)];

  // --- TAB 1: CHUNG ---
  NSTabViewItem *tab1 = [[NSTabViewItem alloc] initWithIdentifier:@"general"];
  tab1.label = @"Chung";
  NSView *tab1View = [[NSView alloc] initWithFrame:self.tabView.bounds];
  tab1.view = tab1View;

  [tab1View addSubview:[self label:@"Kiểu gõ:" at:NSMakeRect(16, 442, 60, 20)]];
  self.methodPopup =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(80, 440, 100, 26)];
  [self.methodPopup addItemsWithTitles:@[ @"Telex", @"VNI" ]];
  self.methodPopup.target = self;
  self.methodPopup.action = @selector(onMethod);
  [tab1View addSubview:self.methodPopup];

  [tab1View addSubview:[self label:@"Đặt dấu:"
                                at:NSMakeRect(206, 442, 60, 20)]];
  self.tonePopup =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(270, 440, 200, 26)];
  [self.tonePopup addItemsWithTitles:@[ @"Dấu kiểu mới", @"Dấu kiểu cũ" ]];
  self.tonePopup.target = self;
  self.tonePopup.action = @selector(onTone);
  [tab1View addSubview:self.tonePopup];

  self.autostartCheck = [self checkbox:@"Khởi động cùng hệ thống"
                                    at:NSMakeRect(16, 412, 220, 20)
                                action:@selector(onAutostartToggle)];
  [tab1View addSubview:self.autostartCheck];

  self.exclusionCheck = [self checkbox:@"Bật tính năng loại trừ theo app"
                                    at:NSMakeRect(16, 388, 300, 20)
                                action:@selector(onExclusionToggle)];
  [tab1View addSubview:self.exclusionCheck];

  self.revertCheck = [self checkbox:@"Bỏ bật/tắt riêng khi rời app"
                                 at:NSMakeRect(16, 364, 300, 20)
                             action:@selector(onRevertToggle)];
  [tab1View addSubview:self.revertCheck];

  self.spellCheckBox =
      [self checkbox:@"Kiểm tra và khôi phục từ không phải tiếng Việt"
                  at:NSMakeRect(16, 340, 500, 20)
              action:@selector(onSpellToggle)];
  [tab1View addSubview:self.spellCheckBox];
  NSButton *spellHelp = [self helpButtonAt:NSMakeRect(520, 338, 24, 24)
                                    action:@selector(onSpellHelp:)];
  [tab1View addSubview:spellHelp];

  self.lockCancelBox =
      [self checkbox:@"Giữ nguyên phần còn lại của từ sau khi hủy dấu"
                  at:NSMakeRect(16, 316, 500, 20)
              action:@selector(onLockToggle)];
  [tab1View addSubview:self.lockCancelBox];
  NSButton *lockHelp = [self helpButtonAt:NSMakeRect(520, 314, 24, 24)
                                   action:@selector(onLockHelp:)];
  [tab1View addSubview:lockHelp];

  self.restoreAfterSpaceBox =
      [self checkbox:@"Tiếp tục sửa từ sau khi xóa dấu cách"
                  at:NSMakeRect(16, 292, 500, 20)
              action:@selector(onRestoreAfterSpaceToggle)];
  [tab1View addSubview:self.restoreAfterSpaceBox];
  NSButton *restoreHelp =
      [self helpButtonAt:NSMakeRect(520, 290, 24, 24)
                  action:@selector(onRestoreAfterSpaceHelp:)];
  [tab1View addSubview:restoreHelp];

  self.autocompleteCheckBox = [self checkbox:@"Sửa lỗi dấu gợi ý (autocomplete)"
                                          at:NSMakeRect(16, 268, 500, 20)
                                      action:@selector(onAutocompleteToggle)];
  [tab1View addSubview:self.autocompleteCheckBox];
  NSButton *autocompleteHelp =
      [self helpButtonAt:NSMakeRect(520, 266, 24, 24)
                  action:@selector(onAutocompleteHelp:)];
  [tab1View addSubview:autocompleteHelp];

  self.soundGlobalCheck = [self checkbox:@"Âm báo khi đổi E/V"
                                      at:NSMakeRect(16, 242, 210, 20)
                                  action:@selector(onSoundToggle)];
  [tab1View addSubview:self.soundGlobalCheck];
  self.soundExcludedCheck = [self checkbox:@"Âm báo khi đổi V-/V+"
                                        at:NSMakeRect(240, 242, 210, 20)
                                    action:@selector(onSoundToggle)];
  [tab1View addSubview:self.soundExcludedCheck];

  self.masterHotkeyCheck = [self checkbox:@""
                                       at:NSMakeRect(16, 212, 18, 20)
                                   action:@selector(onHotkeyChanged)];
  [tab1View addSubview:self.masterHotkeyCheck];
  [tab1View addSubview:[self label:@"Bật/tắt tiếng Việt"
                                at:NSMakeRect(38, 214, 120, 18)]];
  self.masterMods = [self modifierChecksAtY:212 inView:tab1View];
  self.masterKey = [self keyEditAt:NSMakeRect(480, 212, 64, 22)];
  [tab1View addSubview:self.masterKey];

  self.overrideHotkeyCheck = [self checkbox:@""
                                         at:NSMakeRect(16, 182, 18, 20)
                                     action:@selector(onHotkeyChanged)];
  [tab1View addSubview:self.overrideHotkeyCheck];
  [tab1View addSubview:[self label:@"Bật V+ app loại trừ"
                                at:NSMakeRect(38, 184, 120, 18)]];
  self.overrideMods = [self modifierChecksAtY:182 inView:tab1View];
  self.overrideKey = [self keyEditAt:NSMakeRect(480, 182, 64, 22)];
  [tab1View addSubview:self.overrideKey];

  // Excluded list.
  NSScrollView *scroll =
      [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 60, 528, 112)];
  scroll.hasVerticalScroller = YES;
  self.excludedTable = [[NSTableView alloc] initWithFrame:scroll.bounds];
  NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:@"bundle"];
  col.title = @"Bundle ID bị loại trừ (kèm override)";
  col.width = 508;
  [self.excludedTable addTableColumn:col];
  self.excludedTable.dataSource = self;
  self.excludedTable.delegate = self;
  scroll.documentView = self.excludedTable;
  [tab1View addSubview:scroll];

  self.removeButton =
      [[NSButton alloc] initWithFrame:NSMakeRect(16, 32, 100, 28)];
  self.removeButton.title = @"Xoá";
  self.removeButton.bezelStyle = NSBezelStyleRounded;
  self.removeButton.target = self;
  self.removeButton.action = @selector(onRemove);
  [tab1View addSubview:self.removeButton];

  self.runningApps =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(122, 32, 300, 28)];
  [tab1View addSubview:self.runningApps];
  NSButton *add = [[NSButton alloc] initWithFrame:NSMakeRect(430, 32, 114, 28)];
  add.title = @"Thêm app";
  add.bezelStyle = NSBezelStyleRounded;
  add.target = self;
  add.action = @selector(onAddRunning);
  [tab1View addSubview:add];

  // --- TAB 2: GAMING ---
  NSTabViewItem *tab2 = [[NSTabViewItem alloc] initWithIdentifier:@"gaming"];
  tab2.label = @"Gaming";
  NSView *tab2View = [[NSView alloc] initWithFrame:self.tabView.bounds];
  tab2.view = tab2View;

  [tab2View addSubview:[self label:@"Gaming Mode:"
                                at:NSMakeRect(16, 442, 100, 20)]];
  self.gamingPolicyPopup =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(120, 440, 416, 26)];
  [self.gamingPolicyPopup addItemsWithTitles:@[
    @"Không dùng (Disabled)", @"Bật đổi V-/V+ cho ứng dụng game (Toggle)",
    @"Bật gõ tiếng Việt tạm thời (Temporary Trigger)"
  ]];
  self.gamingPolicyPopup.target = self;
  self.gamingPolicyPopup.action = @selector(onGamingPolicy);
  [tab2View addSubview:self.gamingPolicyPopup];

  [tab2View addSubview:[self label:@"Phím kích hoạt:"
                                at:NSMakeRect(16, 408, 100, 20)]];
  self.gamingTriggerKey = [self keyEditAt:NSMakeRect(120, 408, 64, 22)];
  [tab2View addSubview:self.gamingTriggerKey];

  self.soundGamingCheck =
      [self checkbox:@"Bật âm thanh khi VietKi chuyển chế độ"
                  at:NSMakeRect(16, 376, 400, 20)
              action:@selector(onGamingConfigChanged)];
  [tab2View addSubview:self.soundGamingCheck];

  self.gamingOverlayCheck = [self checkbox:@"Hiện overlay khi gõ tiếng Việt"
                                        at:NSMakeRect(16, 348, 200, 20)
                                    action:@selector(onGamingConfigChanged)];
  [tab2View addSubview:self.gamingOverlayCheck];

  [tab2View addSubview:[self label:@"Vị trí:" at:NSMakeRect(230, 350, 50, 20)]];
  self.gamingOverlayCornerPopup =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(280, 348, 150, 26)];
  [self.gamingOverlayCornerPopup addItemsWithTitles:@[
    @"Trên trái", @"Trên phải", @"Dưới trái", @"Dưới phải"
  ]];
  self.gamingOverlayCornerPopup.target = self;
  self.gamingOverlayCornerPopup.action = @selector(onGamingConfigChanged);
  [tab2View addSubview:self.gamingOverlayCornerPopup];

  [tab2View addSubview:[self label:@"Ứng dụng Game:"
                                at:NSMakeRect(16, 318, 260, 20)]];
  [tab2View addSubview:[self label:@"Sử dụng Clipboard (Paste):"
                                at:NSMakeRect(284, 318, 260, 20)]];

  NSScrollView *scrollGaming =
      [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 120, 260, 190)];
  scrollGaming.hasVerticalScroller = YES;
  self.gamingTable = [[NSTableView alloc] initWithFrame:scrollGaming.bounds];
  NSTableColumn *colG = [[NSTableColumn alloc] initWithIdentifier:@"gamingApp"];
  colG.title = @"Tên/Bundle ID game";
  colG.width = 240;
  [self.gamingTable addTableColumn:colG];
  self.gamingTable.dataSource = self;
  self.gamingTable.delegate = self;
  scrollGaming.documentView = self.gamingTable;
  [tab2View addSubview:scrollGaming];

  NSScrollView *scrollGamingPaste =
      [[NSScrollView alloc] initWithFrame:NSMakeRect(284, 120, 260, 190)];
  scrollGamingPaste.hasVerticalScroller = YES;
  self.gamingPasteTable =
      [[NSTableView alloc] initWithFrame:scrollGamingPaste.bounds];
  NSTableColumn *colGP =
      [[NSTableColumn alloc] initWithIdentifier:@"gamingPasteApp"];
  colGP.title = @"Tên/Bundle ID paste";
  colGP.width = 240;
  [self.gamingPasteTable addTableColumn:colGP];
  self.gamingPasteTable.dataSource = self;
  self.gamingPasteTable.delegate = self;
  scrollGamingPaste.documentView = self.gamingPasteTable;
  [tab2View addSubview:scrollGamingPaste];

  self.gamingRunningApps =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(16, 82, 300, 28)];
  [tab2View addSubview:self.gamingRunningApps];

  NSButton *addGame =
      [[NSButton alloc] initWithFrame:NSMakeRect(324, 82, 110, 28)];
  addGame.title = @"Thêm -> Game";
  addGame.bezelStyle = NSBezelStyleRounded;
  addGame.target = self;
  addGame.action = @selector(onAddGame);
  [tab2View addSubview:addGame];

  NSButton *addPaste =
      [[NSButton alloc] initWithFrame:NSMakeRect(438, 82, 110, 28)];
  addPaste.title = @"Thêm -> Paste";
  addPaste.bezelStyle = NSBezelStyleRounded;
  addPaste.target = self;
  addPaste.action = @selector(onAddPaste);
  [tab2View addSubview:addPaste];

  self.removeGameButton =
      [[NSButton alloc] initWithFrame:NSMakeRect(16, 48, 100, 28)];
  self.removeGameButton.title = @"Xoá Game";
  self.removeGameButton.bezelStyle = NSBezelStyleRounded;
  self.removeGameButton.target = self;
  self.removeGameButton.action = @selector(onRemoveGame);
  [tab2View addSubview:self.removeGameButton];

  self.removePasteButton =
      [[NSButton alloc] initWithFrame:NSMakeRect(284, 48, 100, 28)];
  self.removePasteButton.title = @"Xoá Paste";
  self.removePasteButton.bezelStyle = NSBezelStyleRounded;
  self.removePasteButton.target = self;
  self.removePasteButton.action = @selector(onRemovePaste);
  [tab2View addSubview:self.removePasteButton];

  // --- TAB 3: THỐNG KÊ ---
  NSTabViewItem *tab3 = [[NSTabViewItem alloc] initWithIdentifier:@"stats"];
  tab3.label = @"Thống kê";
  NSView *tab3View = [[NSView alloc] initWithFrame:self.tabView.bounds];
  tab3.view = tab3View;

  self.typingStatsCheck = [self checkbox:@"Bật thu thập thống kê gõ phím"
                                      at:NSMakeRect(16, 442, 300, 20)
                                  action:@selector(onTypingStatsToggle)];
  [tab3View addSubview:self.typingStatsCheck];
  NSButton *statsHelp = [self helpButtonAt:NSMakeRect(520, 440, 24, 24)
                                    action:@selector(onTypingStatsHelp:)];
  [tab3View addSubview:statsHelp];

  NSTextField *statsDesc =
      [self label:@"Chỉ lưu trên máy, không gửi đi đâu. Tắt = không thu thập, "
                  @"không ghi tệp."
               at:NSMakeRect(16, 420, 500, 18)];
  statsDesc.textColor = [NSColor secondaryLabelColor];
  statsDesc.font = [NSFont systemFontOfSize:11];
  [tab3View addSubview:statsDesc];

  [tab3View addSubview:[self label:@"Tổng quan:"
                                at:NSMakeRect(16, 388, 200, 18)]];
  self.statsSummaryLabel = [self label:@"" at:NSMakeRect(16, 330, 528, 54)];
  self.statsSummaryLabel.font = [NSFont systemFontOfSize:12];
  self.statsSummaryLabel.cell.wraps = YES;
  self.statsSummaryLabel.maximumNumberOfLines = 0;
  [tab3View addSubview:self.statsSummaryLabel];

  [tab3View addSubview:[self label:@"Từ hay gõ nhất:"
                                at:NSMakeRect(16, 300, 200, 18)]];
  NSScrollView *scrollStats =
      [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 60, 528, 234)];
  scrollStats.hasVerticalScroller = YES;
  self.statsWordsTable = [[NSTableView alloc] initWithFrame:scrollStats.bounds];
  NSTableColumn *colWord =
      [[NSTableColumn alloc] initWithIdentifier:@"statsWord"];
  colWord.title = @"Từ";
  colWord.width = 400;
  [self.statsWordsTable addTableColumn:colWord];
  NSTableColumn *colCount =
      [[NSTableColumn alloc] initWithIdentifier:@"statsCount"];
  colCount.title = @"Số lần";
  colCount.width = 100;
  [self.statsWordsTable addTableColumn:colCount];
  self.statsWordsTable.dataSource = self;
  self.statsWordsTable.delegate = self;
  scrollStats.documentView = self.statsWordsTable;
  [tab3View addSubview:scrollStats];

  NSButton *clearStats =
      [[NSButton alloc] initWithFrame:NSMakeRect(16, 24, 160, 28)];
  clearStats.title = @"Xoá toàn bộ dữ liệu";
  clearStats.bezelStyle = NSBezelStyleRounded;
  clearStats.target = self;
  clearStats.action = @selector(onClearStats);
  [tab3View addSubview:clearStats];

  // --- TAB 4: GÕ TẮT ---
  NSTabViewItem *tab4 = [[NSTabViewItem alloc] initWithIdentifier:@"macro"];
  tab4.label = @"Gõ tắt";
  NSView *tab4View = [[NSView alloc] initWithFrame:self.tabView.bounds];
  tab4.view = tab4View;

  self.macroCheck = [self checkbox:@"Bật gõ tắt"
                                at:NSMakeRect(16, 442, 300, 20)
                            action:@selector(onMacroToggle)];
  [tab4View addSubview:self.macroCheck];
  NSButton *macroHelp = [self helpButtonAt:NSMakeRect(520, 440, 24, 24)
                                    action:@selector(onMacroHelp:)];
  [tab4View addSubview:macroHelp];

  NSTextField *macroDesc =
      [self label:@"Gõ khoá rồi dấu cách (hoặc dấu câu, Tab, Enter) để bung. "
                  @"Bấm Backspace ngay sau đó để hoàn tác."
               at:NSMakeRect(16, 418, 500, 18)];
  macroDesc.textColor = [NSColor secondaryLabelColor];
  macroDesc.font = [NSFont systemFontOfSize:11];
  [tab4View addSubview:macroDesc];

  NSScrollView *scrollMacro =
      [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 150, 528, 260)];
  scrollMacro.hasVerticalScroller = YES;
  self.macroTable = [[NSTableView alloc] initWithFrame:scrollMacro.bounds];
  NSTableColumn *colKey = [[NSTableColumn alloc] initWithIdentifier:@"macroKey"];
  colKey.title = @"Khoá";
  colKey.width = 130;
  [self.macroTable addTableColumn:colKey];
  NSTableColumn *colValue =
      [[NSTableColumn alloc] initWithIdentifier:@"macroValue"];
  colValue.title = @"Nội dung thay thế";
  colValue.width = 370;
  [self.macroTable addTableColumn:colValue];
  self.macroTable.dataSource = self;
  self.macroTable.delegate = self;
  self.macroTable.target = self;
  // Double-clicking a row loads it into the editors below, which is also how a
  // row gets changed: re-adding the same key overwrites it.
  self.macroTable.doubleAction = @selector(onMacroEditSelected);
  scrollMacro.documentView = self.macroTable;
  [tab4View addSubview:scrollMacro];

  [tab4View addSubview:[self label:@"Khoá:" at:NSMakeRect(16, 122, 40, 18)]];
  self.macroKeyField =
      [[NSTextField alloc] initWithFrame:NSMakeRect(58, 118, 110, 24)];
  [tab4View addSubview:self.macroKeyField];
  [tab4View addSubview:[self label:@"Nội dung:"
                                at:NSMakeRect(180, 122, 60, 18)]];
  self.macroValueField =
      [[NSTextField alloc] initWithFrame:NSMakeRect(244, 118, 300, 24)];
  [tab4View addSubview:self.macroValueField];

  NSButton *addMacro =
      [[NSButton alloc] initWithFrame:NSMakeRect(16, 84, 150, 28)];
  addMacro.title = @"Thêm / Cập nhật";
  addMacro.bezelStyle = NSBezelStyleRounded;
  addMacro.target = self;
  addMacro.action = @selector(onMacroAddOrUpdate);
  [tab4View addSubview:addMacro];

  self.removeMacroButton =
      [[NSButton alloc] initWithFrame:NSMakeRect(172, 84, 100, 28)];
  self.removeMacroButton.title = @"Xoá mục";
  self.removeMacroButton.bezelStyle = NSBezelStyleRounded;
  self.removeMacroButton.target = self;
  self.removeMacroButton.action = @selector(onMacroRemove);
  [tab4View addSubview:self.removeMacroButton];

  NSButton *openMacro =
      [[NSButton alloc] initWithFrame:NSMakeRect(278, 84, 160, 28)];
  openMacro.title = @"Mở tệp macro.txt";
  openMacro.bezelStyle = NSBezelStyleRounded;
  openMacro.target = self;
  openMacro.action = @selector(onMacroOpenFile);
  [tab4View addSubview:openMacro];

  NSButton *reloadMacro =
      [[NSButton alloc] initWithFrame:NSMakeRect(444, 84, 100, 28)];
  reloadMacro.title = @"Nạp lại";
  reloadMacro.bezelStyle = NSBezelStyleRounded;
  reloadMacro.target = self;
  reloadMacro.action = @selector(onMacroReload);
  [tab4View addSubview:reloadMacro];

  NSTextField *macroPathLabel =
      [self label:@(("Tệp: " + vietki::mac::macroPath()).c_str())
               at:NSMakeRect(16, 58, 528, 18)];
  macroPathLabel.textColor = [NSColor secondaryLabelColor];
  macroPathLabel.font = [NSFont systemFontOfSize:11];
  [tab4View addSubview:macroPathLabel];

  NSTextField *macroCaseHint =
      [self label:@"Khoá không phân biệt hoa/thường; cách gõ khoá quyết định chữ "
                  @"hoa của kết quả: vk → vũ khí, Vk → Vũ khí, VK → VŨ KHÍ."
               at:NSMakeRect(16, 34, 528, 18)];
  macroCaseHint.textColor = [NSColor secondaryLabelColor];
  macroCaseHint.font = [NSFont systemFontOfSize:11];
  [tab4View addSubview:macroCaseHint];

  // --- TAB 5: BẢN ĐỒ NHIỆT ---
  NSTabViewItem *tab5 = [[NSTabViewItem alloc] initWithIdentifier:@"heatmap"];
  tab5.label = @"Bản đồ nhiệt";
  NSView *tab5View = [[NSView alloc] initWithFrame:self.tabView.bounds];
  tab5.view = tab5View;

  self.heatmapCheck = [self checkbox:@"Bật bản đồ nhiệt bàn phím"
                                 at:NSMakeRect(16, 442, 300, 20)
                             action:@selector(onHeatmapToggle)];
  [tab5View addSubview:self.heatmapCheck];
  NSButton *heatHelp = [self helpButtonAt:NSMakeRect(520, 440, 24, 24)
                                   action:@selector(onHeatmapHelp:)];
  [tab5View addSubview:heatHelp];

  NSTextField *heatDesc =
      [self label:@"Đếm số lần bấm từng phím, lưu riêng ở heatmap.dat — không "
                  @"ảnh hưởng dữ liệu thống kê gõ phím."
               at:NSMakeRect(16, 418, 500, 18)];
  heatDesc.textColor = [NSColor secondaryLabelColor];
  heatDesc.font = [NSFont systemFontOfSize:11];
  [tab5View addSubview:heatDesc];

  self.heatmapView = [[VietKiHeatmapView alloc]
      initWithFrame:NSMakeRect(16, 232, 528, 172)];
  [tab5View addSubview:self.heatmapView];

  self.heatmapSummaryLabel = [self label:@"" at:NSMakeRect(16, 206, 528, 18)];
  self.heatmapSummaryLabel.font = [NSFont systemFontOfSize:12];
  [tab5View addSubview:self.heatmapSummaryLabel];

  NSTextField *heatLegend =
      [self label:@"Màu càng đậm là phím bấm càng nhiều. Thang màu theo logarit "
                  @"nên các phím ít dùng vẫn phân biệt được. Chỉ đếm phím bạn tự "
                  @"bấm: phím VietKi tự gửi khi thay chữ tiếng Việt (Delete, chữ "
                  @"mới) không được tính, và giữ một phím cho nó tự lặp cũng chỉ "
                  @"tính một lần. Không hiện Shift/Ctrl/Option/Command vì VietKi "
                  @"không đếm chúng, và phím tắt (vd Cmd+C) cũng không được tính."
               at:NSMakeRect(16, 150, 528, 50)];
  heatLegend.textColor = [NSColor secondaryLabelColor];
  heatLegend.font = [NSFont systemFontOfSize:11];
  heatLegend.cell.wraps = YES;
  heatLegend.maximumNumberOfLines = 0;
  [tab5View addSubview:heatLegend];

  NSButton *clearHeat =
      [[NSButton alloc] initWithFrame:NSMakeRect(16, 24, 210, 28)];
  clearHeat.title = @"Xoá dữ liệu bản đồ nhiệt";
  clearHeat.bezelStyle = NSBezelStyleRounded;
  clearHeat.target = self;
  clearHeat.action = @selector(onClearHeatmap);
  [tab5View addSubview:clearHeat];

  NSButton *refreshHeat =
      [[NSButton alloc] initWithFrame:NSMakeRect(232, 24, 110, 28)];
  refreshHeat.title = @"Cập nhật";
  refreshHeat.bezelStyle = NSBezelStyleRounded;
  refreshHeat.target = self;
  refreshHeat.action = @selector(onRefreshHeatmap);
  [tab5View addSubview:refreshHeat];

  [self.tabView addTabViewItem:tab1];
  [self.tabView addTabViewItem:tab2];
  [self.tabView addTabViewItem:tab4];
  [self.tabView addTabViewItem:tab3];
  [self.tabView addTabViewItem:tab5];
  self.tabView.delegate = self;
  [v addSubview:self.tabView];

  NSTextField *about =
      [[NSTextField alloc] initWithFrame:NSMakeRect(16, 12, 548, 20)];
  about.editable = NO;
  about.bordered = NO;
  about.drawsBackground = NO;
  // Read from the bundle's own Info.plist rather than repeating the number
  // here — one fewer place to forget when bumping (see CMakeLists.txt).
  about.stringValue = [NSString
      stringWithFormat:@"VietKi %s — bộ gõ tiếng Việt",
                       vietki::mac::runningVersionString().c_str()];
  [v addSubview:about];
}

- (void)populateRunningApps {
  [self.runningApps removeAllItems];
  [self.gamingRunningApps removeAllItems];
  NSArray<NSRunningApplication *> *apps =
      NSWorkspace.sharedWorkspace.runningApplications;
  for (NSRunningApplication *a in apps) {
    if (a.activationPolicy != NSApplicationActivationPolicyRegular)
      continue;
    if (!a.bundleIdentifier)
      continue;
    NSString *title =
        [NSString stringWithFormat:@"%@ (%@)", a.localizedName ?: @"?",
                                   a.bundleIdentifier];
    [self.runningApps addItemWithTitle:title];
    self.runningApps.lastItem.representedObject = a.bundleIdentifier;

    [self.gamingRunningApps addItemWithTitle:title];
    self.gamingRunningApps.lastItem.representedObject = a.bundleIdentifier;
  }
}

- (void)refresh {
  AppConfig &c = state().config;
  [self.methodPopup selectItemAtIndex:(c.method == Method::VNI ? 1 : 0)];
  [self.tonePopup selectItemAtIndex:(c.tone == TonePlacement::Old ? 1 : 0)];
  self.autostartCheck.state =
      c.autostart ? NSControlStateValueOn : NSControlStateValueOff;
  self.exclusionCheck.state =
      c.exclusionFeatureOn ? NSControlStateValueOn : NSControlStateValueOff;
  self.revertCheck.state =
      c.revertOverrideOnBlur ? NSControlStateValueOn : NSControlStateValueOff;
  self.spellCheckBox.state =
      c.spellCheck ? NSControlStateValueOn : NSControlStateValueOff;
  self.lockCancelBox.state =
      c.lockWordAfterCancel ? NSControlStateValueOn : NSControlStateValueOff;
  self.restoreAfterSpaceBox.state =
      c.restoreAfterSpace ? NSControlStateValueOn : NSControlStateValueOff;
  self.autocompleteCheckBox.state =
      c.autocompleteFix ? NSControlStateValueOn : NSControlStateValueOff;
  self.soundGlobalCheck.state =
      c.soundOnGlobalToggle ? NSControlStateValueOn : NSControlStateValueOff;
  self.soundExcludedCheck.state =
      c.soundOnExcludedToggle ? NSControlStateValueOn : NSControlStateValueOff;
  self.typingStatsCheck.state =
      c.typingStats ? NSControlStateValueOn : NSControlStateValueOff;
  [self refreshStatsDisplay];
  self.macroCheck.state =
      c.macroEnabled ? NSControlStateValueOn : NSControlStateValueOff;
  [self reloadMacroRows];
  self.heatmapCheck.state =
      c.keyHeatmap ? NSControlStateValueOn : NSControlStateValueOff;
  [self refreshHeatmapDisplay];
  self.masterHotkeyCheck.state = c.toggleVietnameseHotkeyEnabled
                                     ? NSControlStateValueOn
                                     : NSControlStateValueOff;
  self.overrideHotkeyCheck.state =
      c.overrideHotkeyEnabled ? NSControlStateValueOn : NSControlStateValueOff;
  [self setHotkey:hotkeyFromString(c.hotkey)
             mods:self.masterMods
              key:self.masterKey];
  [self setHotkey:c.overrideHotkey mods:self.overrideMods key:self.overrideKey];

  // Gaming fields
  [self.gamingPolicyPopup
      selectItemAtIndex:static_cast<NSInteger>(c.gamingPolicy)];
  self.gamingTriggerKey.stringValue =
      @(keyNameFromKeycode(c.gamingTrigger.keycode).c_str());
  self.soundGamingCheck.state = c.soundOnGamingModeSwitch
                                    ? NSControlStateValueOn
                                    : NSControlStateValueOff;
  self.gamingOverlayCheck.state =
      c.gamingOverlayEnabled ? NSControlStateValueOn : NSControlStateValueOff;
  [self.gamingOverlayCornerPopup selectItemAtIndex:c.gamingOverlayCorner];

  [self populateRunningApps];
  [self.excludedTable reloadData];
  [self.gamingTable reloadData];
  [self.gamingPasteTable reloadData];

  AppState &st = state();
  NSString *mode = st.currentModeVN ? @"Tiếng Việt" : @"Tiếng Anh";
  NSString *app =
      st.currentApp.empty() ? @"(không rõ)" : @(st.currentApp.c_str());
  self.statusLabel.stringValue =
      [NSString stringWithFormat:@"Đang gõ: %@   App: %@", mode, app];
  [self updateRemoveButtonStates];
}

// Pull the latest counters and repaint the summary text + top-words list.
// Read-only: this never feeds back into AppConfig.
- (void)refreshStatsDisplay {
  vietki::mac::TypingStatsSnapshot s = vietki::mac::typingStatsSnapshot(50);
  _statsWords = s.topWords;

  self.statsSummaryLabel.stringValue =
      [NSString stringWithFormat:
                    @"Tổng số từ đã gõ: %lld\nTốc độ gõ trung bình: %.0f WPM\n"
                    @"Tỷ lệ dùng Backspace: %.1f%%",
                    s.totalWords, s.wpm, s.backspaceRatioPct];
  [self.statsWordsTable reloadData];
}

- (NSString *)nsStringFromU32:(const std::u32string &)text {
  std::vector<unichar> out;
  out.reserve(text.size());
  for (char32_t c : text) {
    if (c <= 0xFFFF) {
      out.push_back((unichar)c);
    } else {
      char32_t v = c - 0x10000;
      out.push_back((unichar)(0xD800 + (v >> 10)));
      out.push_back((unichar)(0xDC00 + (v & 0x3FF)));
    }
  }
  return [NSString stringWithCharacters:out.data() length:out.size()];
}

- (std::u32string)u32StringFromNSString:(NSString *)text {
  std::u32string out;
  const NSUInteger n = text.length;
  out.reserve(n);
  for (NSUInteger i = 0; i < n; ++i) {
    const unichar c = [text characterAtIndex:i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) {
      const unichar lo = [text characterAtIndex:i + 1];
      if (lo >= 0xDC00 && lo <= 0xDFFF) {
        out.push_back(0x10000 + (((char32_t)(c - 0xD800) << 10) |
                                 (char32_t)(lo - 0xDC00)));
        ++i;
        continue;
      }
    }
    out.push_back((char32_t)c);
  }
  return out;
}

// --- "Gõ tắt" table ---
//
// This tab applies changes immediately, like the rest of this window (there is
// no Save button here, unlike the Windows Settings dialog): every edit rewrites
// macro.txt and hands the new table to the engine straight away.
- (void)reloadMacroRows {
  _macroRows.clear();
  std::shared_ptr<vietki::MacroTable> table = vietki::mac::loadMacros();
  for (const auto &kv : table->entries())
    _macroRows.emplace_back(kv.first, kv.second);
  [self.macroTable reloadData];
  [self updateRemoveButtonStates];
}

// Persist the rows and push them to the engine. Returns NO if the file could not
// be written, in which case the caller warns rather than pretending it saved.
- (BOOL)commitMacroRows {
  auto table = std::make_shared<vietki::MacroTable>();
  for (const auto &kv : _macroRows) table->add(kv.first, kv.second);
  const BOOL ok = vietki::mac::saveMacros(*table) ? YES : NO;
  if (state().engine) state().engine->setMacros(table);
  [self.macroTable reloadData];
  [self updateRemoveButtonStates];
  return ok;
}

- (void)warnMacroSaveFailed {
  NSAlert *a = [[NSAlert alloc] init];
  a.messageText = @"Không ghi được macro.txt";
  a.informativeText = @"Các mục gõ tắt vừa sửa đang có hiệu lực, nhưng sẽ mất "
                      @"khi khởi động lại VietKi.";
  a.alertStyle = NSAlertStyleWarning;
  [a runModal];
}

- (NSInteger)macroRowIndexForKey:(const std::u32string &)key {
  for (NSInteger i = 0; i < (NSInteger)_macroRows.size(); ++i)
    if (_macroRows[i].first == key) return i;
  return -1;
}

// --- table data source ---
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t {
  if (t == self.excludedTable) {
    return (NSInteger)state().config.excludedBundles.size();
  } else if (t == self.gamingTable) {
    return (NSInteger)state().config.gamingBundles.size();
  } else if (t == self.gamingPasteTable) {
    return (NSInteger)state().config.gamingPasteBundles.size();
  } else if (t == self.statsWordsTable) {
    return (NSInteger)_statsWords.size();
  } else if (t == self.macroTable) {
    return (NSInteger)_macroRows.size();
  }
  return 0;
}

- (id)tableView:(NSTableView *)t
    objectValueForTableColumn:(NSTableColumn *)col
                          row:(NSInteger)row {
  AppState &st = state();
  if (t == self.excludedTable) {
    if (row < 0 || row >= (NSInteger)st.config.excludedBundles.size())
      return @"";
    std::string b = st.config.excludedBundles[row];
    NSString *line = @(b.c_str());
    auto it = st.perAppOverride.find(b);
    if (it != st.perAppOverride.end() && it->second != Override::None)
      line = [line stringByAppendingString:@"   [V+]"];
    return line;
  } else if (t == self.gamingTable) {
    if (row < 0 || row >= (NSInteger)st.config.gamingBundles.size())
      return @"";
    return @(st.config.gamingBundles[row].c_str());
  } else if (t == self.gamingPasteTable) {
    if (row < 0 || row >= (NSInteger)st.config.gamingPasteBundles.size())
      return @"";
    return @(st.config.gamingPasteBundles[row].c_str());
  } else if (t == self.statsWordsTable) {
    if (row < 0 || row >= (NSInteger)_statsWords.size())
      return @"";
    const vietki::mac::WordCount &wc = _statsWords[row];
    if ([col.identifier isEqualToString:@"statsCount"])
      return [NSString stringWithFormat:@"%lld", wc.count];
    return [self nsStringFromU32:wc.word];
  } else if (t == self.macroTable) {
    if (row < 0 || row >= (NSInteger)_macroRows.size())
      return @"";
    if ([col.identifier isEqualToString:@"macroValue"])
      return [self nsStringFromU32:_macroRows[row].second];
    return [self nsStringFromU32:_macroRows[row].first];
  }
  return @"";
}

- (void)updateRemoveButtonStates {
  self.removeButton.enabled = (self.excludedTable.selectedRow >= 0);
  self.removeGameButton.enabled = (self.gamingTable.selectedRow >= 0);
  self.removePasteButton.enabled = (self.gamingPasteTable.selectedRow >= 0);
  self.removeMacroButton.enabled = (self.macroTable.selectedRow >= 0);
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification {
  [self updateRemoveButtonStates];
}

// --- actions ---
- (void)onMethod {
  setMethod(self.methodPopup.indexOfSelectedItem == 1 ? Method::VNI
                                                      : Method::Telex);
}
- (void)onTone {
  setTonePlacement(self.tonePopup.indexOfSelectedItem == 1
                       ? TonePlacement::Old
                       : TonePlacement::Modern);
}
- (void)onAutostartToggle {
  state().config.autostart =
      (self.autostartCheck.state == NSControlStateValueOn);
  saveConfig(state().config);
}
- (void)onExclusionToggle {
  toggleExclusionFeature();
}
- (void)onRevertToggle {
  state().config.revertOverrideOnBlur =
      (self.revertCheck.state == NSControlStateValueOn);
  saveConfig(state().config);
}
- (void)onSpellToggle {
  state().config.spellCheck =
      (self.spellCheckBox.state == NSControlStateValueOn);
  saveConfig(state().config);
  applyResolvedState();
}
- (void)onLockToggle {
  state().config.lockWordAfterCancel =
      (self.lockCancelBox.state == NSControlStateValueOn);
  saveConfig(state().config);
  applyResolvedState();
}
- (void)onRestoreAfterSpaceToggle {
  state().config.restoreAfterSpace =
      (self.restoreAfterSpaceBox.state == NSControlStateValueOn);
  saveConfig(state().config);
  applyResolvedState();
}
- (void)onAutocompleteToggle {
  state().config.autocompleteFix =
      (self.autocompleteCheckBox.state == NSControlStateValueOn);
  saveConfig(state().config);
  applyResolvedState();
}
- (void)onSoundToggle {
  state().config.soundOnGlobalToggle =
      (self.soundGlobalCheck.state == NSControlStateValueOn);
  state().config.soundOnExcludedToggle =
      (self.soundExcludedCheck.state == NSControlStateValueOn);
  saveConfig(state().config);
}
- (void)onTypingStatsToggle {
  state().config.typingStats =
      (self.typingStatsCheck.state == NSControlStateValueOn);
  saveConfig(state().config);
}
// --- keyboard heat map ---
- (void)refreshHeatmapDisplay {
  [self.heatmapView reload];
  const vietki::mac::KeyHeatmapSnapshot snap = vietki::mac::keyHeatmapSnapshot();
  const long long total = snap.counts.total();
  if (total == 0) {
    self.heatmapSummaryLabel.stringValue =
        @"Chưa có dữ liệu. Bật tuỳ chọn ở trên rồi gõ một lúc.";
    return;
  }
  self.heatmapSummaryLabel.stringValue = [NSString
      stringWithFormat:@"Tổng số lần bấm: %lld   ·   Phím nhiều nhất: %s (%lld lần)",
                       total, snap.busiestLabel.c_str(), snap.counts.busiest()];
}

- (void)onHeatmapToggle {
  state().config.keyHeatmap =
      (self.heatmapCheck.state == NSControlStateValueOn);
  saveConfig(state().config);
}

- (void)onRefreshHeatmap {
  [self refreshHeatmapDisplay];
}

- (void)onClearHeatmap {
  NSAlert *a = [[NSAlert alloc] init];
  a.messageText = @"Xoá bản đồ nhiệt";
  a.informativeText = @"Xoá toàn bộ dữ liệu bản đồ nhiệt? Thống kê gõ phím "
                      @"(typing_stats.dat) không bị ảnh hưởng.";
  a.alertStyle = NSAlertStyleWarning;
  [a addButtonWithTitle:@"Xoá"];
  [a addButtonWithTitle:@"Huỷ"];
  if ([a runModal] == NSAlertFirstButtonReturn) {
    vietki::mac::clearKeyHeatmap();
    [self refreshHeatmapDisplay];
  }
}

- (void)onHeatmapHelp:(id)sender {
  [self showHelpTitle:@"Bản đồ nhiệt bàn phím"
                 body:@"Đếm số lần bạn bấm từng phím, rồi vẽ thành bàn phím tô "
                      @"màu theo tần suất — xem ngón nào phải làm việc nhiều "
                      @"nhất.\n\n"
                      @"Dữ liệu lưu riêng trong heatmap.dat cạnh config.ini, "
                      @"tách khỏi typing_stats.dat. Xoá bên nào cũng không ảnh "
                      @"hưởng bên kia.\n\n"
                      @"Chỉ lưu con số mỗi phím, không lưu thứ tự bấm nên không "
                      @"dựng lại được nội dung bạn đã gõ. Không gửi đi đâu.\n\n"
                      @"Không đếm Shift/Ctrl/Option/Command và không đếm phím tắt "
                      @"(vd Cmd+C), nên bảng phản ánh đúng phần gõ chữ."
           relativeTo:sender];
}

- (void)onMacroToggle {
  state().config.macroEnabled =
      (self.macroCheck.state == NSControlStateValueOn);
  saveConfig(state().config);
  applyResolvedState(); // pushes the new Config (and the gate) to the engine
}

- (void)onMacroEditSelected {
  const NSInteger row = self.macroTable.selectedRow;
  if (row < 0 || row >= (NSInteger)_macroRows.size()) return;
  self.macroKeyField.stringValue = [self nsStringFromU32:_macroRows[row].first];
  self.macroValueField.stringValue =
      [self nsStringFromU32:_macroRows[row].second];
}

- (void)onMacroAddOrUpdate {
  NSString *keyText = [self.macroKeyField.stringValue
      stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  NSString *valueText = [self.macroValueField.stringValue
      stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  if (keyText.length == 0 || valueText.length == 0) {
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = @"Thiếu thông tin";
    a.informativeText = @"Hãy nhập cả khoá và nội dung thay thế.";
    [a runModal];
    return;
  }
  // A key with whitespace can never fire: the engine's buffer covers one word,
  // and a space would have ended it first. Say so rather than storing a dead row.
  if ([keyText rangeOfCharacterFromSet:NSCharacterSet.whitespaceCharacterSet]
          .location != NSNotFound) {
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = @"Khoá không hợp lệ";
    a.informativeText = @"Khoá không được chứa dấu cách — nếu có, VietKi sẽ "
                        @"không bao giờ bung được mục này.";
    a.alertStyle = NSAlertStyleWarning;
    [a runModal];
    return;
  }

  // MacroTable stores keys lower-cased, so match that here to keep the table and
  // the file in step.
  const std::u32string key =
      [self u32StringFromNSString:keyText.lowercaseString];
  const std::u32string value = [self u32StringFromNSString:valueText];

  const NSInteger existing = [self macroRowIndexForKey:key];
  if (existing >= 0)
    _macroRows[existing].second = value;
  else
    _macroRows.emplace_back(key, value);
  std::sort(_macroRows.begin(), _macroRows.end(),
            [](const auto &a, const auto &b) { return a.first < b.first; });

  if (![self commitMacroRows]) [self warnMacroSaveFailed];
  self.macroKeyField.stringValue = @"";
  self.macroValueField.stringValue = @"";
  const NSInteger row = [self macroRowIndexForKey:key];
  if (row >= 0)
    [self.macroTable
        selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)row]
    byExtendingSelection:NO];
}

- (void)onMacroRemove {
  const NSInteger row = self.macroTable.selectedRow;
  if (row < 0 || row >= (NSInteger)_macroRows.size()) return;
  _macroRows.erase(_macroRows.begin() + row);
  if (![self commitMacroRows]) [self warnMacroSaveFailed];
}

- (void)onMacroReload {
  [self reloadMacroRows];
}

- (void)onMacroOpenFile {
  NSString *path = @(vietki::mac::macroPath().c_str());
  // Create the file first if it does not exist yet, otherwise the editor opens
  // nothing and the user cannot tell where to type.
  if (![NSFileManager.defaultManager fileExistsAtPath:path]) {
    if (![self commitMacroRows]) {
      [self warnMacroSaveFailed];
      return;
    }
  }
  [NSWorkspace.sharedWorkspace openFile:path];
}

- (void)onMacroHelp:(id)sender {
  [self showHelpTitle:@"Gõ tắt"
                 body:@"Gõ một khoá ngắn rồi kết thúc từ, VietKi thay bằng nội "
                      @"dung dài: \"vk\" + dấu cách → \"vũ khí\".\n\n"
                      @"Bung khi kết thúc từ (dấu cách, dấu câu, Tab, Enter), "
                      @"nên gõ khoá giữa một từ dài hơn thì không bung. Bấm "
                      @"Backspace ngay sau khi bung để lấy lại khoá cũ.\n\n"
                      @"Khoá không phân biệt hoa/thường, nhưng cách gõ khoá "
                      @"quyết định chữ hoa của kết quả. Khoá viết theo chữ nhìn "
                      @"thấy hay theo phím thô đều chạy: \"đc=được\" và "
                      @"\"ddc=được\" là như nhau.\n\n"
                      @"Bảng lưu trong macro.txt cạnh config.ini và mặc định "
                      @"trống. Không bung trong app đang ở chế độ tiếng Anh và "
                      @"trong app thuộc danh sách Gaming."
           relativeTo:sender];
}

- (void)onClearStats {
  NSAlert *a = [[NSAlert alloc] init];
  a.messageText = @"Xoá thống kê";
  a.informativeText =
      @"Xoá toàn bộ dữ liệu thống kê gõ phím đã lưu? Không thể hoàn tác.";
  a.alertStyle = NSAlertStyleWarning;
  [a addButtonWithTitle:@"Xoá"];
  [a addButtonWithTitle:@"Huỷ"];
  if ([a runModal] == NSAlertFirstButtonReturn) {
    vietki::mac::clearTypingStats();
    [self refreshStatsDisplay];
  }
}

- (void)onHotkeyChanged {
  Hotkey master = [self hotkeyFromMods:self.masterMods
                                   key:self.masterKey
                     allowModifierOnly:YES
                              fallback:"Ctrl+Shift"];
  Hotkey override = [self hotkeyFromMods:self.overrideMods
                                     key:self.overrideKey
                       allowModifierOnly:NO
                                fallback:nullptr];

  std::string triggerStr = self.gamingTriggerKey.stringValue.UTF8String;
  Hotkey trigger = hotkeyFromString(triggerStr);

  state().config.toggleVietnameseHotkeyEnabled =
      (self.masterHotkeyCheck.state == NSControlStateValueOn);
  state().config.overrideHotkeyEnabled =
      (self.overrideHotkeyCheck.state == NSControlStateValueOn);
  state().config.hotkey = stringFromHotkey(master);
  state().config.overrideHotkey = override;

  if (trigger.bound()) {
    state().config.gamingTrigger = trigger;
  }

  saveConfig(state().config);
}

- (void)controlTextDidChange:(NSNotification *)note {
  [self onHotkeyChanged];
}

- (void)onRemove {
  NSInteger row = self.excludedTable.selectedRow;
  auto &v = state().config.excludedBundles;
  if (row < 0 || row >= (NSInteger)v.size())
    return;
  v.erase(v.begin() + row);
  saveConfig(state().config);
  [self.excludedTable reloadData];
  [self updateRemoveButtonStates];
  applyResolvedState();
}

- (void)onAddRunning {
  NSString *bid = self.runningApps.selectedItem.representedObject;
  if (!bid)
    return;
  std::string b = bid.UTF8String;
  for (const auto &e : state().config.excludedBundles)
    if (e == b)
      return;
  state().config.excludedBundles.push_back(b);
  saveConfig(state().config);
  [self.excludedTable reloadData];
  [self updateRemoveButtonStates];
  applyResolvedState();
}

- (void)onGamingPolicy {
  GamingPolicy gp =
      static_cast<GamingPolicy>(self.gamingPolicyPopup.indexOfSelectedItem);
  applyGamingPolicy(gp);
  saveConfig(state().config);
}

- (void)onGamingConfigChanged {
  state().config.soundOnGamingModeSwitch =
      (self.soundGamingCheck.state == NSControlStateValueOn);
  state().config.gamingOverlayEnabled =
      (self.gamingOverlayCheck.state == NSControlStateValueOn);
  state().config.gamingOverlayCorner =
      (int)self.gamingOverlayCornerPopup.indexOfSelectedItem;
  saveConfig(state().config);
  applyResolvedState();
}

- (void)onAddGame {
  NSString *bid = self.gamingRunningApps.selectedItem.representedObject;
  if (!bid)
    return;
  std::string b = bid.UTF8String;
  for (const auto &e : state().config.gamingBundles)
    if (e == b)
      return;
  state().config.gamingBundles.push_back(b);
  saveConfig(state().config);
  [self.gamingTable reloadData];
  [self updateRemoveButtonStates];
  applyResolvedState();
}

- (void)onAddPaste {
  NSString *bid = self.gamingRunningApps.selectedItem.representedObject;
  if (!bid)
    return;
  std::string b = bid.UTF8String;
  for (const auto &e : state().config.gamingPasteBundles)
    if (e == b)
      return;
  state().config.gamingPasteBundles.push_back(b);
  saveConfig(state().config);
  [self.gamingPasteTable reloadData];
  [self updateRemoveButtonStates];
  applyResolvedState();
}

- (void)onRemoveGame {
  NSInteger row = self.gamingTable.selectedRow;
  auto &v = state().config.gamingBundles;
  if (row < 0 || row >= (NSInteger)v.size())
    return;
  v.erase(v.begin() + row);
  saveConfig(state().config);
  [self.gamingTable reloadData];
  [self updateRemoveButtonStates];
  applyResolvedState();
}

- (void)onRemovePaste {
  NSInteger row = self.gamingPasteTable.selectedRow;
  auto &v = state().config.gamingPasteBundles;
  if (row < 0 || row >= (NSInteger)v.size())
    return;
  v.erase(v.begin() + row);
  saveConfig(state().config);
  [self.gamingPasteTable reloadData];
  [self updateRemoveButtonStates];
  applyResolvedState();
}

- (void)tabView:(NSTabView *)tabView
    didSelectTabViewItem:(NSTabViewItem *)item {
  if ([item.identifier isEqual:@"stats"])
    [self refreshStatsDisplay];
  // Re-read macro.txt on entering the tab, so an edit made in a text editor
  // shows up without reopening the window.
  else if ([item.identifier isEqual:@"macro"])
    [self reloadMacroRows];
  // The tally changes as you type in other apps, so refresh on every visit.
  else if ([item.identifier isEqual:@"heatmap"])
    [self refreshHeatmapDisplay];
}

- (void)windowWillClose:(NSNotification *)n {
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  vietki::mac::saveTypingStats(); // main thread: a safe, low-frequency point to
                                  // flush
  vietki::mac::saveKeyHeatmap();
}

@end

namespace vietki::mac {

void openSettings() {
  if (!g_settings) {
    g_settings = [[VietKiSettingsController alloc] init];
    [g_settings build];
  }
  [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
  [NSApp activateIgnoringOtherApps:YES];
  [g_settings refresh];
  [g_settings.window center];
  [g_settings.window makeKeyAndOrderFront:nil];
}

void refreshSettingsWindow() {
  if (g_settings && g_settings.window.isVisible)
    [g_settings refresh];
}

} // namespace vietki::mac
