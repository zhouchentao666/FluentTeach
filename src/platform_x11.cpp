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
#include <fstream>
#include <sys/stat.h>
#include <cstdio>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/videodev2.h>
#include <dirent.h>

namespace ft {

// freedesktop.org autostart: ~/.config/autostart/FluentTeach.desktop
static std::string autoStartPath() { return homeDir() + "/.config/autostart/FluentTeach.desktop"; }
static std::string selfExePath() {
    char b[4096] = {};
    ssize_t n = readlink("/proc/self/exe", b, sizeof(b) - 1);
    if (n > 0) { b[n] = 0; return b; }
    return "FluentTeach";
}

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
        // Without an explicit focus the overlay receives no key events at all
        // (Esc, F1, shortcuts) on minimal / no-WM X11 sessions.
        XSetInputFocus(dpy_, win_, RevertToPointerRoot, CurrentTime);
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
    void setPassthroughRects(bool on, const std::vector<Rect>& rects) override {
        passthrough_ = on;
        shapeCombine(on, rects);
    }
    void setPassthrough(bool on, const Rect& keep) override {
        passthrough_ = on;
        std::vector<Rect> v; if (on) v.push_back(keep);
        shapeCombine(on, v);
        // (kept for API compatibility; shapeCombine does the real work)
        (void)keep;
    }
    void shapeCombine(bool on, const std::vector<Rect>& rects) {
        struct XR { short x, y; unsigned short w, h; };
        typedef void (*ShapeFn)(Display*, Window, int, int, int, XR*, int, int, int);
        static void* lib = dlopen("libXext.so.6", RTLD_LAZY);
        static ShapeFn fn = lib ? (ShapeFn)dlsym(lib, "XShapeCombineRectangles") : nullptr;
        if (!fn || !win_) return;
        std::vector<XR> rs;
        if (on) for (const Rect& r : rects)
            rs.push_back(XR{short(r.x), short(r.y), (unsigned short)std::max(1,r.w), (unsigned short)std::max(1,r.h)});
        else rs.push_back(XR{0, 0, (unsigned short)w_, (unsigned short)h_});
        fn(dpy_, win_, 2 /*ShapeInput*/, 0, 0, rs.data(), int(rs.size()), 0 /*ShapeSet*/, 0);
        XFlush(dpy_);
    }
    void auxStartDrag(int sx, int sy) override {
        grabX_ = sx - auxWinX_; grabY_ = sy - auxWinY_;
    }
    void auxDrag(int sx, int sy) override {
        if (!auxWin_) return;
        // Absolute target from the platform's own tracked position: no
        // XGetWindowAttributes round trip (whose stale value caused drift).
        auxWinX_ = sx - grabX_; auxWinY_ = sy - grabY_;
        XMoveWindow(dpy_, auxWin_, auxWinX_, auxWinY_);
        XFlush(dpy_);
    }
    void auxMove(int dx, int dy) override { auxDrag(auxWinX_ + grabX_ + dx, auxWinY_ + grabY_ + dy); }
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
            XSetInputFocus(dpy_, win_, RevertToPointerRoot, CurrentTime);
            XFlush(dpy_);
            return true;
        }
        if (!auxWin_) {
            int sw = DisplayWidth(dpy_, screen_), sh = DisplayHeight(dpy_, screen_);
            auxW_ = w; auxH_ = h;
            auxWinX_ = (sw-w)/2; auxWinY_ = (sh-h)/2;
            auxWin_ = XCreateSimpleWindow(dpy_, RootWindow(dpy_, screen_),
                                          auxWinX_, auxWinY_, w, h, 0, 0, 0xf7f9fd);
            XStoreName(dpy_, auxWin_, "FluentTeach - Settings");
            XSelectInput(dpy_, auxWin_, ExposureMask | KeyPressMask | ButtonPressMask |
                         ButtonReleaseMask | PointerMotionMask | StructureNotifyMask);
            XSetWMProtocols(dpy_, auxWin_, &wmDelete_, 1);
            XSetTransientForHint(dpy_, auxWin_, win_);
            // Custom (self-drawn) window chrome: ask the WM not to decorate.
            Atom mh = XInternAtom(dpy_, "_MOTIF_WM_HINTS", False);
            if (mh) { long hints[5] = {2, 0, 0, 0, 0};
                XChangeProperty(dpy_, auxWin_, mh, mh, 32, PropModeReplace,
                                (unsigned char*)hints, 5); }
            XMapWindow(dpy_, auxWin_);
            Atom st = XInternAtom(dpy_, "_NET_WM_STATE", False);
            Atom above = XInternAtom(dpy_, "_NET_WM_STATE_ABOVE", False);
            XChangeProperty(dpy_, auxWin_, st, XA_ATOM, 32, PropModeReplace, (unsigned char*)&above, 1);
            XRaiseWindow(dpy_, auxWin_);
            XSetInputFocus(dpy_, auxWin_, RevertToPointerRoot, CurrentTime);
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
    bool autoStart() override {
        std::ifstream f(autoStartPath());
        if (!f) return false;
        std::string line;
        while (std::getline(f, line)) {
            if (line.find("X-GNOME-Autostart-enabled=false") != std::string::npos) return false;
        }
        return true;
    }
    bool setAutoStart(bool on) override {
        const std::string path = autoStartPath();
        if (!on) { std::remove(path.c_str()); return true; }
        const std::string dir = homeDir() + "/.config", sub = dir + "/autostart";
        mkdir(dir.c_str(), 0700);
        mkdir(sub.c_str(), 0700);
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << "[Desktop Entry]\n"
             "Type=Application\n"
             "Name=FluentTeach\n"
             "Comment=Floating toolbar for desktop annotation\n"
             "Exec=" << selfExePath() << "\n"
             "Terminal=false\n"
             "X-GNOME-Autostart-enabled=true\n";
        return true;
    }
    const uint32_t* captureScreen(int* w, int* h) override {
        Window root = RootWindow(dpy_, screen_);
        XImage* img = XGetImage(dpy_, root, 0, 0, w_, h_, AllPlanes, ZPixmap);
        if (!img) return nullptr;
        cap_.assign(size_t(w_) * h_, 0);
        unsigned long rm = img->red_mask, gm = img->green_mask, bm = img->blue_mask;
        auto sh = [](unsigned long m) { int n = 0; while (m && !(m & 1)) { m >>= 1; ++n; } return n; };
        int rs = sh(rm), gs = sh(gm), bs = sh(bm);
        for (int y = 0; y < h_; ++y) for (int x = 0; x < w_; ++x) {
            unsigned long v = XGetPixel(img, x, y);
            cap_[size_t(y)*w_ + x] = rgba(uint8_t((v & rm) >> rs), uint8_t((v & gm) >> gs),
                                          uint8_t((v & bm) >> bs), 255);
        }
        XDestroyImage(img);
        *w = w_; *h = h_;
        return cap_.data();
    }
    const uint32_t* captureCamera(int* w, int* h) override {
        // V4L2 read() path: no external library, no network, no server.
        *w = *h = 0;
        int fd = open("/dev/video0", O_RDONLY | O_NONBLOCK);
        if (fd < 0) return nullptr;
        struct v4l2_format fmt{}; fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.fmt.pix.width = 320; fmt.fmt.pix.height = 240;
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
        if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0 || fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV) { close(fd); return nullptr; }
        int cw = int(fmt.fmt.pix.width), ch = int(fmt.fmt.pix.height);
        size_t need = size_t(cw)*ch*2;
        std::vector<uint8_t> yuyv(need);
        ssize_t got = 0;
        for (int tries=0; tries<3 && got < ssize_t(need); ++tries) { ssize_t n=read(fd,yuyv.data(),need); if(n>0) got=n; }
        close(fd);
        if (got < ssize_t(need)) return nullptr;
        camera_.assign(size_t(cw)*ch, 0);
        for (int i=0;i<cw*ch;++i) {
            int y0 = yuyv[2*i], u = yuyv[4*(i/2)], v = yuyv[4*(i/2)+2];
            auto cl = [](int x){return uint8_t(x<0?0:(x>255?255:x));};
            camera_[i] = rgba(cl(y0 + 1.402*(v-128)), cl(y0 - .344*(u-128) - .714*(v-128)),
                              cl(y0 + 1.772*(u-128)), 255);
        }
        *w=cw; *h=ch; return camera_.data();
    }
    bool listDirs(const std::string& path, std::vector<std::string>& out) override {
        out.clear();
        DIR* d = opendir(path.empty() ? "/" : path.c_str());
        if (!d) return false;
        while (dirent* e = readdir(d)) {
            if (!e->d_name[0] || (e->d_name[0]=='.' && (!e->d_name[1] || (e->d_name[1]=='.'&&!e->d_name[2])))) continue;
            std::string full = path + (path.empty() || path.back()=='/' ? "" : "/") + e->d_name;
            struct stat st{};
            if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) out.push_back(e->d_name);
        }
        closedir(d);
        std::sort(out.begin(), out.end());
        return true;
    }
    void releaseCapture() override { std::vector<uint32_t>().swap(cap_); }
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
        case XK_BackSpace: return VK_FT_BACKSPACE;
        default:
            // Printable ASCII punctuation is needed by the function editor.
            if (k >= 0x20 && k <= 0x7e) return int(k);
            return 0;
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
            // XLookupString applies the Shift column, so '+' '*' '^' '(' are
            // received as real ASCII instead of their unshifted keysym.
            KeySym k = 0; char buf[8];
            int n = XLookupString((XKeyEvent*)&xe.xkey, buf, sizeof(buf), &k, nullptr);
            if (n > 0 && (unsigned char)buf[0] >= 0x20 && (unsigned char)buf[0] <= 0x7e)
                e.key = (unsigned char)buf[0];
            else e.key = mapKey(k);
            e.ctrl = (xe.xkey.state & ControlMask) != 0;
            e.shift = (xe.xkey.state & ShiftMask) != 0;
            e.alt = (xe.xkey.state & Mod1Mask) != 0;
            break;
        }
        case ButtonPress:
            if (xe.xbutton.button == 4 || xe.xbutton.button == 5) {
                e.kind = EV_WHEEL; e.wheel = xe.xbutton.button == 4 ? 120.f : -120.f;
            } else { e.kind = EV_DOWN; e.button = xe.xbutton.button == 1 ? 0 : xe.xbutton.button == 3 ? 1 : 2; }
            e.x = xe.xbutton.x; e.y = xe.xbutton.y;
            e.sx = xe.xbutton.x_root; e.sy = xe.xbutton.y_root; break;
        case ButtonRelease:
            if (xe.xbutton.button == 4 || xe.xbutton.button == 5) break;
            e.kind = EV_UP; e.x = xe.xbutton.x; e.y = xe.xbutton.y;
            e.sx = xe.xbutton.x_root; e.sy = xe.xbutton.y_root; break;
        case MotionNotify:
            e.kind = EV_MOVE; e.x = xe.xmotion.x; e.y = xe.xmotion.y;
            e.sx = xe.xmotion.x_root; e.sy = xe.xmotion.y_root; break;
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
    std::vector<uint32_t> buf_, cap_, camera_; int w_ = 0, h_ = 0;
    Window auxWin_ = 0; GC auxGC_ = nullptr; XImage* auxImg_ = nullptr;
    int auxWinX_ = 0, auxWinY_ = 0, grabX_ = 0, grabY_ = 0;
    std::vector<uint32_t> auxBuf_; int auxW_ = 0, auxH_ = 0;
    bool layered_ = false, topmost_ = false, click_ = false, passthrough_ = false, quit_ = false;
    std::deque<Event> queue_;
};

Platform* createPlatform() { return new X11Platform(); }

} // namespace ft
#endif
