// The macOS reference: each case the kit's tests drew (KIT_SHOTS: name.case.json) built as the real AppKit control - its
// appearance (Aqua, Dark Aqua), its state put as AppKit puts it - and drawn by AppKit into name.ref.bgra (w, h as uint32,
// then BGRA rows, the page's colour under it), the format the kit's shots are in: kit/refdiff.mjs compares them. Beside
// each, name.ref.json: the control's parts as AppKit laid them out (frames, the cell's drawing rects, its font).
// --tokens: AppKit's own measures and colours - the semantic colours in each appearance, the system fonts, each control's
// size at each control size, and its motions sampled frame by frame (presentation layers, every 1/120 s) - into
// kit/macos.ref.json, what kit/macos.mjs is built from.
// The window is borderless and off the screen: nothing is shown, nothing takes the focus.
//   clang++ -std=c++20 -fobjc-arc -framework AppKit -framework QuartzCore kit/reference-mac/MacRef.mm -o MacRef
//   ./MacRef <shots dir> [<component>]        ./MacRef --tokens <out.json>
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <string>
#include <vector>

static NSColor* hexColour(NSString* h)
{
    unsigned v = 0;
    [[NSScanner scannerWithString:[h substringFromIndex:1]] scanHexInt:&v];
    return [NSColor colorWithSRGBRed:((v >> 16) & 255) / 255.0 green:((v >> 8) & 255) / 255.0 blue:(v & 255) / 255.0 alpha:1];
}
static NSString* str(NSDictionary* s, NSString* k, NSString* d = @"")
{
    id v = s[k];
    return [v isKindOfClass:NSString.class] ? v : d;
}
static bool flag(NSDictionary* s, NSString* k)
{
    id v = s[k];
    return [v isKindOfClass:NSNumber.class] ? [v boolValue] : [v isKindOfClass:NSString.class] && [v isEqualToString:@"Dark"];
}
static double num(NSDictionary* s, NSString* k, double d)
{
    id v = s[k];
    return [v isKindOfClass:NSNumber.class] ? [v doubleValue] : d;
}
static NSString* hexOf(NSColor* c)
{
    NSColor* s = [c colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!s) return @"";
    return [NSString
        stringWithFormat:@"#%02x%02x%02x%02x", (int)lround(s.redComponent * 255), (int)lround(s.greenComponent * 255), (int)lround(s.blueComponent * 255), (int)lround(s.alphaComponent * 255)];
}
static NSArray* rectOf(NSRect r) { return @[ @(r.origin.x), @(r.origin.y), @(r.size.width), @(r.size.height) ]; }

// --- drawing a view: at 1x (the kit's shots are 96 DPI), the page under it, flipped to rows top first ------------------
static NSBitmapImageRep* render(NSView* host, NSInteger w, NSInteger h)
{
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                    pixelsWide:w
                                                                    pixelsHigh:h
                                                                 bitsPerSample:8
                                                               samplesPerPixel:4
                                                                      hasAlpha:YES
                                                                      isPlanar:NO
                                                                colorSpaceName:NSCalibratedRGBColorSpace
                                                                   bytesPerRow:w * 4
                                                                  bitsPerPixel:32];
    rep = [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace];
    rep.size = NSMakeSize(w, h);
    [host cacheDisplayInRect:NSMakeRect(0, 0, w, h) toBitmapImageRep:rep];
    return rep;
}
static void writeBgra(NSBitmapImageRep* rep, NSString* path)
{
    const uint32_t w = (uint32_t)rep.pixelsWide, h = (uint32_t)rep.pixelsHigh;
    NSMutableData* d = [NSMutableData dataWithCapacity:8 + w * h * 4];
    [d appendBytes:&w length:4];
    [d appendBytes:&h length:4];
    const unsigned char* px = rep.bitmapData;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const unsigned char* p = px + y * rep.bytesPerRow + x * 4;   // (RGBA, opaque: the page drawn under)
            const unsigned char bgra[4] = { p[2], p[1], p[0], 255 };
            [d appendBytes:bgra length:4];
        }
    [d writeToFile:path atomically:YES];
}

