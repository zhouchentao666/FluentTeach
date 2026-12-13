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

static const uint32_t kPalette[] = {
    rgba(0x4c,0xd9,0xc8), rgba(0x5b,0x9c,0xff), rgba(0xf5,0x76,0x7e),
    rgba(0xff,0xc7,0x4d), rgba(0xb9,0x8c,0xff), rgba(0x28,0x2c,0x34), rgba(0xff,0xff,0xff)
};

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
    p.text(r.x + (r.w - p.textW(label)) * .5f, centerY(r.y, r.h, kFontSmall, 1.f), label, fg);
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
void App::drawTopBar(Painter& p) {
    if (mode_ != M_BOARD && mode_ != M_SLIDES) return;
    float s = uiScale_;
    float w = 168*s, h = 38*s, x = 18*s, y = 16*s;
    uint8_t a = 235;
    p.fillRound(x+2, y+4, w, h, 12*s, rgba(0,0,0,60));
    p.fillRound(x, y, w, h, 12*s, rgba(0x21,0x24,0x2b,a));
    p.strokeRound(x, y, w, h, 12*s, 1.f, rgba(0x4a,0x51,0x5e,a));
    pushHit({x, y, w, h}, H_BACK_FLOAT, 0);
    if (hover_ == H_BACK_FLOAT) p.glow(x+20*s, y+h*.5f, 30*s, withA(kAccent, 30));
    p.text(x+12*s, y+8*s, "‹", kAccent, kFontLarge, 1.15f);
    p.fillRound(x+38*s, y+9*s, 20*s, 20*s, 6*s, kAccent);
    p.line(x+43*s, y+25*s, x+51*s, y+15*s, 2.f*s, rgba(0x12,0x2a,0x2c));
    const char* lab = T("返回悬浮", "Back to float");
    p.text(x+66*s, centerY(y, h, kFontLarge, .85f), lab, theme(kWhite, rgba(0x1e,0x26,0x32)), kFontLarge, .85f);
}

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
        FRect r = {x+14*s+i*step, y+34*s, cw, 34*s};
        pushHit(r, H_PEN_TYPE, pens[i]);
        bool on = tool_ == pens[i] || (pens[i]==T_SHAPE && tool_==T_SHAPE);
        if (on) p.fillRound(r.x, r.y, r.w, r.h, 8*s, withA(kAccent, 60));
        else if (hover_ == H_PEN_TYPE && hoverVal_ == pens[i]) p.fillRound(r.x, r.y, r.w, r.h, 8*s, kBarHi);
        drawIcon(p, pens[i], r.x+r.w*.5f, r.y+15*s, 17*s, on ? kAccent : rgba(0xc8,0xd1,0xde));
    }
    // thickness
    p.text(x+14*s, y+78*s, T("粗细","Size"), kSub);
    drawSlider(p, x+14*s, y+102*s, 198*s, (width_ - 1.f)/11.f, H_WIDTH, "");
    // colours
    p.text(x+14*s, y+126*s, T("颜色","Color"), kSub);
    for (int i = 0; i < 7; ++i) {
        float cx = x+26*s+i*30*s, cy = y+164*s;
        FRect r = {cx-13*s, cy-13*s, 26*s, 26*s}; pushHit(r, H_COLOR, i);
        if (color_ == kPalette[i]) { p.fillRound(r.x,r.y,r.w,r.h,13*s,withA(kPalette[i],60)); p.strokeRound(r.x,r.y,r.w,r.h,13*s,1.6f*s,kPalette[i]); }
        else if (hover_ == H_COLOR && hoverVal_ == i) p.glow(cx,cy,20*s,withA(kPalette[i],70));
        p.fillCircle(cx,cy,9*s,kPalette[i]);
        if (i == 5 || i == 6) p.strokeCircle(cx,cy,9*s,1.f,withA(kSub,180));
    }
    // shapes
    p.text(x+14*s, y+190*s, T("形状","Shapes"), kSub);
    const int shapes[] = {S_LINE, S_RECT, S_ELLIPSE, S_ARROW, S_SMART};
    for (int i = 0; i < 5; ++i) {
        FRect r = {x+14*s+i*42*s, y+212*s, 36*s, 26*s}; pushHit(r, H_SHAPE, shapes[i]);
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
    p.text(x+14*s, y+246*s, T("画布","Canvas"), kSub);
    const char* bz[] = {"点","格","纯"}; const char* be[] = {"·","#","□"};
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s+i*48*s, y+268*s, 42*s, 26*s}; pushHit(r, H_BG, i);
        if (bgStyle_==i) p.fillRound(r.x,r.y,r.w,r.h,6*s,withA(kAccent,60));
        p.text(r.x+(r.w-p.textW(T(bz[i],be[i])))*.5f, centerY(r.y,r.h,kFontSmall,1.f), T(bz[i],be[i]), bgStyle_==i?kAccent:kSub);
    }
}
void App::drawEraserPanel(Painter& p, float x, float y) {
    float s = uiScale_;
    p.text(x+14*s, y+12*s, T("擦除方式","Eraser mode"), kSub);
    const char* mz[] = {"区域擦除","笔画橡皮擦"};
    const char* me[] = {"Area erase","Stroke eraser"};
    for (int i = 0; i < 2; ++i) {
        FRect r = {x+14*s, y+34*s+i*36*s, 198*s, 30*s}; pushHit(r, H_ERASE_MODE, i);
        bool on = eraseMode_==i;
        p.fillRound(r.x,r.y,r.w,r.h,8*s,on?withA(kAccent,60):theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)));
        if (on) p.strokeRound(r.x,r.y,r.w,r.h,8*s,1.2f*s,kAccent);
        drawButton(p, {r.x,r.y,r.w,r.h}, T(mz[i],me[i]), on?kAccent:theme(kWhite,rgba(0x1e,0x26,0x32)), rgba(0,0,0,0), false);
        if (hover_==H_ERASE_MODE && hoverVal_==i) p.glow(r.x+r.w*.5f,r.y+r.h*.5f,40*s,withA(kAccent,22));
    }
    p.text(x+14*s, y+116*s, T("橡皮大小","Eraser size"), kSub);
    const char* sz[] = {"小","中","大"}; const char* se[] = {"S","M","L"};
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+14*s+i*68*s, y+138*s, 62*s, 30*s}; pushHit(r, H_ERASE_SIZE, i);
        bool on = eraseSize_==i;
        drawButton(p, r, T(sz[i],se[i]), on?rgba(0x10,0x28,0x2a):theme(kWhite,rgba(0x1e,0x26,0x32)),
                   on?kAccent:theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        if (on) p.strokeRound(r.x,r.y,r.w,r.h,8.f,1.2f*s,kAccent);
    }
    FRect rc = {x+14*s, y+184*s, 198*s, 34*s};
    pushHit(rc, H_CLEAR_ALL, 0);
    p.fillRound(rc.x,rc.y,rc.w,rc.h,8*s,withA(rgba(0xf5,0x76,0x7e), hover_==H_CLEAR_ALL?70:38));
    p.strokeRound(rc.x,rc.y,rc.w,rc.h,8*s,1.f,withA(rgba(0xf5,0x76,0x7e),180));
    p.text(rc.x+(rc.w-p.textW(T("全部清除","Clear all")))*.5f, centerY(rc.y,rc.h,kFontSmall,1.f),
           T("全部清除","Clear all"), rgba(0xff,0xd9,0xdc));
}
void App::drawPopover(Painter& p) {
    if (popover_ == 0 || collapsed_ || clickThrough_) return;
    float s = uiScale_;
    float w = 226*s, h = popover_==1 ? 306*s : 230*s;
    float x = clampf(toolbarX_ + toolbarW_*.5f - w*.5f, 8*s, std::max(8*s, W_-w-8*s));
    float y = toolbarY_ - h - 12*s;
    if (y < 8*s) y = toolbarY_ + toolbarH_ + 12*s;
    y = clampf(y, 8*s, std::max(8*s, H_-h-8*s));
    uint32_t panel = theme(rgba(0x26,0x29,0x31,246), rgba(0x2b,0x30,0x3a,238));
    panelChrome(p, x, y, w, h, s, panel, theme(rgba(0x45,0x4c,0x58),rgba(0x50,0x58,0x66)));
    if (popover_==1) drawPenPanel(p,x,y); else drawEraserPanel(p,x,y);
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
                  (id == H_TOOL+T_SELECT && tool_ == T_SELECT) ||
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
    float w = 194*s, h = 62*s, x = W_ - w - 22*s, y = H_ - h - 96*s;
    uint8_t a = uint8_t(245*alpha);
    p.fillRound(x, y, w, h, 15*s, rgba(0x21,0x24,0x2b,a));
    p.strokeRound(x, y, w, h, 15*s, 1.f, rgba(0x4a,0x51,0x5e,a));
    FRect r1 = {x+6*s, y+8*s, 42*s, 46*s}, r2 = {x+w-48*s, y+8*s, 42*s, 46*s};
    FRect ra = {x+w-48*s, y-34*s, 42*s, 28*s};
    // "End slideshow" sits right next to the page-turn keys (not in More).
    FRect re = {x-96*s, y+8*s, 88*s, 46*s};
    pushHit(r1, H_PREV, 0); pushHit(r2, H_NEXT, 0); pushHit(ra, H_PAGEADD, 0);
    if (alpha > .35f) pushHit(re, H_PPT_EXIT, 0);
    if (hover_ == H_PREV || hover_ == H_NEXT || hover_ == H_PAGEADD || hover_ == H_PPT_EXIT)
        p.glow(mx_, my_, 30*s, withA(kAccent, uint8_t(26*alpha)));
    p.fillRound(re.x, re.y, re.w, re.h, 12*s, rgba(0x21,0x24,0x2b,a));
    p.strokeRound(re.x, re.y, re.w, re.h, 12*s, 1.f, rgba(0x4a,0x51,0x5e,a));
    if (hover_ == H_PPT_EXIT) p.fillRound(re.x+2*s, re.y+2*s, re.w-4*s, re.h-4*s, 10*s, withA(kAccent, 40));
    drawIcon(p, 209, re.x+22*s, re.y+16*s, 19*s, rgba(0xf2,0xf6,0xfb,a));
    {
        const char* el = T("退出放映", "End show");
        float ew = p.textW(el, kFontSmall, .82f);
        float ix0=0, iy0=0, ix1=ew, iy1=0;
        textInkBox(el, std::max(8, int(std::lround(kFontSmall.px*.82f))), &ix0, &iy0, &ix1, &iy1);
        p.text(re.x + (re.w - (ix0+ix1))*.5f - ix0, re.y + 33*s - (iy0+iy1)*.5f,
               el, rgba(0xf2,0xf6,0xfb,a), kFontSmall, .82f);
    }
    p.text(r1.x + 15*s, centerY(r1.y, r1.h, kFontLarge, 1.3f), "‹", rgba(0xff,0xff,0xff,a), kFontLarge, 1.3f);
    p.text(r2.x + 15*s, centerY(r2.y, r2.h, kFontLarge, 1.3f), "›", rgba(0xff,0xff,0xff,a), kFontLarge, 1.3f);
    char num[32]; snprintf(num, sizeof(num), "%d / %d", page_+1, pageCount_);
    p.text(x + 64*s, centerY(y+8*s, 26*s, kFontLarge, .95f), num, rgba(0xf2,0xf6,0xfb,a), kFontLarge, .95f);
    p.text(x + 68*s, centerY(y+34*s, 22*s, kFontSmall, 1.f), T("上一页 / 下一页","Prev / Next"), rgba(0x9e,0xa9,0xb9,a));
    p.fillRound(ra.x, ra.y, ra.w, ra.h, 8*s, rgba(0x21,0x24,0x2b,a));
    p.text(ra.x + 14*s, ra.y + 4*s, "+", rgba(0xf2,0xf6,0xfb,a), kFontLarge, 1.05f);
}

