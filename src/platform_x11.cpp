#if defined(__linux__) && !defined(_WIN32)
#include "ft_core.h"
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <vector>
#include <deque>
#include <chrono>
#include <cstring>
#include <algorithm>
#include <unistd.h>
#include <dlfcn.h>

namespace ft {

class X11Platform : public Platform {
public:
    bool init(PlatformConfig& cfg) override {
        dpy_ = XOpenDisplay(nullptr);
        if (!dpy_) return false;
        screen_ = DefaultScreen(dpy_);
        Visual* vis = DefaultVisual(dpy_, screen_);
        int depth = DefaultDepth(dpy_, screen_);
        w_ = cfg.w; h_ = cfg.h;
        win_ = XCreateSimpleWindow(dpy_, RootWindow(dpy_, screen_), 60, 40, w_, h_, 0, 0,
                                   depth == 24 ? 0x1b1d23 : 0xffffff);
        XStoreName(dpy_, win_, cfg.title);
        XSelectInput(dpy_, win_, ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                     ButtonReleaseMask | PointerMotionMask | StructureNotifyMask | FocusChangeMask);
        wmDelete_ = XInternAtom(dpy_, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(dpy_, win_, &wmDelete_, 1);
        XMapWindow(dpy_, win_);
        XFlush(dpy_);
        gc_ = XCreateGC(dpy_, win_, 0, nullptr);
        alloc(w_, h_, vis, depth);
        return true;
    }
    uint32_t* framebuffer(int* w, int* h) override { *w = w_; *h = h_; return buf_.data(); }
    double now() override {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void present() override {
        if (!img_ || buf_.empty()) return;
        img_->data = (char*)buf_.data();
        XPutImage(dpy_, win_, gc_, img_, 0, 0, 0, 0, w_, h_);
        XFlush(dpy_);
    }
    bool poll(Event& ev, int timeoutMs) override {
        while (XPending(dpy_)) {
            XEvent xe; XNextEvent(dpy_, &xe);
            handle(xe);
        }
        XFlush(dpy_);
        if (!queue_.empty()) { ev = queue_.front(); queue_.pop_front(); return true; }
        if (timeoutMs > 0) usleep(std::min(timeoutMs, 16) * 1000);
        ev = Event(); ev.kind = EV_TICK; ev.t = now();
        return !quit_;
    }
    void setTopmost(bool on) override {
        topmost_ = on;
        if (!dpy_) return;
        Atom state = XInternAtom(dpy_, "_NET_WM_STATE", False);
        Atom above = XInternAtom(dpy_, "_NET_WM_STATE_ABOVE", False);
        Atom type = XA_ATOM;
        XChangeProperty(dpy_, win_, state, type, 32, PropModeReplace,
                        on ? (unsigned char*)&above : nullptr, on ? 1 : 0);
        if (on) XRaiseWindow(dpy_, win_);
        XFlush(dpy_);
    }
    void setClickThrough(bool on) override { click_ = on; }  // compositor-dependent on X11
    void setPassthrough(bool on, const Rect& keep) override {
        passthrough_ = on;
        // XShape input shape, loaded dynamically so no extra link dependency.
        struct XR { short x, y; unsigned short w, h; };
        typedef void (*ShapeFn)(Display*, Window, int, int, int, XR*, int, int, int);
        static void* lib = dlopen("libXext.so.6", RTLD_LAZY);
        static ShapeFn fn = lib ? (ShapeFn)dlsym(lib, "XShapeCombineRectangles") : nullptr;
        if (!fn || !win_) return;
        XR r = on ? XR{short(keep.x), short(keep.y), (unsigned short)keep.w, (unsigned short)keep.h}
                  : XR{0, 0, (unsigned short)w_, (unsigned short)h_};
        fn(dpy_, win_, 2 /*ShapeInput*/, 0, 0, &r, 1, 0 /*ShapeSet*/, 0);
        XFlush(dpy_);
    }
    void resize(int w, int h, int style) override {
        bool layered = style == WIN_OVERLAY;
        layered_ = layered;
        int nw = w, nh = h;
        if (layered || style == WIN_FULLSCREEN) {
            nw = DisplayWidth(dpy_, screen_); nh = DisplayHeight(dpy_, screen_);
        }
        XMoveResizeWindow(dpy_, win_, 0, 0, nw, nh);
        XFlush(dpy_);
        if (nw != w_ || nh != h_) {
            alloc(nw, nh, DefaultVisual(dpy_, screen_), DefaultDepth(dpy_, screen_));
            Event e; e.kind = EV_RESIZE; e.newW = nw; e.newH = nh; push(e);
        }
        setTopmost(topmost_);
    }
    bool auxWindow(bool on, int w, int h) override {
        if (!dpy_) return false;
        if (!on) {
            if (auxWin_) { XDestroyWindow(dpy_, auxWin_); auxWin_ = 0; }
            if (auxImg_) { auxImg_->data = nullptr; XDestroyImage(auxImg_); auxImg_ = nullptr; }
            if (auxGC_) { XFreeGC(dpy_, auxGC_); auxGC_ = nullptr; }
            auxBuf_.clear(); auxW_ = auxH_ = 0;
            XFlush(dpy_);
            return true;
        }
        if (!auxWin_) {
            int sw = DisplayWidth(dpy_, screen_), sh = DisplayHeight(dpy_, screen_);
            auxW_ = w; auxH_ = h;
            auxWin_ = XCreateSimpleWindow(dpy_, RootWindow(dpy_, screen_),
                                          (sw-w)/2, (sh-h)/2, w, h, 0, 0, 0xf7f9fd);
            XStoreName(dpy_, auxWin_, "FluentTeach - Settings");
            XSelectInput(dpy_, auxWin_, ExposureMask | KeyPressMask | ButtonPressMask |
                         ButtonReleaseMask | PointerMotionMask | StructureNotifyMask);
            XSetWMProtocols(dpy_, auxWin_, &wmDelete_, 1);
            XSetTransientForHint(dpy_, auxWin_, win_);
            XMapWindow(dpy_, auxWin_);
            Atom st = XInternAtom(dpy_, "_NET_WM_STATE", False);
            Atom above = XInternAtom(dpy_, "_NET_WM_STATE_ABOVE", False);
            XChangeProperty(dpy_, auxWin_, st, XA_ATOM, 32, PropModeReplace, (unsigned char*)&above, 1);
            XRaiseWindow(dpy_, auxWin_);
            XFlush(dpy_);
            auxGC_ = XCreateGC(dpy_, auxWin_, 0, nullptr);
            auxBuf_.assign(size_t(w)*h, 0xfffcfdff);
            auxImg_ = XCreateImage(dpy_, DefaultVisual(dpy_, screen_), DefaultDepth(dpy_, screen_),
                                  ZPixmap, 0, nullptr, w, h, 32, 0);
            if (auxImg_) { auxImg_->data = (char*)auxBuf_.data(); auxImg_->byte_order = LSBFirst; }
        }
        return auxWin_ != 0;
    }
    uint32_t* auxFramebuffer(int* w, int* h) override { *w = auxW_; *h = auxH_; return auxBuf_.empty() ? nullptr : auxBuf_.data(); }
    void auxPresent() override {
        if (!auxWin_ || !auxImg_ || auxBuf_.empty()) return;
        auxImg_->data = (char*)auxBuf_.data();
        XPutImage(dpy_, auxWin_, auxGC_, auxImg_, 0, 0, 0, 0, auxW_, auxH_);
        XFlush(dpy_);
    }
    void openUrl(const char* url) override { (void)url; }  // no desktop integration on headless X11
    void quit() override { quit_ = true; }

private:
    void alloc(int w, int h, Visual* vis, int depth) {
        w_ = w; h_ = h;
        buf_.assign(size_t(w)*h, 0xff1b1d23);
        if (img_) { img_->data = nullptr; XDestroyImage(img_); img_ = nullptr; }
        int bpp = depth >= 24 ? 32 : 32;
        img_ = XCreateImage(dpy_, vis, depth, ZPixmap, 0, nullptr, w, h, bpp, 0);
        if (img_) { img_->data = (char*)buf_.data(); img_->byte_order = LSBFirst; }
    }
    void push(Event e) { e.t = now(); if (queue_.size() < 512) queue_.push_back(e); }
    int mapKey(KeySym k) {
        if (k >= XK_A && k <= XK_Z) return int('a' + (k - XK_A));
        if (k >= XK_a && k <= XK_z) return int(k);
        if (k >= XK_0 && k <= XK_9) return int('0' + (k - XK_0));
        switch (k) {
        case XK_Escape: return VK_FT_ESC; case XK_Left: return VK_FT_LEFT; case XK_Right: return VK_FT_RIGHT;
        case XK_Up: return VK_FT_UP; case XK_Down: return VK_FT_DOWN;
        case XK_Prior: return VK_FT_PGUP; case XK_Next: return VK_FT_PGDN;
        case XK_Delete: return VK_FT_DELETE; case XK_Tab: return VK_FT_TAB;
        case XK_Return: return VK_FT_ENTER; case XK_F1: return VK_FT_F1; case XK_space: return VK_FT_SPACE;
        default: return 0;
        }
    }
    void handle(const XEvent& xe) {
        Event e; e.kind = EV_NONE;
        bool aux = auxWin_ && xe.xany.window == auxWin_;
        e.aux = aux;
        if (aux && xe.type == ClientMessage && (Atom)xe.xclient.data.l[0] == wmDelete_) {
            e.kind = EV_AUXCLOSE; push(e);
            XUnmapWindow(dpy_, auxWin_); XFlush(dpy_); return;
        }
        switch (xe.type) {
        case KeyPress: {
            e.kind = EV_KEY;
            KeySym k = XLookupKeysym((XKeyEvent*)&xe.xkey, 0);
            e.key = mapKey(k);
            e.ctrl = (xe.xkey.state & ControlMask) != 0;
            e.shift = (xe.xkey.state & ShiftMask) != 0;
            e.alt = (xe.xkey.state & Mod1Mask) != 0;
            break;
        }
        case ButtonPress:
            if (xe.xbutton.button == 4 || xe.xbutton.button == 5) {
                e.kind = EV_WHEEL; e.wheel = xe.xbutton.button == 4 ? 120.f : -120.f;
            } else { e.kind = EV_DOWN; e.button = xe.xbutton.button == 1 ? 0 : xe.xbutton.button == 3 ? 1 : 2; }
            e.x = xe.xbutton.x; e.y = xe.xbutton.y; break;
        case ButtonRelease:
            if (xe.xbutton.button == 4 || xe.xbutton.button == 5) break;
            e.kind = EV_UP; e.x = xe.xbutton.x; e.y = xe.xbutton.y; break;
        case MotionNotify: e.kind = EV_MOVE; e.x = xe.xmotion.x; e.y = xe.xmotion.y; break;
        case ConfigureNotify:
            if (xe.xany.window != win_) break;
            if (xe.xconfigure.width > 16 && xe.xconfigure.height > 16 &&
                (xe.xconfigure.width != w_ || xe.xconfigure.height != h_)) {
                alloc(xe.xconfigure.width, xe.xconfigure.height, DefaultVisual(dpy_, screen_), DefaultDepth(dpy_, screen_));
                e.kind = EV_RESIZE; e.newW = xe.xconfigure.width; e.newH = xe.xconfigure.height;
            }
            break;
        case ClientMessage:
            if (!aux && (Atom)xe.xclient.data.l[0] == wmDelete_) { quit_ = true; e.kind = EV_QUIT; }
            break;
        case DestroyNotify: if (xe.xany.window == win_) { quit_ = true; e.kind = EV_QUIT; } break;
        default: break;
        }
        if (e.kind != EV_NONE) push(e);
    }

    Display* dpy_ = nullptr; int screen_ = 0; Window win_ = 0; GC gc_ = nullptr;
    XImage* img_ = nullptr; Atom wmDelete_ = 0;
    std::vector<uint32_t> buf_; int w_ = 0, h_ = 0;
    Window auxWin_ = 0; GC auxGC_ = nullptr; XImage* auxImg_ = nullptr;
    std::vector<uint32_t> auxBuf_; int auxW_ = 0, auxH_ = 0;
    bool layered_ = false, topmost_ = false, click_ = false, passthrough_ = false, quit_ = false;
    std::deque<Event> queue_;
};

Platform* createPlatform() { return new X11Platform(); }

} // namespace ft
#endif