// --- a key window in an active app, without either taking the focus: AppKit draws a control's emphasis (the accent: a
// default button, a check, a switch) only there - `inactive` in a case's state draws it as in a window behind ------------
static bool gInactive = false;
@interface RefApp : NSApplication
@end
@implementation RefApp
- (BOOL)isActive
{
    return !gInactive;
}
@end
@interface RefWindow : NSPanel
@end
@implementation RefWindow
- (BOOL)isKeyWindow
{
    return !gInactive;
}
- (BOOL)isMainWindow
{
    return !gInactive;
}
- (BOOL)canBecomeKeyWindow
{
    return YES;
}
@end

// --- the page a control sits on: the window's background, as the kit's stage has it ------------------------------------
@interface Page : NSView
@property(strong) NSColor* colour;
@end
@implementation Page
- (BOOL)isFlipped
{
    return YES;
}
- (void)drawRect:(NSRect)r
{
    [self.colour setFill];
    NSRectFill(r);
}
@end

// --- one case: its control built and put in its state --------------------------------------------------------------------
struct Built {
    NSView* view = nil;
    NSString* note = @"";
};
static NSControlSize sizeOf(NSDictionary* s)
{
    NSString* z = str(s, @"size", @"regular");
    return [z isEqualToString:@"large"] ? NSControlSizeLarge : [z isEqualToString:@"small"] ? NSControlSizeSmall : [z isEqualToString:@"mini"] ? NSControlSizeMini : NSControlSizeRegular;
}
static Built build(NSString* comp, NSDictionary* s, NSRect box)
{
    Built b;
    const bool off = flag(s, @"disabled");
    NSString* force = str(s, @"force");
    const NSControlSize cs = sizeOf(s);
    if ([comp isEqualToString:@"macos_button"]) {
        NSButton* x = [NSButton buttonWithTitle:str(s, @"label", @"Button") target:nil action:nil];
        x.bezelStyle = flag(s, @"textured") ? NSBezelStyleToolbar : NSBezelStylePush;
        x.controlSize = cs;
        if (flag(s, @"default")) x.keyEquivalent = @"\r";   // (the default button: the accent)
        if ([force isEqualToString:@"pressed"]) x.highlighted = YES;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_switch"]) {
        NSSwitch* x = [[NSSwitch alloc] init];
        x.controlSize = cs;
        x.state = flag(s, @"checked") ? NSControlStateValueOn : NSControlStateValueOff;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_check"] || [comp isEqualToString:@"macos_radio"]) {
        const bool radio = [comp isEqualToString:@"macos_radio"];
        NSString* label = str(s, @"label", @"");
        NSButton* x = radio ? [NSButton radioButtonWithTitle:label target:nil action:nil] : [NSButton checkboxWithTitle:label target:nil action:nil];
        x.controlSize = cs;
        x.state = flag(s, @"mixed") ? NSControlStateValueMixed : flag(s, @"checked") ? NSControlStateValueOn : NSControlStateValueOff;
        if (flag(s, @"mixed")) x.allowsMixedState = YES;
        if ([force isEqualToString:@"pressed"]) x.highlighted = YES;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_slider"]) {
        NSSlider* x = [NSSlider sliderWithValue:num(s, @"value", 0.5) minValue:0 maxValue:1 target:nil action:nil];
        x.controlSize = cs;
        if (const int ticks = (int)num(s, @"ticks", 0)) {
            x.numberOfTickMarks = ticks;
            x.allowsTickMarkValuesOnly = NO;
        }
        b.view = x;
    } else if ([comp isEqualToString:@"macos_textfield"] || [comp isEqualToString:@"macos_search"]) {
        NSTextField* x = [comp isEqualToString:@"macos_search"] ? [[NSSearchField alloc] init] : [[NSTextField alloc] init];
        x.controlSize = cs;
        x.stringValue = str(s, @"text");
        x.placeholderString = str(s, @"placeholder", @"");
        x.font = [NSFont systemFontOfSize:[NSFont systemFontSizeForControlSize:cs]];
        if (flag(s, @"rounded")) x.bezelStyle = NSTextFieldRoundedBezel;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_popup"]) {
        NSPopUpButton* x = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:flag(s, @"pullsDown")];
        x.controlSize = cs;
        [x addItemsWithTitles:@[ str(s, @"text", @"Blue"), @"Red", @"Green" ]];
        if ([force isEqualToString:@"pressed"]) x.highlighted = YES;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_segmented"]) {
        NSArray* labels = [s[@"labels"] isKindOfClass:NSArray.class] ? s[@"labels"] : @[ @"One", @"Two", @"Three" ];
        NSSegmentedControl* x = [NSSegmentedControl segmentedControlWithLabels:labels trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
        x.controlSize = cs;
        x.selectedSegment = (NSInteger)num(s, @"selected", 0);
        b.view = x;
    } else if ([comp isEqualToString:@"macos_stepper"]) {
        NSStepper* x = [[NSStepper alloc] init];
        x.controlSize = cs;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_progress"]) {
        NSProgressIndicator* x = [[NSProgressIndicator alloc] init];
        x.style = NSProgressIndicatorStyleBar;
        x.indeterminate = NO;
        x.controlSize = cs;
        x.minValue = 0;
        x.maxValue = 1;
        x.doubleValue = num(s, @"value", 0.4);
        b.view = x;
    } else if ([comp isEqualToString:@"macos_scroller"]) {
        NSScroller* x = [[NSScroller alloc] initWithFrame:box];
        x.scrollerStyle = flag(s, @"legacy") ? NSScrollerStyleLegacy : NSScrollerStyleOverlay;
        x.knobProportion = num(s, @"view", 0.3);
        x.doubleValue = num(s, @"pos", 0.2);
        x.enabled = YES;
        b.view = x;
    } else if ([comp isEqualToString:@"macos_label"]) {
        NSTextField* x = [NSTextField labelWithString:str(s, @"text", @"Label")];
        x.font = [NSFont systemFontOfSize:num(s, @"fontSize", 13)];
        b.view = x;
    }
    if (b.view && off && [b.view isKindOfClass:NSControl.class]) ((NSControl*)b.view).enabled = NO;
    return b;
}

