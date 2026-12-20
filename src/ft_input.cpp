#include "ft_app.h"

namespace {
static std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return "/" + b;
    std::string r = a;
    while (r.size()>1 && (r.back()=='/'||r.back()=='\\')) r.pop_back();
    return r + "/" + b;
}
static std::string parentPath(const std::string& a) {
    std::string r = a;
    while (r.size()>1 && (r.back()=='/'||r.back()=='\\')) r.pop_back();
    size_t k = r.find_last_of("/\\");
    if (k == std::string::npos || k == 0) return "/";
    return r.substr(0,k);
}
}

#include <cctype>
#include <cstdio>

namespace ft {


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
    if (sceneDirty_) { buildSceneNow(); sceneDirty_ = false; }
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
    // meant for other applications. Only UI panels stay hittable.
    // Panels no longer disable passthrough: while a timer / settings window is
    // open the rest of the screen must still belong to the apps underneath.
    // The keep-list enumerates exactly those UI rectangles instead of making
    // the whole full-screen overlay hittable (that was the "can't operate the
    // interface behind the timer" bug).
    // Timer / settings panels must never hold the whole screen hostage: while
    // either is open the background passes through even if a pen tool is
    // selected. Only the listed UI rectangles remain hittable.
    bool panelOpen = timerOpen_ || settings_ || toolbox_ || activeTool_ != TK_NONE;
    bool draggingAny = draggingBar_ || draggingPill_ || draggingTimer_ || draggingSettings_ ||
                       draggingToolbox_ || draggingMini_ || draggingMind_ || draggingToolCard_ || draggingToolPanel_;
    bool toolFull = (activeTool_ == TK_CAMERA);   // full-screen presenter owns the screen
    bool want = !frozen_ && !timerFull_ && !toolFull && !draggingAny && (mode_ != M_BOARD) &&
                (panelOpen || (tool_ == T_SELECT && selectMode_ == 0 && !clickThrough_ && !frozen_ &&
                              !more_ && !help_ && !popover_));
    std::vector<Rect> rects;
    rects.push_back(Rect{int(toolbarX_), int(toolbarY_), int(toolbarW_), int(toolbarH_)});
    if (timerOpen_ && !timerFull_) {
        float s = uiScale_, w = timerPanelW(), h = timerPanelH();
        float x = timerX_ >= 0 ? timerX_ : (W_-w)*.5f;
        float y = timerY_ >= 0 ? timerY_ : (H_-h)*.5f;
        x = clampf(x, 4*s, std::max(4*s, W_-w-4*s));
        y = clampf(y, 4*s, std::max(4*s, H_-h-4*s));
        rects.push_back(Rect{int(x), int(y), int(w), int(h)});
    }
    if (tool_ == T_SELECT && selectMode_ == 2 && !selected_.empty()) {
        float ax0,ay0,ax1,ay1;
        if (selectionBounds(&ax0,&ay0,&ax1,&ay1)) {
            float s = uiScale_, tw = 5*46*s + 4*4*s + 12*s, th = 54*s;
            float tx = clampf((ax0+ax1)*.5f-tw*.5f, 8*s, std::max(8*s,W_-tw-8*s));
            float ty = ay0-62*s; if (ty < 8*s) ty = ay1+12*s;
            ty = clampf(ty, 8*s, std::max(8*s,H_-th-8*s));
            rects.push_back(Rect{int(tx),int(ty),int(tw),int(th)});
            if (selColorOpen_) {
                float cw = 7*30*s+16*s, ch = 44*s;
                float cx = clampf(tx,8*s,std::max(8*s,W_-cw-8*s));
                float cy = clampf(ty+46*s+14*s,8*s,std::max(8*s,H_-ch-8*s));
                rects.push_back(Rect{int(cx),int(cy),int(cw),int(ch)});
            }
        }
    }
    if (more_) {
        float s = uiScale_, mw = 300.f*s, mh = moreMenuH();
        float mx = clampf(toolbarX_ + toolbarW_ - mw, 8*s, std::max(8*s, W_-mw-8*s));
        float my = toolbarY_ - mh - 12*s;
        if (my < 8*s) my = toolbarY_ + toolbarH_ + 12*s;
        rects.push_back(Rect{int(mx), int(my), int(mw), int(mh)});
    }
    if (toolbox_) rects.push_back(Rect{int(toolboxX_>=0?toolboxX_:(W_-toolboxW())*.5f),
                                       int(toolboxY_>=0?toolboxY_:(H_-toolboxH())*.5f),
                                       int(toolboxW()), int(toolboxH())});
    if (activeTool_ != TK_NONE) {
        float s = uiScale_;
        if (activeTool_ != TK_TIMER) {
            float cx = toolCardX_>=0 ? toolCardX_ : (W_-toolCardW())*.5f;
            float cy = toolCardY_>=0 ? toolCardY_ : (H_-toolCardH())*.5f-20.f*s;
            rects.push_back(Rect{int(cx), int(cy), int(toolCardW()), int(toolCardH())});
        }
        if (funcPanel_) {
            float pw = 440.f*s, ph = 360.f*s;
            float px = toolPanelX_>=0 ? toolPanelX_ : (W_-pw)*.5f;
            float py = toolPanelY_>=0 ? toolPanelY_ : (H_-ph)*.5f;
            rects.push_back(Rect{int(px), int(py), int(pw), int(ph)});
        }
    }
    // Settings is a separate custom window; its own events never come through
    // the overlay, so it needs no keep-rect here.
    if (want == passthrough_ && rects == passthroughRects_) return;
    passthrough_ = want; passthroughRects_ = rects;
    plat_->setPassthroughRects(want, rects);
    dirty_ = true;
}
void App::frame(double dt, double now) {
    t_ = now;
    if (freezePending_ && --freezeDelay_ <= 0) {
        // Two frames later: the clean (menu-free) frame has been presented,
        // so XGetImage / BitBlt now sees the real desktop, not our own UI.
        freezePending_ = false;
        if (frozen_) captureFreezeFrame();
    }
    // Debounced settings persistence: any change anywhere (doAction, slider
    // drag, wheel, toolbar move) is caught by the serialized signature.
    std::string sig = configString();
    if (sig != cfgSig_ && now - cfgSaveAt_ > .5) { saveConfig(); cfgSaveAt_ = now; }
    pollPpt();
    toolFrame(now);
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
    if (!settings_) { dirPicker_ = false; settingsEditing_ = false; }
    if (settings_ != auxOpen_) {
        auxOpen_ = settings_;
        int aw = int(560.f*uiScale_), ah = std::min(760, int(520.f*uiScale_));
        settingsWinW_ = float(aw); settingsWinH_ = float(ah);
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
    // Remember the last real pen so "clear all" can return to it.
    if (tool_ >= T_SOFT && tool_ <= T_SHAPE) lastPenTool_ = tool_;
    bool dbl = isDouble(id);
    if (id == H_PEN_BTN || id == H_ERASE_BTN || id == H_TOOL+T_SELECT) {
        lastClickId_ = id; lastClickT_ = evtT_; lastClickX_ = mx_; lastClickY_ = my_;
    } else { lastClickId_ = 0; lastClickT_ = -1e9; }
    if (id >= H_TOOL && id < H_TOOL + T_COUNT) {
        Tool t = Tool(id - H_TOOL);
        if (t == T_SELECT) {
            tool_ = T_SELECT;
            if (dbl) popover_ = popover_ == 3 ? 0 : 3;
            else if (popover_ == 3) popover_ = 0;   // tap again hides the detail panel
            more_ = false; dirty_ = true; return;
        }
        switch (t) {
        case T_UNDO: undo(); break;
        case T_REDO: redo(); break;
        case T_CLEAR: clearPage(); break;
        case T_MORE: more_ = !more_; dirty_ = true; break;
        case T_SETTINGS: settings_ = !settings_; help_ = false; more_ = false; popover_ = 0; dirty_ = true; break;
        case T_BOARD: setMode(mode_ == M_BOARD ? M_FLOAT : M_BOARD); popover_ = 0; more_ = false; break;
        case T_DESKTOP: setMode(M_FLOAT); popover_ = 0; more_ = false; break;   // back to the bare floating toolbar
        case T_SLIDES: setMode(M_SLIDES); popover_ = 0; more_ = false; break;
        case T_FREEZE: toggleFreeze(); break;
        default: tool_ = t; more_ = false; dirty_ = true; break;
        }
        return;
    }
    switch (id) {
    case H_ACCENT: {
        static const uint32_t pal[] = { rgba(0x4c,0xd9,0xc8), rgba(0x5b,0x9c,0xff), rgba(0xb9,0x8c,0xff),
                                        rgba(0xf5,0x76,0x7e), rgba(0xff,0xc7,0x4d), rgba(0x63,0xd6,0x8f) };
        accentIdx_ = val % 6; g_accent = pal[accentIdx_]; dirty_ = true; return;
    }
    case H_SELECT_MODE:
        if (val == 0 && mode_ == M_BOARD) { toast(T("白板无后方界面","No app behind a whiteboard")); dirty_=true; return; }
        selectMode_ = val; selected_.clear(); selectRect_ = false; movingAll_ = false;
        toast(val==0 ? T("可操作后方界面","Clicks pass through to the app behind")
             : val==1 ? T("拖动可移动所有笔迹","Drag to move all ink")
                      : T("点选或框选笔迹","Click or drag to select ink"));
        dirty_ = true; return;
    case H_TOOLBOX_OPEN:
        toolbox_ = !toolbox_; activeTool_ = TK_NONE; more_ = false; popover_ = 0; dirty_ = true; return;
    case H_TOOLBOX_CLOSE: toolbox_ = false; dirty_ = true; return;
    case H_TOOL_PICK: toolPick(val); more_ = false; dirty_ = true; return;
    case H_TOOL_CLOSE: closeTool(); dirty_ = true; return;
    case H_TOOL_ITEM: toolItem(val); dirty_ = true; return;
    case H_TOOL_MINI_DRAG: return;
    case H_SEL_MOVE:
        toast(T("拖动选中笔迹即可移动","Drag selected ink to move"));
        selColorOpen_ = false; dirty_ = true; return;
    case H_SEL_CLONE: cloneSelection(); dirty_ = true; return;
    case H_SEL_RESIZE:
        toast(T("拖动四角控制点调整大小","Drag a corner handle to resize"));
        selColorOpen_ = false; dirty_ = true; return;
    case H_SEL_COLOR: selColorOpen_ = !selColorOpen_; dirty_ = true; return;
    case H_SEL_DELETE: deleteSelection(); dirty_ = true; return;
    case H_SEL_COLOR_PICK:
        if (val >= 0 && val < 7) colorSelection(kPalette[val]);
        selColorOpen_ = false; toast(T("已修改笔迹颜色","Ink colour changed"));
        dirty_ = true; return;
    case H_SEL_HANDLE: break;
    case H_SETTINGS_TAB: settingsTab_ = val; settingsScroll_ = 0.f; dirty_ = true; break;
    case H_SETTINGS_SCROLL: break;
    case H_PPT_EXIT:
        if (plat_->pptExit()) { toast(T("已退出放映", "Slideshow ended")); }
        else toast(T("未检测到放映", "No slideshow detected"));
        more_ = false; dirty_ = true; return;
    case H_TIMER_OPEN:
        timerOpen_ = !timerOpen_; more_ = false; timerLastSec_ = -1;
        if (timerOpen_ && timerX_ < 0) {   // first open: centered
            float s = uiScale_, w = timerPanelW(), h = timerPanelH();
            timerX_ = (W_ - w)*.5f; timerY_ = (H_ - h)*.5f;
        }
        dirty_ = true; return;
    case H_TIMER_CLOSE: timerOpen_ = false; timerFull_ = false; dirty_ = true; return;
    case H_TIMER_FULL: timerFull_ = !timerFull_; timerLastSec_ = -1; dirty_ = true; return;
    case H_PILL_DRAG: if (!draggingPill_) { collapsed_ = false; dirty_ = true; } return;
    case H_TIMER_MODE:
        timerMode_ = val; timerRunning_ = false; timerElapsed_ = 0; timerLastSec_ = -1;
        // Panel height changes between modes; keep the default centred vertical
        // placement (and clamp so the taller countdown panel never clips).
        if (!draggingTimer_) {
            float s = uiScale_;
            timerY_ = clampf((H_ - timerPanelH())*.5f, 4.f*s, std::max(4.f*s, H_ - timerPanelH() - 4.f*s));
        }
        dirty_ = true; return;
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
        timerDuration_ = double(std::max(60, spinH_*3600 + spinM_*60 + spinS_));
        syncSpinFromDuration();
        timerRunning_ = false; timerElapsed_ = 0; timerLastSec_ = -1;
        dirty_ = true; return;
    }
    case H_TIMER_PLUS: case H_TIMER_MINUS: {
        timerDuration_ = clampf(float(timerDuration_ + (id==H_TIMER_PLUS ? 60.0 : -60.0)), 60.f, 86340.f);
        syncSpinFromDuration(); dirty_ = true; return;
    }
    case H_TIMER_PRESET: {
        timerDuration_ = double(val * 60);
        syncSpinFromDuration();
        timerRunning_ = false; timerElapsed_ = 0; timerLastSec_ = -1;
        dirty_ = true; return;
    }
    case H_PEN_BTN:
        eraserSliding_ = false; eraserHasLast_ = false;
        tool_ = (tool_ >= T_SOFT && tool_ <= T_SHAPE) ? tool_ : Tool(lastPenTool_);
        if (dbl) popover_ = popover_ == 1 ? 0 : 1;
        else if (popover_) popover_ = 0;   // double-click to open, tap once to hide
        more_ = false; dirty_ = true; return;
    case H_ERASE_BTN:
        eraserSliding_ = false; eraserHasLast_ = false;
        tool_ = T_ERASE;
        if (dbl) popover_ = popover_ == 2 ? 0 : 2;
        else if (popover_) popover_ = 0;
        more_ = false; dirty_ = true; return;
    case H_COLLAPSE: collapsed_ = true; popover_ = 0; more_ = false; dirty_ = true; return;
    case H_EXPAND: collapsed_ = false; dirty_ = true; return;
    case H_PEN_TYPE: tool_ = Tool(val); popover_ = 1; dirty_ = true; return;
    case H_ERASE_MODE:
        eraseMode_ = val; tool_ = T_ERASE;
        eraserSliding_ = false; eraserHasLast_ = false; dirty_ = true; return;
    case H_ERASE_SIZE: eraseSize_ = val; tool_ = T_ERASE; dirty_ = true; return;
    case H_CLEAR_ALL:
        clearPage(); popover_ = 0; tool_ = Tool(lastPenTool_);
        toast(T("已清除并返回画笔","Cleared · back to pen"));
        dirty_ = true; return;
    case H_COLOR:
        color_ = kPalette[val]; penColor_ = val;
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
    case H_PREV: switchPage(-1); break;
    case H_NEXT: switchPage(1); break;
    case H_EXPORT: exportPNG(); more_ = false; break;
    case H_SAVE: save((homeDir() + "/FluentTeach.fteach").c_str()); more_ = false; break;
    case H_OPEN: open((homeDir() + "/FluentTeach.fteach").c_str()); more_ = false; break;
    case H_ERASEPAGE: clearPage(); more_ = false; break;
    case H_TOGGLE_SMART: smartDraw_ = !smartDraw_; dirty_ = true; break;
    case H_TOGGLE_PALM: palmErase_ = !palmErase_; dirty_ = true; break;
    case H_TOGGLE_PSPEED: penSpeedErase_ = !penSpeedErase_; dirty_ = true; break;
    case H_TOGGLE_PRESSURE: pressure_ = !pressure_; dirty_ = true; break;
    case H_TOGGLE_THEME: dark_ = !dark_; rebuildScene(); break;
    case H_TOGGLE_AUTOSTART:
        autostart_ = !autostart_;
        if (!plat_->setAutoStart(autostart_)) {
            autostart_ = !autostart_;
            toast(T("当前系统不支持开机自启", "Auto-start not supported here"));
        } else toast(autostart_ ? T("已开启开机自启", "Launch at login: on")
                              : T("已关闭开机自启", "Launch at login: off"));
        dirty_ = true; break;
    case H_EXPORT_DIR_EDIT:
        settingsEditing_ = true;
        snprintf(settingsInput_, sizeof(settingsInput_), "%s",
                 (exportDir_.empty() ? homeDir() : exportDir_).c_str());
        dirty_ = true; break;
    case H_EXPORT_DIR_PICK: openDirPicker(); break;
    case H_DIR_BG: break;
    case H_DIR_CANCEL: dirPicker_ = false; dirty_ = true; break;
    case H_DIR_UP:
        dirBrowse_ = parentPath(dirBrowse_); dirOff_ = 0;
        plat_->listDirs(dirBrowse_, dirEntries_); dirty_ = true; break;
    case H_DIR_ITEM: {
        int i = clampf(float(val),0.f,float(std::max(0,int(dirEntries_.size())-1)));
        if (i < int(dirEntries_.size())) {
            dirBrowse_ = joinPath(dirBrowse_, dirEntries_[size_t(i)]); dirOff_ = 0;
            plat_->listDirs(dirBrowse_, dirEntries_);
        }
        dirty_ = true; break; }
    case H_DIR_PAGE:
        dirOff_ = std::max(0, dirOff_ + (val ? 5 : -5)); dirty_ = true; break;
    case H_DIR_SELECT:
        exportDir_ = dirBrowse_; dirPicker_ = false; saveConfig();
        { std::string msg=T("导出目录已保存","Export folder saved"); toast(msg.c_str()); }
        dirty_ = true; break;
    case H_EXPORT_DIR_DEFAULT:
        exportDir_.clear(); settingsEditing_ = false;
        toast(T("导出目录已恢复默认","Export folder reset to default"));
        dirty_ = true; break;
    case H_QUIT: saveConfig(); plat_->quit(); break;
    }
}