// ---------------- more menu ----------------
void App::drawMore(Painter& p, float slide) {
    if (slide <= .01f || collapsed_) return;
    float s = uiScale_;
    float w = 210*s, h = 320*s;
    float x = clampf(toolbarX_ + toolbarW_ - w, 8*s, std::max(8*s, W_-w-8*s));
    float y = toolbarY_ - h - 12*s;
    if (y < 8*s) y = toolbarY_ + toolbarH_ + 12*s;
    p.fillRound(x, y, w, h, 14*s, theme(rgba(0x2a,0x2e,0x36,250),rgba(0xf8,0xfa,0xfe,250)));
    uint32_t fg = theme(kWhite, rgba(0x1e,0x26,0x32));
    p.text(x+16*s, y+12*s, T("更多操作","More"), kSub);
    struct Item { int id; const char* zh; const char* en; int icon; };
    Item items[] = {{H_EXPORT,T("导出 PNG","Export PNG"),T("Export PNG","Export PNG"),203},
                    {H_SAVE,T("保存墨迹","Save ink"),T("Save ink","Save ink"),204},
                    {H_OPEN,T("打开墨迹","Open ink"),T("Open ink","Open ink"),205},
                    {H_TOOL+T_FREEZE,T("冻结屏幕","Freeze screen"),T("Freeze screen","Freeze screen"),T_FREEZE},
                    {H_SETTINGS,T("设置","Settings"),T("Settings","Settings"),T_SETTINGS},
                    {H_HELP,T("快捷键","Shortcuts"),T("Shortcuts","Shortcuts"),200},
                    {H_TIMER_OPEN,T("计时器","Timer"),T("Timer","Timer"),208},
                    {H_QUIT,T("退出软件","Quit FluentTeach"),T("Quit","Quit"),201}};
    for (int i = 0; i < 8; ++i) {
        FRect r = {x+8*s, y+36*s+i*33*s, w-16*s, 30*s}; pushHit(r, items[i].id, 0);
        if (hover_ == items[i].id) p.fillRound(r.x, r.y, r.w, r.h, 7*s, theme(rgba(0x3c,0x43,0x4f),rgba(0xe2,0xe9,0xf3)));
        drawIcon(p, items[i].icon, x+26*s, y+51*s+i*33*s, 17*s, kAccent);
        p.text(x+44*s, centerY(r.y, r.h, kFontLarge, .82f), T(items[i].zh, items[i].en), fg, kFontLarge, .82f);
    }
}

