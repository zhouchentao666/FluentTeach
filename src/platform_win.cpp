#ifdef _WIN32
#define _WIN32_WINNT 0x0602
#include "ft_core.h"
#include "ft_ppt_win.h"
#include <windows.h>
#include <vector>
#include <deque>
#include <chrono>
#include <cstring>
#include <algorithm>

#ifndef WM_POINTERDOWN
#define WM_POINTERDOWN 0x0246
#define WM_POINTERUP   0x0247
#define WM_POINTERMOVE 0x0245
#define WM_POINTERUPDATE 0x0245
#define GET_POINTERID_WPARAM(w) (LOWORD(w))
#endif
#ifndef GET_X_LPARAM
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))
#endif

namespace ft {

// HKCU Run-key auto-start. advapi32 is loaded dynamically so the import table
// stays at the small set of OS DLLs we already link (no new link dependency).
static const char* kRunKey = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const char* kRunName = "FluentTeach";
struct RegApi {
    HMODULE lib = nullptr;
    LONG (*open)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY) = nullptr;
    LONG (*set)(HKEY, LPCSTR, DWORD, DWORD, const BYTE*, DWORD) = nullptr;
    LONG (*del)(HKEY, LPCSTR) = nullptr;
    LONG (*query)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) = nullptr;
    LONG (*close)(HKEY) = nullptr;
    bool ok() const { return open && set && del && query && close; }
};
static const RegApi& regApi() {
    static RegApi a = [] {
        RegApi r;
        r.lib = LoadLibraryA("advapi32.dll");
        if (r.lib) {
            r.open  = (decltype(r.open)) GetProcAddress(r.lib, "RegOpenKeyExA");
            r.set   = (decltype(r.set))  GetProcAddress(r.lib, "RegSetValueExA");
            r.del   = (decltype(r.del))  GetProcAddress(r.lib, "RegDeleteValueA");
            r.query = (decltype(r.query))GetProcAddress(r.lib, "RegQueryValueExA");
            r.close = (decltype(r.close))GetProcAddress(r.lib, "RegCloseKey");
        }
        return r;
    }();
    return a;
}
static std::string selfExe() {
    char b[MAX_PATH * 2] = {};
    GetModuleFileNameA(nullptr, b, DWORD(sizeof(b) - 1));
    return std::string(1, '"') + b + std::string(1, '"');
}
static bool regOpen(HKEY* out, REGSAM access) {
    const RegApi& a = regApi();
    return a.ok() && a.open(HKEY_CURRENT_USER, kRunKey, 0, access, out) == 0;
}

