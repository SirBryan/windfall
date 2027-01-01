// SPDX-License-Identifier: MIT
// Windfall's icon in the menu bar: connects and disconnects the card in the dock, by hand or as soon as macOS finds it. It runs
// `windfall-mac start` and `stop`; windfall-keeper then looks after the card, so quitting the icon leaves the card as it is.
// Its settings, in the defaults of org.windfall.mac:
//   Tools         the folder with windfall-mac, which `windfall-mac install` writes there
//   Automatic     connect the card when it is found, and open at login
//   Disconnected  the card that was disconnected here, so that a new start of the icon leaves it alone until it is plugged in again
//   Starting      the boot in which a start is under way. One from another boot: the Mac went down during a start
// Built with WINDFALL_KERNEL it is for the Raspberry Pi 5 and the Ampere Altra: there the kernel has the driver and the card starts at boot, so
// the icon only shows the card, and has no settings. It expects windfall-nvidia in /usr/local/windfall, and package/org.windfall.load.plist.
#import <AppKit/AppKit.h>
#import <ServiceManagement/ServiceManagement.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <IOKit/IOKitLib.h>
#include <libproc.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/un.h>
#include <unistd.h>

#include "card_work.hpp"

namespace {

#ifdef WINDFALL_KERNEL
constexpr bool kKernel = true;
#else
constexpr bool kKernel = false;
#endif

NSString *boot() {
    char id[64] = {};
    size_t size = sizeof id - 1;
    sysctlbyname("kern.bootsessionuuid", id, &size, nullptr, 0);
    return @(id);
}

// Not through the main queue: that stands still while one of its blocks shows an alert
void on_main(void (^block)(void)) {
    CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, block);
    CFRunLoopWakeUp(CFRunLoopGetMain());
}

uint32_t pci_id(io_service_t service, CFStringRef key) { // of the PCI device that the driver sits on
    uint32_t v = 0;
    NSData *data = CFBridgingRelease(IORegistryEntrySearchCFProperty(service, kIOServicePlane, key, nullptr, kIORegistryIterateRecursively | kIORegistryIterateParents));
    if ([data isKindOfClass:NSData.class] && data.length <= 4) memcpy(&v, data.bytes, data.length);
    return v & 0xffff;
}

// A fan in a box, as the card in the charts page (docs/charts/index.html). Filled while the card runs
NSImage *fan(BOOL filled) {
    NSImage *image = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:YES drawingHandler:^BOOL(NSRect) {
        NSBezierPath *box = [NSBezierPath bezierPathWithRoundedRect:filled ? NSMakeRect(1, 1, 16, 16) : NSMakeRect(1.625, 1.625, 14.75, 14.75) xRadius:3.6 yRadius:3.6];
        [NSColor.blackColor set];
        box.lineWidth = 1.25;
        if (filled) [box fill];
        else [box stroke];
        NSBezierPath *blade = [NSBezierPath bezierPath];
        [blade moveToPoint:NSMakePoint(-59, -117)];
        [blade curveToPoint:NSMakePoint(-101, -302) controlPoint1:NSMakePoint(-83, -185) controlPoint2:NSMakePoint(-100, -250)];
        [blade curveToPoint:NSMakePoint(-80, -340) controlPoint:NSMakePoint(-100, -323)];
        [blade curveToPoint:NSMakePoint(149, -356) controlPoint1:NSMakePoint(-23, -388) controlPoint2:NSMakePoint(57, -402)];
        [blade curveToPoint:NSMakePoint(157, -285) controlPoint1:NSMakePoint(182, -339) controlPoint2:NSMakePoint(183, -310)];
        [blade curveToPoint:NSMakePoint(37, -126) controlPoint1:NSMakePoint(97, -226) controlPoint2:NSMakePoint(52, -165)];
        [blade curveToPoint:NSMakePoint(-59, -117) controlPoint1:NSMakePoint(7, -135) controlPoint2:NSMakePoint(-30, -132)];
        [blade closePath];
        NSAffineTransform *place = [NSAffineTransform transform];
        [place translateXBy:9 yBy:9];
        [place scaleBy:(filled ? 6.6 : 5.4) / 390];
        [place concat];
        NSGraphicsContext.currentContext.compositingOperation = filled ? NSCompositingOperationDestinationOut : NSCompositingOperationSourceOver;
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(-111, -111, 222, 222)] fill];
        NSAffineTransform *turn = [NSAffineTransform transform];
        [turn rotateByDegrees:90];
        for (int i = 0; i < 4; i++, [turn concat]) [blade fill];
        return YES;
    }];
    [image setTemplate:YES];
    image.accessibilityDescription = @"Windfall";
    return image;
}

