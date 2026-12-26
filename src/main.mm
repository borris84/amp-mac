/**
 * Copyright (C) 2026, Patrick Perdue, N2DYI
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
/*
 The app: a small window and a menu around the program (program.cpp), which does the
 work on a thread of its own. The control panel is the web page, in the browser.
*/
#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include "program.h"

static Options options;
static NSString* const OPEN_AT_START = @"openControlPanelAtStart";

enum class Port { FREE, ANSWERS, SILENT };

/** What there is on this port of this Mac. (SILENT: something that doesn't take the connection.) */
static Port tryPort(int port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(fd, F_SETFL, O_NONBLOCK);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Port r = Port::FREE;
    if (connect(fd, (sockaddr*)&a, sizeof(a)) == 0)
        r = Port::ANSWERS;
    else if (errno == EINPROGRESS) {
        pollfd p = { fd, POLLOUT, 0 };
        int error = 0;
        socklen_t len = sizeof(error);
        if (poll(&p, 1, 250) <= 0)
            r = Port::SILENT;
        else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) == 0 && error == 0)
            r = Port::ANSWERS;
    }
    close(fd);
    return r;
}

static void* programThread(void*) {
    runProgram(options);
    return nullptr;
}

static void startProgram() {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    // (the bridge keeps large things on the stack)
    pthread_attr_setstacksize(&attr, 16 * 1024 * 1024);
    // Audio every 20 ms: it goes before what isn't urgent
    pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, 0);
    pthread_t t;
    if (pthread_create(&t, &attr, programThread, nullptr) != 0) {
        perror("Unable to start");
        exit(-1);
    }
    pthread_detach(t);
}

/** Asks for the microphone, if the user hasn't been asked before, and then calls done */
static void askForMicrophone(void (^done)(void)) {
    // (for tests: no sound devices, and so no question)
    const char* sound = getenv("AMP_SOUND");
    if (sound && strcmp(sound, "OFF") == 0) {
        dispatch_async(dispatch_get_main_queue(), done);
        return;
    }
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
        setMicrophonePermission(granted);
        dispatch_async(dispatch_get_main_queue(), done);
    }];
}

@interface AppDelegate : NSObject<NSApplicationDelegate>
@end

@implementation AppDelegate {
    NSWindow* _window;
    NSTextField* _status;
    NSTextField* _sound;
    NSButton* _open;
    BOOL _ready;
    BOOL _asked;
    BOOL _opened;
}

- (NSString*)address {
    return [NSString stringWithFormat:@"http://localhost:%d", options.uiPort];
}

- (void)openControlPanel:(id)sender {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:self.address]];
}

- (void)showLog:(id)sender {
    [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:@(logFile().c_str())]];
}

- (void)showSettings:(id)sender {
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:
        @[ [NSURL fileURLWithPath:@(options.cfgFileName.c_str())] ]];
}

- (void)changeOpenAtStart:(NSButton*)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.state == NSControlStateValueOn forKey:OPEN_AT_START];
}

