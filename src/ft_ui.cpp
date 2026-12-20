#include "ft_app.h"
#include "icon_paths.h"
#include <cstdio>
#include <ctime>

namespace ft {

#define kAccent g_accent
static const uint32_t kAccentChoices[] = {
    rgba(0x4c,0xd9,0xc8), rgba(0x5b,0x9c,0xff), rgba(0xb9,0x8c,0xff),
    rgba(0xf5,0x76,0x7e), rgba(0xff,0xc7,0x4d), rgba(0x63,0xd6,0x8f)
};
static const uint32_t kAccent2 = rgba(0x5b, 0x9c, 0xff);
// Light appearance must also recolour the floating toolbar, not just panels.
#define kBar   theme(rgba(0x21,0x24,0x2b,242), rgba(0xf7,0xf9,0xfd,242))
#define kBarHi theme(rgba(0x33,0x38,0x42,255), rgba(0xe5,0xeb,0xf4,255))
#define kWhite theme(rgba(0xf2,0xf6,0xfb),     rgba(0x1e,0x26,0x32))
#define kSub   theme(rgba(0x9e,0xa9,0xb9),     rgba(0x66,0x72,0x84))

// All labels use one baseline rule so text never sits high/low across panels or scales.
static float centerY(float y, float h, const Font& f, float scale) { return y + (h - f.px * scale) * .5f; }
// Vertical origin that puts the VISIBLE INK centre of the rasterized system
// font at (y + h/2). centerY() uses the nominal px / glyph box, whose ascender
// padding differs per font -> every label sits a few pixels too low.
static float inkTextY(float y, float h, const char* t, const Font& f, float scale) {
    int px = std::max(6, int(std::lround(f.px * scale)));
    float ix0=0, iy0=0, ix1=0, iy1=0;
    if (!textInkBox(t, px, &ix0, &iy0, &ix1, &iy1)) return centerY(y, h, f, scale);
    return y + h*.5f - (iy0 + iy1)*.5f;
}
static float inkTextX(float x, float w, const char* t, const Font& f, float scale) {
    int px = std::max(6, int(std::lround(f.px * scale)));
    float ix0=0, iy0=0, ix1=0, iy1=0;
    if (!textInkBox(t, px, &ix0, &iy0, &ix1, &iy1)) return x + w*.5f;
    return x + w*.5f - (ix0 + ix1)*.5f;
}


// ---------------- vector icons ----------------
void App::drawIcon(Painter& p, int icon, float cx, float cy, float s, uint32_t c) {
    // Real Lucide SVG outlines (tools/icons/*.svg -> tools/svg_icons.py).
    // kIconPts is on the same 24-unit grid centred at (0,0), so k = s/24.
    const float k = s / 24.f;
    const float w = 2.f * k;
    for (int i = 0; i < kIconStrokeCount; ++i) {
        const IconStroke& st = kIconStrokes[i];
        if (st.id != icon) continue;
        const float* q = kIconPts + size_t(st.off) * 2;
        for (int j = 0; j + 1 < st.n; ++j) {
            const float x0 = cx + q[2*j] * k, y0 = cy + q[2*j+1] * k;
            const float x1 = cx + q[2*j+2] * k, y1 = cy + q[2*j+3] * k;
            // Curves are densely sampled; skip sub-pixel stubs so the same
            // capsule is not alpha-composited twice on one pixel.
            if (std::fabs(x1-x0) + std::fabs(y1-y0) < .25f) continue;
            p.line(x0, y0, x1, y1, w, c);
        }
    }
}

void App::drawButton(Painter& p, FRect r, const char* label, uint32_t fg, uint32_t bg, bool active) {
    p.fillRound(r.x, r.y, r.w, r.h, 8.f, bg);
    if (active) p.strokeRound(r.x, r.y, r.w, r.h, 8.f, 1.f, withA(kAccent, 180));
    p.text(inkTextX(r.x, r.w, label, kFontSmall, 1.f),
           inkTextY(r.y, r.h, label, kFontSmall, 1.f), label, fg);
}
void App::drawToggle(Painter& p, float x, float y, bool on, int id) {
    FRect r = {x, y, 40, 21}; pushHit(r, id, 0);
    p.fillRound(x, y, 40, 21, 10.5f, on ? kAccent : theme(rgba(0x52,0x58,0x64), rgba(0xc9,0xd2,0xdf)));
    p.fillCircle(x + (on ? 29.5f : 10.5f), y + 10.5f, 7.5f, rgba(0xff,0xff,0xff));
    if (hover_ == id) p.glow(x + 20, y + 10, 26, withA(kAccent, 26));
}
void App::drawSlider(Painter& p, float x, float y, float w, float v, int id, const char* label) {
    p.text(x, y - 18, label, kSub);
    FRect r = {x, y - 3, w, 20}; pushHit(r, id, 0);
    p.fillRound(x, y + 5, w, 5, 2.5f, theme(rgba(0x44,0x4a,0x55), rgba(0xd4,0xdd,0xea)));
    float cx = x + w * clampf(v, 0.f, 1.f);
    p.fillRound(x, y + 5, cx - x, 5, 2.5f, kAccent);
    p.fillCircle(cx, y + 7.5f, 8.f, rgba(0xff,0xff,0xff));
    p.fillCircle(cx, y + 7.5f, 4.f, kAccent);
}

// ---------------- floating chrome ----------------
// In float / desktop mode the ONLY visible chrome is the floating toolbar.
// A tiny "back to floating" pill appears when a board or slide canvas is open.

// ---------------- popovers (opened by double-clicking Pen / Eraser) ----------------
static void panelChrome(Painter& p, float x, float y, float w, float h, float s, uint32_t panel, uint32_t border) {
    p.fillRound(x, y, w, h, 16*s, panel);
    p.strokeRound(x, y, w, h, 16*s, 1.f, border);
}
void App::drawPenPanel(Painter& p, float x, float y) {
    float s = uiScale_;
    // pen types
    static const int pens[] = {T_SOFT, T_PEN, T_HIGHLIGHT, T_LASER, T_SHAPE};
    const char* pz[] = {"软笔","硬笔","荧光","激光","形状"};
    const char* pe[] = {"Soft","Pen","Mark","Laser","Shape"};
    float cw = 38*s, step = 42*s;
    p.text(x+14*s, y+12*s, T("笔型","Pen type"), kSub);
    for (int i = 0; i < 5; ++i) {
        FRect r = {x+14*s+i*step, y+34*s, cw, 48*s};   // taller: icon above name
        pushHit(r, H_PEN_TYPE, pens[i]);
        bool on = tool_ == pens[i] || (pens[i]==T_SHAPE && tool_==T_SHAPE);
        if (on) p.fillRound(r.x, r.y, r.w, r.h, 8*s, withA(kAccent, 60));
        else if (hover_ == H_PEN_TYPE && hoverVal_ == pens[i]) p.fillRound(r.x, r.y, r.w, r.h, 8*s, kBarHi);
        drawIcon(p, pens[i], r.x+r.w*.5f, r.y+15*s, 17*s, on ? kAccent : theme(rgba(0xc8,0xd1,0xde), rgba(0x4a,0x55,0x66)));
        // Exact ink-box centred name (same rule as the main toolbar).
        const char* nm = T(pz[i], pe[i]);
        int px = std::max(8, int(std::lround(kFontSmall.px * .82f)));
        float ts = float(px) / float(kFontSmall.px);
        float tw = p.textW(nm, kFontSmall, ts);
        float ix0=0, iy0=0, ix1=tw, iy1=0;
        textInkBox(nm, px, &ix0, &iy0, &ix1, &iy1);
        p.text(r.x + r.w*.5f - (ix0+ix1)*.5f, r.y + 38*s - (iy0+iy1)*.5f,
               nm, on ? kAccent : kSub, kFontSmall, ts);
    }
    // thickness
    p.text(x+14*s, y+92*s, T("粗细","Size"), kSub);
    drawSlider(p, x+14*s, y+116*s, 198*s, (width_ - 1.f)/11.f, H_WIDTH, "");
    // colours
    p.text(x+14*s, y+140*s, T("颜色","Color"), kSub);
    for (int i = 0; i < 7; ++i) {
        float cx = x+26*s+i*30*s, cy = y+178*s;
        FRect r = {cx-13*s, cy-13*s, 26*s, 26*s}; pushHit(r, H_COLOR, i);
        if (color_ == kPalette[i]) { p.fillRound(r.x,r.y,r.w,r.h,13*s,withA(kPalette[i],60)); p.strokeRound(r.x,r.y,r.w,r.h,13*s,1.6f*s,kPalette[i]); }
        else if (hover_ == H_COLOR && hoverVal_ == i) p.glow(cx,cy,20*s,withA(kPalette[i],70));
        p.fillCircle(cx,cy,9*s,kPalette[i]);
        if (i == 5 || i == 6) p.strokeCircle(cx,cy,9*s,1.f,withA(kSub,180));
    }
    // shapes
    p.text(x+14*s, y+204*s, T("形状","Shapes"), kSub);
    const int shapes[] = {S_LINE, S_RECT, S_ELLIPSE, S_ARROW, S_SMART};
    for (int i = 0; i < 5; ++i) {
        FRect r = {x+14*s+i*42*s, y+226*s, 36*s, 26*s}; pushHit(r, H_SHAPE, shapes[i]);
        bool on = shape_ == shapes[i] && tool_ == T_SHAPE;
        if (on) p.fillRound(r.x,r.y,r.w,r.h,6*s,withA(kAccent,60));
        else if (hover_ == H_SHAPE && hoverVal_ == shapes[i]) p.fillRound(r.x,r.y,r.w,r.h,6*s,kBarHi);
        float cx=r.x+18*s, cy=r.y+13*s, k=s*.85f;
        uint32_t ic = on ? kAccent : kSub;
        if (shapes[i]==S_LINE) p.line(cx-7*k,cy+5*k,cx+7*k,cy-5*k,1.8f*k,ic);
        else if (shapes[i]==S_RECT) p.strokeRound(cx-7*k,cy-5*k,14*k,10*k,1*k,1.6f*k,ic);
        else if (shapes[i]==S_ELLIPSE) p.strokeCircle(cx,cy,6*k,1.6f*k,ic);
        else if (shapes[i]==S_ARROW) { p.line(cx-7*k,cy+5*k,cx+7*k,cy-5*k,1.6f*k,ic);
            p.line(cx+7*k,cy-5*k,cx,cy-5*k,1.4f*k,ic); p.line(cx+7*k,cy-5*k,cx+7*k,cy+2*k,1.4f*k,ic); }
        else { for (int j=0;j<4;++j) { float a=1.5707963f*j; p.line(cx,cy,cx+std::cos(a)*6*k,cy+std::sin(a)*6*k,1.6f*k,ic); } p.fillCircle(cx,cy,1.8f*k,ic); }
    }
    // canvas style
    p.text(x+14*s, y+260*s, T("画布","Canvas"), kSub);
    const char* bz[] = {"点","格","纯"}; const char* be[] = {"·","#","□"};
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s+i*48*s, y+282*s, 42*s, 26*s}; pushHit(r, H_BG, i);
        if (bgStyle_==i) p.fillRound(r.x,r.y,r.w,r.h,6*s,withA(kAccent,60));
        p.text(r.x+(r.w-p.textW(T(bz[i],be[i])))*.5f, centerY(r.y,r.h,kFontSmall,1.f), T(bz[i],be[i]), bgStyle_==i?kAccent:kSub);
    }
}
void App::drawEraserPanel(Painter& p, float x, float y) {
    float s = uiScale_;
    p.text(x+14*s, y+12*s, T("擦除方式","Eraser mode"), kSub);
    const char* mz[] = {"区域擦除","普通橡皮","笔画橡皮擦"};
    const char* me[] = {"Area erase","Normal eraser","Stroke eraser"};
    const int modes[] = {0, 2, 1};
    static const int eicons[] = {4, 6, 0};   // area / normal eraser / stroke eraser
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s, y+34*s+i*36*s, 198*s, 30*s}; pushHit(r, H_ERASE_MODE, modes[i]);
        bool on = eraseMode_==modes[i];
        p.fillRound(r.x,r.y,r.w,r.h,8*s,on?withA(kAccent,60):theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)));
        if (on) p.strokeRound(r.x,r.y,r.w,r.h,8*s,1.2f*s,kAccent);
        drawIcon(p, eicons[i], r.x+18*s, r.y+r.h*.5f, 15*s, on?kAccent:kSub);
        drawButton(p, {r.x,r.y,r.w,r.h}, T(mz[i],me[i]),
                   on?kAccent:theme(kWhite,rgba(0x1e,0x26,0x32)), rgba(0,0,0,0), false);
        if (hover_==H_ERASE_MODE && hoverVal_==modes[i]) p.glow(r.x+r.w*.5f,r.y+r.h*.5f,40*s,withA(kAccent,22));
    }
    p.text(x+14*s, y+152*s, T("橡皮大小","Eraser size"), kSub);
    const char* sz[] = {"小","中","大"}; const char* se[] = {"S","M","L"};
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s+i*68*s, y+174*s, 62*s, 30*s}; pushHit(r, H_ERASE_SIZE, i);
        bool on = eraseSize_==i;
        drawButton(p, r, T(sz[i],se[i]), on?rgba(0x10,0x28,0x2a):theme(kWhite,rgba(0x1e,0x26,0x32)),
                   on?kAccent:theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        if (on) p.strokeRound(r.x,r.y,r.w,r.h,8.f,1.2f*s,kAccent);
    }
    FRect rc = {x+14*s, y+220*s, 198*s, 34*s};
    pushHit(rc, H_CLEAR_ALL, 0);
    p.fillRound(rc.x,rc.y,rc.w,rc.h,8*s,withA(rgba(0xf5,0x76,0x7e), hover_==H_CLEAR_ALL?70:38));
    p.strokeRound(rc.x,rc.y,rc.w,rc.h,8*s,1.f,withA(rgba(0xf5,0x76,0x7e),180));
    p.text(rc.x+(rc.w-p.textW(T("全部清除","Clear all")))*.5f, centerY(rc.y,rc.h,kFontSmall,1.f),
           T("全部清除","Clear all"), rgba(0xff,0xd9,0xdc));
}
// ---- select tool detail panel (double-click the Select button) ----
void App::drawSelectPanel(Painter& p, float x, float y) {
    float s = uiScale_;
    p.text(x+14*s, y+12*s, T("选择模式","Select mode"), kSub);
    const char* mz[] = {"操作后方界面","移动笔迹","选择笔迹"};
    const char* me[] = {"Operate behind","Move ink","Select ink"};
    bool board = mode_ == M_BOARD;
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s, y+34*s+i*40*s, 198*s, 32*s};
        bool disabled = (i==0 && board);          // whiteboard has no "behind" app
        pushHit(r, H_SELECT_MODE, i);
        bool on = selectMode_==i;
        if (on) p.fillRound(r.x,r.y,r.w,r.h,8*s,withA(kAccent, disabled?26:60));
        else if (hover_==H_SELECT_MODE && hoverVal_==i && !disabled)
            p.fillRound(r.x,r.y,r.w,r.h,8*s,kBarHi);
        if (on) p.strokeRound(r.x,r.y,r.w,r.h,8*s,1.2f*s,withA(kAccent, disabled?90:255));
        const char* lab = (i==0 && board) ? T("操作后方界面 · 白板无","Operate behind · n/a on board")
                                          : T(mz[i],me[i]);
        drawButton(p, r, lab, disabled ? kSub : (on ? kAccent : theme(kWhite,rgba(0x1e,0x26,0x32))),
                   rgba(0,0,0,0), false);
    }
    const char* hint = selectMode_==0 ? T("点击可穿透到后方程序","Clicks reach the app behind")
                     : selectMode_==1 ? T("拖动笔迹即可移动","Drag a stroke to move it")
                                      : T("点选或框选笔迹","Click or drag to select strokes");
    p.text(x+14*s, y+166*s, hint, kSub, kFontSmall, .82f);
    if (selectMode_==2 && !selected_.empty()) {
        char n[48]; snprintf(n, sizeof(n), T("已选择 %d 笔","%d selected"), int(selected_.size()));
        p.text(x+14*s, y+190*s, n, kAccent, kFontSmall, .9f);
    }
}
bool App::selectionBounds(float* x0, float* y0, float* x1, float* y1) {
    if (selected_.empty()) return false;
    float a=1e9f, b=-1e9f, c=1e9f, d=-1e9f;
    bool board = mode_ == M_BOARD;
    auto X = [&](float v) { return board ? vx(v) : v; };
    auto Y = [&](float v) { return board ? vy(v) : v; };
    int sc = mode_ == M_BOARD ? 1 : (mode_ == M_SLIDES ? 2 : 0);
    for (int idx : selected_) {
        if (idx < 0 || size_t(idx) >= strokes_.size()) continue;
        const Stroke& st = strokes_[idx];
        if (st.page != page_ || st.scene != sc || st.pts.empty()) continue;
        for (const InkPoint& q : st.pts) {
            a = std::min(a, X(q.x)); b = std::max(b, X(q.x));
            c = std::min(c, Y(q.y)); d = std::max(d, Y(q.y));
        }
    }
    if (b < a) return false;
    *x0=a; *y0=c; *x1=b; *y1=d; return true;
}
// Follow-the-pointer ERASER BLOCK for the normal eraser (Seewo-style cursor).
// An angled two-tone rubber: rounded capsule outline, blue body, white tip,
// its size follows the S/M/L eraser radius.
// A plain BALL cursor for the normal eraser, shown ONLY while the user is
// actually sliding the eraser across the canvas. Cheap: two circles + a dot,
// no per-frame capsule rows (that was the other half of the lag).
void App::drawEraserCursor(Painter& p) {
    if (!eraserSliding_ || tool_ != T_ERASE || eraseMode_ != 2 ||
        timerFull_ || mx_ < 0 || my_ < 0) return;
    float s = uiScale_;
    static const float kRad[] = { 8.f, 18.f, 34.f };
    float r = kRad[eraseSize_] * s;
    p.fillCircle(mx_, my_, r, rgba(0xf4,0xf8,0xff,72));
    p.strokeCircle(mx_, my_, r, 1.6f*s, rgba(0x21,0x26,0x30,190));
    p.strokeCircle(mx_, my_, r, 1.f*s, rgba(0x5b,0x9c,0xff,220));
    p.fillCircle(mx_, my_, 1.6f*s, rgba(0x21,0x26,0x30,220));
}