// What `windfall-amdgpu load` or `windfall-nvidia load` prints, or nil
NSString *run_load(NSString *tool) {
    NSTask *task = [NSTask new];
    NSPipe *out = [NSPipe pipe];
    task.executableURL = [NSURL fileURLWithPath:tool];
    task.arguments = @[@"load"];
    task.standardInput = task.standardError = NSFileHandle.fileHandleWithNullDevice;
    task.standardOutput = out;
    if (![task launchAndReturnError:nil]) return nil;
    NSString *said = [[NSString alloc] initWithData:[out.fileHandleForReading readDataToEndOfFile] encoding:NSUTF8StringEncoding];
    [task waitUntilExit];
    return task.terminationStatus ? nil : said;
}

// The same from launchd's org.windfall.load (package/windfall): there only root may read an AMD card's registers
NSString *ask_load(const char *path) {
    const int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) return nil;
    sockaddr_un to = {.sun_family = AF_UNIX};
    strlcpy(to.sun_path, path, sizeof to.sun_path);
    const timeval limit = {.tv_sec = 5};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    char said[4096];
    size_t n = 0;
    if (!connect(s, reinterpret_cast<const sockaddr *>(&to), sizeof to))
        for (ssize_t r; n < sizeof said && (r = read(s, said + n, sizeof said - n)) > 0;) n += size_t(r);
    close(s);
    return [[NSString alloc] initWithBytes:said length:n encoding:NSUTF8StringEncoding];
}

// "37% · 52 °C", or nil
NSString *read_load(NSString *said) {
    if (!said) return nil;
    const NSRange at = [said rangeOfString:@"load " options:NSBackwardsSearch];
    int percent = -1, celsius = -1;
    if (at.location == NSNotFound || sscanf([said substringFromIndex:at.location].UTF8String, "load %d%%, %d C", &percent, &celsius) != 2) return nil;
    NSMutableArray *parts = [NSMutableArray new];
    if (percent >= 0 && percent <= 100) [parts addObject:[NSString stringWithFormat:@"%d%%", percent]];
    if (celsius > 0 && celsius < 150) [parts addObject:[NSString stringWithFormat:@"%d °C", celsius]];
    return parts.count ? [parts componentsJoinedByString:@" · "] : nil;
}

// Programs that have the card's driver open, without Windfall's own
NSArray<NSString *> *programs(io_service_t service) {
    NSMutableOrderedSet<NSString *> *names = [NSMutableOrderedSet new];
    io_iterator_t children = 0;
    if (IORegistryEntryGetChildIterator(service, kIOServicePlane, &children)) return @[];
    while (const io_object_t child = IOIteratorNext(children)) {
        NSString *creator = CFBridgingRelease(IORegistryEntryCreateCFProperty(child, CFSTR("IOUserClientCreator"), nullptr, 0)); // "pid 123, name"
        IOObjectRelease(child);
        int pid = 0;
        if (![creator isKindOfClass:NSString.class] || sscanf(creator.UTF8String, "pid %d", &pid) != 1 || pid == getpid()) continue;
        char path[PROC_PIDPATHINFO_MAXSIZE] = {};
        proc_pidpath(pid, path, sizeof path);
        NSString *name = @(path).lastPathComponent;
        if (!name.length) continue; // it has ended
        if ([name hasPrefix:@"windfall-"] || [name hasPrefix:@"malum_gpud"]) continue;
        if ([name isEqual:@"Windfall"]) name = @"programs that Windfall opens the driver for"; // helper.c
        else if (NSString *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid].localizedName) name = app;
        [names addObject:name];
    }
    IOObjectRelease(children);
    return names.array;
}

} // namespace