- (void)makeMenu {
    NSMenu* bar = [NSMenu new];
    auto add = [bar](NSString* title) {
        NSMenu* m = [[NSMenu alloc] initWithTitle:title];
        NSMenuItem* i = [bar addItemWithTitle:title action:nil keyEquivalent:@""];
        i.submenu = m;
        return m;
    };
    NSMenu* app = add(@"Ampersand");
    [app addItemWithTitle:@"About Ampersand" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Hide Ampersand" action:@selector(hide:) keyEquivalent:@"h"];
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Quit Ampersand" action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenu* file = add(@"File");
    [file addItemWithTitle:@"Open Control Panel" action:@selector(openControlPanel:) keyEquivalent:@"o"];
    [file addItemWithTitle:@"Show Log" action:@selector(showLog:) keyEquivalent:@"l"];
    [file addItemWithTitle:@"Show Settings File in Finder" action:@selector(showSettings:) keyEquivalent:@""];
    [file addItem:NSMenuItem.separatorItem];
    [file addItemWithTitle:@"Close Window" action:@selector(performClose:) keyEquivalent:@"w"];
    NSMenu* window = add(@"Window");
    [window addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    NSApp.mainMenu = bar;
    NSApp.windowsMenu = window;
}

- (void)makeWindow {
    _status = [NSTextField wrappingLabelWithString:@"Starting..."];
    _sound = [NSTextField wrappingLabelWithString:@""];
    _open = [NSButton buttonWithTitle:@"Open Control Panel" target:self action:@selector(openControlPanel:)];
    _open.keyEquivalent = @"\r";
    _open.enabled = NO;
    NSButton* log = [NSButton buttonWithTitle:@"Show Log" target:self action:@selector(showLog:)];
    NSButton* quit = [NSButton buttonWithTitle:@"Quit" target:NSApp action:@selector(terminate:)];
    NSButton* atStart = [NSButton checkboxWithTitle:@"Open the control panel when Ampersand starts" 
        target:self action:@selector(changeOpenAtStart:)];
    atStart.state = [NSUserDefaults.standardUserDefaults boolForKey:OPEN_AT_START] ? 
        NSControlStateValueOn : NSControlStateValueOff;
    NSStackView* buttons = [NSStackView stackViewWithViews:@[ _open, log, quit ]];
    NSStackView* all = [NSStackView stackViewWithViews:@[ _status, _sound, atStart, buttons ]];
    all.orientation = NSUserInterfaceLayoutOrientationVertical;
    all.alignment = NSLayoutAttributeLeading;
    all.spacing = 14;
    all.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
    [_status.widthAnchor constraintEqualToConstant:420].active = YES;
    [_sound.widthAnchor constraintEqualToConstant:420].active = YES;

    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 460, 200) 
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    _window.title = @"Ampersand";
    _window.releasedWhenClosed = NO;
    _window.contentView = all;
    _window.initialFirstResponder = _open;
    [_window center];
    [_window makeKeyAndOrderFront:nil];
}

/** (only when it is different, so that a screen reader isn't disturbed) */
static void show(NSTextField* field, NSString* text) {
    if (![field.stringValue isEqualToString:text])
        field.stringValue = text;
}

- (void)update {
    if (!_ready && tryPort(options.uiPort) == Port::ANSWERS) {
        _ready = YES;
        _open.enabled = YES;
        show(_status, [NSString stringWithFormat:
            @"Ampersand is running. Its control panel is at %@. Closing this window doesn't stop it.", self.address]);
    }
    // (after the question about the microphone, which the browser would hide)
    if (_ready && _asked && !_opened) {
        _opened = YES;
        if ([NSUserDefaults.standardUserDefaults boolForKey:OPEN_AT_START])
            [self openControlPanel:nil];
    }
    const std::string in = soundInputName(), out = soundOutputName();
    NSString* mic = !_asked ? @"waiting for your permission" : 
        [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] != AVAuthorizationStatusAuthorized ?
        @"not allowed, so nobody can hear you. Allow it in System Settings, Privacy & Security, Microphone" :
        !in.empty() ? @(in.c_str()) : soundInputWanted() ? @"none" : @"off until a node is connected or you press PTT";
    show(_sound, [NSString stringWithFormat:@"Microphone: %@.\nSpeaker: %@.", mic, 
        !out.empty() ? @(out.c_str()) : soundOutputWanted() ? @"none" : @"off until there is something to hear"]);
}

- (void)applicationDidFinishLaunching:(NSNotification*)n {
    [self makeMenu];
    [self makeWindow];
    [NSApp activateIgnoringOtherApps:YES];
    askForMicrophone(^{ self->_asked = YES; });
    [NSTimer scheduledTimerWithTimeInterval:0.5 target:self selector:@selector(update) userInfo:nil repeats:YES];
}

- (BOOL)applicationShouldHandleReopen:(NSApplication*)app hasVisibleWindows:(BOOL)visible {
    [_window makeKeyAndOrderFront:nil];
    return NO;
}

- (void)applicationWillTerminate:(NSNotification*)n {
    // The program's threads are still running: nothing is taken apart under them
    fflush(stdout);
    _exit(0);
}

@end

int main(int argc, const char** argv) {

    options = parseOptions(argc, argv);
    // (written to a connection that has gone: an error, not the end)
    signal(SIGPIPE, SIG_IGN);

    @autoreleasepool {
        [NSUserDefaults.standardUserDefaults registerDefaults:@{ OPEN_AT_START: @YES }];
        // macOS slows down programs that nobody looks at (App Nap): not this one
        static id activity = [NSProcessInfo.processInfo beginActivityWithOptions:
            NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical 
            reason:@"Audio over the network"];
        (void)activity;

        const bool taken = tryPort(options.uiPort) != Port::FREE;
        if (options.console) {
            if (taken) {
                fprintf(stderr, "Port %d is used by another program: choose one with --httpport\n", options.uiPort);
                return -1;
            }
            startProgram();
            askForMicrophone(^{ });
            [NSRunLoop.mainRunLoop addPort:[NSMachPort port] forMode:NSDefaultRunLoopMode];
            while (true)
                [NSRunLoop.mainRunLoop run];
        }

        NSApplication* app = [NSApplication sharedApplication];
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        if (taken) {
            // The next one that is free, unless this one was asked for
            const int asked = options.uiPort;
            for (int p = asked + 1; !options.uiPortGiven && p < asked + 20 && options.uiPort == asked; p++)
                if (tryPort(p) == Port::FREE)
                    options.uiPort = p;
            if (options.uiPort == asked) {
                NSAlert* alert = [NSAlert new];
                alert.messageText = [NSString stringWithFormat:@"Port %d is used by another program", asked];
                alert.informativeText = @"Ampersand's control panel needs it. Quit the other program, or start "
                    "Ampersand with another port (--httpport).";
                [app activateIgnoringOtherApps:YES];
                [alert runModal];
                return -1;
            }
        }
        startProgram();
        static AppDelegate* delegate = [AppDelegate new];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