// ---------------- function-plot touch pan / pinch -------------------------
FRect App::funcPlotRect() const {
    float s = uiScale_, w = toolCardW(), h = toolCardH();
    float x = toolCardX_>=0 ? toolCardX_ : (W_-w)*.5f;
    float y = toolCardY_>=0 ? toolCardY_ : (H_-h)*.5f-20.f*s;
    return FRect{x+186.f*s, y+52.f*s, w-160.f*s-34.f*s, h-160.f*s};
}
// True = consumed. Called BEFORE trackTouch, so a finger on the plot never
// leaks through to the desktop or gets mistaken for a palm / board gesture.
bool App::trackFunctionTouch(const Event& e) {
    if (e.pid == 0 || activeTool_ != TK_FUNCTION) return false;
    FRect pr = funcPlotRect();
    auto find = [&](int pid) -> TouchPt* {
        for (TouchPt& t : funcTouches_) if (t.pid == pid) return &t;
        return nullptr;
    };
    auto worldAt = [&](float cx, float cy, float z, float px, float py, float* wx, float* wy) {
        *wx = (cx-pr.x-pr.w*.5f)*8.f/(z*pr.w) + px;
        *wy = py + (pr.y+pr.h*.5f-cy)/(pr.h*.20f*z);
    };
    if (e.kind == EV_DOWN) {
        int v = 0;
        // UI hits (title bar drag, buttons, bubble keyboard) keep the normal path.
        if (hitAt(float(e.x), float(e.y), &v, e.aux) != H_NONE) return false;
        if (funcPanel_) return false;             // input panel owns the screen
        if (!pr.inside(float(e.x), float(e.y))) return false;
        if (!find(e.pid)) funcTouches_.push_back(TouchPt{e.pid, float(e.x), float(e.y)});
        pressed_ = false; downId_ = H_NONE;
        if (funcTouches_.size() >= 2) {
            const TouchPt& a = funcTouches_[0]; const TouchPt& b = funcTouches_[1];
            funcGCx_=(a.x+b.x)*.5f; funcGCy_=(a.y+b.y)*.5f;
            funcGDist_=std::max(20.f,std::hypot(a.x-b.x,a.y-b.y));
            funcGZoom_=funcZoom_; funcGPanX_=funcPanX_; funcGPanY_=funcPanY_;
            funcGesture_=true; funcPanning_=false;
        } else {
            funcPanning_=true; funcPanPid_=e.pid;
            funcLastX_=float(e.x); funcLastY_=float(e.y);
        }
        dirty_ = true; return true;
    }
    if (e.kind == EV_MOVE) {
        TouchPt* t = find(e.pid);
        if (!t) return false;
        t->x = float(e.x); t->y = float(e.y);
        if (funcGesture_ && funcTouches_.size() >= 2) {
            const TouchPt& a = funcTouches_[0]; const TouchPt& b = funcTouches_[1];
            float cx=(a.x+b.x)*.5f, cy=(a.y+b.y)*.5f;
            float dist=std::max(20.f,std::hypot(a.x-b.x,a.y-b.y));
            float z=clampf(funcGZoom_*dist/funcGDist_,.25f,8.f);
            float wx0=0,wy0=0;
            worldAt(funcGCx_,funcGCy_,funcGZoom_,funcGPanX_,funcGPanY_,&wx0,&wy0);
            // New view must keep that world point under the CURRENT midpoint:
            // this single formula covers both pinch and two-finger panning.
            funcPanX_ = wx0 - (cx-pr.x-pr.w*.5f)*8.f/(z*pr.w);
            funcPanY_ = wy0 - (pr.y+pr.h*.5f-cy)/(pr.h*.20f*z);
            funcZoom_ = z;
            dirty_ = true; return true;
        }
        if (funcPanning_ && e.pid == funcPanPid_) {
            float dx=t->x-funcLastX_, dy=t->y-funcLastY_;
            funcPanX_ -= dx*8.f/(funcZoom_*pr.w);
            funcPanY_ += dy/(pr.h*.20f*funcZoom_);
            funcLastX_=t->x; funcLastY_=t->y;
            dirty_ = true; return true;
        }
        return false;
    }
    if (e.kind == EV_UP) {
        for (size_t i=0;i<funcTouches_.size();++i)
            if (funcTouches_[i].pid==e.pid){ funcTouches_.erase(funcTouches_.begin()+i); break; }
        if (funcTouches_.size() < 2) funcGesture_ = false;
        if (funcTouches_.empty()) funcPanning_ = false;
        else if (!funcGesture_) {   // remaining finger continues as single-finger pan
            funcPanning_=true; funcPanPid_=funcTouches_[0].pid;
            funcLastX_=funcTouches_[0].x; funcLastY_=funcTouches_[0].y;
        }
        pressed_ = false; downId_ = H_NONE;
        dirty_ = true; return true;
    }
    return false;
}