@interface Card : NSObject
@property uint64_t entry; // macOS's number for it: a new one each time it is plugged in
@property(copy) NSString *name;
@property uint32_t vendor, device;
@property(copy) NSString *rom; // the name of our copy of its VBIOS, or nil: it needs none
@property BOOL running;
@property(copy) NSArray<NSString *> *programs;
@end
@implementation Card
+ (Card *)find {
    const io_service_t service = wf_find_accelerator();
    if (!service) return nil;
    Card *c = [Card new];
    uint64_t entry = 0;
    IORegistryEntryGetRegistryEntryID(service, &entry);
    c.entry = entry;
    NSString *model = CFBridgingRelease(IORegistryEntrySearchCFProperty(service, kIOServicePlane, CFSTR("model"), nullptr, kIORegistryIterateRecursively));
    c.name = [model isKindOfClass:NSString.class] ? model : @"Graphics card";
    c.vendor = pci_id(service, CFSTR("vendor-id")), c.device = pci_id(service, CFSTR("device-id"));
    // windfall-amdgpu reads a Polaris card's VBIOS from the card
    if (!kKernel && c.vendor != 0x10de && c.device != 0x67df && c.device != 0x67ef && c.device != 0x67ff)
        c.rom = [NSString stringWithFormat:@"%04x-%04x-%04x-%04x.rom", c.vendor, c.device, pci_id(service, CFSTR("subsystem-vendor-id")),
                                           pci_id(service, CFSTR("subsystem-id"))];
    if (!kKernel) c.programs = programs(service); // there every app that uses Metal has it open, and nothing disconnects it
    IOObjectRelease(service);
    c.running = windfall::mac::card_work().has_value();
    return c;
}
@end

static void changed(void *menu, io_iterator_t found);

@interface Menu : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end
@implementation Menu {
    NSStatusItem *_item;
    dispatch_queue_t _looker; // asks the driver, which may take a while to answer
    BOOL _looking, _lookAgain;
    BOOL _needsRom;    // the VBIOS could not be read from the card
    Card *_card;
    uint64_t _seen;    // the last card that we connected, or decided not to
    int _failures;     // automatic starts in a row: a start can make macOS find the card anew, and must not go on forever
    int _start;        // the number of the last one
    NSString *_busy;   // what we are doing, or nil
    NSString *_problem;
    IONotificationPortRef _port;
    NSTimer *_loadTimer; // only while the menu is open
    NSMenuItem *_loadItem;
    NSString *_load;     // how busy the card is and its temperature, or nil
    BOOL _loading;
}