// --- a case: the control in its box, centred as the kit centres it (its own height, its width the box's unless it has one)
static void runCase(NSWindow* win, NSString* dir, NSString* name)
{
    NSDictionary* c = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:[name stringByAppendingString:@".case.json"]]] options:0 error:nil];
    if (![c isKindOfClass:NSDictionary.class]) return;
    NSString* comp = c[@"component"];
    NSDictionary* s = c[@"state"];
    const NSInteger w = [c[@"w"] integerValue], h = [c[@"h"] integerValue];
    win.appearance = [NSAppearance appearanceNamed:flag(s, @"dark") ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    gInactive = flag(s, @"inactive");
    Page* page = [[Page alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
    page.colour = hexColour(c[@"page"] ?: @"#ececec");
    Built b = build(comp, s, NSMakeRect(0, 0, w, h));
    if (!b.view) {
        NSLog(@"%@: no AppKit control for %@", name, comp);
        return;
    }
    [page addSubview:b.view];
    win.contentView = page;
    [win setContentSize:NSMakeSize(w, h)];
    NSSize fit = b.view.fittingSize;
    if (fit.width <= 0 || [comp isEqualToString:@"macos_scroller"]) fit = NSMakeSize(w, h);
    const bool fill = flag(s, @"fill") || [comp isEqualToString:@"macos_textfield"] || [comp isEqualToString:@"macos_search"] || [comp isEqualToString:@"macos_slider"] ||
                      [comp isEqualToString:@"macos_progress"] || [comp isEqualToString:@"macos_popup"];
    const CGFloat vw = fill ? w : std::min<CGFloat>(w, fit.width), vh = std::min<CGFloat>(h, fit.height);
    b.view.frame = NSMakeRect(fill ? 0 : 0, std::round((h - vh) / 2), vw, vh);
    if (!gInactive) {   // (told it is key and the app active - as AppKit tells its views when they are - so they draw their emphasis)
        [NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:NSApp];
        [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidBecomeMainNotification object:win];
        [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidBecomeKeyNotification object:win];
        for (NSView* v in @[ page, b.view ]) {
            v.needsDisplay = YES;
            [v viewDidMoveToWindow];
        }
    }
    if (flag(s, @"focused") && !flag(s, @"disabled")) [win makeFirstResponder:b.view];
    [page layoutSubtreeIfNeeded];
    [page displayIfNeeded];
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.4]];   // (past its transitions: the state as it ends)
    writeBgra(render(page, w, h), [dir stringByAppendingPathComponent:[name stringByAppendingString:@".ref.bgra"]]);
    NSMutableDictionary* layout = [@{@"frame" : rectOf(b.view.frame), @"fitting" : @[ @(fit.width), @(fit.height) ], @"alignment" : rectOf([b.view alignmentRectForFrame:b.view.frame])} mutableCopy];
    if ([b.view isKindOfClass:NSControl.class]) {
        NSControl* ctl = (NSControl*)b.view;
        layout[@"font"] = @{@"name" : ctl.font.fontName ?: @"", @"size" : @(ctl.font.pointSize)};
        if (NSCell* cell = ctl.cell) {
            layout[@"cellSize"] = @[ @(cell.cellSize.width), @(cell.cellSize.height) ];
            layout[@"drawing"] = rectOf([cell drawingRectForBounds:ctl.bounds]);
            layout[@"title"] = rectOf([cell titleRectForBounds:ctl.bounds]);
        }
    }
    [[NSJSONSerialization dataWithJSONObject:layout options:NSJSONWritingPrettyPrinted
                                       error:nil] writeToFile:[dir stringByAppendingPathComponent:[name stringByAppendingString:@".ref.json"]] atomically:YES];
    printf("%s\n", name.UTF8String);
}

