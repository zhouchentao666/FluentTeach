#include "ft_app.h"
#include <cstdio>
#include <sstream>

namespace ft {

static const uint32_t kPalette[] = {
    rgba(0x4c, 0xd9, 0xc8), rgba(0x5b, 0x9c, 0xff), rgba(0xf5, 0x76, 0x7e),
    rgba(0xff, 0xc7, 0x4d), rgba(0xb9, 0x8c, 0xff), rgba(0x28, 0x2c, 0x34),
    rgba(0xff, 0xff, 0xff)
};
static int sceneOf(Mode m) { return m == M_BOARD ? 1 : (m == M_SLIDES ? 2 : 0); }
static float distToSeg(float px, float py, float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay;
    float l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? clampf(((px - ax) * dx + (py - ay) * dy) / l2, 0.f, 1.f) : 0.f;
    return std::sqrt((px - ax - dx * t) * (px - ax - dx * t) + (py - ay - dy * t) * (py - ay - dy * t));
}

void App::init(Platform* p, int w, int h) {
    plat_ = p;
    int fw = 0, fh = 0;
    uint32_t* fb = plat_->framebuffer(&fw, &fh);
    out_ = Painter(fb, fw, fh);
    W_ = fw; H_ = fh;
    sceneBuf_.assign(size_t(W_) * H_, 0);
    scene_ = Painter(sceneBuf_.data(), W_, H_);
    color_ = kPalette[0];
    setMode(M_FLOAT);        // start as a bare floating toolbar over the desktop
    rebuildScene();
    dirty_ = true;
}
void App::resize(int w, int h) {
    int fw = 0, fh = 0;
    uint32_t* buf = plat_->framebuffer(&fw, &fh);
    out_ = Painter(buf, fw, fh);
    W_ = fw; H_ = fh;
    sceneBuf_.assign(size_t(W_) * H_, 0);
    scene_ = Painter(sceneBuf_.data(), W_, H_);
    (void)w; (void)h;
    rebuildScene(); dirty_ = true;
}
void App::toast(const char* s) { toast_ = s; toastUntil_ = t_ + 2.2; dirty_ = true; }

void App::setMode(Mode m) {
    mode_ = m; panX_ = panY_ = 0; zoom_ = 1.f;
    // Board = borderless full-screen window. Float / desktop / slides = transparent
    // always-on-top overlay, so real PowerPoint/WPS slideshows stay visible underneath.
    bool overlay = (m != M_BOARD);
    plat_->resize(W_, H_, m == M_BOARD ? WIN_FULLSCREEN : WIN_OVERLAY);
    plat_->setTopmost(overlay && topmost_);
    plat_->setClickThrough(overlay && clickThrough_);
    resize(W_, H_);
    toast(m == M_BOARD ? T("白板 · 全屏无限画布", "Board · Full-screen infinite canvas")
        : m == M_SLIDES ? (pptActive_
            ? T("已连接放映 · 逐页墨迹", "Connected to slideshow · ink per slide")
            : T("演示批注 · 未检测到放映，可直接批注当前屏幕", "Slide markup · no slideshow detected"))
        : m == M_FLOAT ? T("悬浮工具栏 · 点「白板」展开画布", "Floating toolbar · tap Board to open canvas")
        : T("桌面标注 · 置顶透明", "Desktop · Always on top"));
}

// ---------------- real slideshow following ----------------
void App::pollPpt() {
    if (!plat_->pptPoll(ppt_)) return;                  // platform has no slideshow integration
    if (ppt_.showActive) {
        if (ppt_.slideCount > 0) pageCount_ = int(clampf(float(ppt_.slideCount), 1.f, 64.f));
        if (!pptActive_) {
            pptActive_ = true;
            // Only take over from the bare floating state; never yank the user
            // out of the full-screen board or an existing markup session.
            if (mode_ == M_FLOAT || mode_ == M_DESKTOP) setMode(M_SLIDES);
            char msg[160];
            snprintf(msg, sizeof(msg), T("已连接 %s 放映 · %d 页", "Connected to %s slideshow · %d slides"),
                     ppt_.app, pageCount_);
            toast(msg);
        }
        // A slideIndex of 0 means the COM read failed this poll: NEVER reset the
        // page to 0 (that made ink look "stuck" after every real page turn).
        if (ppt_.slideIndex > 0 && t_ >= pptManualUntil_) {
            int want = int(clampf(float(ppt_.slideIndex - 1), 0.f, float(pageCount_ - 1)));
            if (want != page_) {
                page_ = want; panX_ = panY_ = 0.f; zoom_ = 1.f;
                redo_.clear(); if (drawing_) endPoint();
                rebuildScene(); toast(T("已跟随放映页", "Followed slideshow slide"));
            }
        }
    } else if (pptActive_) {
        pptActive_ = false;
        if (mode_ == M_SLIDES) setMode(M_FLOAT);
        toast(T("放映已结束 · 返回悬浮", "Slideshow ended · back to floating"));
        dirty_ = true;
    }
}
void App::setTool(Tool t) {
    if (t >= T_UNDO && t <= T_SETTINGS && t != T_FREEZE) { doAction(H_TOOL + t, t); return; }
    tool_ = t; more_ = false; dirty_ = true;
    if (t == T_FREEZE) { frozen_ = !frozen_; toast(frozen_ ? T("已冻结屏幕", "Screen frozen") : T("已解冻", "Unfrozen")); }
}

// ------------------ scene composition ------------------
void App::drawSceneBackground(Painter& p) {
    uint32_t bg = theme(rgba(0x1a, 0x1d, 0x23), rgba(0xf7, 0xf9, 0xfd));
    // Only the full-screen board owns a background. Every other mode is a
    // transparent overlay: real slideshow / desktop content must show through.
    if (mode_ != M_BOARD) return;
    if (bgColor_ > 0) {
        static const uint32_t bgs[] = { rgba(0x1a,0x1d,0x23), rgba(0x25,0x2a,0x33), rgba(0xf7,0xf9,0xfd), rgba(0xff,0xf8,0xe9), rgba(0x16,0x1b,0x1e) };
        bg = bgs[bgColor_ % 5];
    }
    p.gradientV(0, 0, W_, H_, bg, mix(bg, dark_ ? rgba(0x10,0x12,0x18) : rgba(0xe8,0xee,0xf8), .55f));
    uint32_t g = theme(rgba(0x35,0x3c,0x48), rgba(0xd8,0xe1,0xef));
    int top = 44;
    if (bgStyle_ == 0) p.dots(0, top, W_, H_ - top, 28, g);
    else if (bgStyle_ == 1) p.grid(0, top, W_, H_ - top, 32, g);
    bool empty = true;
    for (const Stroke& s : strokes_) if (s.scene == sceneOf(mode_) && s.page == page_) { empty = false; break; }
    if (empty && !drawing_) {
        uint32_t wc = withA(theme(rgba(0x8e,0x9a,0xac), rgba(0x8a,0x98,0xae)), 62);
        const char* w1 = T("随时随地，自由书写", "Write freely, anywhere");
        const char* w2 = "FluentTeach  ·  Fluid ink. Beautiful motion.";
        p.text((W_ - p.textW(w1, kFontLarge, 1.5f))*.5f, H_*.38f, w1, wc, kFontLarge, 1.5f);
        p.text((W_ - p.textW(w2, kFontLarge, .95f))*.5f, H_*.38f + 38.f, w2, withA(wc, 45), kFontLarge, .95f);
    }
}
void App::drawStroke(Painter& p, const Stroke& s, bool preview) {
    if (s.pts.empty()) return;
    bool board = mode_ == M_BOARD;
    auto X = [&](float x) { return board ? vx(x) : x; };
    auto Y = [&](float y) { return board ? vy(y) : y; };
    uint32_t col = s.color;
    float base = s.width * (board ? zoom_ : 1.f);
    if (s.shape >= 0) {
        const InkPoint& a = s.pts.front(); const InkPoint& b = s.pts.back();
        float x0 = X(a.x), y0 = Y(a.y), x1 = X(b.x), y1 = Y(b.y);
        float lw = std::max(1.2f, base);
        if (s.shape == S_LINE) p.line(x0, y0, x1, y1, lw, col);
        else if (s.shape == S_ARROW) {
            p.line(x0, y0, x1, y1, lw, col);
            float ang = std::atan2(y1 - y0, x1 - x0);
            for (int k = -1; k <= 1; k += 2) {
                float a2 = ang + k * .55f;
                p.line(x1, y1, x1 - std::cos(a2) * 18.f, y1 - std::sin(a2) * 18.f, lw, col);
            }
        } else if (s.shape == S_RECT) {
            float x = std::min(x0,x1), y = std::min(y0,y1), w = std::fabs(x1-x0), h = std::fabs(y1-y0);
            p.line(x,y,x+w,y,lw,col); p.line(x+w,y,x+w,y+h,lw,col);
            p.line(x+w,y+h,x,y+h,lw,col); p.line(x,y+h,x,y,lw,col);
        } else if (s.shape == S_ELLIPSE || s.shape == S_SMART) {
            float cx = (x0+x1)*.5f, cy = (y0+y1)*.5f, rx = std::fabs(x1-x0)*.5f, ry = std::fabs(y1-y0)*.5f;
            int n = 72;
            for (int i = 0; i < n; ++i) {
                float a = 6.2831853f * i / n, b2 = 6.2831853f * (i+1) / n;
                p.line(cx + std::cos(a)*rx, cy + std::sin(a)*ry, cx + std::cos(b2)*rx, cy + std::sin(b2)*ry, lw, col);
            }
        }
        return;
    }
    // Catmull-Rom subdivision for smooth, tremor-free ink
    std::vector<InkPoint> q;
    for (size_t i = 0; i + 1 < s.pts.size(); ++i) {
        const InkPoint& p0 = s.pts[i > 0 ? i - 1 : 0];
        const InkPoint& p1 = s.pts[i];
        const InkPoint& p2 = s.pts[i + 1];
        const InkPoint& p3 = s.pts[i + 2 < s.pts.size() ? i + 2 : s.pts.size() - 1];
        int steps = 3;
        for (int k = 0; k < steps; ++k) {
            float u = float(k) / steps, u2 = u*u, u3 = u2*u;
            InkPoint n;
            n.x = .5f*((2*p1.x) + (-p0.x+p2.x)*u + (2*p0.x-5*p1.x+4*p2.x-p3.x)*u2 + (-p0.x+3*p1.x-3*p2.x+p3.x)*u3);
            n.y = .5f*((2*p1.y) + (-p0.y+p2.y)*u + (2*p0.y-5*p1.y+4*p2.y-p3.y)*u2 + (-p0.y+3*p1.y-3*p2.y+p3.y)*u3);
            n.p = p1.p + (p2.p - p1.p) * u;
            q.push_back(n);
        }
    }
    q.push_back(s.pts.back());
    if (s.tool == T_HIGHLIGHT) col = withA(col, 76);
    for (size_t i = 0; i + 1 < q.size(); ++i) {
        float w = base;
        if (s.tool == T_SOFT) {
            float taper = std::min(1.f, std::min(float(i) / 5.f + .25f, float(q.size() - i) / 5.f + .25f));
            w = base * (.45f + .55f * q[i].p) * taper * 1.35f;
        } else if (s.tool == T_PEN) w = base * (.7f + .3f * q[i].p);
        else if (s.tool == T_HIGHLIGHT) w = base * 4.2f;
        w = std::max(.7f, w);
        p.line(X(q[i].x), Y(q[i].y), X(q[i+1].x), Y(q[i+1].y), w, col, false);
    }
    if (preview && s.tool == T_LASER) { /* transient, handled separately */ }
}
void App::rebuildScene() {
    bool overlay = (mode_ != M_BOARD);
    scene_.clear(overlay ? rgba(0,0,0,0) : theme(rgba(0x1a,0x1d,0x23), rgba(0xf7,0xf9,0xfd)));
    drawSceneBackground(scene_);
    scene_.setMaxBlend(true);
    int sc = sceneOf(mode_);
    for (const Stroke& s : strokes_) if (s.page == page_ && s.scene == sc) drawStroke(scene_, s);
    if (drawing_ && !cur_.pts.empty() && cur_.scene == sc) drawStroke(scene_, cur_, true);
    scene_.setMaxBlend(false);
    dirty_ = true;
}

// ------------------ ink input ------------------
void App::beginPoint(float x, float y, float pressure, int pid) {
    lastInput_ = t_;
    if (frozen_) return;
    if (tool_ == T_SELECT) return;   // canvas pan handled in onEvent, no sticky state
    if (tool_ == T_ERASE) {
        if (eraseMode_ == 0) {
            areaErase_ = true; areaX0_ = areaX1_ = x; areaY0_ = areaY1_ = y;
            dirty_ = true; return;
        }
        eraseAt(x, y); return;
    }
    if (tool_ == T_LASER) { laser_.push_back({x, y, evtT_}); return; }
    drawing_ = true; curPid_ = pid;
    fastCount_ = 0;
    cur_ = Stroke(); cur_.tool = tool_; cur_.color = color_; cur_.width = width_; cur_.page = page_;
    cur_.scene = sceneOf(mode_); cur_.born = evtT_;
    if (tool_ == T_SHAPE && shape_ != S_SMART) cur_.shape = shape_;
    float p = pressure_ && pressure > 0 ? pressure : 1.f;
    InkPoint pt = { wx(x), wy(y), p, evtT_ };
    if (mode_ != M_BOARD) { pt.x = x; pt.y = y; }
    cur_.pts.push_back(pt);
}
void App::movePoint(float x, float y, float pressure) {
    lastInput_ = t_;
    if (frozen_) return;
    if (areaErase_) { areaX1_ = x; areaY1_ = y; dirty_ = true; return; }
    if (panning_) {
        panX_ -= (x - downX_) / zoom_; panY_ -= (y - downY_) / zoom_;
        downX_ = x; downY_ = y; rebuildScene(); return;
    }
    if (tool_ == T_LASER) { laser_.push_back({x, y, evtT_}); dirty_ = true; return; }
    if (!drawing_) return;
    float px = wx(x), py = wy(y);
    if (mode_ != M_BOARD) { px = x; py = y; }
    InkPoint prev = cur_.pts.back();
    float d = std::sqrt((px-prev.x)*(px-prev.x) + (py-prev.y)*(py-prev.y));
    double dt = std::max(.004, evtT_ - prev.t); // real event clock, stable even when batched
    float speed = float(d / dt);
    float p = pressure_ && pressure > 0 ? pressure : clampf(1.f - speed / 2600.f, .35f, 1.f);
    // tremor correction: exponential smoothing + minimum spacing
    if (d < 1.1f) return;
    InkPoint n;
    n.x = prev.x + (px - prev.x) * .62f;
    n.y = prev.y + (py - prev.y) * .62f;
    n.p = prev.p + (p - prev.p) * .45f;
    n.t = evtT_;
    // pen-speed eraser / palm eraser: fast contact turns into erase
    // A single batched fast sample used to end the stroke mid-writing ("broken ink").
    // Require several consecutive genuine fast samples, a real long jump, and an
    // explicitly enabled eraser before ever turning a stroke into an erase.
    if ((penSpeedErase_ && speed > 12000.f && d > 45.f) ||
        (palmErase_ && pressure > .92f && speed > 9000.f && d > 45.f)) ++fastCount_;
    else fastCount_ = 0;
    if (fastCount_ >= 3 && cur_.pts.size() > 6) {
        fastCount_ = 0; endPoint(); eraseAt(x, y); return;
    }
    cur_.pts.push_back(n);
    dirty_ = true;
}
void App::endPoint() {
    if (areaErase_) { areaErase_ = false; eraseInRect(); return; }
    if (panning_) { panning_ = false; return; }
    if (!drawing_) return;
    drawing_ = false;
    finishStroke();
}
void App::finishStroke() {
    if (cur_.pts.size() < 1) { cur_ = Stroke(); rebuildScene(); return; }
    if (smartDraw_ && cur_.shape < 0 && tool_ == T_SHAPE && shape_ == S_SMART) trySmartShape();
    if (cur_.shape < 0 && cur_.pts.size() == 1) { // dot
        InkPoint a = cur_.pts[0]; a.x += .6f; cur_.pts.push_back(a);
    }
    strokes_.push_back(cur_);
    redo_.clear();
    cur_ = Stroke();
    rebuildScene();
}
void App::trySmartShape() {
    const std::vector<InkPoint>& v = cur_.pts;
    if (v.size() < 7) return;
    float path = 0;
    for (size_t i = 1; i < v.size(); ++i) path += std::sqrt((v[i].x-v[i-1].x)*(v[i].x-v[i-1].x)+(v[i].y-v[i-1].y)*(v[i].y-v[i-1].y));
    float chord = std::sqrt((v.back().x-v[0].x)*(v.back().x-v[0].x)+(v.back().y-v[0].y)*(v.back().y-v[0].y));
    if (path < 24.f) return;
    if (path / std::max(1.f, chord) < 1.16f) { cur_.shape = S_LINE; }
    else if (chord < path * .18f) {
        float mnx = v[0].x, mxx = v[0].x, mny = v[0].y, mxy = v[0].y;
        for (const auto& p : v) { mnx=std::min(mnx,p.x); mxx=std::max(mxx,p.x); mny=std::min(mny,p.y); mxy=std::max(mxy,p.y); }
        float cx=(mnx+mxx)*.5f, cy=(mny+mxy)*.5f, mean=0; int n=0;
        for (const auto& p : v) { mean += std::sqrt((p.x-cx)*(p.x-cx)+(p.y-cy)*(p.y-cy)); n++; }
        mean /= std::max(1,n); float var=0;
        for (const auto& p : v) { float r=std::sqrt((p.x-cx)*(p.x-cx)+(p.y-cy)*(p.y-cy)); var += (r-mean)*(r-mean); }
        var /= std::max(1,n);
        cur_.shape = var < mean*mean*.16f ? S_ELLIPSE : S_RECT;
        cur_.pts.erase(cur_.pts.begin()+1, cur_.pts.end()-1);
        cur_.pts[0] = {mnx, mny, 1.f, evtT_}; cur_.pts.push_back({mxx, mxy, 1.f, evtT_});
    }
}
void App::eraseAt(float x, float y) {
    float ex = wx(x), ey = wy(y);
    if (mode_ != M_BOARD) { ex = x; ey = y; }
    static const float kEraseRad[] = { 8.f, 18.f, 34.f };
    float rad = kEraseRad[eraseSize_] / (mode_ == M_BOARD ? zoom_ : 1.f);
    bool changed = false;
    for (size_t i = strokes_.size(); i-- > 0;) {
        Stroke& s = strokes_[i];
        if (s.page != page_ || s.scene != sceneOf(mode_)) continue;
        bool hit = false;
        if (s.shape >= 0 && s.pts.size() >= 2) {
            const InkPoint& a = s.pts.front(); const InkPoint& b = s.pts.back();
            if (s.shape == S_LINE || s.shape == S_ARROW) hit = distToSeg(ex,ey,a.x,a.y,b.x,b.y) < rad;
            else { float x0=std::min(a.x,b.x), x1=std::max(a.x,b.x), y0=std::min(a.y,b.y), y1=std::max(a.y,b.y);
                   hit = distToSeg(ex,ey,x0,y0,x1,y0) < rad || distToSeg(ex,ey,x1,y0,x1,y1) < rad ||
                         distToSeg(ex,ey,x1,y1,x0,y1) < rad || distToSeg(ex,ey,x0,y1,x0,y0) < rad; }
        } else {
            for (size_t k = 1; k < s.pts.size(); ++k)
                if (distToSeg(ex, ey, s.pts[k-1].x, s.pts[k-1].y, s.pts[k].x, s.pts[k].y) < rad + s.width*.5f) { hit = true; break; }
        }
        if (hit) { strokes_.erase(strokes_.begin() + i); changed = true; break; }
    }
    if (changed) { redo_.clear(); rebuildScene(); }
}
// Erase every stroke whose rendered geometry intersects the dragged rectangle.
void App::eraseInRect() {
    float x0 = std::min(areaX0_, areaX1_), x1 = std::max(areaX0_, areaX1_);
    float y0 = std::min(areaY0_, areaY1_), y1 = std::max(areaY0_, areaY1_);
    if (x1 - x0 < 3.f && y1 - y0 < 3.f) { eraseAt(areaX0_, areaY0_); return; }
    bool board = mode_ == M_BOARD;
    auto X = [&](float v) { return board ? vx(v) : v; };
    auto Y = [&](float v) { return board ? vy(v) : v; };
    int sc = sceneOf(mode_);
    std::vector<Stroke> keep;
    for (const Stroke& s : strokes_) {
        if (s.page == page_ && s.scene == sc) {
            bool hit = false;
            float mnx = 1e9f, mxx = -1e9f, mny = 1e9f, mxy = -1e9f;
            for (const InkPoint& q : s.pts) {
                float px = X(q.x), py = Y(q.y);
                mnx = std::min(mnx, px); mxx = std::max(mxx, px);
                mny = std::min(mny, py); mxy = std::max(mxy, py);
            }
            // stroke bbox vs selection rect
            if (mxx >= x0 && mnx <= x1 && mxy >= y0 && mny <= y1) {
                for (const InkPoint& q : s.pts) {
                    float px = X(q.x), py = Y(q.y);
                    if (px >= x0 && px <= x1 && py >= y0 && py <= y1) { hit = true; break; }
                }
                if (!hit && s.shape >= 0 && s.pts.size() >= 2 && distToSeg(
                        (x0+x1)*.5f, (y0+y1)*.5f,
                        X(s.pts.front().x), Y(s.pts.front().y),
                        X(s.pts.back().x), Y(s.pts.back().y)) <
                        std::max(x1-x0, y1-y0)*.5f + s.width) hit = true;
            }
            if (hit) continue;
        }
        keep.push_back(s);
    }
    if (keep.size() != strokes_.size()) {
        strokes_.swap(keep); redo_.clear(); rebuildScene();
        toast(T("已擦除框选区域", "Area erased"));
    } else rebuildScene();
}
void App::clearPage() {
    std::vector<Stroke> keep;
    for (auto& s : strokes_) if (s.page != page_ || s.scene != sceneOf(mode_)) keep.push_back(s);
    strokes_.swap(keep); redo_.clear(); rebuildScene();
    toast(T("已清空本页墨迹", "Page ink cleared"));
}
void App::undo() {
    for (size_t i = strokes_.size(); i-- > 0;) if (strokes_[i].page == page_ && strokes_[i].scene == sceneOf(mode_)) { redo_.push_back(strokes_[i]); strokes_.erase(strokes_.begin()+i); rebuildScene(); return; }
    toast(T("没有可撤销的笔画", "Nothing to undo"));
}
void App::redo() {
    if (redo_.empty()) return;
    Stroke s = redo_.back(); redo_.pop_back(); s.page = page_; s.scene = sceneOf(mode_); strokes_.push_back(s); rebuildScene();
}
void App::switchPage(int d) {
    int old = page_;
    // When a real slideshow is connected, drive IT first: our ink must land on
    // the same page the audience sees. Only a short guard suppresses the COM
    // cache (throttled to 220 ms) from snapping back to the old slide index.
    bool driven = pptActive_ && mode_ == M_SLIDES && plat_->pptGo(d);
    pptManualUntil_ = t_ + (driven ? 0.9 : 2.0);
    page_ = clampf(float(page_ + d), 0.f, float(pageCount_ - 1));
    if (page_ == old) return;
    redo_.clear(); if (drawing_) endPoint();
    panX_ = panY_ = 0; zoom_ = 1.f;
    rebuildScene();
    toast(T("切换页面", "Page changed"));
}
void App::rebuildFromPage() { rebuildScene(); }

// ------------------ persistence ------------------
void App::save(const char* path) {
    std::ostringstream o;
    o << "FT1\n" << "page " << page_ << " pages " << pageCount_ << " dark " << (dark_?1:0)
      << " bg " << bgStyle_ << " bgc " << bgColor_ << " dock " << dock_ << " scale " << uiScale_ << "\n";
    o << "STROKES " << strokes_.size() << "\n";
    for (const Stroke& s : strokes_) {
        o << "S " << s.tool << " " << (s.color & 0xffffff) << " " << int(A(s.color)) << " " << s.width
          << " " << s.page << " " << s.shape << " " << s.pts.size() << " " << s.scene << "\n";
        for (const InkPoint& p : s.pts) o << p.x << " " << p.y << " " << p.p << "\n";
    }
    if (saveText(path, o.str())) toast(T("已保存墨迹", "Ink saved")); else toast(T("保存失败", "Save failed"));
}
void App::open(const char* path) {
    std::string txt = loadText(path);
    if (txt.empty()) { toast(T("没有找到存档", "No saved file")); return; }
    std::istringstream in(txt); std::string line;
    if (!std::getline(in, line) || line != "FT1") { toast(T("文件格式不支持", "Unsupported format")); return; }
    strokes_.clear();
    while (std::getline(in, line)) {
        std::istringstream ls(line); std::string tag; ls >> tag;
        if (tag == "page") { int p,n,d,b,bc,dk; float sc; ls >> p >> n >> d >> b >> bc >> dk >> sc; }
        else if (tag == "S") {
            Stroke s; size_t n = 0; int a = 255;
            ls >> s.tool >> std::dec >> s.color >> a >> s.width >> s.page >> s.shape >> n;
            if (!(ls >> s.scene)) s.scene = 0;
            s.color = (s.color & 0xffffff) | (uint32_t(a) << 24);
            for (size_t i = 0; i < n; ++i) {
                std::getline(in, line); std::istringstream ps(line); InkPoint p; ps >> p.x >> p.y >> p.p; p.t = 0;
                if (ps) s.pts.push_back(p);
            }
            strokes_.push_back(s);
        }
    }
    rebuildScene(); toast(T("已载入墨迹", "Ink loaded"));
}
void App::exportPNG() {
    std::string p = homeDir() + "/FluentTeach-export.png";
    if (writePNG(p, sceneBuf_.data(), W_, H_)) toast(T("已导出 PNG", "PNG exported"));
    else toast(T("导出失败", "Export failed"));
}

} // namespace ft