// Floating context toolbar for the current ink selection.
void App::drawSelectionToolbar(Painter& p, float x0, float y0, float x1, float y1) {
    float s = uiScale_;
    struct B { int id; int icon; const char* zh; const char* en; };
    static const B bs[] = {{H_SEL_MOVE,0,"移动","Move"}, {H_SEL_CLONE,202,"克隆","Clone"},
                           {H_SEL_RESIZE,207,"调整大小","Resize"}, {H_SEL_COLOR,16,"颜色","Color"},
                           {H_SEL_DELETE,9,"删除","Delete"}};
    const int N = 5;
    float bw = 46*s, bh = 46*s, gap = 4*s;
    float tw = N*bw + (N-1)*gap + 12*s;
    float tx = clampf((x0+x1)*.5f - tw*.5f, 8*s, std::max(8*s, W_-tw-8*s));
    float ty = y0 - 62*s;
    if (ty < 8*s) ty = y1 + 12*s;
    ty = clampf(ty, 8*s, std::max(8*s, H_-bh-16*s));
    p.fillRound(tx, ty, tw, bh+8*s, 12*s, theme(rgba(0x2a,0x2e,0x36,250),rgba(0xf8,0xfa,0xfe,250)));
    p.strokeRound(tx, ty, tw, bh+8*s, 12*s, 1.f, theme(rgba(0x4a,0x51,0x5e),rgba(0xd8,0xe0,0xeb)));
    for (int i=0;i<N;++i) {
        FRect r = {tx+6*s+i*(bw+gap), ty+4*s, bw, bh};
        pushHit(r, bs[i].id, 0);
        bool on = (bs[i].id==H_SEL_COLOR && selColorOpen_) || (bs[i].id==H_SEL_RESIZE && resizeHandle_>=0);
        if (on) p.fillRound(r.x,r.y,r.w,r.h,9*s,withA(kAccent,52));
        else if (hover_==bs[i].id) p.fillRound(r.x,r.y,r.w,r.h,9*s,kBarHi);
        if (on) p.strokeRound(r.x,r.y,r.w,r.h,9*s,1.2f*s,kAccent);
        uint32_t ic = bs[i].id==H_SEL_DELETE ? rgba(0xf5,0x76,0x7e) : (on?kAccent:theme(rgba(0xc8,0xd1,0xde),rgba(0x4a,0x55,0x66)));
        drawIcon(p, bs[i].icon, r.x+bw*.5f, r.y+17*s, 17*s, ic);
        const char* lab = T(bs[i].zh,bs[i].en);
        int px = std::max(8, int(std::lround(kFontSmall.px*s)));
        float ts = float(px)/float(kFontSmall.px);
        float lw = p.textW(lab, kFontSmall, ts);
        if (lw > bw-4*s) { px=std::max(8,int(px*(bw-4*s)/lw)); ts=float(px)/float(kFontSmall.px); lw=p.textW(lab,kFontSmall,ts); }
        float ix0=0,iy0=0,ix1=lw,iy1=0;
        textInkBox(lab,px,&ix0,&iy0,&ix1,&iy1);
        p.text(r.x+bw*.5f-(ix0+ix1)*.5f, r.y+38*s-(iy0+iy1)*.5f, lab, on?kAccent:kSub, kFontSmall, ts);
    }
    // colour popover under the toolbar
    if (selColorOpen_) {
        float cw = 7*30*s + 16*s, chh = 44*s;
        float cx = clampf(tx, 8*s, std::max(8*s,W_-cw-8*s));
        float cy = clampf(ty+bh+14*s, 8*s, std::max(8*s,H_-chh-8*s));
        p.fillRound(cx,cy,cw,chh,10*s,theme(rgba(0x26,0x29,0x31,246),rgba(0xfb,0xfc,0xff,246)));
        p.strokeRound(cx,cy,cw,chh,10*s,1.f,theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
        for (int i=0;i<7;++i) {
            float px=cx+8*s+15*s+i*30*s, py=cy+chh*.5f;
            FRect r={px-13*s,py-13*s,26*s,26*s}; pushHit(r,H_SEL_COLOR_PICK,i);
            if (hover_==H_SEL_COLOR_PICK && hoverVal_==i) p.glow(px,py,20*s,withA(kPalette[i],70));
            p.fillCircle(px,py,9*s,kPalette[i]);
            if (i==5||i==6) p.strokeCircle(px,py,9*s,1.f,withA(kSub,180));
        }
    }
}
void App::drawSelection(Painter& p) {
    float x0,y0,x1,y1;
    if (!selectionBounds(&x0,&y0,&x1,&y1)) return;
    float s = uiScale_;
    float pad = 8*s;
    float bx=x0-pad, by=y0-pad, bw=x1-x0+2*pad, bh=y1-y0+2*pad;
    p.strokeRound(bx,by,bw,bh,8*s,1.5f*s,withA(kAccent,210));
    // four corner resize handles (drag to scale the whole selection)
    float hx[4]={bx,bx+bw,bx+bw,bx}, hy[4]={by,by,by+bh,by+bh};
    for (int k=0;k<4;++k) {
        FRect r={hx[k]-8*s,hy[k]-8*s,16*s,16*s};
        pushHit(r,H_SEL_HANDLE,k);
        bool active = resizeHandle_==k;
        p.fillRound(hx[k]-4*s,hy[k]-4*s,8*s,8*s,3*s,active?kAccent:theme(kWhite,rgba(0x1e,0x26,0x32)));
        p.strokeRound(hx[k]-4*s,hy[k]-4*s,8*s,8*s,3*s,1.2f*s,kAccent);
    }
    // ghost frames for individually selected strokes
    for (int idx : selected_) {
        if (idx<0 || size_t(idx)>=strokes_.size()) continue;
        const Stroke& st=strokes_[idx];
        if (st.pts.empty()) continue;
        bool board=mode_==M_BOARD;
        auto X=[&](float v){return board?vx(v):v;}; auto Y=[&](float v){return board?vy(v):v;};
        float a=1e9f,b=-1e9f,c=1e9f,d=-1e9f;
        for (const InkPoint& q: st.pts){a=std::min(a,X(q.x));b=std::max(b,X(q.x));c=std::min(c,Y(q.y));d=std::max(d,Y(q.y));}
        if (b>a) p.strokeRound(a-3*s,c-3*s,b-a+6*s,d-c+6*s,5*s,1.f,withA(kAccent,110));
    }
    drawSelectionToolbar(p,x0,y0,x1,y1);
}

void App::drawPopover(Painter& p) {
    if (popover_ == 0 || collapsed_ || clickThrough_) return;
    float s = uiScale_;
    float w = 226*s;
    float h = popover_==1 ? 322*s : (popover_==2 ? 266*s : (popover_==3 ? 224*s : 230*s));
    float x = clampf(toolbarX_ + toolbarW_*.5f - w*.5f, 8*s, std::max(8*s, W_-w-8*s));
    float y = toolbarY_ - h - 12*s;
    if (y < 8*s) y = toolbarY_ + toolbarH_ + 12*s;
    y = clampf(y, 8*s, std::max(8*s, H_-h-8*s));
    // Light appearance must actually be light: both old branches were dark.
    uint32_t panel = theme(rgba(0x26,0x29,0x31,246), rgba(0xfc,0xfd,0xff,250));
    panelChrome(p, x, y, w, h, s, panel, theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
    if (popover_==1) drawPenPanel(p,x,y);
    else if (popover_==2) drawEraserPanel(p,x,y);
    else if (popover_==3) drawSelectPanel(p,x,y);
    // close affordance
    FRect cr = {x+w-30*s, y+8*s, 22*s, 22*s}; pushHit(cr, H_CLOSE_PANEL, 0);
    drawIcon(p, 201, cr.x+11*s, cr.y+11*s, 11*s, kSub);
}
void App::drawAreaRect(Painter& p) {
    if (!areaErase_) return;
    float s = uiScale_;
    float x = std::min(areaX0_,areaX1_), y = std::min(areaY0_,areaY1_);
    float w = std::fabs(areaX1_-areaX0_), h = std::fabs(areaY1_-areaY0_);
    if (w < 2 || h < 2) return;
    p.fillRound(x,y,w,h,4*s,withA(kAccent,32));
    p.strokeRound(x,y,w,h,4*s,1.5f*s,withA(kAccent,210));
}

// ---------------- compact floating toolbar ----------------
// Default: Select | Pen (double-click = pen options) | Eraser (double-click = options)
//          | Whiteboard | Undo | Collapse | More. Square icon+label buttons.
void App::drawToolbar(Painter& p) {
    float s = uiScale_;
    static const int ids[] = {H_TOOL+T_SELECT, H_PEN_BTN, H_ERASE_BTN, H_TOOL+T_BOARD,
                              H_TOOL+T_UNDO, H_COLLAPSE, H_TOOL+T_MORE};
    static const int icons[] = {T_SELECT, T_SOFT, T_ERASE, T_BOARD, T_UNDO, 206, T_MORE};
    const char* z[] = {"选择","画笔","橡皮","白板","撤回","收起","更多"};
    const char* e[] = {"Select","Pen","Erase","Board","Undo","Fold","More"};
    const int N = 7;
    float bw = 56*s, bh = 56*s, pad = 8*s, grip = 18*s;
    float totalW = N*bw + 2*pad + grip, totalH = bh + 14*s;
    if (toolbarX_ < 0 || toolbarY_ < 0) {
        if (dock_ == 1) { toolbarX_ = 14*s; toolbarY_ = H_ - totalH - 12*s; }
        else if (dock_ == 2) { toolbarX_ = 18*s; toolbarY_ = (H_ - totalH)*.5f; }
        else { toolbarX_ = (W_ - totalW)*.5f; toolbarY_ = H_ - totalH - 24*s; }
    }
    // collapsed pill: one small round button that expands the bar again
    if (collapsed_) {
        float cw = 46*s, ch = 46*s;
        float x = clampf(toolbarX_, 4*s, std::max(4*s, W_-cw-4*s));
        float y = clampf(toolbarY_ + (toolbarH_-ch)*.5f, 4*s, std::max(4*s, H_-ch-4*s));
        toolbarW_ = cw; toolbarH_ = ch;
        p.fillRound(x, y, cw, ch, 15*s, withA(kBar, uint8_t(255*opacity_)));
        p.strokeRound(x, y, cw, ch, 15*s, 1.f, theme(rgba(0x4a,0x51,0x5e),rgba(0x4a,0x51,0x5e)));
        pushHit({x,y,cw,ch}, H_PILL_DRAG, 0);
        if (hover_ == H_PILL_DRAG) p.glow(x+cw*.5f, y+ch*.5f, 30*s, withA(kAccent, 40));
        p.fillRound(x+13*s, y+13*s, 20*s, 20*s, 6*s, kAccent);
        p.line(x+18*s, y+29*s, x+26*s, y+19*s, 2.f*s, rgba(0x12,0x2a,0x2c));
        return;
    }
    float x = clampf(toolbarX_, 4*s, std::max(4*s, W_ - totalW - 4*s));
    float y = clampf(toolbarY_, 4*s, std::max(4*s, H_ - totalH - 4*s));
    toolbarX_ = x; toolbarY_ = y; toolbarW_ = totalW; toolbarH_ = totalH;

    uint32_t bar = withA(kBar, uint8_t(255*opacity_));
    p.fillRound(x, y, totalW, totalH, 18*s, bar);
    p.strokeRound(x, y, totalW, totalH, 18*s, 1.f, theme(rgba(0x4a,0x51,0x5e),rgba(0x4a,0x51,0x5e)));

    // drag grip
    FRect gr = {x + pad, y + 7*s, grip, totalH - 14*s};
    pushHit(gr, H_TBAR_DRAG, 0);
    if (hover_ == H_TBAR_DRAG || draggingBar_) p.glow(gr.x + grip*.5f, gr.y + gr.h*.5f, 24*s, withA(kAccent, 34));
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 2; ++c)
        p.fillCircle(gr.x + 5*s + c*7*s, gr.y + gr.h*.5f - 8*s + r*8*s, 1.8f*s,
                     draggingBar_ ? kAccent : rgba(0x8e,0x9a,0xac));

    float baseX = x + pad + grip;
    for (int i = 0; i < N; ++i) {
        float bx = baseX + i*bw, by = y + 7*s;
        FRect r = {bx, by, bw, bh}; pushHit(r, ids[i], ids[i] - H_TOOL);
        int id = ids[i];
        bool on = (id == H_PEN_BTN && (popover_ == 1 ||
                   (tool_ >= T_SOFT && tool_ <= T_SHAPE))) ||
                  (id == H_ERASE_BTN && (popover_ == 2 || tool_ == T_ERASE)) ||
                  (id == H_TOOL+T_SELECT && (tool_ == T_SELECT || popover_ == 3)) ||
                  (id == H_TOOL+T_BOARD && mode_ == M_BOARD) ||
                  (id == H_TOOL+T_MORE && more_);
        bool hv = hover_ == id;
        if (on) p.fillRound(bx + 2*s, by, bw - 4*s, bh - 4*s, 10*s, withA(kAccent, 52));
        else if (hv) p.fillRound(bx + 2*s, by, bw - 4*s, bh - 4*s, 10*s, kBarHi);
        float sc = 1.f + (hv ? .08f : 0.f);
        const float iconCy = by + 19*s;
        uint32_t ic = on ? kAccent : (hv ? kWhite : theme(rgba(0xc8,0xd1,0xde), rgba(0x4a,0x55,0x66)));
        // Pen button shows the currently selected pen type
        int icn = icons[i];
        if (id == H_PEN_BTN && tool_ >= T_SOFT && tool_ <= T_SHAPE) icn = tool_;
        drawIcon(p, icn, bx + bw*.5f, iconCy, 21*s*sc, ic);
        if (on) p.fillRound(bx + bw*.5f - 9*s, by + 2*s, 18*s, 2.2f*s, 1.1f*s, kAccent);
        // Label alignment uses the TIGHT INK BOX of the rasterized system font,
        // so the visible glyphs (not the font's ascender padding) are centred
        // under the icon. This is the only reliable way to kill the offset.
        const char* lab = T(z[i], e[i]);
        int px = std::max(8, int(std::lround(kFontSmall.px * s)));
        float ts = float(px) / float(kFontSmall.px);
        float tw = p.textW(lab, kFontSmall, ts);
        if (tw > bw - 4*s) { px = std::max(8, int(px * (bw - 4*s) / tw)); ts = float(px)/float(kFontSmall.px); tw = p.textW(lab, kFontSmall, ts); }
        float ix0=0, iy0=0, ix1=tw, iy1=0;
        textInkBox(lab, px, &ix0, &iy0, &ix1, &iy1);
        const float targetCX = bx + bw*.5f;
        const float targetCY = by + bh - 15*s;      // visual centre of the label band
        p.text(targetCX - (ix0 + ix1)*.5f, targetCY - (iy0 + iy1)*.5f,
               lab, on ? kAccent : kSub, kFontSmall, ts);
    }
    if (frozen_) {
        float fx = x + totalW - 16*s;
        p.fillCircle(fx, y + 8*s, 7*s, rgba(0x5b,0x9c,0xff));
        p.text(fx - 3*s, y + 4*s, "F", rgba(0xff,0xff,0xff), kFontSmall, .7f);
    }
}

// ---------------- page controls ----------------
void App::drawPageCtl(Painter& p, float alpha) {
    if (mode_ != M_SLIDES) return;
    float s = uiScale_;
    // ONE shared container for "End slideshow" + page turns, pinned to the very
    // bottom on the right; its bottom edge matches the (auto-docked) main
    // toolbar so the two read as one aligned row. No separate "+" page card.
    // Same height / same y as the auto-docked main toolbar: top and bottom
    // edges line up exactly instead of two mismatched floating cards.
    float w = 244*s, h = 70*s;
    float x = W_ - w - 16*s, y = H_ - h - 12*s;
    uint8_t a = uint8_t(245*alpha);
    p.fillRound(x, y, w, h, 14*s, rgba(0x21,0x24,0x2b,a));
    p.strokeRound(x, y, w, h, 14*s, 1.f, rgba(0x4a,0x51,0x5e,a));
    const float by = y + (h - 44*s)*.5f, bh = 44*s;
    FRect re = {x+5*s, by, 78*s, bh};                 // end slideshow
    FRect r1 = {x+88*s, by, 32*s, bh};                // previous
    FRect r2 = {x+w-37*s, by, 32*s, bh};              // next
    if (alpha > .35f) {
        pushHit(re, H_PPT_EXIT, 0); pushHit(r1, H_PREV, 0); pushHit(r2, H_NEXT, 0);
    }
    if (hover_ == H_PREV || hover_ == H_NEXT || hover_ == H_PPT_EXIT)
        p.glow(mx_, my_, 30*s, withA(kAccent, uint8_t(26*alpha)));
    if (hover_ == H_PPT_EXIT) p.fillRound(re.x+2*s, re.y+2*s, re.w-4*s, re.h-4*s, 10*s, withA(kAccent, 40));
    // divider between the exit action and the page turns
    p.fillRect(int(x+85*s), int(by+4*s), 1, int(bh-8*s), rgba(0x4a,0x51,0x5e,a));
    drawIcon(p, 209, re.x+re.w*.5f, re.y+14*s, 19*s, rgba(0xf2,0xf6,0xfb,a));
    auto inkText = [&](const char* t, float cx, float cy, float sc, uint32_t col,
                       const Font& f = kFontSmall) {
        int px = std::max(6, int(std::lround(f.px * sc)));
        float ts = float(px) / float(f.px);
        float iw = p.textW(t, f, ts);
        float ix0=0, iy0=0, ix1=iw, iy1=0;
        textInkBox(t, px, &ix0, &iy0, &ix1, &iy1);
        p.text(cx - (ix0+ix1)*.5f, cy - (iy0+iy1)*.5f, t, col, f, ts);
    };
    inkText(T("退出放映","End show"), re.x+re.w*.5f, re.y+34*s, .82f, rgba(0xf2,0xf6,0xfb,a));
    inkText("‹", r1.x+16*s, by+bh*.5f, 1.3f, rgba(0xff,0xff,0xff,a), kFontLarge);
    inkText("›", r2.x+16*s, by+bh*.5f, 1.3f, rgba(0xff,0xff,0xff,a), kFontLarge);
    char num[32]; snprintf(num, sizeof(num), "%d / %d", page_+1, pageCount_);
    float midCX = (r1.x+r1.w + r2.x)*.5f;
    inkText(num, midCX, by+17*s, .95f, rgba(0xf2,0xf6,0xfb,a));
    inkText(T("翻页","Turn"), midCX, by+33*s, .82f, rgba(0x9e,0xa9,0xb9,a));
}

// ---------------- more menu ----------------
float App::moreMenuH() const { return 386.f * uiScale_; }
// The WHOLE More menu is a grid: 15 teaching tools (4 rows) + 9 commands
// (2 rows), all as icon-over-text square cells. No text list anywhere.
void App::drawMore(Painter& p, float slide) {
    if (slide <= .01f || collapsed_) return;
    float s = uiScale_;
    float w = 300*s, h = moreMenuH();
    float x = clampf(toolbarX_ + toolbarW_ - w, 8*s, std::max(8*s, W_-w-8*s));
    float y = toolbarY_ - h - 12*s;
    if (y < 8*s) y = clampf(toolbarY_ + toolbarH_ + 12*s, 8*s, std::max(8*s, H_-h-8*s));
    p.fillRound(x, y, w, h, 14*s, theme(rgba(0x2a,0x2e,0x36,250),rgba(0xf8,0xfa,0xfe,250)));
    p.strokeRound(x, y, w, h, 14*s, 1.2f*s, withA(kAccent, 130));
    uint32_t fg = theme(kWhite, rgba(0x1e,0x26,0x32));
    p.text(x+16*s, y+8*s, T("教学工具","Teaching tools"), kAccent, kFontSmall, 1.f);
    struct Cell { int id; const char* zh; const char* en; int icon; int pick; };
    static const Cell cells[] = {
        {TK_TIMER,"计时","Timer",208,1}, {TK_MINIBOARD,"板中板","Board",207,1},
        {TK_ROLLCALL,"点学号","Roll no.",16,1}, {TK_CAMERA,"视频展台","Presenter",13,1},
        {0,"","",0,0},
        {TK_HANZI,"汉字","Hanzi",5,1}, {TK_PINYIN,"拼音","Pinyin",16,1},
        {TK_POEM,"古诗","Poems",1,1}, {0,"","",0,0}, {0,"","",0,0},
        {TK_GEOMETRY,"几何","Geometry",5,1}, {TK_FUNCTION,"函数","Function",16,1},
        {TK_FORMULA,"公式","Formula",202,1}, {TK_CHEMISTRY,"化学","Chemistry",202,1},
        {TK_PLANETS,"3D 星球","Planets",4,1},
        {TK_MINDMAP,"思维导图","Mind map",5,1}, {TK_PIANO,"钢琴","Piano",3,1},
        {0,"","",0,0}, {0,"","",0,0}, {0,"","",0,0},
        {H_EXPORT,"导出 PNG","Export PNG",203,0}, {H_SAVE,"保存墨迹","Save ink",204,0},
        {H_OPEN,"打开墨迹","Open ink",205,0},
        {H_TOOL+T_FREEZE,"冻结屏幕","Freeze",T_FREEZE,0},
        {H_SETTINGS,"设置","Settings",T_SETTINGS,0},
        {H_HELP,"快捷键","Keys",200,0}, {H_TIMER_OPEN,"计时器","Timer",208,0},
        {H_TOOLBOX_OPEN,"工具箱","Toolbox",16,0}, {H_QUIT,"退出软件","Quit",201,0},
        {0,"","",0,0}
    };
    const int N = int(sizeof(cells)/sizeof(cells[0]));
    float gw=(w-16*s)/5, gh=52.f*s, gy0=26.f*s;
    auto cell=[&](int i){
        const Cell& c=cells[i]; if(!c.icon && !c.pick && !c.id) return;
        FRect r={x+8*s+(i%5)*gw, y+gy0+(i/5)*gh, gw-3*s, gh-4*s};
        int hid = c.pick ? H_TOOL_PICK : c.id;
        pushHit(r,hid,c.pick?c.id:0);
        bool hv=(hover_==hid && (!c.pick || hoverVal_==c.id));
        bool on=(c.pick && activeTool_==c.id);
        if(on||hv) p.fillRound(r.x,r.y,r.w,r.h,8*s,withA(kAccent,hv?60:34));
        drawIcon(p,c.icon,r.x+r.w*.5f,r.y+17*s,18*s,(on||hv)?kAccent:fg);
        const char* lab=T(c.zh,c.en);
        int px=std::max(8,int(std::lround(kFontSmall.px*.78f)));
        float ts=float(px)/float(kFontSmall.px);
        float tw=p.textW(lab,kFontSmall,ts);
        if(tw>r.w-4*s){px=std::max(8,int(px*(r.w-4*s)/tw));ts=float(px)/float(kFontSmall.px);tw=p.textW(lab,kFontSmall,ts);}
        float ix0=0,iy0=0,ix1=tw,iy1=0;
        textInkBox(lab,px,&ix0,&iy0,&ix1,&iy1);
        p.text(r.x+r.w*.5f-(ix0+ix1)*.5f,r.y+38*s-(iy0+iy1)*.5f,lab,(on||hv)?kAccent:kSub,kFontSmall,ts);
    };
    for(int i=0;i<20;++i) cell(i);
    float sep=y+gy0+4*gh+2*s;
    p.fillRect(int(x+14*s),int(sep),int(w-28*s),1,theme(rgba(0x4a,0x51,0x5e),rgba(0xd8,0xe0,0xeb)));
    p.text(x+16*s,sep+5*s,T("常用","Commands"),kAccent,kFontSmall,1.f);
    for(int i=20;i<N;++i){
        // second block starts at row 4 with a small offset for the group label
        int k=i-20;
        const Cell& c=cells[i]; if(!c.icon) return;
        FRect r={x+8*s+(k%5)*gw, sep+20*s+(k/5)*gh, gw-3*s, gh-4*s};
        pushHit(r,c.id,0);
        bool hv=hover_==c.id;
        if(hv) p.fillRound(r.x,r.y,r.w,r.h,8*s,withA(kAccent,60));
        drawIcon(p,c.icon,r.x+r.w*.5f,r.y+17*s,18*s,hv?kAccent:fg);
        const char* lab=T(c.zh,c.en);
        int px=std::max(8,int(std::lround(kFontSmall.px*.78f)));
        float ts=float(px)/float(kFontSmall.px);
        float tw=p.textW(lab,kFontSmall,ts);
        if(tw>r.w-4*s){px=std::max(8,int(px*(r.w-4*s)/tw));ts=float(px)/float(kFontSmall.px);tw=p.textW(lab,kFontSmall,ts);}
        float ix0=0,iy0=0,ix1=tw,iy1=0;
        textInkBox(lab,px,&ix0,&iy0,&ix1,&iy1);
        p.text(r.x+r.w*.5f-(ix0+ix1)*.5f,r.y+38*s-(iy0+iy1)*.5f,lab,hv?kAccent:kSub,kFontSmall,ts);
    }
}

// ---------------- settings (Fluent 2 cards) ----------------
void App::drawSettings(Painter& p, float slide) {
    if (slide <= .01f) return;
    // CUSTOM WINDOW: rendered into a dedicated framebuffer of a borderless OS
    // window. All coordinates here are client-relative (0,0)-(VW,VH), the same
    // coordinate space as the aux hit table and aux mouse events -> no offset.
    const float VW = float(p.w()), VH = float(p.h());
    float s = uiScale_;
    uint32_t card = theme(rgba(0x21,0x24,0x2b,255), rgba(0xfc,0xfd,0xff,255));
    uint32_t fg = theme(kWhite, rgba(0x1e,0x26,0x32));
    p.fillRound(0, 0, VW, VH, 16*s, card);
    p.strokeRound(0, 0, VW, VH, 16*s, 1.f, theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
    // self-drawn title bar = drag handle
    const float titleH = 44*s;
    p.fillRound(1, 1, VW-2, titleH, 15*s, theme(rgba(0x2a,0x2e,0x36,255), rgba(0xf0,0xf4,0xfa,255)));
    pushHit({0, 0, VW-46*s, titleH}, H_SETTINGS_DRAG, 0);
    {
        const char* tt = T("设置","Settings");
        p.text(18*s, inkTextY(0, titleH, tt, kFontLarge, 1.1f), tt, fg, kFontLarge, 1.1f);
    }
    FRect cr = {VW-40*s, (titleH-26*s)*.5f, 26*s, 26*s}; pushHit(cr, H_CLOSE_PANEL, 0);
    drawIcon(p, 201, cr.x+13*s, cr.y+13*s, 13*s, kSub);
    // ---- sidebar ----
    const float sbW = 108*s;
    p.fillRect(int(sbW), int(titleH), 1, int(VH-titleH), theme(rgba(0x3a,0x40,0x4a),rgba(0xe2,0xe8,0xf1)));
    static const char* tz[] = {"外观","书写","语言","关于"};
    static const char* te[] = {"Appearance","Writing","Language","About"};
    static const int ticons[] = {16, 2, 200, 15};
    for (int i = 0; i < 4; ++i) {
        FRect r = {8*s, titleH+12*s+i*40*s, sbW-16*s, 34*s};
        pushHit(r, H_SETTINGS_TAB, i);
        bool on = settingsTab_ == i;
        if (on) p.fillRound(r.x, r.y, r.w, r.h, 9*s, withA(kAccent, 52));
        else if (hover_ == H_SETTINGS_TAB && hoverVal_ == i)
            p.fillRound(r.x, r.y, r.w, r.h, 9*s, theme(rgba(0x3c,0x43,0x4f),rgba(0xe2,0xe9,0xf3)));
        drawIcon(p, ticons[i], r.x+17*s, r.y+17*s, 15*s, on ? kAccent : kSub);
        {
            const char* tt = T(tz[i],te[i]);
            p.text(r.x+32*s, inkTextY(r.y, r.h, tt, kFontSmall, .9f), tt, on ? kAccent : kSub, kFontSmall, .9f);
        }
    }
    // ---- scrollable content ----
    const float cx0 = sbW + 10*s, cy0 = titleH + 8*s;
    const float cw = VW - cx0 - 14*s, ch = VH - cy0 - 10*s;
    settingsScroll_ = clampf(settingsScroll_, 0.f, settingsMaxScroll_);
    float cy = cy0 + 8*s - settingsScroll_;
    auto group = [&](const char* zh, const char* en) {
        {
            const char* tt = T(zh,en);
            p.text(cx0+8*s, inkTextY(cy, 20*s, tt, kFontSmall, 1.f), tt, kAccent);
        }
        cy += 24*s;
        p.fillRect(int(cx0+6*s), int(cy-6*s), int(cw-12*s), 1, theme(rgba(0x3a,0x40,0x4a),rgba(0xe2,0xe8,0xf1)));
        cy += 8*s;
    };
    auto row = [&](const char* zh, const char* en, float yy) {
        {
            const char* tt = T(zh,en);
            p.text(cx0+10*s, inkTextY(yy, 26*s, tt, kFontLarge, .84f), tt, fg, kFontLarge, .84f);
        }
    };
    p.setClip(int(cx0), int(cy0), int(cw), int(ch));
    if (settingsTab_ == 0) {
        group("外观", "Appearance");
        row("深色主题", "Dark theme", cy); drawToggle(p, cx0+cw-56*s, cy-2*s, dark_, H_TOGGLE_THEME); cy += 34*s;
        row("工具栏停靠", "Toolbar dock", cy); cy += 30*s;
        const char* dz[] = {"居中","贴底","左侧"}; const char* de[] = {"Float","Bar","Left"};
        for (int i = 0; i < 3; ++i) {
            FRect r = {cx0+8*s+i*86*s, cy, 80*s, 28*s}; pushHit(r, H_DOCK, i);
            drawButton(p, r, T(dz[i],de[i]), dock_==i ? rgba(0x10,0x28,0x2a) : fg,
                       dock_==i ? kAccent : theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), dock_==i);
        }
        cy += 36*s;
        row("主题色", "Theme color", cy); cy += 34*s;
        for (int i = 0; i < 6; ++i) {
            FRect r = {cx0+10*s+i*42*s, cy, 34*s, 26*s}; pushHit(r, H_ACCENT, i);
            p.fillRound(r.x, r.y, r.w, r.h, 7*s, kAccentChoices[i]);
            if (g_accent == kAccentChoices[i]) p.strokeRound(r.x-2*s, r.y-2*s, r.w+4*s, r.h+4*s, 9*s, 2*s, theme(kWhite, rgba(0x1e,0x26,0x32)));
            else if (hover_==H_ACCENT && hoverVal_==i) p.glow(r.x+r.w*.5f, r.y+r.h*.5f, 26*s, withA(kAccentChoices[i],60));
        }
        cy += 44*s;
        drawSlider(p, cx0+10*s, cy+14*s, cw-20*s, (uiScale_-.8f)/.6f, H_SCALE, T("无级缩放","Stepless scaling")); cy += 46*s;
        drawSlider(p, cx0+10*s, cy+14*s, cw-20*s, (opacity_-.5f)/.5f, H_OPACITY, T("工具栏透明度","Toolbar opacity")); cy += 40*s;
        row("开机自启", "Launch at login", cy);
        drawToggle(p, cx0+cw-56*s, cy-2*s, autostart_, H_TOGGLE_AUTOSTART); cy += 34*s;
        group("导出", "Export");
        row("PNG 保存目录", "PNG folder", cy); cy += 30*s;
        {
            FRect r = {cx0+8*s, cy, cw-166*s, 30*s};
            pushHit(r, H_EXPORT_DIR_EDIT, 0);
            p.fillRound(r.x, r.y, r.w, r.h, 6*s, theme(rgba(0x2f,0x34,0x3e),rgba(0xe9,0xee,0xf6)));
            p.strokeRound(r.x, r.y, r.w, r.h, 6*s, settingsEditing_?1.6f*s:1.f,
                          settingsEditing_?kAccent:withA(kAccent,90));
            std::string shown = settingsEditing_ ? std::string(settingsInput_)
                                                 : (exportDir_.empty()?homeDir():exportDir_);
            const char* txt = shown.c_str();
            // Show the tail of a long path so the folder name stays visible.
            while (p.textW(txt, kFontSmall, .8f) > r.w-14*s && strlen(txt)>4) txt++;
            p.text(r.x+7*s, inkTextY(r.y,r.h,txt,kFontSmall,.8f), txt,
                   settingsEditing_?kAccent:fg, kFontSmall, .8f);
            if (settingsEditing_ && std::fmod(t_,1.0)<.5) {
                float cxp = r.x+9*s+p.textW(txt,kFontSmall,.8f);
                p.fillRect(int(cxp),int(r.y+6*s),int(1.4f*s),int(r.h-12*s),kAccent);
            }
            FRect bp = {cx0+cw-154*s, cy, 70*s, 30*s}; pushHit(bp, H_EXPORT_DIR_PICK, 0);
            drawButton(p,bp,T("选择","Browse"),rgba(0x10,0x28,0x2a),kAccent,false);
            FRect b = {cx0+cw-80*s, cy, 72*s, 30*s}; pushHit(b, H_EXPORT_DIR_DEFAULT, 0);
            drawButton(p,b,T("默认","Default"),fg,theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),false);
        }
        cy += 38*s;
        {
            const char* tt=T("输入绝对路径后回车生效","Type an absolute path, press Enter");
            p.text(cx0+10*s, inkTextY(cy, 20*s, tt, kFontSmall, .82f), tt, kSub, kFontSmall, .82f);
        }
        cy += 24*s;
    } else if (settingsTab_ == 1) {
        group("书写", "Writing");
        struct Tg { const char* zh,*en; bool* v; int id; };
        Tg tgs[] = {{"智能绘图","Smart drawing",&smartDraw_,H_TOGGLE_SMART},
                    {"手掌橡皮","Palm eraser",&palmErase_,H_TOGGLE_PALM},
                    {"笔速橡皮","Pen-speed eraser",&penSpeedErase_,H_TOGGLE_PSPEED},
                    {"压感支持","Pressure support",&pressure_,H_TOGGLE_PRESSURE}};
        for (auto& tg : tgs) { row(tg.zh,tg.en,cy); drawToggle(p, cx0+cw-56*s, cy-2*s, *tg.v, tg.id); cy += 34*s; }
    } else if (settingsTab_ == 2) {
        group("语言", "Language");
        {
            const char* tt = T("界面语言（20 种）","Interface language (20)");
            p.text(cx0+10*s, inkTextY(cy, 20*s, tt, kFontSmall, 1.f), tt, kSub);
        }
        cy += 26*s;
        int cols = 1; float bw = (cw-20*s)/cols;
        for (int i = 0; i < 20; ++i) {
            int col = i%cols, rowi = i/cols;
            FRect r = {cx0+8*s+col*bw, cy+rowi*32*s, bw-6*s, 27*s}; pushHit(r, H_LANG, i);
            bool on = (g_lang == LANG_ZH && i==0) || (g_lang == LANG_EN && i==3);
            if (on) p.fillRound(r.x, r.y, r.w, r.h, 6*s, withA(kAccent, 55));
            else if (hover_==H_LANG && hoverVal_==i) p.fillRound(r.x, r.y, r.w, r.h, 6*s, theme(rgba(0x3c,0x43,0x4f),rgba(0xe2,0xe9,0xf3)));
            p.text(r.x+5*s, inkTextY(r.y, r.h, langName(i), kFontSmall, .8f), langName(i), on ? kAccent : kSub, kFontSmall, .8f);
        }
        cy += 20*32*s;
    } else {
        group("关于", "About");
        {
            const char* l1 = "FluentTeach 1.0  ·  Fluid ink";
            const char* l2 = T("原生 C++ · 无运行时依赖","Native C++ · No runtime");
            const char* l3 = T("内存 < 30 MB · 安装体积 < 50 MB","RAM < 30 MB · Size < 50 MB");
            p.text(cx0+10*s, inkTextY(cy, 20*s, l1, kFontSmall, .95f), l1, kSub, kFontSmall, .95f); cy += 24*s;
            p.text(cx0+10*s, inkTextY(cy, 20*s, l2, kFontSmall, .9f), l2, kSub, kFontSmall, .9f); cy += 22*s;
            p.text(cx0+10*s, inkTextY(cy, 20*s, l3, kFontSmall, .9f), l3, kSub, kFontSmall, .9f); cy += 26*s;
        }
    }
    p.clearClip();
    float totalH = (cy - (cy0 + 8*s - settingsScroll_)) + 12*s;
    settingsMaxScroll_ = std::max(0.f, totalH - ch);
    settingsScroll_ = clampf(settingsScroll_, 0.f, settingsMaxScroll_);
    if (settingsMaxScroll_ > 0) {
        float trackX = VW - 8*s, trackY = cy0, trackH = ch;
        p.fillRound(trackX, trackY, 4*s, trackH, 2*s, theme(rgba(0x3a,0x40,0x4a),rgba(0xd8,0xe0,0xeb)));
        float thumbH = std::max(28.f*s, trackH * ch / (ch + settingsMaxScroll_));
        float thumbY = trackY + (trackH - thumbH) * (settingsScroll_ / settingsMaxScroll_);
        p.fillRound(trackX, thumbY, 4*s, thumbH, 2*s, withA(kAccent, 210));
        pushHit({trackX-8*s, trackY, 20*s, trackH}, H_SETTINGS_SCROLL, 0);
    }
    settingsX_ = 0; settingsY_ = 0;
    // Folder picker is a self-contained layer INSIDE the settings window, so
    // its hits and events share the same aux coordinate space (no offsets).
    if (dirPicker_) drawDirPicker(p);
}