// ---------------- settings (Fluent 2 cards) ----------------
void App::drawSettings(Painter& p, float slide) {
    if (slide <= .01f) return;
    // Rendered into a REAL OS window's framebuffer: coordinates are relative to
    // its client area, no screen dimming and no fake shadow / fake title bar.
    const float VW = float(p.w()), VH = float(p.h());
    float s = std::min(uiScale_, VW / 342.f);
    float w = 330*s, h = std::max(560.f*s, VH - 12.f*s);
    float x = (VW - w)*.5f, y = (VH - h)*.5f;
    settingsX_ = 0; settingsY_ = 0;
    uint32_t card = dark_ ? rgba(0x21,0x24,0x2b,246) : rgba(0xfc,0xfd,0xff,246);
    uint32_t fg = theme(kWhite, rgba(0x1e,0x26,0x32));
    p.fillRound(x, y, w, h, 16*s, card);
    p.strokeRound(x, y, w, h, 16*s, 1.f, theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
    p.text(x+20*s, y+16*s, T("设置","Settings"), fg, kFontLarge, 1.25f);
    FRect cr = {x+w-38*s, y+12*s, 28*s, 28*s}; pushHit(cr, H_CLOSE_PANEL, 0);
    drawIcon(p, 201, cr.x+14*s, cr.y+14*s, 15*s, kSub);
    float cy = y + 54*s;
    auto group = [&](const char* zh, const char* en) {
        p.text(x+20*s, centerY(cy, 20*s, kFontSmall, 1.f), T(zh,en), kAccent); cy += 24*s;
        p.fillRect(int(x+18*s), int(cy-6*s), int(w-36*s), 1, theme(rgba(0x3a,0x40,0x4a),rgba(0xe2,0xe8,0xf1)));
        cy += 8*s;
    };
    auto row = [&](const char* zh, const char* en, float yy) { p.text(x+22*s, centerY(yy, 26*s, kFontLarge, .84f), T(zh,en), fg, kFontLarge, .84f); };
    group("外观", "Appearance");
    row("深色主题", "Dark theme", cy); drawToggle(p, x+w-66*s, cy-2*s, dark_, H_TOGGLE_THEME); cy += 34*s;
    row("工具栏停靠", "Toolbar dock", cy); cy += 30*s;
    const char* dz[] = {"居中","贴底","左侧"}; const char* de[] = {"Float","Bar","Left"};
    for (int i = 0; i < 3; ++i) {
        FRect r = {x+20*s+i*96*s, cy, 88*s, 28*s}; pushHit(r, H_DOCK, i);
        drawButton(p, r, T(dz[i],de[i]), dock_==i ? rgba(0x10,0x28,0x2a) : fg, dock_==i ? kAccent : theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), dock_==i);
        cy = cy;
    }
    cy += 36*s;
    row("主题色", "Theme color", cy); cy += 34*s;
    for (int i = 0; i < 6; ++i) {
        FRect r = {x+22*s+i*46*s, cy, 38*s, 26*s}; pushHit(r, H_ACCENT, i);
        p.fillRound(r.x, r.y, r.w, r.h, 7*s, kAccentChoices[i]);
        if (g_accent == kAccentChoices[i]) p.strokeRound(r.x-2*s, r.y-2*s, r.w+4*s, r.h+4*s, 9*s, 2*s, theme(kWhite, rgba(0x1e,0x26,0x32)));
        else if (hover_==H_ACCENT && hoverVal_==i) p.glow(r.x+r.w*.5f, r.y+r.h*.5f, 26*s, withA(kAccentChoices[i],60));
    }
    cy += 44*s;
    drawSlider(p, x+22*s, cy+14*s, w-44*s, (uiScale_-.8f)/.6f, H_SCALE, T("无级缩放","Stepless scaling")); cy += 46*s;
    drawSlider(p, x+22*s, cy+14*s, w-44*s, (opacity_-.5f)/.5f, H_OPACITY, T("工具栏透明度","Toolbar opacity")); cy += 40*s;
    group("书写", "Writing");
    struct Tg { const char* zh,*en; bool* v; int id; };
    Tg tgs[] = {{"智能绘图","Smart drawing",&smartDraw_,H_TOGGLE_SMART},
                {"手掌橡皮","Palm eraser",&palmErase_,H_TOGGLE_PALM},
                {"笔速橡皮","Pen-speed eraser",&penSpeedErase_,H_TOGGLE_PSPEED},
                {"压感支持","Pressure support",&pressure_,H_TOGGLE_PRESSURE}};
    for (auto& tg : tgs) { row(tg.zh,tg.en,cy); drawToggle(p, x+w-66*s, cy-2*s, *tg.v, tg.id); cy += 30*s; }
    group("语言", "Language");
    p.text(x+22*s, cy, T("界面语言（20 种）","Interface language (20)"), kSub); cy += 22*s;
    for (int i = 0; i < 20; ++i) {
        int col = i%2, rowi = i/2;
        if (rowi > 3) break;  // compact view, top 8
        FRect r = {x+20*s+col*146*s, cy+rowi*25*s, 140*s, 23*s}; pushHit(r, H_LANG, i);
        bool on = (g_lang == LANG_ZH && i==0) || (g_lang == LANG_EN && i==3);
        if (on) p.fillRound(r.x, r.y, r.w, r.h, 6*s, withA(kAccent, 55));
        else if (hover_==H_LANG && hoverVal_==i) p.fillRound(r.x, r.y, r.w, r.h, 6*s, theme(rgba(0x3c,0x43,0x4f),rgba(0xe2,0xe9,0xf3)));
        p.text(r.x+6*s, centerY(r.y, r.h, kFontSmall, .82f), langName(i), on ? kAccent : kSub, kFontSmall, .82f);
    }
    cy += 4*25*s + 6*s;
    group("关于", "About");
    p.text(x+22*s, cy, "FluentTeach 1.0  ·  Fluid ink", kSub, kFontSmall, .95f); cy += 18*s;
    p.text(x+22*s, cy, T("原生 C++ · 无运行时依赖","Native C++ · No runtime"), kSub, kFontSmall, .9f); cy += 18*s;
    p.text(x+22*s, cy, T("内存 < 30 MB · 安装体积 < 50 MB","RAM < 30 MB · Size < 50 MB"), kSub, kFontSmall, .9f);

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
    float w = 272*s, h = (timerMode_==1 ? 344.f : 250.f)*s;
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
        FRect bf = {x+16*s, y+300*s, w-32*s, 34*s}; pushHit(bf, H_TIMER_FULL, 0);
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
    if (timerMode_ == 1) {
        FRect m = {x+140*s, y+192*s, 30*s, 34*s}, pl = {x+222*s, y+192*s, 30*s, 34*s};
        pushHit(m, H_TIMER_MINUS, 0); pushHit(pl, H_TIMER_PLUS, 0);
        drawButton(p, m, "-", fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        drawButton(p, pl, "+", fg, theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)), false);
        char d[32]; snprintf(d, sizeof(d), "%dm", int(timerDuration_/60));
        float dw2 = p.textW(d, kFontSmall, .9f);
        p.text(x+185*s-dw2*.5f, y+202*s, d, kSub, kFontSmall, .9f);
    }
}