class WinPlatform : public Platform {
public:
    bool init(PlatformConfig& cfg) override {
        inst_ = GetModuleHandleA(nullptr);
        WNDCLASSA wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = inst_;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = "FluentTeachWindow";
        RegisterClassA(&wc);
        w_ = cfg.w; h_ = cfg.h;
        createWindow(false);
        alloc(w_, h_);
        return hwnd_ != nullptr;
    }
    uint32_t* framebuffer(int* w, int* h) override { *w = w_; *h = h_; return buf_.data(); }
    double now() override {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void present() override {
        if (!hwnd_ || buf_.empty()) return;
        if (layered_) {
            if (!dibBits_) return;
            uint32_t* dst = (uint32_t*)dibBits_;
            // GDI expects premultiplied BGRA bytes (0xAARRGGBB on little endian).
            for (int i = 0, n = w_*h_; i < n; ++i) {
                uint32_t c = buf_[i]; uint32_t a = A(c);
                // A layered window hit-tests per pixel by alpha. With alpha=0 the
                // mouse goes straight to the application underneath (select tool);
                // alpha=1 is visually identical but makes the overlay hittable so
                // pen strokes can start anywhere. Toolbar pixels are opaque and
                // stay clickable in both cases (no WS_EX_TRANSPARENT needed).
                if (!a) { dst[i] = (click_ || passthrough_) ? 0u : (1u << 24); continue; }
                if (a == 255) { dst[i] = (255u << 24) | (uint32_t(R(c)) << 16) | (uint32_t(G(c)) << 8) | B(c); continue; }
                dst[i] = (a << 24) | ((R(c)*a/255) << 16) | ((G(c)*a/255) << 8) | (B(c)*a/255);
            }
            HDC screen = GetDC(nullptr);
            POINT src{0,0}, dstpt{winX_, winY_}; SIZE sz{w_, h_};
            BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UpdateLayeredWindow(hwnd_, screen, &dstpt, &sz, memDC_, &src, 0, &bf, ULW_ALPHA);
            ReleaseDC(nullptr, screen);
        } else {
            HDC dc = GetDC(hwnd_);
            bmi_.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi_.bmiHeader.biWidth = w_; bmi_.bmiHeader.biHeight = -h_;
            bmi_.bmiHeader.biPlanes = 1; bmi_.bmiHeader.biBitCount = 32;
            bmi_.bmiHeader.biCompression = BI_RGB;
            StretchDIBits(dc, 0, 0, w_, h_, 0, 0, w_, h_, buf_.data(), &bmi_, DIB_RGB_COLORS, SRCCOPY);
            ReleaseDC(hwnd_, dc);
        }
    }
    bool poll(Event& ev, int timeoutMs) override {
        // Apply a pending overlay/slideshow alignment at frame start, before any
        // rendering happens, so reallocating the framebuffer can never leave the
        // app holding a dangling pointer.
        if (wantAlign_) {
            wantAlign_ = false;
            if (hwnd_ && layered_ && (wantX_ != winX_ || wantY_ != winY_ || wantW_ != w_ || wantH_ != h_)) {
                winX_ = wantX_; winY_ = wantY_; alloc(wantW_, wantH_);
                SetWindowPos(hwnd_, nullptr, winX_, winY_, w_, h_, SWP_NOZORDER|SWP_NOACTIVATE);
                Event e; e.kind = EV_RESIZE; e.newW = w_; e.newH = h_; push(e);
            }
        }
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg); DispatchMessageA(&msg);
        }
        if (!queue_.empty()) { ev = queue_.front(); queue_.pop_front(); return true; }
        if (timeoutMs > 0) Sleep(std::min(timeoutMs, 16));
        ev = Event(); ev.kind = EV_TICK; ev.t = now();
        return !quit_;
    }
    void setTopmost(bool on) override {
        topmost_ = on;
        if (hwnd_) SetWindowPos(hwnd_, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    void setPassthrough(bool on, const Rect& keep) override {
        (void)keep;
        passthrough_ = on;
    }
    void setClickThrough(bool on) override {
        click_ = on;
        if (!hwnd_) return;
        LONG ex = GetWindowLongA(hwnd_, GWL_EXSTYLE);
        if (on) ex |= WS_EX_TRANSPARENT; else ex &= ~WS_EX_TRANSPARENT;
        SetWindowLongA(hwnd_, GWL_EXSTYLE, ex);
    }
    void resize(int w, int h, int style) override {
        bool layered = style == WIN_OVERLAY, full = style == WIN_FULLSCREEN;
        if (layered != layered_ || full != full_) {
            layered_ = layered; full_ = full;
            createWindow(layered);                 // window style change needs a new HWND
        }
        int nw = w, nh = h;
        if (layered_) {
            winX_ = GetSystemMetrics(SM_XVIRTUALSCREEN); winY_ = GetSystemMetrics(SM_YVIRTUALSCREEN);
            nw = GetSystemMetrics(SM_CXVIRTUALSCREEN); nh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        } else if (full_) {
            winX_ = 0; winY_ = 0;
            nw = GetSystemMetrics(SM_CXSCREEN); nh = GetSystemMetrics(SM_CYSCREEN);
        } else { winX_ = 0; winY_ = 0; }
        if (nw != w_ || nh != h_) alloc(nw, nh);
        if (hwnd_) {
            SetWindowPos(hwnd_, nullptr, winX_, winY_, nw, nh, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            setTopmost(topmost_);
            if (layered_) setClickThrough(click_);
        }
    }
    bool pptPoll(PptInfo& info) override {
        if (!link_.poll(info, now())) return false;
        if (info.showActive) {
            // Super Topmost: refresh z-order so the annotation overlay stays above
            // the (also topmost) PowerPoint / WPS slideshow window.
            if (hwnd_) SetWindowPos(hwnd_, HWND_TOPMOST, 0,0,0,0,
                                    SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            // Follow the slideshow window: it may live on a secondary monitor.
            if (info.hwnd && layered_) {
                HWND show = (HWND)(intptr_t)info.hwnd;
                RECT r{};
                if (IsWindow(show) && GetWindowRect(show, &r) &&
                    r.right - r.left > 200 && r.bottom - r.top > 200) {
                    int x = r.left, y = r.top, nw = r.right - r.left, nh = r.bottom - r.top;
                    if (x != winX_ || y != winY_ || nw != w_ || nh != h_) {
                        wantAlign_ = true; wantX_ = x; wantY_ = y; wantW_ = nw; wantH_ = nh;
                    }
                }
            }
        }
        return true;
    }
    bool pptGo(int dir) override { return link_.go(dir); }
    bool pptExit() override { return link_.exitShow(); }
    bool auxWindow(bool on, int w, int h) override {
        if (!on) {
            if (auxHwnd_) { DestroyWindow(auxHwnd_); auxHwnd_ = nullptr; }
            auxBuf_.clear(); auxW_ = auxH_ = 0;
            return true;
        }
        if (!auxClass_) {
            WNDCLASSA wc{}; wc.lpfnWndProc = AuxProc; wc.hInstance = inst_;
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
            wc.lpszClassName = "FluentTeachSettingsWindow";
            auxClass_ = RegisterClassA(&wc) != 0;
        }
        if (!auxClass_) return false;
        if (!auxHwnd_) {
            // CUSTOM (self-drawn) window: no OS caption/border. The client
            // rect IS the framebuffer rect, so hit coordinates never offset.
            int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
            auxWinX_ = (sw-w)/2; auxWinY_ = (sh-h)/2;
            auxHwnd_ = CreateWindowExA(WS_EX_TOOLWINDOW, "FluentTeachSettingsWindow", "FluentTeach - Settings",
                                       WS_POPUP | WS_VISIBLE,
                                       auxWinX_, auxWinY_, w, h, hwnd_, nullptr, inst_, nullptr);
            if (!auxHwnd_) return false;
            SetWindowLongPtrA(auxHwnd_, GWLP_USERDATA, (LONG_PTR)this);
            ShowWindow(auxHwnd_, SW_SHOW);
        } else ShowWindow(auxHwnd_, SW_SHOW);
        if (w != auxW_ || h != auxH_) {
            auxW_ = w; auxH_ = h;
            auxBuf_.assign(size_t(w)*h, 0xfffcfdff);
            memset(&auxBmi_, 0, sizeof(auxBmi_));
            auxBmi_.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            auxBmi_.bmiHeader.biWidth = w; auxBmi_.bmiHeader.biHeight = -h;
            auxBmi_.bmiHeader.biPlanes = 1; auxBmi_.bmiHeader.biBitCount = 32;
            auxBmi_.bmiHeader.biCompression = BI_RGB;
        }
        return true;
    }
    void setPassthroughRects(bool on, const std::vector<Rect>&) override {
        // Windows layered hit-testing is per-pixel: opaque UI pixels stay
        // clickable, transparent background passes through to other apps.
        passthrough_ = on;
    }
    void auxStartDrag(int sx, int sy) override { grabX_ = sx - auxWinX_; grabY_ = sy - auxWinY_; }
    void auxDrag(int sx, int sy) override {
        if (!auxHwnd_) return;
        auxWinX_ = sx - grabX_; auxWinY_ = sy - grabY_;
        SetWindowPos(auxHwnd_, nullptr, auxWinX_, auxWinY_, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void auxMove(int dx, int dy) override { auxDrag(auxWinX_ + grabX_ + dx, auxWinY_ + grabY_ + dy); }
    uint32_t* auxFramebuffer(int* w, int* h) override { *w = auxW_; *h = auxH_; return auxBuf_.empty() ? nullptr : auxBuf_.data(); }
    void auxPresent() override {
        if (!auxHwnd_ || auxBuf_.empty()) return;
        HDC dc = GetDC(auxHwnd_);
        StretchDIBits(dc, 0, 0, auxW_, auxH_, 0, 0, auxW_, auxH_, auxBuf_.data(), &auxBmi_, DIB_RGB_COLORS, SRCCOPY);
        ReleaseDC(auxHwnd_, dc);
    }
    void openUrl(const char* url) override { ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL); }
    bool autoStart() override {
        const RegApi& a = regApi();
        HKEY k = nullptr;
        if (!regOpen(&k, KEY_QUERY_VALUE)) return false;
        DWORD type = 0, size = 0;
        LONG r = a.query(k, kRunName, nullptr, &type, nullptr, &size);
        a.close(k);
        return r == 0 && type == REG_SZ && size > 0;
    }
    bool setAutoStart(bool on) override {
        const RegApi& a = regApi();
        HKEY k = nullptr;
        if (!regOpen(&k, KEY_QUERY_VALUE | KEY_SET_VALUE)) return false;
        LONG r;
        if (on) {
            std::string cmd = selfExe();
            r = a.set(k, kRunName, 0, REG_SZ, (const BYTE*)cmd.c_str(), DWORD(cmd.size() + 1));
        } else {
            r = a.del(k, kRunName);
            if (r == 2 /*ERROR_FILE_NOT_FOUND*/) r = 0;   // already absent
        }
        a.close(k);
        return r == 0;
    }
    const uint32_t* captureScreen(int* w, int* h) override {
        HDC scr = GetDC(nullptr);
        if (!scr) return nullptr;
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        if (sw <= 0 || sh <= 0) { ReleaseDC(nullptr, scr); return nullptr; }
        HDC mem = CreateCompatibleDC(scr);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = sw; bi.bmiHeader.biHeight = -sh;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        const uint32_t* out = nullptr;
        if (dib && bits) {
            HGDIOBJ old = SelectObject(mem, dib);
            BitBlt(mem, 0, 0, sw, sh, scr, 0, 0, SRCCOPY | CAPTUREBLT);
            SelectObject(mem, old);
            cap_.assign(size_t(sw) * sh, 0);
            const uint8_t* q = (const uint8_t*)bits;   // 32bpp BI_RGB = BGRA
            for (size_t i = 0; i < cap_.size(); ++i)
                cap_[i] = rgba(q[4*i+2], q[4*i+1], q[4*i], 255);
            out = cap_.data(); *w = sw; *h = sh;
            DeleteObject(dib);
        }
        DeleteDC(mem); ReleaseDC(nullptr, scr);
        return out;
    }
    const uint32_t* captureCamera(int* w, int* h) override {
        // VFW / avicap32 is part of Windows; loaded dynamically so the import
        // table stays system-DLL-only. Grab a single DIB and decode the BMP.
        *w = *h = 0;
        static HMODULE av = LoadLibraryA("avicap32.dll");
        if (!av) return nullptr;
        typedef HWND (WINAPI* CapCreate)(LPCSTR, DWORD, int, int, int, int, HWND, int);
        static CapCreate create = (CapCreate)GetProcAddress(av, "capCreateCaptureWindowA");
        if (!create) return nullptr;
        HWND cap = create("FT_CAM", WS_CHILD, 0, 0, 320, 240, hwnd_, 0);
        if (!cap) return nullptr;
        DWORD_PTR ok = 0;
        // WM_CAP_DRIVER_CONNECT = WM_CAP_START + 10
        SendMessageTimeout(cap, 0x400 + 10, 0, 0, SMTO_ABORTIFHUNG, 700, &ok);
        if (!ok) { DestroyWindow(cap); return nullptr; }
        // WM_CAP_SET_PREVIEWRATE / WM_CAP_GRAB_FRAME_NOPREVIEW
        SendMessageTimeout(cap, 0x400 + 52, 66, 0, SMTO_ABORTIFHUNG, 300, &ok);
        SendMessageTimeout(cap, 0x400 + 61, 0, 0, SMTO_ABORTIFHUNG, 700, &ok);
        char tmp[MAX_PATH]{}; char path[MAX_PATH]{};
        GetTempPathA(MAX_PATH, tmp); GetTempFileNameA(tmp, "ftc", 0, path);
        // WM_CAP_FILE_SAVEDIB = WM_CAP_START + 25
        SendMessageTimeout(cap, 0x400 + 25, 0, (LPARAM)path, SMTO_ABORTIFHUNG, 900, &ok);
        SendMessageTimeout(cap, 0x400 + 11, 0, 0, SMTO_ABORTIFHUNG, 300, &ok);  // disconnect
        DestroyWindow(cap);
        if (!ok) { DeleteFileA(path); return nullptr; }
        FILE* f = fopen(path, "rb"); if (!f) { DeleteFileA(path); return nullptr; }
        uint8_t hdr[54]{}; if (fread(hdr,1,54,f)!=54 || hdr[0]!='B' || hdr[1]!='M') { fclose(f); DeleteFileA(path); return nullptr; }
        int bw = int(hdr[18] | hdr[19]<<8 | hdr[20]<<16 | hdr[21]<<24);
        int bh = int(hdr[22] | hdr[23]<<8 | hdr[24]<<16 | hdr[25]<<24);
        int bpp = hdr[28] | hdr[29]<<8;
        int off = int(hdr[10] | hdr[11]<<8 | hdr[12]<<16 | hdr[13]<<24);
        bool flip = bh > 0; bh = bh < 0 ? -bh : bh;
        if (bw<=0 || bh<=0 || bw>1920 || bh>1080 || (bpp!=24 && bpp!=32)) { fclose(f); DeleteFileA(path); return nullptr; }
        int stride = ((bw*bpp+31)/32)*4;
        std::vector<uint8_t> raw(size_t(stride)*bh);
        fseek(f, off, SEEK_SET); fread(raw.data(),1,raw.size(),f); fclose(f); DeleteFileA(path);
        camera_.assign(size_t(bw)*bh, 0);
        for (int y=0;y<bh;++y) {
            int sy = flip ? bh-1-y : y;
            const uint8_t* row = raw.data()+size_t(sy)*stride;
            for (int x=0;x<bw;++x) {
                const uint8_t* q = row+x*(bpp/8);
                camera_[size_t(y)*bw+x] = rgba(q[2],q[1],q[0],255);
            }
        }
        *w=bw; *h=bh; return camera_.data();
    }
    bool listDirs(const std::string& path, std::vector<std::string>& out) override {
        out.clear();
        std::string q = path; if (q.empty()) return false;
        if (q.back()!='\\' && q.back()!='/') q += "\\";
        q += "*";
        WIN32_FIND_DATAA fd{}; HANDLE h = FindFirstFileA(q.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return false;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.cFileName[0]=='.' && (fd.cFileName[1]==0 || (fd.cFileName[1]=='.'&&fd.cFileName[2]==0))) continue;
            out.push_back(fd.cFileName);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        std::sort(out.begin(), out.end());
        return true;
    }
    void playNote(int semi) override {
        // winmm MIDI: 0x007F3090 | note<<8 | channel  => Note On, vol 0x7f
        static HMODULE mm = LoadLibraryA("winmm.dll");
        if (!mm) return;
        typedef MMRESULT (WINAPI* MOpen)(HMIDIOUT*, UINT, DWORD_PTR, DWORD_PTR, DWORD);
        typedef MMRESULT (WINAPI* MShort)(HMIDIOUT, DWORD);
        typedef MMRESULT (WINAPI* MClose)(HMIDIOUT);
        static MOpen op = (MOpen)GetProcAddress(mm, "midiOutOpen");
        static MShort sh = (MShort)GetProcAddress(mm, "midiOutShortMsg");
        static MClose cl = (MClose)GetProcAddress(mm, "midiOutClose");
        if (op && sh && cl) {
            HMIDIOUT h = nullptr;
            if (op(&h, 0, 0, 0, 0) == 0) {
                sh(h, 0x004F3090u | (uint32_t(60+semi)<<8));  // short piano-ish note
                cl(h);
            }
        }
    }
    void releaseCapture() override { std::vector<uint32_t>().swap(cap_); }
    void quit() override { quit_ = true; PostQuitMessage(0); }

private:
    void alloc(int w, int h) {
        if (w == w_ && h == h_ && !buf_.empty() && (!layered_ || dibBits_)) return;
        w_ = w; h_ = h;
        buf_.assign(size_t(w)*h, 0);
        if (dib_) DeleteObject(dib_); if (memDC_) DeleteDC(memDC_);
        dib_ = nullptr; memDC_ = nullptr; dibBits_ = nullptr;
        if (layered_) {
            HDC screen = GetDC(nullptr);
            memset(&bmi_, 0, sizeof(bmi_));
            bmi_.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi_.bmiHeader.biWidth = w_; bmi_.bmiHeader.biHeight = -h_;
            bmi_.bmiHeader.biPlanes = 1; bmi_.bmiHeader.biBitCount = 32;
            bmi_.bmiHeader.biCompression = BI_RGB;
            memDC_ = CreateCompatibleDC(screen);
            dib_ = CreateDIBSection(screen, &bmi_, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
            SelectObject(memDC_, dib_);
            ReleaseDC(nullptr, screen);
        }
    }
    // Windows delays/gesture-filters touch input unless the window is
    // explicitly registered for fine touch. TWF_WANTPALM also stops the OS
    // from suppressing large (palm) contacts, which the palm eraser needs.
    typedef BOOL (WINAPI* RegisterTouchFn)(HWND, ULONG);
    void registerTouch() {
        if (!hwnd_) return;
        static HMODULE u = LoadLibraryA("user32.dll");
        static RegisterTouchFn fn = u ? (RegisterTouchFn)GetProcAddress(u, "RegisterTouchWindow") : nullptr;
        if (fn) fn(hwnd_, 0x1 /*TWF_FINETOUCH*/ | 0x2 /*TWF_WANTPALM*/);
    }
    struct FTTouchInfo {
        POINTER_INFO pi;
        UINT32 touchFlags, touchMask;
        RECT rcContact;
    };
    typedef BOOL (WINAPI* GetTouchInfoFn)(UINT32, FTTouchInfo*);
    float touchContact(UINT32 pid) {
        static HMODULE u = LoadLibraryA("user32.dll");
        static GetTouchInfoFn fn = u ? (GetTouchInfoFn)GetProcAddress(u, "GetPointerTouchInfo") : nullptr;
        if (!fn) return 0.f;
        FTTouchInfo ti{}; if (!fn(pid, &ti)) return 0.f;
        float d = float(std::max(ti.rcContact.right - ti.rcContact.left,
                                 ti.rcContact.bottom - ti.rcContact.top));
        HDC dc = GetDC(nullptr); int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
        if (dc) ReleaseDC(nullptr, dc);
        return d * 96.f / float(dpi > 0 ? dpi : 96);
    }

    void createWindow(bool layered) {
        if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
        int x = 80, y = 60, w = w_, h = h_;
        if (layered) {
            x = GetSystemMetrics(SM_XVIRTUALSCREEN); y = GetSystemMetrics(SM_YVIRTUALSCREEN);
            w = GetSystemMetrics(SM_CXVIRTUALSCREEN); h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        } else if (full_) {
            x = 0; y = 0;
            w = GetSystemMetrics(SM_CXSCREEN); h = GetSystemMetrics(SM_CYSCREEN);
        }
        winX_ = x; winY_ = y;
        DWORD ex = layered ? (WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (click_ ? WS_EX_TRANSPARENT : 0)) : 0;
        DWORD st = layered ? WS_POPUP : (full_ ? (WS_POPUP | WS_VISIBLE) : (WS_OVERLAPPEDWINDOW | WS_VISIBLE));
        hwnd_ = CreateWindowExA(ex, "FluentTeachWindow", "FluentTeach", st, x, y, w, h,
                                nullptr, nullptr, inst_, nullptr);
        SetWindowLongPtrA(hwnd_, GWLP_USERDATA, (LONG_PTR)this);
        if (layered) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        else ShowWindow(hwnd_, SW_SHOW);
        if (layered_) alloc(w, h); else if (w != w_ || h != h_) alloc(w, h);
        registerTouch();
    }
    void push(Event e) {
        e.t = now();
        if (queue_.size() >= 512) {
            // Never drop a stroke terminator: discard the oldest MOVE instead.
            size_t k = 0; while (k < queue_.size() && queue_[k].kind != EV_MOVE) ++k;
            if (k < queue_.size()) queue_.erase(queue_.begin() + k); else queue_.pop_front();
        }
        queue_.push_back(e);
    }
    int mapKey(WPARAM vk) {
        if (vk >= 'A' && vk <= 'Z') return int('a' + (vk - 'A'));
        if (vk >= '0' && vk <= '9') return int(vk);
        switch (vk) {
        case VK_ESCAPE: return VK_FT_ESC; case VK_LEFT: return VK_FT_LEFT; case VK_RIGHT: return VK_FT_RIGHT;
        case VK_UP: return VK_FT_UP; case VK_DOWN: return VK_FT_DOWN;
        case VK_PRIOR: return VK_FT_PGUP; case VK_NEXT: return VK_FT_PGDN;
        case VK_DELETE: return VK_FT_DELETE; case VK_TAB: return VK_FT_TAB;
        case VK_RETURN: return VK_FT_ENTER; case VK_F1: return VK_FT_F1; case VK_SPACE: return VK_FT_SPACE;
        case VK_BACK: return VK_FT_BACKSPACE;
        default: return 0;
        }
    }
    static LRESULT CALLBACK AuxProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        WinPlatform* self = (WinPlatform*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
        if (!self) return DefWindowProcA(hwnd, msg, wp, lp);
        Event e; e.kind = EV_NONE; e.aux = true;
        switch (msg) {
        case WM_CLOSE: e.kind = EV_AUXCLOSE; ShowWindow(hwnd, SW_HIDE); break;
        case WM_DESTROY: return 0;
        case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: {
            e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp);
            POINT pt{e.x, e.y}; ClientToScreen(hwnd, &pt);
            e.sx = pt.x; e.sy = pt.y;
            if (msg == WM_MOUSEMOVE) e.kind = EV_MOVE;
            else if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) { e.kind = EV_DOWN; e.button = msg == WM_LBUTTONDOWN ? 0 : 1; }
            else e.kind = EV_UP;
            break;
        }
        case WM_MOUSEWHEEL: {
            e.kind = EV_WHEEL; e.wheel = float(GET_WHEEL_DELTA_WPARAM(wp));
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(hwnd, &pt);
            e.x = pt.x; e.y = pt.y; break;
        }
        case WM_KEYDOWN: {
            e.kind = EV_KEY; e.key = self->mapKey(wp);
            e.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            e.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (e.shift && wp >= '0' && wp <= '9') e.kind = EV_NONE;  // WM_CHAR handles it
            break;
        }
        case WM_CHAR: {
            int c = int(wp);
            if (c >= 0x20 && c <= 0x7e && !((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')))
                { e.kind = EV_KEY; e.key = c; }
            break;
        }
        case WM_POINTERDOWN: case WM_POINTERUP: case WM_POINTERUPDATE: {
            UINT32 pid = GET_POINTERID_WPARAM(wp);
            POINTER_INFO pi{};
            if (GetPointerInfo(pid, &pi)) {
                POINT sp = pi.ptPixelLocation; e.sx = sp.x; e.sy = sp.y;
                POINT pt = sp; ScreenToClient(hwnd, &pt);
                e.x = pt.x; e.y = pt.y; e.pid = int(pid);
                e.kind = msg == WM_POINTERDOWN ? EV_DOWN : msg == WM_POINTERUP ? EV_UP : EV_MOVE;
                e.button = 0;
            }
            break;
        }
        default: return DefWindowProcA(hwnd, msg, wp, lp);
        }
        if (e.kind != EV_NONE) self->push(e);
        return 0;
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        WinPlatform* self = (WinPlatform*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
        if (!self) return DefWindowProcA(hwnd, msg, wp, lp);
        // Windows emits compatibility mouse messages for touch/pen alongside
        // WM_POINTER*.  Duplicates would start/end a stroke instantly -> no ink.
        bool legacyMouse = msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
                           msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_MBUTTONDOWN ||
                           msg == WM_MBUTTONUP;
        if (legacyMouse && self->now() - self->lastPointerT_ < .018) return 0;
        Event e; e.kind = EV_NONE;
        switch (msg) {
        case WM_CLOSE: self->quit(); return 0;
        case WM_DESTROY: return 0;
        case WM_SIZE: {
            int nw = LOWORD(lp), nh = HIWORD(lp);
            if (nw > 16 && nh > 16 && (nw != self->w_ || nh != self->h_)) {
                self->alloc(nw, nh);
                e.kind = EV_RESIZE; e.newW = nw; e.newH = nh; self->push(e);
            }
            return 0;
        }
        case WM_MOUSEMOVE: e.kind = EV_MOVE; e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp); break;
        case WM_LBUTTONDOWN: e.kind = EV_DOWN; e.button = 0; e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp); break;
        case WM_LBUTTONUP: e.kind = EV_UP; e.button = 0; e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp); break;
        case WM_RBUTTONDOWN: e.kind = EV_DOWN; e.button = 1; e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp); break;
        case WM_MBUTTONDOWN: e.kind = EV_DOWN; e.button = 2; e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp); break;
        case WM_RBUTTONUP: case WM_MBUTTONUP: e.kind = EV_UP; e.x = GET_X_LPARAM(lp); e.y = GET_Y_LPARAM(lp); break;
        case WM_MOUSEWHEEL: {
            // WM_MOUSEWHEEL carries SCREEN coords (unlike the other mouse messages).
            e.kind = EV_WHEEL; e.wheel = float(GET_WHEEL_DELTA_WPARAM(wp));
            e.x = GET_X_LPARAM(lp) - self->winX_; e.y = GET_Y_LPARAM(lp) - self->winY_;
            break;
        }
        case WM_KEYDOWN: {
            e.kind = EV_KEY; e.key = self->mapKey(wp);
            e.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            e.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            e.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (e.shift && wp >= '0' && wp <= '9') e.kind = EV_NONE;  // WM_CHAR handles it
            break;
        }
        case WM_CHAR: {
            // Only punctuation: letters/digits already arrive via WM_KEYDOWN.
            int c = int(wp);
            if (c >= 0x20 && c <= 0x7e && !((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9'))) {
                e.kind = EV_KEY; e.key = c;
            }
            break;
        }
        case WM_POINTERDOWN: case WM_POINTERUP: case WM_POINTERUPDATE: {
            UINT32 pid = GET_POINTERID_WPARAM(wp);
            POINTER_INFO pi{};
            if (GetPointerInfo(pid, &pi)) {
                // Only pen/touch emit compatibility mouse duplicates. A mouse
                // pointer must never suppress real mouse messages (that caused
                // random 0.3s ink dropouts on some devices).
                if (pi.pointerType != PT_MOUSE) self->lastPointerT_ = self->now();
                POINT sp = pi.ptPixelLocation; e.sx = sp.x; e.sy = sp.y;
                POINT pt = sp; ScreenToClient(hwnd, &pt);
                e.x = pt.x; e.y = pt.y; e.pid = int(pid);
                e.ptype = pi.pointerType == PT_TOUCH ? 1 : pi.pointerType == PT_PEN ? 2 : 0;
                if (pi.pointerType == PT_PEN) {
                    POINTER_PEN_INFO ppi{}; if (GetPointerPenInfo(pid, &ppi)) e.pressure = ppi.pressure / 1024.f;
                } else if (pi.pointerType == PT_TOUCH) {
                    e.contact = self->touchContact(pid);
                }
                if (msg == WM_POINTERDOWN) { e.kind = EV_DOWN; e.button = 0; }
                else if (msg == WM_POINTERUP) { e.kind = EV_UP; e.button = 0; }
                else e.kind = EV_MOVE;
                e.button = 0;
            }
            break;
        }
        default: return DefWindowProcA(hwnd, msg, wp, lp);
        }
        if (e.kind != EV_NONE) self->push(e);
        return 0;
    }

    HWND hwnd_ = nullptr, auxHwnd_ = nullptr; HINSTANCE inst_ = nullptr;
    bool auxClass_ = false;
    std::vector<uint32_t> auxBuf_; int auxW_ = 0, auxH_ = 0; BITMAPINFO auxBmi_{};
    int auxWinX_ = 0, auxWinY_ = 0, grabX_ = 0, grabY_ = 0;
    std::vector<uint32_t> buf_, cap_, camera_; int w_ = 0, h_ = 0;
    bool layered_ = false, full_ = false, topmost_ = false, click_ = false, passthrough_ = false, quit_ = false;
    PptLink link_;
    bool wantAlign_ = false; int wantX_ = 0, wantY_ = 0, wantW_ = 0, wantH_ = 0;
    int winX_ = 0, winY_ = 0;
    BITMAPINFO bmi_{}; HDC memDC_ = nullptr; HBITMAP dib_ = nullptr; void* dibBits_ = nullptr;
    double lastPointerT_ = -1e9;   // suppress legacy mouse duplicates of touch/pen pointer messages
    std::deque<Event> queue_;
};

// ---------- system font rasterizer (GDI, installed UI font) ----------
// Called once per (size, string) through the Painter text cache.
bool winSysTextMask(const char* utf8, int px, int* w, int* h, std::vector<uint8_t>* a) {
    *w = *h = 0; a->clear();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (n <= 1) return true;
    std::vector<wchar_t> ws; ws.resize(size_t(n));
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, ws.data(), n);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    // System UI font: Microsoft YaHei on zh Windows, Segoe UI elsewhere; GDI
    // falls back automatically if the face is missing. ANTIALIASED_QUALITY
    // gives clean grayscale AA (no ClearType colour fringes in our BGRA buffer).
    HFONT font = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
    if (!font) { DeleteDC(dc); return false; }
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, ws.data(), n - 1, &sz);
    int W = sz.cx + 8, H = int(px * 1.4f) + 4;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bm || !bits) { SelectObject(dc, oldFont); DeleteObject(font); DeleteDC(dc); return false; }
    HGDIOBJ oldBm = SelectObject(dc, bm);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT rc{0, 0, W, H};
    DrawTextW(dc, ws.data(), n - 1, &rc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    a->resize(size_t(W) * H);
    const uint32_t* src = (const uint32_t*)bits;
    for (int i = 0, k = W * H; i < k; ++i) {
        uint32_t v = src[i];
        // grayscale AA writes the same value into R/G/B; alpha stays 0 on a DIB.
        uint32_t r = v & 255, g = (v >> 8) & 255, b = (v >> 16) & 255;
        (*a)[size_t(i)] = uint8_t((r + g + b) / 3u);
    }
    *w = W; *h = H;
    SelectObject(dc, oldBm); SelectObject(dc, oldFont);
    DeleteObject(bm); DeleteObject(font); DeleteDC(dc);
    return true;
}

Platform* createPlatform() { return new WinPlatform(); }

} // namespace ft
#endif