// --- tokens: AppKit's colours, fonts, sizes and motions -----------------------------------------------------------------
static NSDictionary* colours()
{
    NSDictionary<NSString*, NSColor*>* named = @{
        @"label" : NSColor.labelColor,
        @"secondaryLabel" : NSColor.secondaryLabelColor,
        @"tertiaryLabel" : NSColor.tertiaryLabelColor,
        @"quaternaryLabel" : NSColor.quaternaryLabelColor,
        @"text" : NSColor.textColor,
        @"placeholderText" : NSColor.placeholderTextColor,
        @"selectedText" : NSColor.selectedTextColor,
        @"textBackground" : NSColor.textBackgroundColor,
        @"selectedTextBackground" : NSColor.selectedTextBackgroundColor,
        @"keyboardFocusIndicator" : NSColor.keyboardFocusIndicatorColor,
        @"unemphasizedSelectedText" : NSColor.unemphasizedSelectedTextColor,
        @"unemphasizedSelectedTextBackground" : NSColor.unemphasizedSelectedTextBackgroundColor,
        @"link" : NSColor.linkColor,
        @"separator" : NSColor.separatorColor,
        @"selectedContentBackground" : NSColor.selectedContentBackgroundColor,
        @"unemphasizedSelectedContentBackground" : NSColor.unemphasizedSelectedContentBackgroundColor,
        @"selectedMenuItemText" : NSColor.selectedMenuItemTextColor,
        @"grid" : NSColor.gridColor,
        @"headerText" : NSColor.headerTextColor,
        @"alternatingContent0" : NSColor.alternatingContentBackgroundColors[0],
        @"alternatingContent1" : NSColor.alternatingContentBackgroundColors[1],
        @"controlAccent" : NSColor.controlAccentColor,
        @"control" : NSColor.controlColor,
        @"controlBackground" : NSColor.controlBackgroundColor,
        @"controlText" : NSColor.controlTextColor,
        @"disabledControlText" : NSColor.disabledControlTextColor,
        @"selectedControl" : NSColor.selectedControlColor,
        @"selectedControlText" : NSColor.selectedControlTextColor,
        @"alternateSelectedControlText" : NSColor.alternateSelectedControlTextColor,
        @"scrubberTexturedBackground" : NSColor.scrubberTexturedBackgroundColor,
        @"windowBackground" : NSColor.windowBackgroundColor,
        @"windowFrameText" : NSColor.windowFrameTextColor,
        @"underPageBackground" : NSColor.underPageBackgroundColor,
        @"findHighlight" : NSColor.findHighlightColor,
        @"highlight" : NSColor.highlightColor,
        @"shadow" : NSColor.shadowColor,
        @"systemBlue" : NSColor.systemBlueColor,
        @"systemRed" : NSColor.systemRedColor,
        @"systemGreen" : NSColor.systemGreenColor,
        @"systemOrange" : NSColor.systemOrangeColor,
        @"systemYellow" : NSColor.systemYellowColor,
        @"systemPurple" : NSColor.systemPurpleColor,
        @"systemPink" : NSColor.systemPinkColor,
        @"systemGray" : NSColor.systemGrayColor,
        @"systemFill" : NSColor.systemFillColor,
        @"secondarySystemFill" : NSColor.secondarySystemFillColor,
        @"tertiarySystemFill" : NSColor.tertiarySystemFillColor,
        @"quaternarySystemFill" : NSColor.quaternarySystemFillColor,
        @"quinarySystemFill" : NSColor.quinarySystemFillColor
    };
    NSMutableDictionary* out = [NSMutableDictionary dictionary];
    for (NSString* a in @[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]) {
        NSMutableDictionary* m = [NSMutableDictionary dictionary];
        [[NSAppearance appearanceNamed:a] performAsCurrentDrawingAppearance:^{
          for (NSString* k in named) m[k] = hexOf(named[k]);
        }];
        out[[a isEqualToString:NSAppearanceNameAqua] ? @"light" : @"dark"] = m;
    }
    return out;
}
static NSDictionary* fontOf(NSFont* f)
{
    return @{
        @"name" : f.fontName,
        @"family" : f.familyName ?: @"",
        @"size" : @(f.pointSize),
        @"ascender" : @(f.ascender),
        @"descender" : @(f.descender),
        @"leading" : @(f.leading),
        @"capHeight" : @(f.capHeight),
        @"xHeight" : @(f.xHeight)
    };
}
static NSDictionary* fonts()
{
    NSMutableDictionary* out = [@{
        @"system" : fontOf([NSFont systemFontOfSize:NSFont.systemFontSize]),
        @"small" : fontOf([NSFont systemFontOfSize:NSFont.smallSystemFontSize]),
        @"label" : fontOf([NSFont labelFontOfSize:NSFont.labelFontSize]),
        @"menu" : fontOf([NSFont menuFontOfSize:0]),
        @"menuBar" : fontOf([NSFont menuBarFontOfSize:0]),
        @"toolTips" : fontOf([NSFont toolTipsFontOfSize:0]),
        @"titleBar" : fontOf([NSFont titleBarFontOfSize:0]),
        @"message" : fontOf([NSFont messageFontOfSize:0]),
        @"monospaced" : fontOf([NSFont monospacedSystemFontOfSize:NSFont.systemFontSize weight:NSFontWeightRegular])
    } mutableCopy];
    NSMutableDictionary* styles = [NSMutableDictionary dictionary];
    NSDictionary* ts = @{
        @"largeTitle" : NSFontTextStyleLargeTitle,
        @"title1" : NSFontTextStyleTitle1,
        @"title2" : NSFontTextStyleTitle2,
        @"title3" : NSFontTextStyleTitle3,
        @"headline" : NSFontTextStyleHeadline,
        @"body" : NSFontTextStyleBody,
        @"callout" : NSFontTextStyleCallout,
        @"subheadline" : NSFontTextStyleSubheadline,
        @"footnote" : NSFontTextStyleFootnote,
        @"caption1" : NSFontTextStyleCaption1,
        @"caption2" : NSFontTextStyleCaption2
    };
    for (NSString* k in ts) {
        NSFont* f = [NSFont preferredFontForTextStyle:ts[k] options:@{}];
        NSNumber* wt = [f.fontDescriptor objectForKey:NSFontTraitsAttribute][NSFontWeightTrait];
        styles[k] = @{@"size" : @(f.pointSize), @"weight" : wt ?: @0, @"name" : f.fontName};
    }
    out[@"textStyles"] = styles;
    out[@"controlSizes"] = @{
        @"mini" : @([NSFont systemFontSizeForControlSize:NSControlSizeMini]),
        @"small" : @([NSFont systemFontSizeForControlSize:NSControlSizeSmall]),
        @"regular" : @([NSFont systemFontSizeForControlSize:NSControlSizeRegular]),
        @"large" : @([NSFont systemFontSizeForControlSize:NSControlSizeLarge])
    };
    return out;
}
static NSDictionary* sizes()
{
    NSMutableDictionary* out = [NSMutableDictionary dictionary];
    NSDictionary* comps = @{
        @"macos_button" : @{ @"label" : @"Button" },
        @"macos_switch" : @{},
        @"macos_check" : @{ @"label" : @"Check" },
        @"macos_radio" : @{ @"label" : @"Radio" },
        @"macos_slider" : @{},
        @"macos_textfield" : @{ @"text" : @"Text" },
        @"macos_search" : @{},
        @"macos_popup" : @{},
        @"macos_segmented" : @{},
        @"macos_stepper" : @{},
        @"macos_progress" : @{}
    };
    for (NSString* comp in comps) {
        NSMutableDictionary* per = [NSMutableDictionary dictionary];
        for (NSString* z in @[ @"mini", @"small", @"regular", @"large" ]) {
            NSMutableDictionary* st = [comps[comp] mutableCopy];
            st[@"size"] = z;
            Built b = build(comp, st, NSMakeRect(0, 0, 200, 40));
            if (!b.view) continue;
            const NSSize f = b.view.fittingSize, in = b.view.intrinsicContentSize;
            NSRect frame = NSMakeRect(0, 0, f.width > 0 ? f.width : 120, f.height);
            b.view.frame = frame;
            per[z] = @{
                @"fitting" : @[ @(f.width), @(f.height) ],
                @"intrinsic" : @[ @(in.width), @(in.height) ],
                @"alignment" : rectOf([b.view alignmentRectForFrame:frame]),
                @"baseline" : @(b.view.firstBaselineOffsetFromTop)
            };
        }
        out[comp] = per;
    }
    return out;
}
// a motion: the control drawn every 1/120 s after its change (presentation layers rendered: what is on its way), each frame
// how far it is from the first to the last - its duration and curve read from those
static NSDictionary* motion(NSWindow* win, NSString* comp, NSDictionary* from, NSDictionary* to, bool dark)
{
    win.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    const NSInteger w = 120, h = 40;
    Page* page = [[Page alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
    page.colour = dark ? hexColour(@"#1e1e1e") : hexColour(@"#ececec");
    Built b = build(comp, from, NSMakeRect(0, 0, w, h));
    if (!b.view) return @{};
    [page addSubview:b.view];
    win.contentView = page;
    [win setContentSize:NSMakeSize(w, h)];
    const NSSize fit = b.view.fittingSize;
    b.view.frame = NSMakeRect(8, std::round((h - fit.height) / 2), fit.width, fit.height);
    page.wantsLayer = YES;
    [page layoutSubtreeIfNeeded];
    [page displayIfNeeded];
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
    auto snap = [&] {
        NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                        pixelsWide:w
                                                                        pixelsHigh:h
                                                                     bitsPerSample:8
                                                                   samplesPerPixel:4
                                                                          hasAlpha:YES
                                                                          isPlanar:NO
                                                                    colorSpaceName:NSCalibratedRGBColorSpace
                                                                       bytesPerRow:w * 4
                                                                      bitsPerPixel:32];
        NSGraphicsContext* g = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
        CALayer* l = page.layer.presentationLayer ?: page.layer;
        [l renderInContext:g.CGContext];
        return std::string((const char*)rep.bitmapData, (size_t)(w * h * 4));
    };
    std::vector<std::string> frames;
    frames.push_back(snap());
    // the change, as a click makes it: AppKit animates what the user does (performClick), not a state set in code
    if ([b.view isKindOfClass:NSControl.class]) [(NSControl*)b.view performClick:nil];
    const CFTimeInterval t0 = CACurrentMediaTime();
    while (CACurrentMediaTime() - t0 < 0.8) {
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1 / 120.0]];
        frames.push_back(snap());
    }
    auto apart = [&](const std::string& a, const std::string& z) {
        double d = 0;
        for (size_t i = 0; i < a.size(); ++i) d += std::abs((int)(unsigned char)a[i] - (int)(unsigned char)z[i]);
        return d;
    };
    const double whole = apart(frames.front(), frames.back());
    NSMutableArray* curve = [NSMutableArray array];
    double moving = 0;
    for (size_t i = 0; i < frames.size(); ++i) {
        const double u = whole > 0 ? 1 - apart(frames[i], frames.back()) / whole : 1;
        [curve addObject:@(std::round(u * 1000) / 1000)];
        if (u < 0.995) moving = (i + 1) / 120.0;
    }
    (void)to;
    return @{@"frameMs" : @(1000 / 120.0), @"progress" : curve, @"durationMs" : @(std::round(moving * 1000)), @"changed" : @(whole > 0)};
}

