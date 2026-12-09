// gputemp.m: a small click-through overlay that shows the GPU temperature and fan speed over everything, also over a game in
// (exclusive) fullscreen, from the file the local.n48temp service writes (/Users/Shared/n48-temp.txt, every 3 s).
// Also the CPU temperature (SMC TC0P). A menu-bar item shows the same text and has: hide / show overlay, corner, quit. No Dock icon (LSUIElement).
//   clang -fobjc-arc -O2 -framework AppKit -framework CoreGraphics -o GPUTemp gputemp.m
#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <IOKit/IOKitLib.h>
// CPU temperature: SMC key TC0P through AppleSMC (published on this Hackintosh by SMCAMDProcessor; readable as a normal user).
typedef struct { uint8_t major, minor, build, reserved; uint16_t release; } SMCVers;
typedef struct { uint16_t version, length; uint32_t cpuPLimit, gpuPLimit, memPLimit; } SMCPLimit;
typedef struct { uint32_t dataSize, dataType; uint8_t dataAttributes; } SMCKeyInfo;
typedef struct { uint32_t key; SMCVers vers; SMCPLimit pLimitData; SMCKeyInfo keyInfo; uint8_t result, status, data8; uint32_t data32; uint8_t bytes[32]; } SMCKeyData;
static io_connect_t gSmc;
static double cpuTemp(void) {
    if (!gSmc) { io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSMC")); if (!s || IOServiceOpen(s, mach_task_self(), 0, &gSmc) != KERN_SUCCESS) { gSmc = 0; return -1; } }
    const uint32_t key = 'T' << 24 | 'C' << 16 | '0' << 8 | 'P';
    SMCKeyData in = {0}, out = {0}; size_t n = sizeof out; in.key = key; in.data8 = 9;
    if (IOConnectCallStructMethod(gSmc, 2, &in, sizeof in, &out, &n) != KERN_SUCCESS || out.result) return -1;
    const uint32_t size = out.keyInfo.dataSize; memset(&in, 0, sizeof in); memset(&out, 0, sizeof out); n = sizeof out;
    in.key = key; in.keyInfo.dataSize = size; in.data8 = 5;
    if (IOConnectCallStructMethod(gSmc, 2, &in, sizeof in, &out, &n) != KERN_SUCCESS || out.result) return -1;
    return (int16_t)(out.bytes[0] << 8 | out.bytes[1]) / 256.0;   // sp78
}
static NSString *const kFile = @"/Users/Shared/n48-temp.txt";
@interface App : NSObject <NSApplicationDelegate>
@property (strong) NSPanel *panel; @property (strong) NSTextField *label; @property (strong) NSStatusItem *item;
@property (strong) NSMenuItem *toggle; @property NSInteger corner;   // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
@end
@implementation App
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    (void)n;
    self.corner = [[NSUserDefaults standardUserDefaults] integerForKey:@"corner"];
    self.panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 360, 34) styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    self.panel.level = CGShieldingWindowLevel() + 1;   // above a captured (exclusive fullscreen) display too
    self.panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
    self.panel.ignoresMouseEvents = YES; self.panel.opaque = NO; self.panel.hasShadow = NO; self.panel.backgroundColor = NSColor.clearColor;
    self.panel.hidesOnDeactivate = NO; self.panel.floatingPanel = YES;
    NSView *bg = [[NSView alloc] initWithFrame:self.panel.contentView.bounds]; bg.wantsLayer = YES;
    bg.layer.backgroundColor = [[NSColor colorWithWhite:0 alpha:0.55] CGColor]; bg.layer.cornerRadius = 7; bg.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [self.panel.contentView addSubview:bg];
    self.label = [NSTextField labelWithString:@"GPU …"]; self.label.frame = NSMakeRect(10, 6, 344, 22);
    self.label.font = [NSFont monospacedDigitSystemFontOfSize:15 weight:NSFontWeightSemibold]; self.label.textColor = NSColor.whiteColor;
    [self.panel.contentView addSubview:self.label];
    self.item = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    self.item.button.title = @"GPU …";
    NSMenu *m = [[NSMenu alloc] init];
    self.toggle = [m addItemWithTitle:@"Göstergeyi gizle" action:@selector(toggleOverlay:) keyEquivalent:@""]; self.toggle.target = self;
    NSArray *names = @[@"Sol üst", @"Sağ üst", @"Sol alt", @"Sağ alt"];
    NSMenu *cm = [[NSMenu alloc] init];
    for (NSInteger i = 0; i < 4; i++) { NSMenuItem *c = [cm addItemWithTitle:names[i] action:@selector(chooseCorner:) keyEquivalent:@""]; c.target = self; c.tag = i; }
    NSMenuItem *ci = [m addItemWithTitle:@"Köşe" action:nil keyEquivalent:@""]; ci.submenu = cm;
    [m addItem:[NSMenuItem separatorItem]];
    NSMenuItem *q = [m addItemWithTitle:@"Çık" action:@selector(terminate:) keyEquivalent:@"q"]; q.target = NSApp;
    self.item.menu = m;
    if ([[NSUserDefaults standardUserDefaults] boolForKey:@"hidden"]) self.toggle.title = @"Göstergeyi göster"; else [self.panel orderFrontRegardless];
    [self place];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(place) name:NSApplicationDidChangeScreenParametersNotification object:nil];
    [NSTimer scheduledTimerWithTimeInterval:1.0 target:self selector:@selector(tick) userInfo:nil repeats:YES];
    [self tick];
}
- (void)place {
    NSScreen *s = NSScreen.screens.firstObject ?: NSScreen.mainScreen; NSRect f = s.frame, w = self.panel.frame; const CGFloat pad = 12;
    CGFloat x = (self.corner == 1 || self.corner == 3) ? NSMaxX(f) - w.size.width - pad : NSMinX(f) + pad;
    CGFloat y = (self.corner >= 2) ? NSMinY(f) + pad : NSMaxY(f) - w.size.height - pad - 30;
    [self.panel setFrameOrigin:NSMakePoint(x, y)];
}
- (void)chooseCorner:(NSMenuItem *)c { self.corner = c.tag; [[NSUserDefaults standardUserDefaults] setInteger:c.tag forKey:@"corner"]; [self place]; }
- (void)toggleOverlay:(id)s {
    (void)s; const BOOL vis = self.panel.isVisible;
    if (vis) [self.panel orderOut:nil]; else { [self place]; [self.panel orderFrontRegardless]; }
    self.toggle.title = vis ? @"Göstergeyi göster" : @"Göstergeyi gizle"; [[NSUserDefaults standardUserDefaults] setBool:vis forKey:@"hidden"];
}
- (void)tick {
    NSString *t = [NSString stringWithContentsOfFile:kFile encoding:NSUTF8StringEncoding error:nil];
    NSDictionary *a = [[NSFileManager defaultManager] attributesOfItemAtPath:kFile error:nil];
    const NSTimeInterval age = a ? -[a.fileModificationDate timeIntervalSinceNow] : 1e9;
    t = [t stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSInteger temp = -1; NSString *fan = nil;
    if (t.length && age < 30) {
        NSScanner *sc = [NSScanner scannerWithString:t]; [sc scanString:@"GPU" intoString:nil]; [sc scanInteger:&temp];
        NSRange r = [t rangeOfString:@"fan "]; if (r.location != NSNotFound) fan = [t substringFromIndex:NSMaxRange(r)];
    }
    const double ct = cpuTemp();
    NSString *cpu = ct >= 0 ? [NSString stringWithFormat:@"CPU %.0f°C", ct] : @"CPU —";
    NSString *gpu = temp >= 0 ? [NSString stringWithFormat:@"GPU %ld°C  ·  %@", (long)temp, [fan stringByReplacingOccurrencesOfString:@"stopped" withString:@"fan durdu"] ?: @""] : @"GPU —";
    NSString *text = [NSString stringWithFormat:@"%@   %@", cpu, gpu];
    const double worst = MAX((double)temp, ct >= 0 ? ct - 5 : -1);   // the 7900X runs hotter by design (Tctl limit 95 C)
    NSColor *col = worst < 0 ? NSColor.grayColor : worst >= 90 ? NSColor.systemRedColor : worst >= 80 ? NSColor.systemOrangeColor : NSColor.systemGreenColor;
    self.label.stringValue = text; self.label.textColor = col;
    self.item.button.title = [NSString stringWithFormat:@"%@ %@", ct >= 0 ? [NSString stringWithFormat:@"C%.0f°", ct] : @"C—", temp >= 0 ? [NSString stringWithFormat:@"G%ld°", (long)temp] : @"G—"];
    if (self.panel.isVisible) [self.panel orderFrontRegardless];   // stay on top of a game that raised its own level
}
@end
int main(void) {
    @autoreleasepool { NSApplication *a = NSApplication.sharedApplication; App *d = [App new]; a.delegate = d; a.activationPolicy = NSApplicationActivationPolicyAccessory; [a run]; }
    return 0;
}