// ---------------- mini-board local ink ------------------------------------
void App::beginMini(float x, float y, float pressure) {
    FRect br = miniBoardRect();
    miniDrawing_ = true; mini_ = Stroke();
    mini_.tool = tool_; mini_.color = color_; mini_.width = width_;
    mini_.pts.push_back(InkPoint{x-br.x, y-br.y,
        (pressure_ && pressure > 0) ? pressure : 1.f, evtT_});
    dirty_ = true;
}
void App::moveMini(float x, float y, float pressure) {
    if (!miniDrawing_) return;
    FRect br = miniBoardRect();
    InkPoint q{x-br.x, y-br.y, (pressure_ && pressure > 0) ? pressure : 1.f, evtT_};
    if (!mini_.pts.empty()) {
        const InkPoint& p0 = mini_.pts.back();
        float dx=q.x-p0.x, dy=q.y-p0.y;
        if (dx*dx+dy*dy < .5f) return;
    }
    mini_.pts.push_back(q); dirty_ = true;
}
void App::endMini() {
    if (!miniDrawing_) return;
    miniDrawing_ = false;
    if (!mini_.pts.empty()) miniInk_.push_back(mini_);
    mini_ = Stroke(); dirty_ = true;
}

// ---------------- multi-touch: two-finger pan/pinch + palm eraser ----------
FRect App::miniBoardRect() const {
    float s = uiScale_, w = toolCardW(), h = toolCardH();
    float x = toolCardX_>=0 ? toolCardX_ : (W_-w)*.5f;
    float y = toolCardY_>=0 ? toolCardY_ : (H_-h)*.5f-20.f*s;
    return FRect{x, y+40.f*s, w, h-40.f*s};
}
void App::gestureStart() {
    if (touches_.size() < 2) return;
    const TouchPt& a = touches_[0]; const TouchPt& b = touches_[1];
    gCx_ = (a.x+b.x)*.5f; gCy_ = (a.y+b.y)*.5f;
    gDist_ = std::max(20.f, std::hypot(a.x-b.x, a.y-b.y));
    gPanX_ = panX_; gPanY_ = panY_; gZoom_ = zoom_;
    gesture_ = true;
}
void App::gestureApply() {
    if (touches_.size() < 2) return;
    const TouchPt& a = touches_[0]; const TouchPt& b = touches_[1];
    float cx = (a.x+b.x)*.5f, cy = (a.y+b.y)*.5f;
    float dist = std::max(20.f, std::hypot(a.x-b.x, a.y-b.y));
    float z = clampf(gZoom_ * dist / gDist_, .35f, 4.f);
    // Keep the WORLD point under the starting midpoint anchored, so both
    // two-finger panning (center moves) and pinch zoom feel natural.
    float wx0 = gCx_/gZoom_ + gPanX_, wy0 = gCy_/gZoom_ + gPanY_;
    zoom_ = z; panX_ = wx0 - cx/zoom_; panY_ = wy0 - cy/zoom_;
    rebuildScene(); dirty_ = true;
}
// Returns true when the touch event was fully handled (skip the normal path).
bool App::trackTouch(const Event& e) {
    if (e.pid == 0) return false;
    // While a tool card is open, a large contact or a second finger must NOT
    // erase ink behind the overlay or pan the whiteboard: function tool has
    // its own gesture path, other tools are point-and-click.
    if (activeTool_ != TK_NONE) return false;
    // Two-finger pan/pinch belongs to the full-screen board; the PALM ERASER
    // must also work while annotating the desktop / slideshow.
    bool wantPalm = palmErase_ && e.ptype == 1;
    if (mode_ != M_BOARD && !wantPalm) return false;
    auto find = [&](int pid) -> TouchPt* {
        for (TouchPt& t : touches_) if (t.pid == pid) return &t;
        return nullptr;
    };
    if (e.kind == EV_DOWN) {
        int v = 0;
        if (hitAt(float(e.x), float(e.y), &v, e.aux) != H_NONE) return false; // UI wins
        if (!find(e.pid)) touches_.push_back(TouchPt{e.pid, float(e.x), float(e.y)});
        // Palm: a large TOUCH contact acts as a wide eraser while it is down,
        // then the pen is back immediately on lift (tool never changes).
        if (palmErase_ && e.ptype == 1 && e.contact >= 34.f && touches_.size() == 1) {
            if (drawing_) endPoint();
            pressed_ = false; downId_ = H_NONE;
            palmActive_ = true;
            palmRad_ = clampf(e.contact*.65f, 20.f, 72.f);
            palmLastX_ = float(e.x); palmLastY_ = float(e.y);
            normalEraseAt(palmLastX_, palmLastY_, palmRad_);
            dirty_ = true; return true;
        }
        if (palmActive_) return true;
        if (touches_.size() >= 2) {
            if (drawing_) endPoint();
            pressed_ = false; downId_ = H_NONE;
            gestureStart(); dirty_ = true; return true;
        }
        return false;                        // normal one-finger stroke
    }
    if (e.kind == EV_MOVE) {
        TouchPt* t = find(e.pid);
        if (!t) return false;
        t->x = float(e.x); t->y = float(e.y);
        if (palmActive_) {
            float dx = t->x-palmLastX_, dy = t->y-palmLastY_;
            float d = std::hypot(dx,dy), step = std::max(3.f, palmRad_*.4f);
            int n = std::min(14, int(d/step));
            for (int i = 1; i <= n; ++i) {
                float q = float(i)/float(n);
                normalEraseAt(palmLastX_+dx*q, palmLastY_+dy*q, palmRad_);
            }
            if (n) { palmLastX_ = t->x; palmLastY_ = t->y; }
            dirty_ = true; return true;
        }
        if (gesture_) { gestureApply(); return true; }
        return false;
    }
    if (e.kind == EV_UP) {
        for (size_t i = 0; i < touches_.size(); ++i)
            if (touches_[i].pid == e.pid) { touches_.erase(touches_.begin()+i); break; }
        if (palmActive_) {
            if (touches_.empty()) palmActive_ = false;
            dirty_ = true; return true;      // no stroke to finish
        }
        if (gesture_) {
            if (touches_.size() < 2) { gesture_ = false; pressed_ = false; downId_ = H_NONE; }
            dirty_ = true; return true;
        }
        return false;
    }
    return false;
}