// ---------------- local folder picker (no network / no server) -------------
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
    if (k == std::string::npos) return "/";
    if (k == 0) return "/";
    return r.substr(0,k);
}
void App::openDirPicker() {
    dirPicker_ = true; settingsEditing_ = false;
    dirBrowse_ = exportDir_.empty() ? homeDir() : exportDir_;
    dirOff_ = 0;
    plat_->listDirs(dirBrowse_, dirEntries_);
    dirty_ = true;
}
void App::drawDirPicker(Painter& p) {
    const float VW=float(p.w()), VH=float(p.h());
    float s=uiScale_;
    uint32_t fg=theme(kWhite,rgba(0x1e,0x26,0x32));
    p.fillRound(0,0,VW,VH,16*s,theme(rgba(0x21,0x24,0x2b,255),rgba(0xfc,0xfd,0xff,255)));
    pushHit({0,0,VW,VH}, H_DIR_BG, 0);   // shield the settings controls underneath
    p.strokeRound(0,0,VW,VH,16*s,1.4f*s,kAccent);
    p.fillRound(1,1,VW-2,44*s,15*s,withA(kAccent,46));
    p.text(16*s,inkTextY(0,44*s,T("选择导出目录","Choose export folder"),kFontLarge,1.05f),
           T("选择导出目录","Choose export folder"),kAccent,kFontLarge,1.05f);
    FRect cr={VW-40*s,9*s,26*s,26*s}; pushHit(cr,H_DIR_CANCEL,0);
    drawIcon(p,201,cr.x+13*s,cr.y+13*s,13*s,kSub);
    // current path
    FRect pr={16*s,52*s,VW-32*s,34*s};
    p.fillRound(pr.x,pr.y,pr.w,pr.h,7*s,theme(rgba(0x2f,0x34,0x3e),rgba(0xe9,0xee,0xf6)));
    p.strokeRound(pr.x,pr.y,pr.w,pr.h,7*s,1.f,withA(kAccent,120));
    std::string shown=dirBrowse_; const char* ct=shown.c_str();
    while(p.textW(ct,kFontSmall,.85f)>pr.w-16*s && strlen(ct)>4) ct++;
    p.text(pr.x+8*s,inkTextY(pr.y,pr.h,ct,kFontSmall,.85f),ct,fg,kFontSmall,.85f);
    FRect up={16*s,92*s,84*s,30*s}; pushHit(up,H_DIR_UP,0);
    drawButton(p,up,T("上级","Up"),fg,theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),false);
    {
        const char* hint=T("点目录名进入 · 可选当前目录","Tap a folder to enter");
        p.text(110*s,inkTextY(up.y,up.h,hint,kFontSmall,.85f),hint,kSub,kFontSmall,.85f);
    }
    // folder list
    float ly=130*s, lh=VH-130*s-104*s, rh=42.f*s;
    int per=std::max(1,int(lh/rh));
    dirOff_=clampf(float(dirOff_),0.f,float(std::max(0,int(dirEntries_.size())-per)));
    for(int i=0;i<per;++i){
        int idx=dirOff_+i; if(idx>=int(dirEntries_.size())) break;
        FRect r={16*s,ly+i*rh,VW-32*s,rh-4*s};
        pushHit(r,H_DIR_ITEM,idx);
        bool hv=hover_==H_DIR_ITEM&&hoverVal_==idx;
        if(hv) p.fillRound(r.x,r.y,r.w,r.h,7*s,withA(kAccent,50));
        p.fillRound(r.x,r.y,r.w,r.h,7*s,theme(rgba(0x2b,0x30,0x39),rgba(0xf0,0xf3,0xf9)));
        drawIcon(p,205,r.x+20*s,r.y+r.h*.5f,15*s,kAccent);
        const char* nm=dirEntries_[size_t(idx)].c_str();
        const char* t2=nm;
        while(p.textW(t2,kFontSmall,.9f)>r.w-46*s && strlen(t2)>3) t2++;
        p.text(r.x+38*s,inkTextY(r.y,r.h,t2,kFontSmall,.9f),t2,hv?kAccent:fg,kFontSmall,.9f);
    }
    if(dirEntries_.empty()){
        const char* e=T("没有子目录","No subfolders");
        p.text(VW*.5f-p.textW(e,kFontSmall,.95f)*.5f,ly+20*s,e,kSub,kFontSmall,.95f);
    }
    FRect pg1={16*s,VH-96*s,70*s,28*s}; pushHit(pg1,H_DIR_PAGE,0);
    drawButton(p,pg1,T("上翻","Prev"),fg,theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),false);
    FRect pg2={92*s,VH-96*s,70*s,28*s}; pushHit(pg2,H_DIR_PAGE,1);
    drawButton(p,pg2,T("下翻","Next"),fg,theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),false);
    // actions
    float by=VH-54*s, bw=(VW-32*s-8*s)*.5f;
    FRect ca={16*s,by,bw,36*s}; pushHit(ca,H_DIR_CANCEL,0);
    drawButton(p,ca,T("取消","Cancel"),fg,theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),false);
    FRect sa={24*s+bw,by,bw,36*s}; pushHit(sa,H_DIR_SELECT,0);
    drawButton(p,sa,T("选为导出目录","Use this folder"),rgba(0x10,0x28,0x2a),kAccent,false);
}