- (NSUserDefaults *)settings { return NSUserDefaults.standardUserDefaults; }
- (BOOL)automatic { return [self.settings boolForKey:@"Automatic"]; }
- (NSString *)mark:(Card *)c { return [NSString stringWithFormat:@"%@ %llu", boot(), c.entry]; }

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    _looker = dispatch_queue_create("windfall.look", nullptr);
    _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    _item.menu = [NSMenu new];
    _item.menu.delegate = self;
    _item.menu.autoenablesItems = NO;
    [self show];
    if (!kKernel) [self setUpAutomatic];

    _port = IONotificationPortCreate(kIOMainPortDefault);
    IONotificationPortSetDispatchQueue(_port, dispatch_get_main_queue());
    for (const char *what : {kIOFirstMatchNotification, kIOTerminatedNotification}) {
        io_iterator_t found = 0;
        if (!IOServiceAddMatchingNotification(_port, what, IOServiceNameMatching(WF_SERVICE_CLASS), changed, (__bridge void *)self, &found)) changed(nullptr, found);
    }
    NSTimer *timer = [NSTimer scheduledTimerWithTimeInterval:5 target:self selector:@selector(look) userInfo:nil repeats:YES]; // started in Terminal, for one
    timer.tolerance = 2;
    [self look];
}
- (void)setUpAutomatic {
    NSString *starting = [self.settings stringForKey:@"Starting"];
    [self.settings removeObjectForKey:@"Starting"];
    if (starting && ![starting isEqual:boot()]) {
        [self.settings setBool:NO forKey:@"Automatic"];
        _problem = @"The Mac went down while the card was starting, so Windfall doesn't connect it automatically any more. You can turn that on again in the menu.";
    }
    if (![self.settings objectForKey:@"Automatic"]) {
        NSAlert *alert = [NSAlert new];
        alert.messageText = @"Connect the graphics card automatically?";
        alert.informativeText = @"Windfall then opens at login and connects the card whenever it's in the dock. Your Mac doesn't go to sleep by itself while the "
                                @"card is connected. You can change this in the menu bar.";
        [alert addButtonWithTitle:@"Connect Automatically"];
        [alert addButtonWithTitle:@"Only When I Ask"];
        [self setAutomatic:[self ask:alert] == NSAlertFirstButtonReturn];
    } else if (self.automatic && SMAppService.mainAppService.status != SMAppServiceStatusRequiresApproval) { // that: turned off in System Settings
        NSError *error = nil; // an update is another app to macOS
        if (![SMAppService.mainAppService registerAndReturnError:&error]) NSLog(@"not opened at login: %@", error);
    }
}
static void changed(void *menu, io_iterator_t found) {
    while (const io_object_t o = IOIteratorNext(found)) IOObjectRelease(o); // it reports again only once this is empty
    if (menu) [(__bridge Menu *)menu look];
}
- (void)applicationWillTerminate:(NSNotification *)note { [self.settings removeObjectForKey:@"Starting"]; }

// --- what is there

- (void)look {
    if (_looking) { _lookAgain = YES; return; }
    _looking = YES, _lookAgain = NO;
    dispatch_async(_looker, ^{
        Card *c = [Card find];
        on_main(^{
            self->_looking = NO;
            [self found:c];
            if (self->_lookAgain) [self look];
        });
    });
}

- (void)found:(Card *)c {
    _card = c;
    if (!c.running) _load = nil;
    const BOOL fresh = c && c.entry != _seen;
    if (fresh) _seen = c.entry;
    if (!_busy && !kKernel) {
        if (c.running) _failures = 0, _problem = nil;
        else if (fresh && self.automatic && _failures < 3 && ![[self.settings stringForKey:@"Disconnected"] isEqual:[self mark:c]]) [self connect:YES];
    }
    [self show];
}

- (void)show {
    NSImage *image = _problem ? [NSImage imageWithSystemSymbolName:@"exclamationmark.triangle" accessibilityDescription:@"Windfall"] : fan(_card.running);
    _item.button.image = image;
    _item.button.appearsDisabled = !_card && !_problem;
    _item.button.toolTip = [self state];
    [self fill];
}
- (NSString *)state {
    if (_busy) return _busy;
    if (!_card) return kKernel ? @"No graphics card" : @"No graphics card in the dock";
    if (kKernel) return [NSString stringWithFormat:_card.running ? @"%@: running" : @"%@: not running", _card.name];
    return [NSString stringWithFormat:_card.running ? @"%@: connected" : @"%@: not connected", _card.name];
}

// --- the menu