int main(int argc, char** argv)
{
    @autoreleasepool {
        [RefApp sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];   // (no Dock icon, never active)
        NSWindow* win = [[RefWindow alloc] initWithContentRect:NSMakeRect(-20000, -20000, 400, 200)
                                                     styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                                       backing:NSBackingStoreBuffered
                                                         defer:NO];   // (key without the app taking the focus)
        win.releasedWhenClosed = NO;
        [win orderBack:nil];
        [win makeKeyWindow];
        if (argc >= 3 && std::string(argv[1]) == "--tokens") {
            NSMutableDictionary* motions = [NSMutableDictionary dictionary];
            for (NSNumber* dark in @[ @NO, @YES ]) {
                NSString* t = dark.boolValue ? @"dark" : @"light";
                motions[t] = @{
                    @"switch.on" : motion(win, @"macos_switch", @{}, @{}, dark.boolValue),
                    @"check.on" : motion(win, @"macos_check", @{ @"label" : @"" }, @{}, dark.boolValue),
                    @"radio.on" : motion(win, @"macos_radio", @{ @"label" : @"" }, @{}, dark.boolValue),
                    @"segmented.pick" : motion(win, @"macos_segmented", @{}, @{}, dark.boolValue)
                };
            }
            NSOperatingSystemVersion v = NSProcessInfo.processInfo.operatingSystemVersion;
            NSDictionary* all = @{
                @"macOS" : [NSString stringWithFormat:@"%ld.%ld.%ld", (long)v.majorVersion, (long)v.minorVersion, (long)v.patchVersion],
                @"colours" : colours(),
                @"fonts" : fonts(),
                @"sizes" : sizes(),
                @"motions" : motions,
                @"defaults" : @{
                    @"animationDurationMs" : @([NSAnimationContext currentContext].duration * 1000),
                    @"doubleClickMs" : @(NSEvent.doubleClickInterval * 1000),
                    @"keyRepeatDelayMs" : @(NSEvent.keyRepeatDelay * 1000),
                    @"keyRepeatMs" : @(NSEvent.keyRepeatInterval * 1000)
                }
            };
            [[NSJSONSerialization dataWithJSONObject:all options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:nil] writeToFile:@(argv[2]) atomically:YES];
            printf("tokens: %s\n", argv[2]);
            return 0;
        }
        if (argc < 2) {
            fprintf(stderr, "usage: MacRef <shots dir> [<component>] | MacRef --tokens <out.json>\n");
            return 2;
        }
        NSString* dir = @(argv[1]);
        NSString* only = argc > 2 ? @(argv[2]) : @"";
        NSArray* files = [[[NSFileManager defaultManager] contentsOfDirectoryAtPath:dir error:nil] sortedArrayUsingSelector:@selector(compare:)];
        for (NSString* f in files)
            if ([f hasSuffix:@".case.json"] && (only.length == 0 || [f hasPrefix:only])) {
                NSString* name = [f substringToIndex:f.length - 10];
                NSDictionary* c = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:f]] options:0 error:nil];
                if (![c[@"component"] hasPrefix:@"macos_"]) continue;
                runCase(win, dir, name);
            }
    }
    return 0;
}
