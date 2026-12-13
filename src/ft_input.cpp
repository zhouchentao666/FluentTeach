#include "ft_app.h"
#include <cctype>
#include <cstdio>

namespace ft {

static const uint32_t kPalette[] = {
    rgba(0x4c,0xd9,0xc8), rgba(0x5b,0x9c,0xff), rgba(0xf5,0x76,0x7e),
    rgba(0xff,0xc7,0x4d), rgba(0xb9,0x8c,0xff), rgba(0x28,0x2c,0x34), rgba(0xff,0xff,0xff)
};

int App::hitAt(float x, float y, int* val, bool aux) const {
    const std::vector<Hit>& hs = aux ? prevAuxHits_ : prevHits_;
    for (size_t i = hs.size(); i-- > 0;) {
        const Hit& h = hs[i];
        if (h.r.inside(x, y)) { if (val) *val = h.value; return h.id; }
    }
    if (val) *val = 0;
    return H_NONE;
}
bool App::needsRender() const { return dirty_; }
void App::render() {
    out_.blit(scene_.data());
    drawUi();                       // settings is NOT drawn on the overlay any more
    prevHits_.swap(hits_);
    hits_.clear();
    if (auxOpen_) {
        int aw = 0, ah = 0;
        uint32_t* ab = plat_->auxFramebuffer(&aw, &ah);
        if (ab && aw > 0 && ah > 0) {
            Painter ap(ab, aw, ah);
            ap.clear(theme(rgba(0x21,0x24,0x2b), rgba(0xfc,0xfd,0xff)));
            hitsTarget_ = &auxHits_;
            drawSettings(ap, 1.f);
            hitsTarget_ = nullptr;
            prevAuxHits_.swap(auxHits_);
            auxHits_.clear();
            plat_->auxPresent();
        }
    }
    dirty_ = false;
}
double App::timerValue() const {
    double e = timerElapsed_ + (timerRunning_ ? t_ - timerStart_ : 0.0);
    if (timerMode_ == 1) return std::max(0.0, timerDuration_ - e);
    return e;
}
void App::syncPassthrough() {
    // Select tool = ordinary mouse: the transparent overlay must NOT eat clicks
    // meant for other applications. Only toolbar/panel pixels remain hittable.
    // While dragging any floating chrome the whole overlay must stay hittable:
    // an input shape / alpha=0 background would hand the mouse to the app
    // underneath as soon as the pointer leaves the toolbar -> laggy, "not
    // following the hand" dragging, especially in Select mode.
    bool draggingAny = draggingBar_ || draggingPill_ || draggingTimer_ || draggingSettings_;
    // With the native Settings window open the overlay must be fully
    // transparent to input (and invisible chrome) so the OS window behaves
    // like a normal application window.
    bool want = settings_ || (!draggingAny && (mode_ != M_BOARD) && tool_ == T_SELECT &&
               !clickThrough_ && !frozen_ && !more_ && !settings_ && !help_ &&
               !popover_ && !timerOpen_ && !timerFull_);
    Rect r{int(toolbarX_), int(toolbarY_), int(toolbarW_), int(toolbarH_)};
    if (want == passthrough_ && r.x == passthroughKeep_.x && r.y == passthroughKeep_.y &&
        r.w == passthroughKeep_.w && r.h == passthroughKeep_.h) return;
    passthrough_ = want; passthroughKeep_ = r;
    plat_->setPassthrough(want, r);
    dirty_ = true;
}
void App::frame(double dt, double now) {
    t_ = now;
    pollPpt();
    syncPassthrough();
    if (timerOpen_) {
        int sec = int(timerValue());
        if (sec != timerLastSec_) { timerLastSec_ = sec; dirty_ = true; }
        if (timerRunning_ && timerMode_ == 1 && timerValue() <= 0) {
            timerRunning_ = false; timerElapsed_ = timerDuration_;
            toast(T("倒计时结束", "Countdown finished"));
        }
    }                       // follow real PowerPoint / WPS slideshows
    // Native settings window: open/close exactly once, no spring animation
    // driving the overlay (that was the source of the constant twitching).
    if (settings_ != auxOpen_) {
        auxOpen_ = settings_;
        int aw = int(342.f*uiScale_), ah = std::min(820, int(800.f*uiScale_));
        if (!plat_->auxWindow(auxOpen_, aw, ah)) { auxOpen_ = false; settings_ = false; }
        dirty_ = true;
    }
    float p0 = 0.f, m0 = springMore_.x, h0 = springHint_.x;
    springMore_.step(more_ ? 1.f : 0.f, dt);
    float target = (t_ - lastInput_ > 3.0) ? .26f : 1.f;
    springHint_.step(target, dt, 55.f, 13.f);
    if (std::fabs(springMore_.x-m0) > .0008f ||
        std::fabs(springHint_.x-h0) > .0008f) dirty_ = true;
    size_t ln = laser_.size();
    while (!laser_.empty() && t_ - laser_.front().t > 1.15) laser_.erase(laser_.begin());
    if (ln != laser_.size()) dirty_ = true;
    if (!laser_.empty()) dirty_ = true;
    if (!toast_.empty() && t_ >= toastUntil_) { toast_.clear(); dirty_ = true; }
    else if (!toast_.empty()) dirty_ = true;
}

// ---------------- slider interaction ----------------
static bool sliderRect(const std::vector<Hit>& hits, int id, FRect& out) {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        if (it->id == id) { out = it->r; return true; }
    return false;
}
static void applySlider(App* app, const std::vector<Hit>& hits, int id, float x) {} // implemented below via friend-free helpers

void App::doAction(int id, int val) {
    if (id >= H_TOOL && id < H_TOOL + T_COUNT) {
        Tool t = Tool(id - H_TOOL);
        switch (t) {
        case T_UNDO: undo(); break;
        case T_REDO: redo(); break;
        case T_CLEAR: clearPage(); break;
        case T_MORE: more_ = !more_; dirty_ = true; break;
        case T_SETTINGS: settings_ = !settings_; help_ = false; more_ = false; popover_ = 0; dirty_ = true; break;
        case T_BOARD: setMode(mode_ == M_BOARD ? M_FLOAT : M_BOARD); popover_ = 0; more_ = false; break;
        case T_DESKTOP: setMode(M_FLOAT); popover_ = 0; more_ = false; break;   // back to the bare floating toolbar
        case T_SLIDES: setMode(M_SLIDES); popover_ = 0; more_ = false; break;
        case T_FREEZE: frozen_ = !frozen_; toast(frozen_ ? T("已冻结屏幕","Screen frozen") : T("已解冻","Unfrozen")); break;
        default: tool_ = t; more_ = false; dirty_ = true; break;
        }
        return;
    }
    // A double click on Pen / Eraser opens the matching option panel.
    bool dbl = isDouble(id);
    if ((id == H_PEN_BTN || id == H_ERASE_BTN)) {
        lastClickId_ = id; lastClickT_ = evtT_; lastClickX_ = mx_; lastClickY_ = my_;
    } else { lastClickId_ = 0; lastClickT_ = -1e9; }
    switch (id) {
    case H_ACCENT: {
        static const uint32_t pal[] = { rgba(0x4c,0xd9,0xc8), rgba(0x5b,0x9c,0xff), rgba(0xb9,0x8c,0xff),
                                        rgba(0xf5,0x76,0x7e), rgba(0xff,0xc7,0x4d), rgba(0x63,0xd6,0x8f) };
        accentIdx_ = val % 6; g_accent = pal[accentIdx_]; color_ = g_accent; dirty_ = true; return;
    }
    case H_PPT_EXIT:
        if (plat_->pptExit()) { toast(T("已退出放映", "Slideshow ended")); }
        else toast(T("未检测到放映", "No slideshow detected"));
        more_ = false; dirty_ = true; return;
    case H_TIMER_OPEN:
        timerOpen_ = !timerOpen_; more_ = false; timerLastSec_ = -1;
        if (timerOpen_ && timerX_ < 0) {   // first open: centered
            float s = uiScale_, w = 272.f*s, h = (timerMode_==1 ? 344.f : 250.f)*s;
            timerX_ = (W_ - w)*.5f; timerY_ = (H_ - h)*.5f;
        }
        dirty_ = true; return;
    case H_TIMER_CLOSE: timerOpen_ = false; timerFull_ = false; dirty_ = true; return;
    case H_TIMER_FULL: timerFull_ = !timerFull_; timerLastSec_ = -1; dirty_ = true; return;
    case H_PILL_DRAG: if (!draggingPill_) { collapsed_ = false; dirty_ = true; } return;
    case H_TIMER_MODE:
        timerMode_ = val; timerRunning_ = false; timerElapsed_ = 0; timerLastSec_ = -1; dirty_ = true; return;
    case H_TIMER_RUN:
        if (timerRunning_) { timerElapsed_ = timerValue(); if (timerMode_==1) timerElapsed_ = timerDuration_ - timerElapsed_; timerRunning_ = false; }
        else { if (timerMode_==1 && timerValue() <= 0) timerElapsed_ = 0; timerStart_ = t_; timerRunning_ = true; }
        dirty_ = true; return;
    case H_TIMER_RESET: timerRunning_ = false; timerElapsed_ = 0; timerLastSec_ = -1; dirty_ = true; return;
    case H_TIMER_SPIN: {
        int col = val / 2, dir = (val % 2) ? 1 : -1;   // dir -1 = up/prev, +1 = down/next
        int cap = col==0 ? 23 : 59;
        int* v = col==0 ? &spinH_ : (col==1 ? &spinM_ : &spinS_);
        *v = (*v + dir + cap + 1) % (cap + 1);
        timerDuration_ = spinH_*3600.0 + spinM_*60.0 + spinS_;
        timerRunning_ = false; timerElapsed_ = 0; timerLastSec_ = -1;
        dirty_ = true; return;
    }
    case H_TIMER_PLUS: timerDuration_ = std::min(7200.0, timerDuration_ + 60); dirty_ = true; return;
    case H_TIMER_MINUS: timerDuration_ = std::max(60.0, timerDuration_ - 60); dirty_ = true; return;
    case H_PEN_BTN:
        tool_ = (tool_ >= T_SOFT && tool_ <= T_SHAPE) ? tool_ : T_SOFT;
        if (dbl) popover_ = popover_ == 1 ? 0 : 1;
        else if (popover_ == 2) popover_ = 0;
        more_ = false; dirty_ = true; return;
    case H_ERASE_BTN:
        tool_ = T_ERASE;
        if (dbl) popover_ = popover_ == 2 ? 0 : 2;
        else if (popover_ == 1) popover_ = 0;
        more_ = false; dirty_ = true; return;
    case H_COLLAPSE: collapsed_ = true; popover_ = 0; more_ = false; dirty_ = true; return;
    case H_EXPAND: collapsed_ = false; dirty_ = true; return;
    case H_PEN_TYPE: tool_ = Tool(val); popover_ = 1; dirty_ = true; return;
    case H_ERASE_MODE: eraseMode_ = val; tool_ = T_ERASE; dirty_ = true; return;
    case H_ERASE_SIZE: eraseSize_ = val; tool_ = T_ERASE; dirty_ = true; return;
    case H_CLEAR_ALL: clearPage(); popover_ = 0; dirty_ = true; return;
    case H_COLOR:
        color_ = kPalette[val];
        if (tool_ == T_SELECT || tool_ == T_ERASE || tool_ == T_SHAPE) tool_ = T_SOFT;
        dirty_ = true; break;
    case H_SHAPE: shape_ = ShapeKind(val); tool_ = T_SHAPE; dirty_ = true; break;
    case H_MODE: setMode(val == 0 ? M_BOARD : val == 1 ? M_SLIDES : M_DESKTOP); break;
    case H_BG: bgStyle_ = val; rebuildScene(); break;
    case H_DOCK: dock_ = val; toolbarX_ = -1.f; toolbarY_ = -1.f; dirty_ = true; break;
    case H_LANG:
        if (val == 0) { g_lang = LANG_ZH; toast(T("已切换为简体中文","Switched to Chinese")); }
        else if (val == 3) { g_lang = LANG_EN; toast("Switched to English"); }
        else toast(T("该语言包即将支持","Language pack coming soon"));
        dirty_ = true; break;
    case H_SETTINGS: settings_ = !settings_; help_ = false; more_ = false; dirty_ = true; break;
    case H_HELP: help_ = !help_; settings_ = false; more_ = false; dirty_ = true; break;
    case H_MORE: more_ = !more_; dirty_ = true; break;
    case H_CLOSE_PANEL: settings_ = false; help_ = false; more_ = false; popover_ = 0; dirty_ = true; break;
    case H_PALETTE_TOGGLE: popover_ = popover_ == 1 ? 0 : 1; more_ = false; dirty_ = true; break;
    case H_BACK_FLOAT: setMode(M_FLOAT); popover_ = 0; more_ = false; break;
    case H_PREV: switchPage(-1); break;
    case H_NEXT: switchPage(1); break;
    case H_PAGEADD:
        if (pageCount_ < 20) { pageCount_++; switchPage(1); toast(T("已添加新页","New page added")); }
        break;
    case H_EXPORT: exportPNG(); more_ = false; break;
    case H_SAVE: save((homeDir() + "/FluentTeach.fteach").c_str()); more_ = false; break;
    case H_OPEN: open((homeDir() + "/FluentTeach.fteach").c_str()); more_ = false; break;
    case H_ERASEPAGE: clearPage(); more_ = false; break;
    case H_TOGGLE_SMART: smartDraw_ = !smartDraw_; dirty_ = true; break;
    case H_TOGGLE_PALM: palmErase_ = !palmErase_; dirty_ = true; break;
    case H_TOGGLE_PSPEED: penSpeedErase_ = !penSpeedErase_; dirty_ = true; break;
    case H_TOGGLE_PRESSURE: pressure_ = !pressure_; dirty_ = true; break;
    case H_TOGGLE_THEME: dark_ = !dark_; rebuildScene(); break;
    case H_QUIT: plat_->quit(); break;
    }
}

void App::onEvent(const Event& e) {
    evtT_ = e.t > 0 ? e.t : t_;
    // keep one active pointer per stroke (mouse messages have pid 0)
    if (drawing_ && e.pid != 0 && curPid_ != 0 && e.pid != curPid_ &&
        (e.kind == EV_MOVE || e.kind == EV_UP)) return;
    switch (e.kind) {
    case EV_AUXCLOSE: settings_ = false; dirty_ = true; break;
    case EV_QUIT: plat_->quit(); break;
    case EV_RESIZE: resize(e.newW, e.newH); break;
    case EV_TICK: break;
    case EV_MOVE: {
        mx_ = float(e.x); my_ = float(e.y);
        int v = 0; int id = hitAt(mx_, my_, &v, e.aux);
        if (id != hover_ || v != hoverVal_) { hover_ = id; hoverVal_ = v; dirty_ = true; }
        // Touch / pen / mouse drag on the countdown wheel picker: every
        // ~26px of vertical travel spins that column by one step.
        if (pressed_ && downId_ == H_TIMER_SPIN && !spinDragging_ &&
            std::fabs(my_ - downY_) > 6.f) { spinDragging_ = true; spinDragY_ = downY_; }
        if (spinDragging_) {
            const float step = 26.f * uiScale_;
            int guard = 0;
            while (std::fabs(my_ - spinDragY_) >= step && guard++ < 12) {
                bool down = my_ > spinDragY_;
                doAction(H_TIMER_SPIN, (downVal_ / 2) * 2 + (down ? 1 : 0));
                spinDragY_ += down ? step : -step;
            }
            dirty_ = true;
            break;
        }
        if (draggingPill_) {
            toolbarX_ = clampf(mx_ - dragOffX_, 4.f, std::max(4.f, W_ - toolbarW_ - 4.f));
            toolbarY_ = clampf(my_ - dragOffY_, 4.f, std::max(4.f, H_ - toolbarH_ - 4.f));
            dirty_ = true;
        } else if (draggingSettings_) {
            settingsX_ = clampf(mx_ - dragOffX_, 0.f, std::max(0.f, W_ - 330.f*uiScale_));
            settingsY_ = clampf(my_ - dragOffY_, 0.f, std::max(0.f, H_ - (H_ - 60.f*uiScale_)));
            dirty_ = true;
        } else if (draggingTimer_) {
            timerX_ = clampf(mx_ - dragOffX_, 0.f, std::max(0.f, W_ - 272.f*uiScale_));
            timerY_ = clampf(my_ - dragOffY_, 0.f, std::max(0.f, H_ - 250.f*uiScale_));
            dirty_ = true;
        } else if (draggingBar_) {
            toolbarX_ = clampf(mx_ - dragOffX_, 4.f, std::max(4.f, W_ - toolbarW_ - 4.f));
            toolbarY_ = clampf(my_ - dragOffY_, 4.f, std::max(4.f, H_ - toolbarH_ - 4.f));
            dirty_ = true;
        } else if (pressed_ && downId_ == H_WIDTH) {
            FRect r; if (sliderRect(e.aux ? prevAuxHits_ : prevHits_, H_WIDTH, r)) { width_ = 1.f + 11.f*clampf((mx_-r.x)/r.w,0.f,1.f); dirty_ = true; }
        } else if (pressed_ && downId_ == H_OPACITY) {
            FRect r; if (sliderRect(e.aux ? prevAuxHits_ : prevHits_, H_OPACITY, r)) { opacity_ = .5f + .5f*clampf((mx_-r.x)/r.w,0.f,1.f); dirty_ = true; }
        } else if (pressed_ && downId_ == H_SCALE) {
            FRect r; if (sliderRect(e.aux ? prevAuxHits_ : prevHits_, H_SCALE, r)) { uiScale_ = .8f + .6f*clampf((mx_-r.x)/r.w,0.f,1.f); dirty_ = true; }
        } else if (pressed_ && downId_ == H_PILL_DRAG && !draggingPill_ &&
                   (std::fabs(mx_-downX_) > 5.f || std::fabs(my_-downY_) > 5.f)) {
            draggingPill_ = true;
            toolbarX_ = clampf(mx_ - dragOffX_, 4.f, std::max(4.f, W_ - toolbarW_ - 4.f));
            toolbarY_ = clampf(my_ - dragOffY_, 4.f, std::max(4.f, H_ - toolbarH_ - 4.f));
            dirty_ = true;
        } else if (pressed_ && downId_ == H_NONE && tool_ == T_SELECT &&
                   mode_ == M_BOARD && !frozen_) {
            // Select pans ONLY the full-screen board canvas. On the desktop
            // overlay it must never run a full-screen rebuild per mouse move;
            // that swallowed UI clicks right after clicking the screen.
            panX_ -= (mx_ - downX_) / zoom_; panY_ -= (my_ - downY_) / zoom_;
            downX_ = mx_; downY_ = my_; rebuildScene();
        } else if (drawing_ || panning_ || areaErase_) movePoint(mx_, my_, e.pressure);
        break;
    }
    case EV_DOWN: {
        mx_ = float(e.x); my_ = float(e.y);
        int v = 0; downId_ = hitAt(mx_, my_, &v, e.aux); downVal_ = v;
        downX_ = mx_; downY_ = my_; pressed_ = true; lastInput_ = t_;
        // Fullscreen timer: any click / Esc exits, no ink or toolbar actions underneath.
        if (timerFull_) { timerFull_ = false; dirty_ = true; break; }
        if (downId_ != H_NONE) {
            // Any UI hit wins: clear every gesture residue so the click always works.
            panning_ = false; areaErase_ = false; draggingBar_ = false;
        }
        spinDragging_ = false; spinDragY_ = my_;
        if (downId_ == H_TBAR_DRAG) {
            draggingBar_ = true; dragOffX_ = mx_ - toolbarX_; dragOffY_ = my_ - toolbarY_;
        } else if (downId_ == H_PILL_DRAG) {
            draggingPill_ = false; dragOffX_ = mx_ - toolbarX_; dragOffY_ = my_ - toolbarY_;
        } else if (downId_ == H_SETTINGS_DRAG) {
            draggingSettings_ = true;
            float sx = settingsX_ >= 0 ? settingsX_ : (W_ - 330.f*uiScale_)*.5f;
            float sy = settingsY_ >= 0 ? settingsY_ : (H_ - std::max(560.f*uiScale_, H_ - 60.f*uiScale_))*.5f;
            dragOffX_ = mx_ - sx; dragOffY_ = my_ - sy;
        } else if (downId_ == H_TIMER_DRAG) {
            draggingTimer_ = true;
            float tx = timerX_ >= 0 ? timerX_ : (settings_ ? 16.f*uiScale_ : W_ - 272.f*uiScale_ - 16.f*uiScale_);
            float ty = timerY_ >= 0 ? timerY_ : 64.f*uiScale_;
            dragOffX_ = mx_ - tx; dragOffY_ = my_ - ty;
        } else if (downId_ == H_WIDTH || downId_ == H_OPACITY || downId_ == H_SCALE) {
            Event m = e; m.kind = EV_MOVE; onEvent(m);
        } else if (downId_ == H_NONE) {
            draggingBar_ = false;                // never let a stale drag swallow ink
            if (help_ || settings_ || more_ || popover_) {
                bool modal = help_ || settings_;
                help_ = false; settings_ = false; more_ = false; popover_ = 0; dirty_ = true;
                // Closing a lightweight popover must not swallow the very stroke
                // the user is starting (e.g. dragging an area-erase rectangle).
                if (modal) break;
            }
            if (e.button == 1 || (e.key == VK_FT_SPACE)) { panning_ = true; downX_ = mx_; downY_ = my_; break; }
            if (e.button == 2) { panning_ = true; downX_ = mx_; downY_ = my_; break; }
            beginPoint(mx_, my_, e.pressure, e.pid);
        }
        dirty_ = true; break;
    }
    case EV_UP: {
        if (!pressed_) { draggingBar_ = false; panning_ = false; areaErase_ = false; break; }
        int v = 0; int id = hitAt(float(e.x), float(e.y), &v, e.aux);
        if (downId_ != H_NONE && downId_ == id &&
            downId_ != H_WIDTH && downId_ != H_OPACITY && downId_ != H_SCALE &&
            downId_ != H_TBAR_DRAG && downId_ != H_TIMER_DRAG && downId_ != H_SETTINGS_DRAG &&
            !(downId_ == H_TIMER_SPIN && spinDragging_))
            doAction(downId_, downVal_);
        else if (downId_ == H_NONE) endPoint();
        else panning_ = false;
        pressed_ = false; downId_ = H_NONE; draggingBar_ = false;
        draggingTimer_ = false; draggingPill_ = false; draggingSettings_ = false; spinDragging_ = false;
        break;
    }
    case EV_WHEEL: {
        lastInput_ = t_;
        if (timerOpen_ && !timerFull_ && timerMode_ == 1) {
            // Wheel over the countdown picker spins the hovered column.
            float s = uiScale_, w = 272.f*s, h = 344.f*s;
            float x = timerX_ >= 0 ? timerX_ : (W_-w)*.5f;
            float y = timerY_ >= 0 ? timerY_ : (H_-h)*.5f;
            float cx = float(e.x), cy = float(e.y);
            if (cx >= x+16*s && cx < x+16*s+3*(76*s+4*s) && cy >= y+78*s && cy < y+78*s+132*s) {
                int col = clampf((cx - (x+16*s)) / (76*s+4*s), 0.f, 2.f);
                doAction(H_TIMER_SPIN, col*2 + (e.wheel > 0 ? 0 : 1));
                break;
            }
        }
        if (mode_ == M_BOARD) {
            float old = zoom_;
            zoom_ = clampf(zoom_ * (e.wheel > 0 ? 1.12f : .89f), .35f, 4.f);
            panX_ += (e.x / old - e.x / zoom_); panY_ += (e.y / old - e.y / zoom_);
            rebuildScene();
        } else if (mode_ == M_SLIDES) switchPage(e.wheel > 0 ? -1 : 1);
        break;
    }
    case EV_KEY: {
        lastInput_ = t_;
        int k = e.key;
        if (e.ctrl) {
            int c = std::tolower(k & 255);
            if (c == 'z') { e.shift ? redo() : undo(); }
            else if (c == 'y') redo();
            else if (c == 's') save((homeDir()+"/FluentTeach.fteach").c_str());
            else if (c == 'o') open((homeDir()+"/FluentTeach.fteach").c_str());
            else if (c == 'e') exportPNG();
            break;
        }
        switch (k) {
        case VK_FT_ESC: if (timerFull_) { timerFull_=false; dirty_=true; break; } settings_=false; help_=false; more_=false; popover_=0; dirty_=true; break;
        case VK_FT_F1: help_ = !help_; settings_ = false; more_ = false; dirty_=true; break;
        case VK_FT_PGUP: case VK_FT_LEFT: case VK_FT_UP: switchPage(-1); break;
        case VK_FT_PGDN: case VK_FT_RIGHT: case VK_FT_DOWN: switchPage(1); break;
        case VK_FT_DELETE: clearPage(); break;
        case VK_FT_SPACE: panning_ = true; downX_=mx_; downY_=my_; break;
        default: {
            int c = std::tolower(k & 255);
            switch (c) {
            case 'p': tool_ = T_PEN; break; case 'b': tool_ = T_SOFT; break;
            case 'h': tool_ = T_HIGHLIGHT; break; case 'l': tool_ = T_LASER; break;
            case 's': tool_ = T_SHAPE; break; case 'e': tool_ = T_ERASE; break;
            case 'v': tool_ = T_SELECT; break;
            case '1': setMode(M_BOARD); break; case '2': setMode(M_SLIDES); break;
            case '3': setMode(M_DESKTOP); break; case '0': setMode(M_FLOAT); break;
            default: break;
            }
            dirty_ = true;
        }
        }
        break;
    }
    }
}

} // namespace ft