void App::onEvent(const Event& e) {
    evtT_ = e.t > 0 ? e.t : t_;
    if (trackFunctionTouch(e)) return;  // plot pan/pinch takes priority
    if (trackTouch(e)) return;   // two-finger pan/pinch or palm eraser consumed it
    // keep one active pointer per stroke (mouse messages have pid 0)
    if (drawing_ && e.pid != 0 && curPid_ != 0 && e.pid != curPid_ &&
        (e.kind == EV_MOVE || e.kind == EV_UP)) return;
    switch (e.kind) {
    case EV_AUXCLOSE: settings_ = false; dirty_ = true; break;
    case EV_QUIT: saveConfig(); plat_->quit(); break;
    case EV_RESIZE: resize(e.newW, e.newH); break;
    case EV_TICK: break;
    case EV_MOVE: {
        mx_ = float(e.x); my_ = float(e.y);
        int v = 0; int id = hitAt(mx_, my_, &v, e.aux);
        if (id != hover_ || v != hoverVal_) { hover_ = id; hoverVal_ = v; dirty_ = true; }
        if (miniDrawing_) { moveMini(mx_, my_, e.pressure); break; }
        if (draggingToolbox_) {
            toolboxX_ = clampf(mx_-dragOffX_, 6.f*uiScale_, std::max(6.f*uiScale_, W_-toolboxW()-6.f*uiScale_));
            toolboxY_ = clampf(my_-dragOffY_, 6.f*uiScale_, std::max(6.f*uiScale_, H_-toolboxH()-6.f*uiScale_));
            dirty_ = true; break;
        }
        if (draggingMini_) {
            miniX_ = clampf(mx_-dragOffX_, 6.f*uiScale_, std::max(6.f*uiScale_, W_-560.f*uiScale_-6.f*uiScale_));
            miniY_ = clampf(my_-dragOffY_, 6.f*uiScale_, std::max(6.f*uiScale_, H_-400.f*uiScale_-6.f*uiScale_));
            dirty_ = true; break;
        }
        if (draggingToolPanel_) {
            float s = uiScale_, w = 440.f*s, h = 360.f*s;
            toolPanelX_ = clampf(mx_-dragOffX_, 4.f*s, std::max(4.f*s, W_-w-4.f*s));
            toolPanelY_ = clampf(my_-dragOffY_, 4.f*s, std::max(4.f*s, H_-h-4.f*s));
            dirty_ = true; break;
        }
        if (draggingToolCard_) {
            float s = uiScale_, w = toolCardW(), h = toolCardH();
            toolCardX_ = clampf(mx_-dragOffX_, 4.f*s, std::max(4.f*s, W_-w-4.f*s));
            toolCardY_ = clampf(my_-dragOffY_, 46.f*s, std::max(46.f*s, H_-h-4.f*s));
            dirty_ = true; break;
        }
        if (draggingMind_ && mindSel_>=0 && size_t(mindSel_)<mindNodes_.size()) {
            float s=uiScale_, cx=(W_-toolCardW())*.5f, cy=(H_-toolCardH())*.5f-20.f*s;
            mindNodes_[size_t(mindSel_)].x = clampf(mx_-dragOffX_, cx+20.f*s, cx+toolCardW()-20.f*s);
            mindNodes_[size_t(mindSel_)].y = clampf(my_-dragOffY_, cy+60.f*s, cy+toolCardH()-60.f*s);
            dirty_ = true; break;
        }
        if (resizeHandle_ >= 0) { applyResize(mx_, my_); dirty_ = true; break; }
        if (movingSelection_) {
            float dx = mx_ - selLastX_, dy = my_ - selLastY_;
            if (mode_ == M_BOARD) { dx /= zoom_; dy /= zoom_; }
            for (int idx : selected_) if (idx >= 0 && size_t(idx) < strokes_.size())
                for (InkPoint& q : strokes_[size_t(idx)].pts) { q.x += dx; q.y += dy; }
            selLastX_ = mx_; selLastY_ = my_; rebuildScene(); dirty_ = true; break;
        }
        if (movingAll_) {
            // "Move ink" sub-mode moves EVERY stroke of the current page/scene,
            // not just the one under the pointer (Seewo-style whole-page drag).
            float dx = mx_ - moveAllLastX_, dy = my_ - moveAllLastY_;
            if (mode_ == M_BOARD) { dx /= zoom_; dy /= zoom_; }
            if (dx || dy) {
                int sc = mode_ == M_BOARD ? 1 : (mode_ == M_SLIDES ? 2 : 0);
                for (Stroke& st : strokes_) {
                    if (st.page != page_ || st.scene != sc) continue;
                    for (InkPoint& q : st.pts) { q.x += dx; q.y += dy; }
                }
                rebuildScene();
            }
            moveAllLastX_ = mx_; moveAllLastY_ = my_; dirty_ = true; break;
        }
        if (selectRect_) { selX1_ = mx_; selY1_ = my_; dirty_ = true; break; }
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
            // Absolute screen-space drag. Never derive the delta from client
            // coordinates: moving the window shifts the cursor's client coords
            // by -delta, which feeds back as an oscillation ("twitching").
            plat_->auxDrag(e.sx, e.sy);
            dirty_ = true;
        } else if (pressed_ && downId_ == H_SETTINGS_SCROLL) {
            float trackY = 52.f*uiScale_, trackH = float(620.f*uiScale_) - trackY - 10.f*uiScale_;
            settingsScroll_ = clampf((my_ - trackY) / std::max(1.f, trackH) * settingsMaxScroll_, 0.f, settingsMaxScroll_); dirty_ = true;
        } else if (draggingTimer_) {
            timerX_ = clampf(mx_ - dragOffX_, 0.f, std::max(0.f, W_ - 272.f*uiScale_));
            timerY_ = clampf(my_ - dragOffY_, 0.f, std::max(0.f, H_ - timerPanelH()));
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
                   selectMode_ == 0 && mode_ == M_BOARD && !frozen_) {
            // Select pans ONLY the full-screen board canvas. On the desktop
            // overlay it must never run a full-screen rebuild per mouse move;
            // that swallowed UI clicks right after clicking the screen.
            panX_ -= (mx_ - downX_) / zoom_; panY_ -= (my_ - downY_) / zoom_;
            downX_ = mx_; downY_ = my_; rebuildScene();
        } else if (drawing_ || panning_ || areaErase_) movePoint(mx_, my_, e.pressure);
        else if (pressed_ && downId_ == H_NONE && tool_ == T_ERASE && !frozen_) {
            // The ball is a follow-the-pointer overlay: every motion must
            // invalidate the frame, otherwise the cursor simply never shows.
            eraserSliding_ = (eraseMode_ == 2 && id == H_NONE);
            dirty_ = true;
            if (eraseMode_ == 2) {
                // Distance-throttled cutting with interpolated gap filling:
                // fast drags still erase a continuous swath, but we avoid a
                // full stroke-table scan on every single motion event.
                static const float kRad[] = { 8.f, 18.f, 34.f };
                float step = std::max(3.f, kRad[eraseSize_]*uiScale_*.45f);
                if (!eraserHasLast_) { eraserLastX_ = mx_; eraserLastY_ = my_; eraserHasLast_ = true; }
                float dx = mx_ - eraserLastX_, dy = my_ - eraserLastY_;
                float dist = std::sqrt(dx*dx + dy*dy);
                if (dist >= step) {
                    int n = std::min(12, int(dist/step));
                    for (int i = 1; i <= n; ++i) {
                        float t = float(i)/float(n);
                        normalEraseAt(eraserLastX_ + dx*t, eraserLastY_ + dy*t);
                    }
                    eraserLastX_ = mx_; eraserLastY_ = my_;
                }
            } else if (eraseMode_ == 1) eraseAt(mx_, my_);
        }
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
        if (downId_ == H_TOOLBOX_DRAG) {
            draggingToolbox_ = true;
            dragOffX_ = mx_ - (toolboxX_>=0?toolboxX_:(W_-toolboxW())*.5f);
            dragOffY_ = my_ - (toolboxY_>=0?toolboxY_:(H_-toolboxH())*.5f);
        } else if (downId_ == H_TOOL_MINI_DRAG) {
            draggingMini_ = true; dragOffX_ = mx_-miniX_; dragOffY_ = my_-miniY_;
        } else if (downId_ == H_TOOL_ITEM && downVal_ >= 400 && downVal_ < 500 &&
                   activeTool_ == TK_MINDMAP && size_t(downVal_-400) < mindNodes_.size()) {
            draggingMind_ = true;
            dragOffX_ = mx_-mindNodes_[size_t(downVal_-400)].x;
            dragOffY_ = my_-mindNodes_[size_t(downVal_-400)].y;
        }
        if (downId_ == H_SEL_HANDLE) {
            float a0,b0,a1,b1;
            if (selectionBounds(&a0,&b0,&a1,&b1)) {
                float s = uiScale_, pad = 8.f*s;
                float cx[4] = {a0-pad, a1+pad, a1+pad, a0-pad};
                float cy[4] = {b0-pad, b0-pad, b1+pad, b1+pad};
                const int opp[4] = {2,3,0,1};
                int h = clampf(float(downVal_), 0.f, 3.f);
                resizeHandle_ = h;
                resizeAx_ = cx[opp[h]]; resizeAy_ = cy[opp[h]];
                resizeW0_ = std::max(10.f, a1-a0); resizeH0_ = std::max(10.f, b1-b0);
                resizeOrig_.clear();
                for (int idx : selected_)
                    if (idx >= 0 && size_t(idx) < strokes_.size()) resizeOrig_.push_back(strokes_[size_t(idx)]);
                dirty_ = true;
            }
        }
        if (downId_ == H_TOOL_CARD_DRAG) {
            float s = uiScale_;
            if (downVal_ == 1) {
                float w = 440.f*s, h = 360.f*s;
                float x = toolPanelX_>=0 ? toolPanelX_ : (W_-w)*.5f;
                float y = toolPanelY_>=0 ? toolPanelY_ : (H_-h)*.5f;
                draggingToolPanel_ = true;
                dragOffX_ = mx_-x; dragOffY_ = my_-y;
            } else {
                float w = toolCardW(), h = toolCardH();
                float x = toolCardX_>=0 ? toolCardX_ : (W_-w)*.5f;
                float y = toolCardY_>=0 ? toolCardY_ : (H_-h)*.5f-20.f*s;
                draggingToolCard_ = true;
                dragOffX_ = mx_-x; dragOffY_ = my_-y;
            }
        } else if (downId_ == H_TBAR_DRAG) {
            draggingBar_ = true; dragOffX_ = mx_ - toolbarX_; dragOffY_ = my_ - toolbarY_;
        } else if (downId_ == H_PILL_DRAG) {
            draggingPill_ = false; dragOffX_ = mx_ - toolbarX_; dragOffY_ = my_ - toolbarY_;
        } else if (downId_ == H_SETTINGS_DRAG) {
            draggingSettings_ = true; lastAuxX_ = mx_; lastAuxY_ = my_;
            plat_->auxStartDrag(e.sx, e.sy);
        } else if (downId_ == H_SETTINGS_SCROLL) {
            float trackY = 52.f*uiScale_, trackH = float(620.f*uiScale_) - trackY - 10.f*uiScale_;
            settingsScroll_ = clampf((my_ - trackY) / std::max(1.f, trackH) * settingsMaxScroll_, 0.f, settingsMaxScroll_);
            dirty_ = true;
        } else if (downId_ == H_TIMER_DRAG) {
            draggingTimer_ = true;
            float tx = timerX_ >= 0 ? timerX_ : (settings_ ? 16.f*uiScale_ : W_ - 272.f*uiScale_ - 16.f*uiScale_);
            float ty = timerY_ >= 0 ? timerY_ : 64.f*uiScale_;
            dragOffX_ = mx_ - tx; dragOffY_ = my_ - ty;
        } else if (downId_ == H_WIDTH || downId_ == H_OPACITY || downId_ == H_SCALE) {
            Event m = e; m.kind = EV_MOVE; onEvent(m);
        } else if (downId_ == H_NONE) {
            // While the overlay passes clicks through, an event with no UI hit
            // belongs to the program BEHIND us: never start ink/gestures here.
            // EXCEPTION: the mini-board card's white area is a real writing
            // surface even though it sits inside a passthrough keep-rect.
            bool inMini = activeTool_ == TK_MINIBOARD &&
                          miniBoardRect().inside(mx_, my_);
            if (passthrough_ && !inMini) { dirty_ = true; break; }
            if (inMini) {
                if (tool_ == T_PEN || tool_ == T_SOFT || tool_ == T_HIGHLIGHT ||
                    tool_ == T_SHAPE || tool_ == T_LASER) beginMini(mx_, my_, e.pressure);
                dirty_ = true; break;
            }
            draggingBar_ = false;                // never let a stale drag swallow ink
            if (help_ || settings_ || more_ || popover_) {
                bool modal = help_ || settings_;
                help_ = false; settings_ = false; more_ = false; popover_ = 0;
                selColorOpen_ = false; dirty_ = true;
                // Closing a lightweight popover must not swallow the very stroke
                // the user is starting (e.g. dragging an area-erase rectangle).
                if (modal) break;
            }
            if (e.button == 1 || (e.key == VK_FT_SPACE)) { panning_ = true; downX_ = mx_; downY_ = my_; break; }
            if (e.button == 2) { panning_ = true; downX_ = mx_; downY_ = my_; break; }
            if (tool_ == T_SELECT && selectMode_ > 0 && !frozen_) {
                int idx = strokeIndexAt(mx_, my_);
                if (selectMode_ == 1) {
                    (void)idx;
                    movingAll_ = true; moveAllLastX_ = mx_; moveAllLastY_ = my_;
                } else if (selectMode_ == 2) {
                    bool inSel = idx >= 0 && std::find(selected_.begin(), selected_.end(), idx) != selected_.end();
                    if (inSel) { movingSelection_ = true; selLastX_ = mx_; selLastY_ = my_; }
                    else if (idx >= 0) toggleSelection(idx);
                    else { selectRect_ = true; selX0_=selX1_=mx_; selY0_=selY1_=my_; }
                }
                dirty_ = true; break;
            }
            if (activeTool_ == TK_MINIBOARD && !miniBoardRect().inside(mx_, my_)) {
                dirty_ = true; break;   // outside the floating board: no ink
            }
            beginPoint(mx_, my_, e.pressure, e.pid);
        }
        dirty_ = true; break;
    }
    case EV_UP: {
        if (miniDrawing_) endMini();
        if (resizeHandle_ >= 0) { resizeHandle_ = -1; resizeOrig_.clear(); dirty_ = true; }
        if (movingSelection_) { movingSelection_ = false; dirty_ = true; }
        if (movingAll_) { movingAll_ = false; dirty_ = true; }
        if (eraserSliding_) { eraserSliding_ = false; eraserHasLast_ = false; dirty_ = true; }
        if (draggingToolbox_ || draggingMini_ || draggingMind_ || draggingToolCard_) {
            draggingToolbox_ = draggingMini_ = draggingMind_ = draggingToolCard_ = draggingToolPanel_ = false;
            dirty_ = true;
        }
        if (selectRect_) {
            selX1_ = float(e.x); selY1_ = float(e.y);
            selectInRect(); selectRect_ = false; dirty_ = true;
        }
        if (!pressed_) { draggingBar_ = false; panning_ = false; areaErase_ = false; break; }
        int v = 0; int id = hitAt(float(e.x), float(e.y), &v, e.aux);
        if (downId_ != H_NONE && downId_ == id &&
            downId_ != H_WIDTH && downId_ != H_OPACITY && downId_ != H_SCALE &&
            downId_ != H_TBAR_DRAG && downId_ != H_TIMER_DRAG && downId_ != H_SETTINGS_DRAG &&
            downId_ != H_SEL_HANDLE && downId_ != H_TOOLBOX_DRAG &&
            downId_ != H_TOOL_MINI_DRAG &&
            !(downId_ == H_TOOL_ITEM && downVal_ >= 400 && downVal_ < 500 &&
              activeTool_ == TK_MINDMAP &&
              (std::fabs(float(e.x)-downX_)>5.f || std::fabs(float(e.y)-downY_)>5.f)) &&
            !(downId_ == H_TIMER_SPIN && spinDragging_))
            doAction(downId_, downVal_);
        else if (downId_ == H_NONE) endPoint();
        else panning_ = false;
        pressed_ = false; downId_ = H_NONE; draggingBar_ = false;
        draggingTimer_ = false; draggingPill_ = false; draggingSettings_ = false; spinDragging_ = false;
        draggingToolbox_ = draggingMini_ = draggingMind_ = draggingToolCard_ = draggingToolPanel_ = false;
        break;
    }
    case EV_WHEEL: {
        lastInput_ = t_;
        if (activeTool_ == TK_FUNCTION) {
            FRect r = funcPlotRect();
            if (float(e.x)>=r.x && float(e.x)<r.x+r.w && float(e.y)>=r.y && float(e.y)<r.y+r.h) {
                toolItem(e.wheel>0 ? 113 : 114); break;
            }
        }
        if (e.aux && settings_) {
            settingsScroll_ = clampf(settingsScroll_ - e.wheel * .35f, 0.f, settingsMaxScroll_);
            dirty_ = true; break;
        }
        if (timerOpen_ && !timerFull_ && timerMode_ == 1) {
            // Wheel over the countdown picker spins the hovered column.
            float s = uiScale_, w = timerPanelW(), h = timerPanelH();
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
        // Settings export-path field (events come from the separate OS window).
        if (e.aux && settings_ && dirPicker_) {
            if (e.key == VK_FT_ESC) { dirPicker_=false; dirty_=true; }
            break;
        }
        if (e.aux && settings_ && settingsEditing_) {
            int k = e.key;
            if (k == VK_FT_ESC) { settingsEditing_=false; dirty_=true; break; }
            if (k == VK_FT_ENTER) {
                exportDir_ = settingsInput_;
                if (!exportDir_.empty() && exportDir_.back()=='/') exportDir_.pop_back();
                settingsEditing_=false; saveConfig();
                toast(T("导出目录已保存","Export folder saved")); dirty_=true; break;
            }
            settingsKey(k); dirty_=true; break;
        }
        // Function editor: capture ALL keys while the input box is active so
        // global shortcuts (p/b/h/...) cannot steal characters.
        if (activeTool_ == TK_FUNCTION && funcEditing_) {
            int k = e.key;
            if (k == VK_FT_ESC) { funcEditing_=false; funcError_=false; dirty_=true; break; }
            if (k == VK_FT_ENTER) { toolFuncAdd(); dirty_=true; break; }
            if (k == VK_FT_BACKSPACE) {
                size_t n = strlen(funcInput_); if (n) funcInput_[n-1]=0;
                funcError_=false; dirty_=true; break;
            }
            if (k >= 0x20 && k <= 0x7e && strlen(funcInput_) < 60) {
                char c = char(k);
                if ((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
                    c=='('||c==')'||c=='+'||c=='-'||c=='*'||c=='/'||c=='^'||c=='.'||c==' ') {
                    size_t n=strlen(funcInput_); funcInput_[n]=c; funcInput_[n+1]=0;
                    funcError_=false;
                }
            }
            dirty_=true; break;
        }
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
        case VK_FT_ESC: if (timerFull_) { timerFull_=false; dirty_=true; break; }
            if (activeTool_ != TK_NONE || toolbox_) { closeTool(); break; }
            if (timerOpen_) { timerOpen_ = false; dirty_ = true; break; }
            settings_=false; help_=false; more_=false; popover_=0; dirty_=true; break;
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

// Automated regression for multi-touch math, callable via --selftest-touch.
// Real touch hardware is not available in this environment, so synthetic
// pointer events with distinct pids exercise exactly the same event path.
void App::touchSelfTest() {
    int fails = 0;
    auto check = [&](bool ok, const char* name) {
        printf("  %-34s %s\n", name, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    };
    printf("== multi-touch selftest ==\n");
    setMode(M_BOARD);
    zoom_ = 1.f; panX_ = panY_ = 0; palmErase_ = true; penSpeedErase_ = false;
    auto ev = [&](int kind, int pid, float x, float y, float contact = 10.f, int ptype = 1) {
        Event e; e.kind = kind; e.pid = pid; e.x = int(x); e.y = int(y);
        e.contact = contact; e.ptype = ptype; e.t = t_ + .01; return e;
    };
    // 1) palm: large contact erases, never starts a stroke, lifts back to pen
    onEvent(ev(EV_DOWN, 11, 300, 300, 60.f));
    check(palmActive_ && !drawing_, "palm detected, no ink started");
    size_t n0 = strokes_.size();
    onEvent(ev(EV_MOVE, 11, 340, 300, 60.f));
    onEvent(ev(EV_UP, 11, 340, 300, 60.f));
    check(!palmActive_ && strokes_.size() == n0, "palm lift restores pen");
    // 2) one-finger stroke still works (a second finger must not be required)
    onEvent(ev(EV_DOWN, 12, 400, 400));
    check(drawing_, "single-finger stroke begins");
    onEvent(ev(EV_MOVE, 12, 460, 430));
    // 3) second finger -> pinch + two-finger pan
    onEvent(ev(EV_DOWN, 13, 600, 400));
    check(gesture_ && !drawing_, "two fingers start gesture");
    float z0 = zoom_, px0 = panX_, py0 = panY_;
    onEvent(ev(EV_MOVE, 13, 700, 460));    // spread + move midpoint
    check(zoom_ > z0, "pinch zoom out/in changes zoom");
    check(panX_ != px0 || panY_ != py0, "two-finger pan moves canvas");
    // anchor consistency: world point under the start midpoint is preserved
    float wx0 = gCx_/gZoom_ + gPanX_;
    float cx = (touches_[0].x+touches_[1].x)*.5f;
    float wx1 = cx/zoom_ + panX_;
    check(std::fabs(wx0-wx1) < .01f, "zoom anchored at gesture center");
    onEvent(ev(EV_UP, 12, 460, 430));
    onEvent(ev(EV_UP, 13, 700, 460));
    check(!gesture_ && touches_.empty(), "gesture ends on lift");
    // 4) back to board pen: normal stroke still possible
    onEvent(ev(EV_DOWN, 14, 500, 500));
    check(drawing_, "pen works after gestures");
    onEvent(ev(EV_UP, 14, 500, 500));
    // 5) Function tool: single-finger plot pan, two-finger pinch + pan
    activateTool(TK_FUNCTION);
    FRect fp = funcPlotRect();
    float fcx = fp.x+fp.w*.5f, fcy = fp.y+fp.h*.5f;
    auto fev = [&](int kind, int pid, float x, float y) {
        Event e = ev(kind, pid, x, y, 12.f);
        e.t = t_ + .02; return e;
    };
    onEvent(fev(EV_DOWN, 21, fcx-60, fcy));
    check(funcPanning_ && !palmActive_, "plot: single finger starts pan");
    onEvent(fev(EV_MOVE, 21, fcx-20, fcy+30));
    check(funcPanX_ != 0.f && funcPanY_ != 0.f, "plot: finger drag pans view");
    onEvent(fev(EV_UP, 21, fcx-20, fcy+30));
    check(!funcPanning_, "plot: pan ends on lift");
    float fz0 = funcZoom_, fpx0 = funcPanX_, fpy0 = funcPanY_;
    onEvent(fev(EV_DOWN, 22, fcx-80, fcy));
    onEvent(fev(EV_DOWN, 23, fcx+80, fcy));
    check(funcGesture_ && funcTouches_.size() == 2, "plot: two fingers start pinch");
    float fwx0 = (funcGCx_-fp.x-fp.w*.5f)*8.f/(funcGZoom_*fp.w)+funcGPanX_;
    float fwy0 = funcGPanY_ + (fp.y+fp.h*.5f-funcGCy_)/(fp.h*.20f*funcGZoom_);
    onEvent(fev(EV_MOVE, 23, fcx+180, fcy+50));
    check(funcZoom_ > fz0, "plot: pinch changes zoom");
    check(funcPanX_ != fpx0 || funcPanY_ != fpy0, "plot: two-finger pan moves view");
    float fmx = (funcTouches_[0].x+funcTouches_[1].x)*.5f;
    float fmy = (funcTouches_[0].y+funcTouches_[1].y)*.5f;
    float fwx1 = (fmx-fp.x-fp.w*.5f)*8.f/(funcZoom_*fp.w)+funcPanX_;
    float fwy1 = funcPanY_ + (fp.y+fp.h*.5f-fmy)/(fp.h*.20f*funcZoom_);
    check(std::fabs(fwx0-fwx1) < .02f && std::fabs(fwy0-fwy1) < .02f,
          "plot: pinch anchored at gesture center");
    onEvent(fev(EV_UP, 22, fcx-80, fcy));
    onEvent(fev(EV_UP, 23, fcx+180, fcy+50));
    check(!funcGesture_ && funcTouches_.empty(), "plot: gesture ends on lift");
    toolItem(116);
    check(funcZoom_ == 1.f && funcPanX_ == 0.f && funcPanY_ == 0.f, "plot: reset view");
    // Large contact inside a tool must not erase the ink behind the overlay.
    onEvent(ev(EV_DOWN, 24, fcx, fcy, 60.f));
    check(!palmActive_, "tool open: large contact not palm eraser");
    onEvent(ev(EV_UP, 24, fcx, fcy, 60.f));
    // 6) Touch drag of the function CARD itself (title bar hit).
    render();                        // build the hit table for this frame
    float tcx0 = toolCardX_ >= 0 ? toolCardX_ : (W_-toolCardW())*.5f;
    float tty = fp.y - 32.f*uiScale_;    // card title bar, screen-size independent
    onEvent(fev(EV_DOWN, 31, tcx0+120.f, tty));
    onEvent(fev(EV_MOVE, 31, tcx0+160.f, tty+24.f));
    onEvent(fev(EV_UP, 31, tcx0+160.f, tty+24.f));
    check(toolCardX_ >= 0 && std::fabs(toolCardX_-tcx0) > 10.f,
          "plot card: touch drag moves card");
    closeTool();
    printf(fails ? "TOUCH SELFTEST FAILED (%d)\n" : "TOUCH SELFTEST OK\n", fails);
}

} // namespace ft
