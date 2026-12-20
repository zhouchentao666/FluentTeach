#include "ft_app.h"
#include <cstdio>
#ifdef __linux__
#include <malloc.h>
#endif
#include <sstream>
#include <fstream>
#include <cstdlib>
#include <cstring>

namespace ft {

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
    loadConfig();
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
    // Slideshow auto-dock: if the main toolbar is not already at the bottom
    // centre, move it there so it lines up with the shared bottom-right
    // page/exit container. Leaving the slideshow restores the exact old spot.
    {
        float s = uiScale_;
        const int N = 7;
        float tw = N*56.f*s + 2*8.f*s + 18.f*s, th = 56.f*s + 14.f*s;
        float dockX = (W_ - tw)*.5f, dockY = H_ - th - 12.f*s;
        if (m == M_SLIDES && !slidesDocked_) {
            float cx = toolbarX_ >= 0 ? toolbarX_ : (W_ - tw)*.5f;
            float cy = toolbarY_ >= 0 ? toolbarY_ : H_ - th - 24.f*s;
            savedToolbarX_ = cx; savedToolbarY_ = cy;
            if (std::fabs(cx - dockX) > 2.f || std::fabs(cy - dockY) > 2.f) {
                toolbarX_ = dockX; toolbarY_ = dockY;
            }
            slidesDocked_ = true;
        } else if (m != M_SLIDES && slidesDocked_) {
            toolbarX_ = savedToolbarX_; toolbarY_ = savedToolbarY_;
            slidesDocked_ = false;
        }
    }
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
    if (t == T_FREEZE) toggleFreeze();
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
        // Butt caps (false) left tiny wedge gaps at every bend / joint because
        // the capsule coverage is clipped exactly at the segment endpoints.
        // Round caps overlap the joints; max-blend means no self-darkening.
        p.line(X(q[i].x), Y(q[i].y), X(q[i+1].x), Y(q[i+1].y), w, col);
    }
    if (preview && s.tool == T_LASER) { /* transient, handled separately */ }
}
void App::buildSceneNow() {
    bool overlay = (mode_ != M_BOARD);
    // FREEZE: the captured desktop becomes the (static) scene background. The
    // overlay then owns the whole screen, so nothing behind can change; ink
    // is still composited on top => you can annotate a frozen screen.
    if (frozen_ && frozenFrame_.size() == size_t(W_)*H_) {
        memcpy(sceneBuf_.data(), frozenFrame_.data(), size_t(W_)*H_*4);
    } else {
        scene_.clear(overlay ? rgba(0,0,0,0) : theme(rgba(0x1a,0x1d,0x23), rgba(0xf7,0xf9,0xfd)));
        drawSceneBackground(scene_);
    }
    scene_.setMaxBlend(true);
    int sc = sceneOf(mode_);
    for (const Stroke& s : strokes_) if (s.page == page_ && s.scene == sc) drawStroke(scene_, s);
    if (drawing_ && !cur_.pts.empty() && cur_.scene == sc) drawStroke(scene_, cur_, true);
    scene_.setMaxBlend(false);
    dirty_ = true;
}
void App::rebuildScene() { markSceneDirty(); }

