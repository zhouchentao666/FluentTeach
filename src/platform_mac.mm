// macOS Cocoa backend for FluentTeach (build with build.sh macos on a Mac).
#if defined(__APPLE__)
#include "ft_core.h"
#import <Cocoa/Cocoa.h>
#include <vector>
#include <deque>
#include <chrono>

namespace ft {

static std::deque<Event>* g_queue = nullptr;

@interface FTView : NSView {
@public
    CGImageRef image;
    uint32_t* pixels;
    int pw, ph;
}
@end
@implementation FTView
- (void)drawRect:(NSRect)dirty {
    if (!image) return;
    CGContextRef ctx = (CGContextRef)[[NSGraphicsContext currentContext] graphicsPort];
    CGContextDrawImage(ctx, NSRectToCGRect(self.bounds), image);
}
- (BOOL)acceptsFirstResponder { return YES; }
- (NSPoint)local:(NSEvent*)ev {
    NSPoint p = [self convertPoint:[ev locationInWindow] fromView:nil];
    return NSMakePoint(p.x, self.bounds.size.height - p.y);
}
- (void)push:(Event&)e { e.t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); if (g_queue && g_queue->size() < 512) g_queue->push_back(e); }
- (void)mouseDown:(NSEvent*)ev { Event e; e.kind = EV_DOWN; e.button = 0; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)mouseDragged:(NSEvent*)ev { Event e; e.kind = EV_MOVE; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)mouseUp:(NSEvent*)ev { Event e; e.kind = EV_UP; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)rightMouseDown:(NSEvent*)ev { Event e; e.kind = EV_DOWN; e.button = 1; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)otherMouseDown:(NSEvent*)ev { Event e; e.kind = EV_DOWN; e.button = 2; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)mouseMoved:(NSEvent*)ev { Event e; e.kind = EV_MOVE; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)scrollWheel:(NSEvent*)ev { Event e; e.kind = EV_WHEEL; e.wheel = [ev deltaY]*40.f; NSPoint p=[self local:ev]; e.x=p.x; e.y=p.y; [self push:e]; }
- (void)keyDown:(NSEvent*)ev {
    Event e; e.kind = EV_KEY;
    NSString* s = [ev charactersIgnoringModifiers];
    unichar c = [s length] ? [s characterAtIndex:0] : 0;
    unsigned short code = [ev keyCode];
    e.ctrl = ([ev modifierFlags] & NSEventModifierFlagCommand) != 0;
    e.shift = ([ev modifierFlags] & NSEventModifierFlagShift) != 0;
    e.alt = ([ev modifierFlags] & NSEventModifierFlagOption) != 0;
    if (c >= 'A' && c <= 'Z') e.key = 'a' + (c - 'A');
    else if (c >= 'a' && c <= 'z' || c >= '0' && c <= '9') e.key = c;
    else switch (code) {
        case 53: e.key = VK_FT_ESC; break; case 123: e.key = VK_FT_LEFT; break;
        case 124: e.key = VK_FT_RIGHT; break; case 126: e.key = VK_FT_UP; break;
        case 125: e.key = VK_FT_DOWN; break; case 116: e.key = VK_FT_PGUP; break;
        case 121: e.key = VK_FT_PGDN; break; case 51: e.key = VK_FT_DELETE; break;
        case 49: e.key = VK_FT_SPACE; break; case 122: e.key = VK_FT_F1; break;
        default: return;
    }
    [self push:e];
}
@end

class MacPlatform : public Platform {
public:
    bool init(PlatformConfig& cfg) override {
        @autoreleasepool {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            NSRect frame = NSMakeRect(80, 80, cfg.w, cfg.h);
            NSUInteger style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                               NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
            win_ = [[NSWindow alloc] initWithContentRect:frame styleMask:style backing:NSBackingStoreBuffered defer:NO];
            [win_ setTitle:@"FluentTeach"];
            view_ = [[FTView alloc] initWithFrame:frame];
            [win_ setContentView:view_];
            [win_ makeKeyAndOrderFront:nil];
            [win_ setAcceptsMouseMovedEvents:YES];
            [NSApp activateIgnoringOtherApps:YES];
            g_queue = &queue_;
            w_ = cfg.w; h_ = cfg.h;
            buf_.assign(size_t(w_)*h_, 0);
            view_->pixels = buf_.data(); view_->pw = w_; view_->ph = h_;
        }
        return true;
    }
    uint32_t* framebuffer(int* w, int* h) override { *w = w_; *h = h_; return buf_.data(); }
    double now() override { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    void present() override {
        @autoreleasepool {
            if (view_->image) CGImageRelease(view_->image);
            CGDataProviderRef prov = CGDataProviderCreateWithData(nullptr, buf_.data(), size_t(w_)*h_*4, nullptr);
            CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
            view_->image = CGImageCreate(w_, h_, 8, 32, w_*4, cs,
                        kCGImageAlphaFirst | kCGBitmapByteOrder32Little, prov, nullptr, false, kCGRenderingIntentDefault);
            CGColorSpaceRelease(cs); CGDataProviderRelease(prov);
            [view_ setNeedsDisplay:YES];
            [view_ displayIfNeeded];
        }
    }
    bool poll(Event& ev, int timeoutMs) override {
        @autoreleasepool {
            NSDate* until = [NSDate dateWithTimeIntervalSinceNow:std::max(1, timeoutMs)/1000.0];
            NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until
                            inMode:NSDefaultRunLoopMode dequeue:YES];
            if (e) [NSApp sendEvent:e];
        }
        if (!queue_.empty()) { ev = queue_.front(); queue_.pop_front(); return true; }
        ev = Event(); ev.kind = EV_TICK; ev.t = now();
        return !quit_;
    }
    void setTopmost(bool on) override { [win_ setLevel:on ? NSFloatingWindowLevel : NSNormalWindowLevel]; }
    void setClickThrough(bool on) override { [win_ setIgnoresMouseEvents:on]; }
    void resize(int w, int h, int style) override {
        bool layered = style == WIN_OVERLAY;
        int nw = w, nh = h;
        if (layered || style == WIN_FULLSCREEN) {
            NSRect f = [[NSScreen mainScreen] frame];
            nw = f.size.width; nh = f.size.height; [win_ setFrame:f display:YES];
        }
        [win_ setOpaque:!layered];
        [win_ setBackgroundColor:layered ? [NSColor clearColor] : [NSColor windowBackgroundColor]];
        [win_ setStyleMask:layered ? NSWindowStyleMaskBorderless : NSWindowStyleMaskBorderless];
        setTopmost(layered);
        if (nw != w_ || nh != h_) {
            w_ = nw; h_ = nh; buf_.assign(size_t(w_)*h_, 0);
            view_->pixels = buf_.data(); view_->pw = w_; view_->ph = h_;
            Event e; e.kind = EV_RESIZE; e.newW = w_; e.newH = h_; queue_.push_back(e);
        }
    }
    void openUrl(const char* url) override {
        NSString* s = [NSString stringWithUTF8String:url];
        if (s) [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:s]];
    }
    void quit() override { quit_ = true; [NSApp terminate:nil]; }
private:
    NSWindow* win_ = nil; FTView* view_ = nil;
    std::vector<uint32_t> buf_; int w_ = 0, h_ = 0;
    bool quit_ = false; std::deque<Event> queue_;
};
Platform* createPlatform() { return new MacPlatform(); }

} // namespace ft
#endif