// ---------------- full UI frame ----------------
void App::drawUi() {
    Painter& p = out_;
    float s = uiScale_;
    // laser trail (transient)
    for (size_t i = 0; i < laser_.size(); ++i) {
        float a = clampf(1.f - float(t_ - laser_[i].t) / 1.1f, 0.f, 1.f);
        if (a <= 0) continue;
        p.glow(laser_[i].x, laser_[i].y, 15*s, rgba(0xf5,0x50,0x55,uint8_t(60*a)));
        p.fillCircle(laser_[i].x, laser_[i].y, 3.4f*s, rgba(0xff,0x66,0x66,uint8_t(230*a)));
    }
    if (drawing_) drawStroke(p, cur_, true);       // live ink prediction preview
    if (!settings_) {           // native Settings window owns the screen; no overlay chrome
        drawTopBar(p);
        drawToolbar(p);
        drawAreaRect(p);
        drawPopover(p);          // popover above the bar, topmost hit priority
        float pageAlpha = springHint_.x;
        drawPageCtl(p, pageAlpha);
        drawMore(p, springMore_.x);
        if (help_) drawHelp(p);
        drawTimer(p);
        drawTimerFull(p);  // fullscreen overlay on top of everything
    }
    // toast
    if (!toast_.empty() && t_ < toastUntil_) {
        float a = clampf(float(toastUntil_ - t_)/.5f, 0.f, 1.f);
        float tw = p.textW(toast_.c_str(), kFontLarge) + 36*s;
        float tx = toolbarX_ + (toolbarW_ - tw)*.5f;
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