// ------------------ ink input ------------------
void App::beginPoint(float x, float y, float pressure, int pid) {
    lastInput_ = t_;
    if (tool_ == T_SELECT) return;   // canvas pan handled in onEvent, no sticky state
    if (tool_ == T_ERASE) {
        if (eraseMode_ == 0) {
            areaErase_ = true; areaX0_ = areaX1_ = x; areaY0_ = areaY1_ = y;
            dirty_ = true; return;
        }
        if (eraseMode_ == 2) { normalEraseAt(x, y); return; }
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
    // Freezing only pins the BACKGROUND; annotation must keep working.
    if (areaErase_) { areaX1_ = x; areaY1_ = y; dirty_ = true; return; }
    if (panning_) {
        panX_ -= (x - downX_) / zoom_; panY_ -= (y - downY_) / zoom_;
        downX_ = x; downY_ = y; rebuildScene(); return;
    }
    if (tool_ == T_LASER) { laser_.push_back({x, y, evtT_}); dirty_ = true; return; }
    // Erasers work continuously while the pointer is down (the ink path is
    // not active here, so movePoint would otherwise return immediately).
    if (tool_ == T_ERASE && pressed_ && downId_ == H_NONE) {
        if (eraseMode_ == 2) normalEraseAt(x, y); else eraseAt(x, y);
        return;
    }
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
// Locate the topmost stroke under (x,y) without modifying it.
int App::strokeIndexAt(float x, float y) {
    float ex = wx(x), ey = wy(y);
    if (mode_ != M_BOARD) { ex = x; ey = y; }
    static const float kEraseRad[] = { 8.f, 18.f, 34.f };
    float rad = kEraseRad[eraseSize_] / (mode_ == M_BOARD ? zoom_ : 1.f);
    for (size_t i = strokes_.size(); i-- > 0;) {
        const Stroke& s = strokes_[i];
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
        if (hit) return int(i);
    }
    return -1;
}
// NORMAL ERASER: unlike the stroke eraser (which deletes the whole stroke),
// this cuts only the part of the ink covered by the eraser disc and keeps the
// remaining segments as separate strokes -- the way a physical eraser works.
void App::normalEraseAt(float x, float y, float radOverride) {
    float ex = wx(x), ey = wy(y);
    if (mode_ != M_BOARD) { ex = x; ey = y; }
    static const float kEraseRad[] = { 8.f, 18.f, 34.f };
    float rad = (radOverride > 0 ? radOverride : kEraseRad[eraseSize_]) /
                (mode_ == M_BOARD ? zoom_ : 1.f);
    int sc = sceneOf(mode_);
    // Pass 1: cheap bbox reject. If the eraser disc misses every stroke's
    // bounding box, return WITHOUT copying the stroke table or redrawing.
    // This is the common case while the pointer travels over empty screen,
    // and was the main source of "rubber is laggy".
    auto bboxHit = [&](const Stroke& s) {
        float mnx=1e9f,mxx=-1e9f,mny=1e9f,mxy=-1e9f;
        for (const InkPoint& q : s.pts) {
            mnx=std::min(mnx,q.x); mxx=std::max(mxx,q.x);
            mny=std::min(mny,q.y); mxy=std::max(mxy,q.y);
        }
        float pad = rad + s.width*.5f;
        return mxx+pad >= ex && mnx-pad <= ex && mxy+pad >= ey && mny-pad <= ey;
    };
    bool maybe = false;
    for (const Stroke& s : strokes_) {
        if (s.page!=page_ || s.scene!=sc || s.shape>=0 || s.pts.size()<2) continue;
        if (bboxHit(s)) { maybe = true; break; }
    }
    if (!maybe) return;
    // Pass 2: split only candidate strokes; build the replacement table once.
    std::vector<Stroke> out;
    out.reserve(strokes_.size() + 4);
    bool changed = false;
    for (const Stroke& s : strokes_) {
        if (s.page!=page_ || s.scene!=sc || s.shape>=0 || s.pts.size()<2) { out.push_back(s); continue; }
        if (!bboxHit(s)) { out.push_back(s); continue; }
        std::vector<InkPoint> seg;
        int pieces = 0;
        auto flush = [&]() {
            if (seg.size() >= 2) { Stroke n = s; n.pts = seg; out.push_back(n); ++pieces; }
            seg.clear();
        };
        for (size_t k = 0; k < s.pts.size(); ++k) {
            const InkPoint& q = s.pts[k];
            bool cut = (q.x-ex)*(q.x-ex) + (q.y-ey)*(q.y-ey) < rad*rad;
            if (!cut && k > 0) cut = distToSeg(ex, ey, s.pts[k-1].x, s.pts[k-1].y, q.x, q.y) < rad;
            if (cut) flush(); else seg.push_back(q);
        }
        flush();
        if (pieces != 1) changed = true;
    }
    if (!changed) return;
    strokes_.swap(out); redo_.clear(); selected_.clear();
    rebuildScene();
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
    if (changed) { redo_.clear(); selected_.clear(); rebuildScene(); }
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
    strokes_.swap(keep); redo_.clear(); selected_.clear(); rebuildScene();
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
    // Parse the human-readable header by key so page count / appearance round-trip.
    {
        std::istringstream hs(txt); std::string h1, h2;
        std::getline(hs, h1); std::getline(hs, h2);
        auto grab = [&](const char* key, int def) {
            size_t k = h2.find(key);
            if (k == std::string::npos) return def;
            return atoi(h2.c_str() + k + strlen(key));
        };
        int p = grab("page", 0), n = grab("pages", pageCount_);
        pageCount_ = std::max(1, n);
        page_ = clampf(float(p), 0.f, float(pageCount_-1));
        dark_ = grab("dark", dark_ ? 1 : 0) != 0;
        bgStyle_ = grab("bg", bgStyle_);
        bgColor_ = grab("bgc", bgColor_);
    }
    while (std::getline(in, line)) {
        std::istringstream ls(line); std::string tag; ls >> tag;
        if (tag == "page") { /* header parsed above by key=value scan */ }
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
    redo_.clear(); selected_.clear();
    buildSceneNow(); sceneDirty_ = false;   // immediate visual feedback, no stale frame
    dirty_ = true;
    char msg[64]; snprintf(msg, sizeof(msg), T("已载入 %d 笔","Loaded %d strokes"), int(strokes_.size()));
    toast(msg);
}
void App::exportPNG() {
    if (sceneDirty_) { buildSceneNow(); sceneDirty_ = false; }   // never export a stale frame
    std::string dir = exportDir_.empty() ? homeDir() : exportDir_;
    std::string p = dir + "/FluentTeach-export.png";
    if (writePNG(p, sceneBuf_.data(), W_, H_)) {
        // Say WHERE the file went (the old toast only said "exported", which
        // left users hunting for it) and keep the toast inside the screen.
        std::string msg = T("PNG 已保存到 ", "PNG saved to "); msg += p;
        toast(msg.c_str());
    } else toast(T("导出失败", "Export failed"));
}


// ---------------- select-tool ink manipulation ----------------
void App::toggleSelection(int idx) {
    for (size_t i = 0; i < selected_.size(); ++i)
        if (selected_[i] == idx) { selected_.erase(selected_.begin() + i); dirty_ = true; return; }
    selected_.push_back(idx); dirty_ = true;
}
void App::selectInRect() {
    float x0 = std::min(selX0_,selX1_), x1 = std::max(selX0_,selX1_);
    float y0 = std::min(selY0_,selY1_), y1 = std::max(selY0_,selY1_);
    if (x1-x0 < 4 && y1-y0 < 4) { dirty_ = true; return; }
    bool board = mode_ == M_BOARD;
    auto X = [&](float v) { return board ? vx(v) : v; };
    auto Y = [&](float v) { return board ? vy(v) : v; };
    int sc = sceneOf(mode_);
    selected_.clear();
    for (size_t i = 0; i < strokes_.size(); ++i) {
        const Stroke& s = strokes_[i];
        if (s.page != page_ || s.scene != sc || s.pts.empty()) continue;
        float mnx=1e9f, mxx=-1e9f, mny=1e9f, mxy=-1e9f;
        for (const InkPoint& q : s.pts) {
            mnx=std::min(mnx,X(q.x)); mxx=std::max(mxx,X(q.x));
            mny=std::min(mny,Y(q.y)); mxy=std::max(mxy,Y(q.y));
        }
        if (mxx >= x0 && mnx <= x1 && mxy >= y0 && mny <= y1) selected_.push_back(int(i));
    }
    toast(T("已框选笔迹","Strokes selected"));
    dirty_ = true;
}
// ---------------- selected-ink operations (Seewo-style) ----------------
void App::cloneSelection() {
    if (selected_.empty()) return;
    float dx = 26.f, dy = 26.f;
    if (mode_ == M_BOARD) { dx /= zoom_; dy /= zoom_; }
    std::vector<int> fresh;
    for (int idx : selected_) {
        if (idx < 0 || size_t(idx) >= strokes_.size()) continue;
        Stroke n = strokes_[size_t(idx)];
        for (InkPoint& q : n.pts) { q.x += dx; q.y += dy; }
        n.born = t_;
        strokes_.push_back(n);
        fresh.push_back(int(strokes_.size()) - 1);
    }
    if (fresh.empty()) return;
    selected_ = fresh; selColorOpen_ = false; resizeHandle_ = -1;
    redo_.clear(); rebuildScene();
    toast(T("已克隆笔迹","Ink cloned"));
}
void App::deleteSelection() {
    if (selected_.empty()) return;
    std::vector<bool> drop(strokes_.size(), false);
    for (int idx : selected_) if (idx >= 0 && size_t(idx) < strokes_.size()) drop[size_t(idx)] = true;
    std::vector<Stroke> keep;
    for (size_t i = 0; i < strokes_.size(); ++i) if (!drop[i]) keep.push_back(strokes_[i]);
    strokes_.swap(keep);
    selected_.clear(); selColorOpen_ = false; resizeHandle_ = -1; redo_.clear();
    rebuildScene(); toast(T("已删除选中笔迹","Selection deleted"));
}
void App::colorSelection(uint32_t c) {
    if (selected_.empty()) return;
    for (int idx : selected_) if (idx >= 0 && size_t(idx) < strokes_.size()) strokes_[size_t(idx)].color = c;
    redo_.clear(); rebuildScene(); dirty_ = true;
}
// Scale every selected stroke around the corner opposite the dragged handle.
void App::applyResize(float mx, float my) {
    if (resizeHandle_ < 0 || resizeOrig_.size() != selected_.size()) return;
    float nw = std::max(10.f, std::fabs(mx - resizeAx_));
    float nh = std::max(10.f, std::fabs(my - resizeAy_));
    float sx = nw / std::max(10.f, resizeW0_), sy = nh / std::max(10.f, resizeH0_);
    sx = clampf(sx, .08f, 12.f); sy = clampf(sy, .08f, 12.f);
    float ax = wx(resizeAx_), ay = wy(resizeAy_);   // world-space anchor
    for (size_t k = 0; k < selected_.size(); ++k) {
        int idx = selected_[k];
        if (idx < 0 || size_t(idx) >= strokes_.size()) continue;
        Stroke n = resizeOrig_[k];
        for (InkPoint& q : n.pts) { q.x = ax + (q.x - ax)*sx; q.y = ay + (q.y - ay)*sy; }
        n.width = clampf(n.width * (sx+sy)*.5f, .8f, 60.f);
        strokes_[size_t(idx)] = n;
    }
    redo_.clear(); rebuildScene(); dirty_ = true;
}
// ---------------- screen freeze ----------------
void App::captureFreezeFrame() {
    int cw = 0, ch = 0;
    const uint32_t* px = plat_->captureScreen(&cw, &ch);
    frozenFrame_.clear();
    if (px && cw > 0 && ch > 0) {
        frozenFrame_.assign(size_t(W_)*H_, rgba(0x12,0x14,0x1a,255));
        // Nearest-neighbour fit for multi-monitor / DPI differences.
        for (int y = 0; y < H_; ++y) {
            int sy = std::min(ch-1, int(y * float(ch) / H_));
            for (int x = 0; x < W_; ++x) {
                int sx = std::min(cw-1, int(x * float(cw) / W_));
                frozenFrame_[size_t(y)*W_ + x] = px[size_t(sy)*cw + sx];
            }
        }
    }
    plat_->releaseCapture();
#ifdef __linux__
    malloc_trim(0);
#endif
    rebuildScene(); dirty_ = true;
}
void App::toggleFreeze() {
    frozen_ = !frozen_;
    more_ = false; popover_ = 0;
    if (frozen_) {
        // Kill the menu's exit spring immediately and capture on the NEXT
        // frame, so the frozen picture contains only the real desktop, not
        // a half-faded copy of our own UI.
        springMore_.x = springMore_.v = 0.f;
        freezePending_ = true; freezeDelay_ = 2;
        toast(T("已冻结屏幕 · 仍可批注","Screen frozen · annotate freely"));
    } else {
        freezePending_ = false; freezeDelay_ = 0;
        std::vector<uint32_t>().swap(frozenFrame_);
#ifdef __linux__
        malloc_trim(0);
#endif
        toast(T("已解冻","Unfrozen"));
        rebuildScene();
    }
    dirty_ = true;
}

uint32_t App::accentTint(uint32_t base, float mix) const {
    uint32_t a = g_accent;
    auto lerp = [](int u, int v, float t) { return uint8_t(u + (v-u)*t); };
    return rgba(lerp(R(base),R(a),mix), lerp(G(base),G(a),mix),
                lerp(B(base),B(a),mix), A(base));
}
// ---------------- settings persistence ----------------
// Small ASCII key=value file: no dependency, human-editable, and written only
// when the serialized config actually changes (debounced in frame()).
static std::string cfgPath() { return homeDir() + "/FluentTeach.cfg"; }

std::string App::rollPickedString() const {
    std::string r; char b[16];
    for (size_t i = 0; i < rollHistory_.size(); ++i) {
        snprintf(b, sizeof(b), "%d", rollHistory_[i]);
        if (i) r += ','; r += b;
    }
    return r;
}
std::string App::configString() const {
    char buf[2048];
    snprintf(buf, sizeof(buf),
        "v=1\n"
        "dark=%d\nscale=%.4f\nopacity=%.4f\ndock=%d\naccent=%d\n"
        "penColor=%d\nwidth=%.3f\nbgStyle=%d\nbgColor=%d\n"
        "smart=%d\npalm=%d\npspeed=%d\npressure=%d\n"
        "topmost=%d\nclickThrough=%d\nlang=%d\nautostart=%d\n"
        "eraseMode=%d\neraseSize=%d\nselectMode=%d\nshape=%d\ntool=%d\n"
        "toolbarX=%.2f\ntoolbarY=%.2f\n"
        "timerMode=%d\ntimerDuration=%.2f\nspinH=%d\nspinM=%d\nspinS=%d\n"
        "rollMax=%d\nrollPicked=%s\nexportDir=%s\n",
        dark_?1:0, uiScale_, opacity_, dock_, accentIdx_,
        penColor_, width_, bgStyle_, bgColor_,
        smartDraw_?1:0, palmErase_?1:0, penSpeedErase_?1:0, pressure_?1:0,
        topmost_?1:0, clickThrough_?1:0, int(g_lang), autostart_?1:0,
        eraseMode_, eraseSize_, selectMode_, int(shape_), int(tool_),
        toolbarX_, toolbarY_,
        timerMode_, timerDuration_, spinH_, spinM_, spinS_,
        rollMax_, rollPickedString().c_str(),
        (exportDir_.empty() ? homeDir() : exportDir_).c_str());
    return buf;
}
void App::saveConfig() {
    std::ofstream f(cfgPath(), std::ios::binary | std::ios::trunc);
    if (!f) return;
    std::string s = configString();
    f.write(s.data(), std::streamsize(s.size()));
    cfgSig_ = s;
}
void App::loadConfig() {
    std::ifstream f(cfgPath(), std::ios::binary);
    if (!f) { cfgSig_ = configString(); return; }
    std::string line;
    auto setI = [](const char* v, int* out) { if (v) *out = int(std::strtol(v, nullptr, 10)); };
    auto setF = [](const char* v, float* out) { if (v) *out = std::strtof(v, nullptr); };
    auto setD = [](const char* v, double* out) { if (v) *out = std::strtod(v, nullptr); };
    auto setB = [](const char* v, bool* out) { if (v) *out = std::strtol(v, nullptr, 10) != 0; };
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        const char* v = line.c_str() + eq + 1;
        int i = 0; float fl = 0; double db = 0; bool b = false;
        if (k=="dark") { setB(v,&b); dark_=b; }
        else if (k=="scale") { setF(v,&fl); uiScale_=clampf(fl,.8f,1.4f); }
        else if (k=="opacity") { setF(v,&fl); opacity_=clampf(fl,.5f,1.f); }
        else if (k=="dock") { setI(v,&i); dock_=clampf(i,0,2); }
        else if (k=="accent") { setI(v,&i); accentIdx_=clampf(i,0,5);
            static const uint32_t pal[] = { rgba(0x4c,0xd9,0xc8), rgba(0x5b,0x9c,0xff), rgba(0xb9,0x8c,0xff),
                                            rgba(0xf5,0x76,0x7e), rgba(0xff,0xc7,0x4d), rgba(0x63,0xd6,0x8f) };
            g_accent = pal[accentIdx_]; }   // accent must NOT override the pen colour
        else if (k=="penColor") { setI(v,&i); penColor_ = (i>=0 && i<7) ? i : -1; }
        else if (k=="width") { setF(v,&fl); width_=clampf(fl,1.f,12.f); }
        else if (k=="bgStyle") { setI(v,&i); bgStyle_=clampf(i,0,2); }
        else if (k=="bgColor") { setI(v,&i); bgColor_=clampf(i,0,5); }
        else if (k=="smart") setB(v,&smartDraw_);
        else if (k=="palm") setB(v,&palmErase_);
        else if (k=="pspeed") setB(v,&penSpeedErase_);
        else if (k=="pressure") setB(v,&pressure_);
        else if (k=="topmost") setB(v,&topmost_);
        else if (k=="clickThrough") setB(v,&clickThrough_);
        else if (k=="lang") { setI(v,&i); g_lang = (i==1) ? LANG_EN : LANG_ZH; }
        else if (k=="autostart") setB(v,&autostart_);
        else if (k=="eraseMode") { setI(v,&i); eraseMode_=clampf(i,0,1); }
        else if (k=="eraseSize") { setI(v,&i); eraseSize_=clampf(i,0,2); }
        else if (k=="selectMode") { setI(v,&i); selectMode_=clampf(i,0,2); }
        else if (k=="shape") { setI(v,&i); shape_=ShapeKind(clampf(i,0,4)); }
        else if (k=="tool") { setI(v,&i); if (i>=0 && i<T_COUNT) tool_=Tool(i); }
        else if (k=="rollMax") { setI(v,&i); rollMax_=clampf(i,10,60); }
        else if (k=="rollPicked") {
            rollHistory_.clear();
            std::string csv(v); size_t p0=0;
            while(p0<csv.size()){ size_t p1=csv.find(',',p0); if(p1==std::string::npos)p1=csv.size();
                int n=atoi(csv.substr(p0,p1-p0).c_str());
                if(n>=1&&n<=60) rollHistory_.push_back(n);
                p0=p1+1; }
        }
        else if (k=="exportDir") { exportDir_=v; if(!exportDir_.empty() && exportDir_.back()=='\r') exportDir_.pop_back(); }
        else if (k=="toolbarX") { setF(v,&fl); toolbarX_=fl; }
        else if (k=="toolbarY") { setF(v,&fl); toolbarY_=fl; }
        else if (k=="timerMode") { setI(v,&i); timerMode_=clampf(i,0,2); }
        else if (k=="timerDuration") { setD(v,&db); timerDuration_=double(clampf(float(db),60.f,86399.f)); }
        else if (k=="spinH") { setI(v,&i); spinH_=clampf(i,0,23); }
        else if (k=="spinM") { setI(v,&i); spinM_=clampf(i,0,59); }
        else if (k=="spinS") { setI(v,&i); spinS_=clampf(i,0,59); }
    }
    // Keep the wheel picker consistent with the restored duration if the file
    // was hand-edited or came from an older version.
    // Only an EXPLICIT user choice may override the default red pen. The old
    // cfg stored "color=" on every write (and accent restore also forced
    // color_), so simply upgrading the app kept the previous teal colour ->
    // "default pen is not red". Old "color=" lines are deliberately ignored.
    if (penColor_ >= 0 && penColor_ < 7) color_ = kPalette[penColor_];
    if (timerDuration_ > 0) {
        int iv = int(timerDuration_);
        spinH_ = iv/3600; spinM_ = (iv/60)%60; spinS_ = iv%60;
    }
    // Re-assert the OS login entry to match the restored config (e.g. if the
    // user deleted the Run key / .desktop file while the app was closed).
    if (autostart_) plat_->setAutoStart(true);
    else if (plat_->autoStart()) plat_->setAutoStart(false);
    cfgSig_ = configString();
}
} // namespace ft