- (NSMenuItem *)add:(NSString *)title action:(SEL)action {
    NSMenuItem *item = [_item.menu addItemWithTitle:title action:action keyEquivalent:@""];
    item.target = self;
    item.enabled = action != nil;
    return item;
}
// A line to read: clicking it only closes the menu. macOS greys out a disabled item, whatever color its text has
- (NSMenuItem *)line:(NSString *)text {
    NSMenuItem *item = [self add:text action:nil];
    item.enabled = YES;
    return item;
}
- (void)fill {
    [_item.menu removeAllItems];
    _loadItem = nil;
    if (kKernel) [self line:[@"Windfall " stringByAppendingString:[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @""]];
    [self line:[self state]];
    if (_card.running && !_busy) {
        _loadItem = [self line:_load ?: @""];
        _loadItem.hidden = !_load;
        if (_card.programs.count) [self line:[@"In use by " stringByAppendingString:[_card.programs componentsJoinedByString:@", "]]];
        if (!kKernel) [self line:@"Mac will not sleep until Disconnected"];
    }
    if (_problem) {
        if ([_problem containsString:@"the driver from before the update"]) [self line:@"Restart the Mac to finish Windfall's update"]; // windfall-mac's REPLUG
        [self add:@"What Went Wrong…" action:@selector(explain)];
    }
    [_item.menu addItem:NSMenuItem.separatorItem];
    if (!kKernel) [self addConnect];
    [self add:_card.running && !kKernel ? @"Quit (the Card Stays Connected)" : @"Quit" action:@selector(quit)];
}
- (void)addConnect {
    if (_card.running) [self add:@"Disconnect" action:_busy ? nil : @selector(disconnect)];
    else [self add:@"Connect" action:_busy || !_card ? nil : @selector(connectNow)];
    [self add:@"Connect Automatically" action:@selector(toggleAutomatic)].state = self.automatic ? NSControlStateValueOn : NSControlStateValueOff;
    if (_needsRom && _card.rom && !_card.running) [self add:@"Choose the Card's VBIOS File…" action:_busy ? nil : @selector(chooseRom)];
    [_item.menu addItem:NSMenuItem.separatorItem];
}
- (void)menuWillOpen:(NSMenu *)menu {
    [self look];
    [self readLoad];
    _loadTimer = [NSTimer timerWithTimeInterval:2 target:self selector:@selector(readLoad) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:_loadTimer forMode:NSRunLoopCommonModes]; // an open menu has a mode of its own
}
- (void)menuDidClose:(NSMenu *)menu {
    [_loadTimer invalidate];
    _loadTimer = nil;
}
- (void)readLoad {
    NSString *folder = kKernel ? @"/usr/local/windfall" : [self.settings stringForKey:@"Tools"];
    if (_loading || _busy || !_card.running || !folder) return;
    _loading = YES;
    const BOOL nvidia = _card.vendor == 0x10de;
    NSString *tool = [folder stringByAppendingPathComponent:nvidia ? @"windfall-nvidia" : @"windfall-amdgpu"];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *load = read_load(kKernel && !nvidia ? ask_load("/var/run/windfall-load.sock") : run_load(tool));
        on_main(^{
            self->_loading = NO;
            self->_load = self->_card.running ? load : nil;
            self->_loadItem.title = self->_load ?: @"";
            self->_loadItem.hidden = !self->_load;
        });
    });
}
- (void)quit { [NSApp terminate:nil]; }
- (void)explain { [self tell:@"The graphics card" text:_problem]; }

- (NSModalResponse)ask:(NSAlert *)alert {
    [NSApp activate];
    alert.window.level = NSFloatingWindowLevel;
    return [alert runModal];
}
- (void)tell:(NSString *)title text:(NSString *)text {
    NSAlert *alert = [NSAlert new];
    alert.messageText = title;
    alert.informativeText = text ?: @"";
    [self ask:alert];
}

- (void)toggleAutomatic {
    [self setAutomatic:!self.automatic];
    if (self.automatic && _card && !_card.running && !_busy) [self connect:NO];
    [self show];
}
- (void)setAutomatic:(BOOL)on {
    [self.settings setBool:on forKey:@"Automatic"];
    _failures = 0;
    SMAppService *login = SMAppService.mainAppService;
    NSError *error = nil;
    if (!on) { [login unregisterAndReturnError:nil]; return; }
    if (![login registerAndReturnError:&error] && login.status != SMAppServiceStatusRequiresApproval)
        [self tell:@"Windfall won't open at login" text:error.localizedDescription];
    else if (login.status == SMAppServiceStatusRequiresApproval) [SMAppService openSystemSettingsLoginItems];
}

// --- the VBIOS