// ---------------- help ----------------
void App::drawHelp(Painter& p) {
    float s = uiScale_;
    float w = 420*s, h = 400*s, x = (W_-w)*.5f, y = (H_-h)*.5f;
    p.fillRound(x, y, w, h, 18*s, theme(rgba(0x25,0x28,0x30,250),rgba(0xfd,0xfe,0xff,250)));
    uint32_t fg = theme(kWhite, rgba(0x1e,0x26,0x32));
    p.text(x+24*s, y+18*s, T("快捷键与操作","Shortcuts & Gestures"), fg, kFontLarge, 1.2f);
    const char* z[][2] = {
        {"P / B / H / L","硬笔 / 软笔 / 荧光笔 / 激光笔"}, {"S / E / V","形状 / 橡皮 / 选择"},
        {"Ctrl+Z / Ctrl+Y","撤销 / 重做"}, {"Ctrl+S / Ctrl+O","保存 / 打开墨迹"},
        {"Ctrl+E","导出 PNG"}, {"PageUp / PageDown","上一页 / 下一页"},
        {"滚轮 / 中键拖动","缩放 / 平移无限画布"}, {"空格 + 拖动","平移画布"},
        {"F1","打开/关闭本帮助"}, {"Esc","关闭面板"}, {"Delete","清空本页墨迹"}
    };
    const char* e[][2] = {
        {"P / B / H / L","Pen / Soft / Mark / Laser"}, {"S / E / V","Shape / Erase / Select"},
        {"Ctrl+Z / Ctrl+Y","Undo / Redo"}, {"Ctrl+S / Ctrl+O","Save / Open ink"},
        {"Ctrl+E","Export PNG"}, {"PageUp / PageDown","Prev / Next page"},
        {"Wheel / mid drag","Zoom / pan infinite canvas"}, {"Space + drag","Pan canvas"},
        {"F1","Toggle this help"}, {"Esc","Close panels"}, {"Delete","Clear page ink"}
    };
    for (int i = 0; i < 11; ++i) {
        float yy = y + 58*s + i*28*s;
        p.fillRound(x+20*s, yy-2*s, w-40*s, 25*s, 6*s, i%2 ? rgba(0,0,0,0) : theme(rgba(0x2e,0x32,0x3b),rgba(0xf0,0xf4,0xfa)));
        p.text(x+28*s, centerY(yy-2*s, 25*s, kFontSmall, .95f), g_lang==LANG_ZH ? z[i][0] : e[i][0], kAccent, kFontSmall, .95f);
        p.text(x+150*s, centerY(yy-2*s, 25*s, kFontSmall, .95f), g_lang==LANG_ZH ? z[i][1] : e[i][1], fg, kFontSmall, .95f);
    }
    p.text(x+24*s, y+h-28*s, T("点击任意处关闭","Click anywhere to close"), kSub);
    pushHit({x,y,w,h}, H_HELP, -1);
}

// ---------------- timer: stopwatch / countdown / clock, draggable + fullscreen ----------------
void App::drawTimerFull(Painter& p) {
    if (!timerFull_) return;
    float s = uiScale_;
    uint32_t bg = theme(rgba(0x16,0x19,0x20,255), rgba(0xf4,0xf7,0xfc,255));
    p.fillRect(0, 0, W_, H_, bg);
    uint32_t fg = theme(rgba(0xf2,0xf6,0xfb), rgba(0x1d,0x24,0x30));
    char big[48];
    if (timerMode_ == 2) {
        time_t now = time(nullptr); struct tm* lt = localtime(&now);
        snprintf(big, sizeof(big), "%02d:%02d:%02d", lt->tm_hour, lt->tm_min, lt->tm_sec);
    } else {
        int iv = int(timerValue());
        snprintf(big, sizeof(big), "%02d:%02d:%02d", iv/3600, (iv/60)%60, iv%60);
    }
    float sc = 6.2f;
    float tw = p.textW(big, kFontLarge, sc);
    p.text((W_-tw)*.5f, (H_ - kFontLarge.px*sc)*.5f - 30*s, big,
           timerMode_==1 && timerValue()<=0 ? rgba(0xf5,0x76,0x7e) : kAccent, kFontLarge, sc);
    const char* lab = timerMode_==0 ? T("正计时","STOPWATCH") : timerMode_==1 ? T("倒计时","COUNTDOWN") : T("当前时间","LOCAL TIME");
    float lw = p.textW(lab, kFontLarge, 1.25f);
    p.text((W_-lw)*.5f, (H_ + kFontLarge.px*sc)*.5f - 10*s, lab, fg, kFontLarge, 1.25f);
    if (timerMode_ == 2) {
        time_t now = time(nullptr); struct tm* lt = localtime(&now);
        char d[64]; snprintf(d, sizeof(d), "%04d-%02d-%02d", lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday);
        float dw = p.textW(d, kFontLarge, 1.f);
        p.text((W_-dw)*.5f, (H_ + kFontLarge.px*sc)*.5f + 24*s, d, kSub, kFontLarge, 1.f);
    }
    const char* hint = T("点击任意处或按 Esc 退出全屏", "Click anywhere or press Esc to exit fullscreen");
    float hw = p.textW(hint, kFontSmall, 1.f);
    p.text((W_-hw)*.5f, H_-52*s, hint, kSub);
}
void App::drawTimer(Painter& p) {
    if (!timerOpen_ || timerFull_) return;
    float s = uiScale_;
    float w = timerPanelW(), h = timerPanelH();
    float x = timerX_ >= 0 ? timerX_ : (W_ - w)*.5f;
    float y = timerY_ >= 0 ? timerY_ : (H_ - h)*.5f;
    x = clampf(x, 4*s, std::max(4*s, W_-w-4*s));
    y = clampf(y, 4*s, std::max(4*s, H_-h-4*s));
    uint32_t card = theme(rgba(0x26,0x29,0x31,246), rgba(0xfb,0xfc,0xff,246));
    uint32_t fg = theme(kWhite, rgba(0x1e,0x26,0x32));
    p.fillRound(x, y, w, h, 16*s, card);
    p.strokeRound(x, y, w, h, 16*s, 1.f, theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
    // title bar is the drag handle
    pushHit({x, y, w-70*s, 36*s}, H_TIMER_DRAG, 0);
    p.text(x+16*s, y+12*s, T("计时器","Timer"), fg, kFontLarge, 1.05f);
    for (int i=0;i<3;++i) for (int j=0;j<2;++j)
        p.fillCircle(x+108*s+j*6*s, y+18*s+i*5*s-5*s, 1.1f*s, kSub);
    FRect fr = {x+w-64*s, y+10*s, 24*s, 24*s}; pushHit(fr, H_TIMER_FULL, 0);
    drawIcon(p, 207, fr.x+12*s, fr.y+12*s, 13*s, hover_==H_TIMER_FULL ? kAccent : kSub);
    FRect cr = {x+w-34*s, y+10*s, 24*s, 24*s}; pushHit(cr, H_TIMER_CLOSE, 0);
    drawIcon(p, 201, cr.x+12*s, cr.y+12*s, 12*s, kSub);
    const char* mz[] = {"正计时","倒计时","时间"};
    const char* me[] = {"Stopwatch","Countdown","Clock"};
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s+i*82*s, y+40*s, 78*s, 28*s};
        pushHit(r, H_TIMER_MODE, i);
        bool on = timerMode_ == i;
        drawButton(p, r, T(mz[i],me[i]), on ? rgba(0x10,0x28,0x2a) : fg,
                   on ? kAccent : theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
    }
    if (timerMode_ == 1) {
        // Seewo-style vertical wheel picker: three columns (h / m / s), each
        // shows prev / selected / next; clicking the upper or lower row spins
        // that column. Wheel events over a column spin it too.
        const char* units[] = {"时","分","秒"};
        const char* ue[] = {"H","M","S"};
        int vals[3] = {spinH_, spinM_, spinS_};
        int cap[3] = {23, 59, 59};
        float px0 = x+16*s, py0 = y+78*s, cw = 76*s, ch = 132*s;
        for (int c = 0; c < 3; ++c) {
            float cx = px0 + c*(cw+4*s);
            p.fillRound(cx, py0, cw, ch, 10*s, theme(rgba(0x1c,0x20,0x27,255), rgba(0xee,0xf2,0xf9,255)));
            for (int row = 0; row < 3; ++row) {
                float ry = py0 + row*44*s;
                int v = (vals[c] + row - 1 + cap[c]+1) % (cap[c]+1);
                char num[16]; snprintf(num, sizeof(num), "%02d", v);
                if (row == 1) {
                    p.fillRound(cx+3*s, ry+2*s, cw-6*s, 40*s, 8*s, withA(kAccent, 46));
                    p.strokeRound(cx+3*s, ry+2*s, cw-6*s, 40*s, 8*s, 1.2f*s, kAccent);
                }
                float fs = row==1 ? 1.5f : .92f;
                uint32_t col = row==1 ? kAccent : kSub;
                float tw = p.textW(num, kFontLarge, fs);
                p.text(cx+(cw-tw)*.5f, centerY(ry, 44*s, kFontLarge, fs), num, col, kFontLarge, fs);
                if (row != 1) {
                    FRect hr = {cx, ry, cw, 44*s};
                    pushHit(hr, H_TIMER_SPIN, c*2 + (row==0 ? 0 : 1));
                    if (hover_==H_TIMER_SPIN && hoverVal_==c*2+(row==0?0:1))
                        p.glow(cx+cw*.5f, ry+22*s, 34*s, withA(kAccent, 30));
                }
            }
            float uw = p.textW(T(units[c],ue[c]), kFontSmall, .82f);
            p.text(cx+(cw-uw)*.5f, py0+ch+2*s, T(units[c],ue[c]), kSub, kFontSmall, .82f);
        }
        double left = timerValue();
        int iv = int(left);
        char rem[48]; snprintf(rem, sizeof(rem), "剩余 %02d:%02d:%02d", iv/3600, (iv/60)%60, iv%60);
        float rw = p.textW(rem, kFontSmall, .95f);
        p.text(x+(w-rw)*.5f, y+236*s, rem, left<=0 ? rgba(0xf5,0x76,0x7e) : fg, kFontSmall, .95f);
        FRect b1 = {x+16*s, y+260*s, 112*s, 32*s}, b2 = {x+140*s, y+260*s, 112*s, 32*s};
        pushHit(b1, H_TIMER_RUN, 0); pushHit(b2, H_TIMER_RESET, 0);
        drawButton(p, b1, timerRunning_ ? T("暂停","Pause") : T("开始","Start"), fg,
                   theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        drawButton(p, b2, T("重置","Reset"), fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        // Seewo-style presets and +/- minute adjustment.
        p.text(x+16*s, y+298*s, T("预设时间","Presets"), kSub, kFontSmall, .88f);
        static const int presets[] = {1, 3, 5, 10, 15, 30};
        float pw = (w-32*s-5*5*s)/6.f;
        for (int i = 0; i < 6; ++i) {
            FRect r = {x+16*s+i*(pw+5*s), y+318*s, pw, 28*s};
            pushHit(r, H_TIMER_PRESET, presets[i]);
            char lab[16]; snprintf(lab, sizeof(lab), "%d", presets[i]);
            bool on = int(timerDuration_/60 + .5) == presets[i] && int(timerDuration_) % 60 == 0;
            drawButton(p, r, lab, on ? rgba(0x10,0x28,0x2a) : fg,
                       on ? kAccent : theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        }
        // +/- keys straddle the current duration (step = 1 minute).
        FRect m = {x+16*s, y+352*s, 44*s, 30*s}, pl = {x+w-60*s, y+352*s, 44*s, 30*s};
        pushHit(m, H_TIMER_MINUS, 0); pushHit(pl, H_TIMER_PLUS, 0);
        drawButton(p, m, "-", fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        drawButton(p, pl, "+", fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        char d[32]; snprintf(d, sizeof(d), T("%d 分钟","%d min"), int(timerDuration_/60 + .5));
        p.text(inkTextX(x+60*s, w-120*s, d, kFontSmall, .9f),
               inkTextY(y+352*s, 30*s, d, kFontSmall, .9f), d, kSub, kFontSmall, .9f);
        FRect bf = {x+16*s, y+390*s, w-32*s, 32*s}; pushHit(bf, H_TIMER_FULL, 0);
        drawButton(p, bf, T("全屏","Fullscreen"), fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        return;
    }
    char big[48];
    if (timerMode_ == 2) {
        time_t now = time(nullptr); struct tm* lt = localtime(&now);
        snprintf(big, sizeof(big), "%02d:%02d:%02d", lt->tm_hour, lt->tm_min, lt->tm_sec);
    } else {
        int iv = int(timerValue());
        snprintf(big, sizeof(big), "%02d:%02d:%02d", iv/3600, (iv/60)%60, iv%60);
    }
    float bw = p.textW(big, kFontLarge, 1.45f);
    p.text(x + (w-bw)*.5f, y + 82*s, big,
           timerMode_==1 && timerValue()<=0 ? rgba(0xf5,0x76,0x7e) : kAccent, kFontLarge, 1.45f);
    if (timerMode_ == 2) {
        time_t now = time(nullptr); struct tm* lt = localtime(&now);
        char d[64]; snprintf(d, sizeof(d), "%04d-%02d-%02d", lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday);
        float dw = p.textW(d, kFontSmall, .95f);
        p.text(x+(w-dw)*.5f, y+126*s, d, kSub, kFontSmall, .95f);
        p.text(x+16*s, y+154*s, T("本机时间 · 可拖动标题栏","Local time · drag the title bar"), kSub, kFontSmall, .9f);
        FRect bf = {x+16*s, y+192*s, w-32*s, 34*s}; pushHit(bf, H_TIMER_FULL, 0);
        drawButton(p, bf, T("全屏显示","Fullscreen"), fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        return;
    }
    p.text(x+16*s, y+126*s,
           timerMode_==1 ? T("剩余时间","Remaining") : T("已用时间","Elapsed"), kSub, kFontSmall, .9f);
    FRect b1 = {x+16*s, y+152*s, 112*s, 32*s}, b2 = {x+140*s, y+152*s, 112*s, 32*s};
    pushHit(b1, H_TIMER_RUN, 0); pushHit(b2, H_TIMER_RESET, 0);
    drawButton(p, b1, timerRunning_ ? T("暂停","Pause") : T("开始","Start"), fg,
               theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
    drawButton(p, b2, T("重置","Reset"), fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
    FRect bf = {x+16*s, y+192*s, 112*s, 34*s}; pushHit(bf, H_TIMER_FULL, 0);
    drawButton(p, bf, T("全屏","Fullscreen"), fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
}

// ---------------- full UI frame ----------------
void App::drawUi() {
    Painter& p = out_;
    float s = uiScale_;
    drawToolOverlay(p);        // local full-screen tools live BELOW the chrome
    // laser trail (transient)
    for (size_t i = 0; i < laser_.size(); ++i) {
        float a = clampf(1.f - float(t_ - laser_[i].t) / 1.1f, 0.f, 1.f);
        if (a <= 0) continue;
        p.glow(laser_[i].x, laser_[i].y, 15*s, rgba(0xf5,0x50,0x55,uint8_t(60*a)));
        p.fillCircle(laser_[i].x, laser_[i].y, 3.4f*s, rgba(0xff,0x66,0x66,uint8_t(230*a)));
    }
    if (drawing_) drawStroke(p, cur_, true);       // live ink prediction preview
    // The floating toolbar stays visible even while the (separate) Settings
    // window is open -- no overlay chrome is hidden by a modal flag.
    if (activeTool_ != TK_CAMERA) {
    drawSelection(p);
    drawToolbar(p);
    drawAreaRect(p);
    if (selectRect_) {
        float x0=std::min(selX0_,selX1_), y0=std::min(selY0_,selY1_);
        float w=std::fabs(selX1_-selX0_), h=std::fabs(selY1_-selY0_);
        if (w>2 && h>2) { p.fillRound(x0,y0,w,h,4*s,withA(kAccent,26));
                          p.strokeRound(x0,y0,w,h,4*s,1.4f*s,withA(kAccent,210)); }
    }
    drawPopover(p);          // popover above the bar, topmost hit priority
    float pageAlpha = springHint_.x;
    drawPageCtl(p, pageAlpha);
    if (help_) drawHelp(p);
    drawTimer(p);
    drawToolbox(p);
    drawToolCard(p);
    drawEraserCursor(p);
    drawTimerFull(p);  // fullscreen overlay on top of everything
    }
    drawFuncPanel(p);                  // Seewo-style bubble keyboard (topmost)
    drawMore(p, springMore_.x);        // More menu wins over tool-card hits
    // toast
    if (!toast_.empty() && t_ < toastUntil_) {
        float a = clampf(float(toastUntil_ - t_)/.5f, 0.f, 1.f);
        float tw = p.textW(toast_.c_str(), kFontLarge) + 36*s;
        float tx = clampf(toolbarX_ + (toolbarW_ - tw)*.5f, 6.f*s, std::max(6.f*s, W_-tw-6.f*s));
        float ty = (more_ || popover_) ? 76*s : toolbarY_ - 52*s;
        p.fillRound(tx, ty, tw, 38*s, 10*s, rgba(0x21,0x24,0x2b,uint8_t(235*a)));
        p.text(tx+18*s, centerY(ty, 38*s, kFontLarge, .95f), toast_.c_str(), rgba(0xf2,0xf6,0xfb,uint8_t(255*a)), kFontLarge, .95f);
    }
    // dynamic pointer light on the toolbar (interaction-following lighting)
    if ((hover_ >= H_TOOL && hover_ < H_TOOL+T_COUNT) || hover_ == H_PALETTE_TOGGLE ||
        hover_ == H_PEN_BTN || hover_ == H_ERASE_BTN || hover_ == H_COLLAPSE || hover_ == H_EXPAND)
        p.glow(mx_, my_, 42*s, withA(kAccent, 14));
}

} // namespace ft