- (NSURL *)romFile:(Card *)c {
    NSURL *support = [NSFileManager.defaultManager URLForDirectory:NSApplicationSupportDirectory inDomain:NSUserDomainMask appropriateForURL:nil create:YES error:nil];
    return [[support URLByAppendingPathComponent:@"Windfall/VBIOS"] URLByAppendingPathComponent:c.rom];
}
- (void)chooseRom { if (_card.rom) [self chooseRomFor:_card]; }

// Keeps a copy of the file. NO: there is none
- (BOOL)chooseRomFor:(Card *)c {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = [NSString stringWithFormat:@"Choose the VBIOS file of the %@. Windfall keeps a copy for the next time.", c.name];
    panel.prompt = @"Choose";
    panel.allowedContentTypes = @[UTTypeData];
    [NSApp activate];
    if ([panel runModal] != NSModalResponseOK) return NO;
    NSError *error = nil;
    NSData *data = [NSData dataWithContentsOfURL:panel.URL options:0 error:&error];
    NSString *wrong = data ? [self romProblem:data card:c] : error.localizedDescription;
    NSURL *file = [self romFile:c];
    if (!wrong && !([NSFileManager.defaultManager createDirectoryAtURL:file.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:&error] &&
                    [data writeToURL:file options:NSDataWritingAtomic error:&error]))
        wrong = error.localizedDescription;
    if (wrong) [self tell:@"Windfall can't use this file" text:wrong];
    return !wrong;
}
// The path of our copy, after asking for the file if there is none yet. nil: there is still none
- (NSString *)romFor:(Card *)c {
    NSString *file = [self romFile:c].path;
    if ([NSFileManager.defaultManager fileExistsAtPath:file]) return file;
    NSAlert *alert = [NSAlert new];
    alert.messageText = [NSString stringWithFormat:@"The %@ needs its VBIOS file", c.name];
    alert.informativeText = @"Windfall couldn't read the VBIOS from the card. It can use a copy in a file: Windfall's README says how to get one. You choose "
                            @"it once for each card.";
    [alert addButtonWithTitle:@"Choose File…"];
    [alert addButtonWithTitle:@"Not Now"];
    return [self ask:alert] == NSAlertFirstButtonReturn && [self chooseRomFor:c] ? file : nil;
}
- (NSString *)romProblem:(NSData *)data card:(Card *)c {
    const auto *b = static_cast<const uint8_t *>(data.bytes);
    const size_t at = data.length >= 512 ? size_t(b[0x18] | b[0x19] << 8) : 0;
    if (data.length < 512 || b[0] != 0x55 || b[1] != 0xaa || at + 8 > data.length || memcmp(b + at, "PCIR", 4)) return @"It isn't a VBIOS.";
    const unsigned vendor = b[at + 4] | b[at + 5] << 8, device = b[at + 6] | b[at + 7] << 8;
    if (vendor == c.vendor && device == c.device) return nil;
    return [NSString stringWithFormat:@"It's the VBIOS of another card (%04x:%04x). Yours is %04x:%04x.", vendor, device, c.vendor, c.device];
}

// --- start and stop

- (void)run:(NSArray<NSString *> *)words then:(void (^)(BOOL ok, NSString *said))then {
    NSString *folder = [self.settings stringForKey:@"Tools"], *tool = [folder stringByAppendingPathComponent:@"windfall-mac"];
    if (!tool || ![NSFileManager.defaultManager isExecutableFileAtPath:tool])
        return then(NO, [NSString stringWithFormat:@"Windfall's folder isn't at %@ any more. Run './windfall-mac install' again in the folder where it is now.", folder ?: @"its place"]);
    // A file: what the card's background programs inherit must not keep us waiting
    NSURL *log = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"windfall-menu.log"]];
    [NSData.data writeToURL:log atomically:NO];
    NSTask *task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:tool];
    task.arguments = words;
    task.standardInput = NSFileHandle.fileHandleWithNullDevice;
    task.standardOutput = task.standardError = [NSFileHandle fileHandleForWritingToURL:log error:nil];
    task.terminationHandler = ^(NSTask *t) {
        NSString *said = [[NSString alloc] initWithData:[NSData dataWithContentsOfURL:log] ?: NSData.data encoding:NSUTF8StringEncoding] ?: @"";
        NSArray *lines = [[said stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] componentsSeparatedByString:@"\n"];
        if (lines.count > 12) lines = [lines subarrayWithRange:NSMakeRange(lines.count - 12, 12)];
        const BOOL ok = t.terminationReason == NSTaskTerminationReasonExit && !t.terminationStatus;
        on_main(^{ then(ok, [lines componentsJoinedByString:@"\n"]); });
    };
    NSError *error = nil;
    if (![task launchAndReturnError:&error]) then(NO, error.localizedDescription);
}

- (void)connectNow { [self connect:NO]; }
- (void)connect:(BOOL)automatic {
    Card *c = _card;
    if (_busy || !c) return;
    _busy = [NSString stringWithFormat:@"%@: connecting…", c.name]; // also while a question is open
    _problem = nil;
    if (!automatic) _failures = 0;
    [self.settings removeObjectForKey:@"Disconnected"];
    [self.settings setObject:boot() forKey:@"Starting"];
    [self.settings synchronize]; // before the card can take the Mac down
    [self show];
    [self start:@[@"start"] automatic:automatic again:YES];
}
- (void)start:(NSArray<NSString *> *)words automatic:(BOOL)automatic again:(BOOL)again {
    const int number = ++_start;
    [self run:words then:^(BOOL ok, NSString *said) {
        Card *c = self->_card;
        if (!ok && c.rom && words.count == 1 && [said containsString:@"could not read the VBIOS from the card"]) { // with a file, then
            self->_needsRom = YES;
            [self.settings removeObjectForKey:@"Starting"]; // the question can stay open for long
            NSString *file = [self romFor:c];
            if (!file) {
                self->_busy = nil;
                return [self look];
            }
            [self.settings setObject:boot() forKey:@"Starting"];
            return [self start:@[@"start", file] automatic:automatic again:YES];
        }
        if (!ok && again && [said containsString:@"The card did not start"]) return [self start:words automatic:automatic again:NO]; // that one resets it first
        self->_busy = nil;
        const auto over = ^{ if (number == self->_start) [self.settings removeObjectForKey:@"Starting"]; };
        if (ok) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC), dispatch_get_main_queue(), over);
        else over();
        // Terminal was faster, or the keeper brings it back after a sleep
        if (!ok && !(automatic && [said containsString:@"is running already"])) {
            self->_problem = said;
            if (automatic) self->_failures++;
            else [self tell:@"The graphics card didn't connect" text:said];
        }
        [self look];
    }];
}

- (void)disconnect {
    if (_busy || !_card) return;
    Card *c = _card;
    if (c.programs.count) {
        NSAlert *alert = [NSAlert new];
        alert.messageText = @"Programs are using the graphics card";
        alert.informativeText = [NSString stringWithFormat:@"%@ will get errors or quit, and can lose work that isn't saved.", [c.programs componentsJoinedByString:@", "]];
        [alert addButtonWithTitle:@"Disconnect"];
        [alert addButtonWithTitle:@"Cancel"];
        if ([self ask:alert] != NSAlertFirstButtonReturn || _busy) return;
    }
    _busy = [NSString stringWithFormat:@"%@: disconnecting…", c.name];
    _problem = nil;
    [self.settings setObject:[self mark:c] forKey:@"Disconnected"];
    [self show];
    [self run:@[@"stop"] then:^(BOOL ok, NSString *said) {
        self->_busy = nil;
        if (!ok) {
            self->_problem = said;
            [self tell:@"The graphics card didn't stop cleanly" text:said];
        }
        [self look];
    }];
}
@end

extern "C" int menu(void) {
    @autoreleasepool {
        static Menu *delegate; // the app holds it weakly
        delegate = [Menu new];
        NSApplication.sharedApplication.delegate = delegate;
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp run];
    }
    return 0;
}
