#include "ft_core.h"
#include "font_atlas.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <map>

namespace ft {

Lang g_lang = LANG_ZH;
uint32_t g_accent = rgba(0x4c, 0xd9, 0xc8);
const char* T(const char* zh, const char* en) { return g_lang == LANG_ZH ? zh : en; }

static const char* kLangNames[] = {
    "简体中文", "繁體中文（台灣）", "繁體中文（香港）", "English (US)", "English (UK)",
    "日本語", "한국어", "Deutsch", "Français", "Español (ES)", "Español (MX)",
    "Italiano", "Português (BR)", "Русский", "Українська", "Polski",
    "Română", "Türkçe", "Bahasa Indonesia", "Tiếng Việt"
};
const char* langName(int i) { return kLangNames[i % 20]; }

const Glyph* Font::find(uint32_t cp) const {
    // linear scan: atlas is tiny (<300 glyphs), keeps binary small
    for (int i = 0; i < count; ++i) if (glyphs[i].cp == cp) return &glyphs[i];
    return nullptr;
}
int Font::width(const char* s) const {
    int w = 0; const unsigned char* p = (const unsigned char*)s;
    while (*p) {
        uint32_t cp = *p++;
        if (cp >= 0xf0) { cp = (cp & 7) << 18; if (*p) cp |= (*p++ & 63) << 12; if (*p) cp |= (*p++ & 63) << 6; if (*p) cp |= (*p++ & 63); }
        else if (cp >= 0xe0) { cp = (cp & 15) << 12; if (*p) cp |= (*p++ & 63) << 6; if (*p) cp |= (*p++ & 63); }
        else if (cp >= 0xc0) { cp = (cp & 31) << 6; if (*p) cp |= (*p++ & 63); }
        const Glyph* g = find(cp); w += g ? g->adv : px / 2;
    }
    return w;
}

// ---------------- painter ----------------
void Painter::blend(int x, int y, uint32_t c, uint8_t a) {
    if (clipOn_ && (x < cx_ || y < cy_ || x >= cx_ + cw_ || y >= cy_ + ch_)) return;
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    uint32_t sa = uint32_t(A(c)) * a / 255;
    if (!sa) return;
    uint32_t& d = p_[y * w_ + x];
    uint32_t da = A(d);
    if (maxBlend_) {
        if (sa >= 255) { d = c; return; }          // opaque ink covers cleanly
        if (da >= 255) {                           // translucent ink over opaque background
            uint32_t inv = 255 - sa;
            d = rgba(uint8_t((R(c)*sa + R(d)*inv)/255), uint8_t((G(c)*sa + G(d)*inv)/255),
                     uint8_t((B(c)*sa + B(d)*inv)/255), 255);
            return;
        }
        if (sa <= da) return;                      // no self-darkening inside one stroke
        d = (c & 0x00ffffff) | (sa << 24);
        return;
    }
    uint32_t oa = sa + da * (255 - sa) / 255;
    if (!oa) { d = 0; return; }
    uint32_t inv = da * (255 - sa) / 255;
    uint32_t r = (R(c) * sa + R(d) * inv) / oa;
    uint32_t g = (G(c) * sa + G(d) * inv) / oa;
    uint32_t b = (B(c) * sa + B(d) * inv) / oa;
    d = rgba(uint8_t(r), uint8_t(g), uint8_t(b), uint8_t(oa));
}

void Painter::clear(uint32_t c) {
    uint32_t n = uint32_t(w_) * h_;
    for (uint32_t i = 0; i < n; ++i) p_[i] = c;
    maxBlend_ = false;
}
void Painter::blit(const uint32_t* src) { memcpy(p_, src, size_t(w_) * h_ * 4); maxBlend_ = false; }
void Painter::fillRect(int x, int y, int w, int h, uint32_t c) {
    int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(w_, x + w), y1 = std::min(h_, y + h);
    if (clipOn_) {
        x0 = std::max(x0, cx_); y0 = std::max(y0, cy_);
        x1 = std::min(x1, cx_ + cw_); y1 = std::min(y1, cy_ + ch_);
    }
    if (A(c) == 255 && !maxBlend_) {
        for (int yy = y0; yy < y1; ++yy) { uint32_t* row = p_ + yy * w_; for (int xx = x0; xx < x1; ++xx) row[xx] = c; }
    } else {
        for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) blend(xx, yy, c, 255);
    }
}
// rounded-box signed distance
static inline float sdfRound(float px, float py, float x, float y, float w, float h, float rad) {
    float qx = std::fabs(px - (x + w * .5f)) - (w * .5f - rad);
    float qy = std::fabs(py - (y + h * .5f)) - (h * .5f - rad);
    return std::sqrt(std::max(qx, 0.f) * std::max(qx, 0.f) + std::max(qy, 0.f) * std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - rad;
}
void Painter::fillRound(float x, float y, float w, float h, float rad, uint32_t c) {
    rad = std::min(rad, std::min(w, h) * .5f);
    int x0 = std::max(0, int(x)), y0 = std::max(0, int(y));
    int x1 = std::min(w_, int(x + w + 1)), y1 = std::min(h_, int(y + h + 1));
    for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
        float a = clampf(.5f - sdfRound(xx + .5f, yy + .5f, x, y, w, h, rad), 0.f, 1.f);
        if (a > 0) blend(xx, yy, c, uint8_t(a * 255));
    }
}
void Painter::strokeRound(float x, float y, float w, float h, float rad, float thick, uint32_t c) {
    int x0 = std::max(0, int(x)), y0 = std::max(0, int(y));
    int x1 = std::min(w_, int(x + w + 1)), y1 = std::min(h_, int(y + h + 1));
    for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
        float d = std::fabs(sdfRound(xx + .5f, yy + .5f, x, y, w, h, rad)) - thick * .5f;
        float a = clampf(.5f - d, 0.f, 1.f);
        if (a > 0) blend(xx, yy, c, uint8_t(a * 255));
    }
}
void Painter::fillCircle(float cx, float cy, float r, uint32_t c) {
    int x0 = std::max(0, int(cx - r - 1)), y0 = std::max(0, int(cy - r - 1));
    int x1 = std::min(w_, int(cx + r + 2)), y1 = std::min(h_, int(cy + r + 2));
    for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
        float d = std::sqrt((xx + .5f - cx) * (xx + .5f - cx) + (yy + .5f - cy) * (yy + .5f - cy)) - r;
        float a = clampf(.5f - d, 0.f, 1.f);
        if (a > 0) blend(xx, yy, c, uint8_t(a * 255));
    }
}
void Painter::strokeCircle(float cx, float cy, float r, float thick, uint32_t c) {
    int rr = int(r + thick + 2);
    int x0 = std::max(0, int(cx - rr)), y0 = std::max(0, int(cy - rr));
    int x1 = std::min(w_, int(cx + rr)), y1 = std::min(h_, int(cy + rr));
    for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
        float d = std::fabs(std::sqrt((xx + .5f - cx) * (xx + .5f - cx) + (yy + .5f - cy) * (yy + .5f - cy)) - r) - thick * .5f;
        float a = clampf(.5f - d, 0.f, 1.f);
        if (a > 0) blend(xx, yy, c, uint8_t(a * 255));
    }
}
void Painter::glow(float cx, float cy, float r, uint32_t c) {
    int x0 = std::max(0, int(cx - r)), y0 = std::max(0, int(cy - r));
    int x1 = std::min(w_, int(cx + r)), y1 = std::min(h_, int(cy + r));
    for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
        float d = std::sqrt((xx - cx) * (xx - cx) + (yy - cy) * (yy - cy)) / r;
        if (d >= 1.f) continue;
        blend(xx, yy, c, uint8_t((1.f - d) * (1.f - d) * A(c)));
    }
}
void Painter::line(float x0, float y0, float x1, float y1, float width, uint32_t c, bool roundCap) {
    // Analytic capsule signed distance: ONE coverage value per pixel.
    // The old implementation stamped overlapping fillCircle() calls along the
    // segment; dozens of partial-alpha blends accumulated into fuzzy, swollen
    // icon strokes and heavy end caps. This is sharp at any width/scale.
    float dx = x1 - x0, dy = y1 - y0;
    float len2 = dx * dx + dy * dy, len = std::sqrt(len2);
    float r = std::max(.35f, width * .5f);
    int x0i = std::max(0, int(std::min(x0, x1) - r - 1)), y0i = std::max(0, int(std::min(y0, y1) - r - 1));
    int x1i = std::min(w_, int(std::max(x0, x1) + r + 2)), y1i = std::min(h_, int(std::max(y0, y1) + r + 2));
    for (int yy = y0i; yy < y1i; ++yy) for (int xx = x0i; xx < x1i; ++xx) {
        float px = xx + .5f, py = yy + .5f;
        float ax = len > .0001f ? ((px - x0) * dx + (py - y0) * dy) / len : 0.f;
        float t = len2 > .0001f ? clampf(((px - x0) * dx + (py - y0) * dy) / len2, 0.f, 1.f) : 0.f;
        if (!roundCap && (ax < 0.f || ax > len)) continue;   // butt cap
        float ex = px - (x0 + dx * t), ey = py - (y0 + dy * t);
        float d = std::sqrt(ex * ex + ey * ey) - r;
        float a = clampf(.5f - d, 0.f, 1.f);
        if (a > 0) blend(xx, yy, c, uint8_t(a * 255));
    }
}
void Painter::lineAA(float x0, float y0, float x1, float y1, uint32_t c) {
    line(x0, y0, x1, y1, 1.f, c);
}
void Painter::gradientV(int x, int y, int w, int h, uint32_t top, uint32_t bottom) {
    for (int i = 0; i < h; ++i) fillRect(x, y + i, w, 1, mix(top, bottom, h > 1 ? float(i) / (h - 1) : 0.f));
}
void Painter::checker(int x, int y, int w, int h, uint32_t c, float alpha) {
    fillRect(x, y, w, h, withA(c, uint8_t(A(c) * alpha)));
}
void Painter::dots(int x, int y, int w, int h, int step, uint32_t c) {
    for (int yy = y + step / 2; yy < y + h; yy += step)
        for (int xx = x + step / 2; xx < x + w; xx += step) fillRect(xx, yy, 2, 2, c);
}
void Painter::grid(int x, int y, int w, int h, int step, uint32_t c) {
    for (int xx = x; xx < x + w; xx += step) fillRect(xx, y, 1, h, c);
    for (int yy = y; yy < y + h; yy += step) fillRect(x, yy, w, 1, c);
}
const Atlas* pickAtlas(int px) {
    const Atlas* best = kAtlases;
    int bd = 1 << 30;
    for (int i = 0; i < kAtlasCount; ++i) {
        int d = std::abs(kAtlases[i].px - px);
        if (d < bd) { bd = d; best = kAtlases + i; }
    }
    return best;
}

// Whole-line rasterization by the SYSTEM font at the exact requested size.
// Windows implements winSysTextMask() with GDI (installed UI font, grayscale AA);
// other platforms compose the string 1:1 from the native system-font atlas.
// Results are cached by (size, string): UI strings are fixed, so the system
// rasterizer runs once per string, never per frame.
struct TextMask { int w = 0, h = 0; float ix0=0, iy0=0, ix1=0, iy1=0; std::vector<uint8_t> a; };
static std::map<int, std::map<std::string, TextMask>>& maskCache() {
    static std::map<int, std::map<std::string, TextMask>> c;
    return c;
}
#ifdef _WIN32
bool winSysTextMask(const char* utf8, int px, int* w, int* h, std::vector<uint8_t>* a);
#endif
static const TextMask& sysText(const char* s, int px) {
    auto& outer = maskCache();
    auto& inner = outer[px];
    auto it = inner.find(s);
    if (it != inner.end()) return it->second;
    TextMask m;
#ifdef _WIN32
    if (!winSysTextMask(s, px, &m.w, &m.h, &m.a)) m.a.clear();
    if (m.a.empty()) {
#endif
        const Atlas* at = pickAtlas(px);
        const unsigned char* p = (const unsigned char*)s;
        int width = 0;
        // First pass: width (same advance table used for layout).
        {
            const unsigned char* q = p;
            while (*q) {
                uint32_t cp = *q++;
                if (cp >= 0xf0) { cp = (cp & 7) << 18; if (*q) cp |= (*q++ & 63) << 12; if (*q) cp |= (*q++ & 63) << 6; if (*q) cp |= (*q++ & 63); }
                else if (cp >= 0xe0) { cp = (cp & 15) << 12; if (*q) cp |= (*q++ & 63) << 6; if (*q) cp |= (*q++ & 63); }
                else if (cp >= 0xc0) { cp = (cp & 31) << 6; if (*q) cp |= (*q++ & 63); }
                const Glyph* g = nullptr;
                for (int i = 0; i < at->count; ++i) if (at->glyphs[i].cp == cp) { g = at->glyphs + i; break; }
                width += g ? g->adv : at->px / 2;
            }
        }
        m.w = width; m.h = at->boxH;
        m.a.assign(size_t(m.w) * m.h, 0);
        int pen = 0;
        while (*p) {
            uint32_t cp = *p++;
            if (cp >= 0xf0) { cp = (cp & 7) << 18; if (*p) cp |= (*p++ & 63) << 12; if (*p) cp |= (*p++ & 63) << 6; if (*p) cp |= (*p++ & 63); }
            else if (cp >= 0xe0) { cp = (cp & 15) << 12; if (*p) cp |= (*p++ & 63) << 6; if (*p) cp |= (*p++ & 63); }
            else if (cp >= 0xc0) { cp = (cp & 31) << 6; if (*p) cp |= (*p++ & 63); }
            const Glyph* g = nullptr;
            for (int i = 0; i < at->count; ++i) if (at->glyphs[i].cp == cp) { g = at->glyphs + i; break; }
            int adv = g ? g->adv : at->px / 2;
            if (g) {
                int ox = pen + g->ox;
                for (int j = 0; j < g->h; ++j) for (int i = 0; i < g->w; ++i) {
                    int x = ox + i, y = j + g->oy;
                    if (x < 0 || x >= m.w || y < 0 || y >= m.h) continue;
                    uint8_t v = at->bits[g->off + size_t(j) * g->w + i];
                    uint8_t& d = m.a[size_t(y) * m.w + x];
                    if (v > d) d = v;
                }
            }
            pen += adv;
        }
#ifdef _WIN32
    }
#endif
    // Tight ink box: what the eye actually sees. Centering on this removes
    // the constant few-pixel drift caused by font ascender padding.
    if (!m.a.empty()) {
        int x0 = m.w, y0 = m.h, x1 = -1, y1 = -1;
        for (int j = 0; j < m.h; ++j) for (int i = 0; i < m.w; ++i) {
            if (m.a[size_t(j)*m.w+i] > 24) {
                if (i < x0) x0 = i; if (i > x1) x1 = i;
                if (j < y0) y0 = j; if (j > y1) y1 = j;
            }
        }
        if (x1 >= x0) { m.ix0 = float(x0); m.iy0 = float(y0); m.ix1 = float(x1+1); m.iy1 = float(y1+1); }
    }
    // Bound the cache: UI text is a fixed, small set.
    if (inner.size() > 400) inner.clear();
    auto res = inner.emplace(s, std::move(m));
    return res.first->second;
}
bool textInkBox(const char* s, int px, float* x0, float* y0, float* x1, float* y1) {
    const TextMask& m = sysText(s, px);
    if (m.a.empty()) return false;
    if (x0) *x0 = m.ix0; if (y0) *y0 = m.iy0;
    if (x1) *x1 = m.ix1; if (y1) *y1 = m.iy1;
    return true;
}
int Painter::text(float x, float y, const char* s, uint32_t c, const Font& f, float scale) {
    if (!s || !*s) return 0;
    (void)f;
    int px = std::max(6, int(std::lround(f.px * scale)));
    const TextMask& m = sysText(s, px);
    if (m.a.empty()) return 0;
    // Integer device origin + 1:1 blit: every glyph sits on the same pixel grid.
    int ox = int(std::floor(x + .5f)), oy = int(std::floor(y + .5f));
    for (int j = 0; j < m.h; ++j) {
        int yy = oy + j;
        if (yy < 0 || yy >= h_) continue;
        for (int i = 0; i < m.w; ++i) {
            uint8_t a = m.a[size_t(j) * m.w + i];
            if (a) blend(ox + i, yy, c, a);
        }
    }
    return m.w;
}
int Painter::textW(const char* s, const Font& f, float scale) const {
    if (!s || !*s) return 0;
    int px = std::max(6, int(std::lround(f.px * scale)));
    return sysText(s, px).w;
}
void Painter::blitScaled(const uint32_t* src, int sw, int sh, float dx, float dy,
                         float dw, float dh, float zoom) {
    if (!src || sw <= 0 || sh <= 0) return;
    // Zoom about the centre of the destination rectangle, then clip the rest.
    float cx = dx + dw*.5f, cy = dy + dh*.5f;
    float zw = dw*zoom, zh = dh*zoom;
    float x0 = cx-zw*.5f, y0 = cy-zh*.5f;
    int ix0 = std::max(0, int(std::floor(x0))), iy0 = std::max(0, int(std::floor(y0)));
    int ix1 = std::min(w_, int(std::ceil(x0+zw))), iy1 = std::min(h_, int(std::ceil(y0+zh)));
    for (int y = iy0; y < iy1; ++y) {
        int sy = int((y - y0) / zh * sh);
        if (sy < 0 || sy >= sh) continue;
        for (int x = ix0; x < ix1; ++x) {
            int sx = int((x - x0) / zw * sw);
            if (sx < 0 || sx >= sw) continue;
            uint32_t c = src[size_t(sy)*sw + sx];
            blend(x, y, c, uint8_t(A(c)));
        }
    }
}
void Painter::blurInto(Painter& dst, int radius) const {
    int s = std::max(2, radius);
    for (int by = 0; by < h_; by += s) for (int bx = 0; bx < w_; bx += s) {
        uint64_t r = 0, g = 0, b = 0, n = 0;
        for (int yy = by; yy < std::min(h_, by + s); yy += 2) for (int xx = bx; xx < std::min(w_, bx + s); xx += 2) {
            uint32_t c = p_[yy * w_ + xx]; r += R(c); g += G(c); b += B(c); n++;
        }
        if (n) dst.fillRect(bx, by, s, s, rgba(uint8_t(r / n), uint8_t(g / n), uint8_t(b / n)));
    }
}

// ---------------- text utilities ----------------
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
    out.push_back(cur); return out;
}
bool saveText(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary); if (!f) return false;
    f.write(text.data(), text.size()); return true;
}
std::string loadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary); if (!f) return "";
    std::ostringstream ss; ss << f.rdbuf(); return ss.str();
}
std::string homeDir() {
#ifdef _WIN32
    const char* p = std::getenv("USERPROFILE"); if (!p) p = std::getenv("APPDATA");
#else
    const char* p = std::getenv("HOME");
#endif
    return p ? p : ".";
}

// ---------------- minimal PNG encoder (zlib stored deflate, no dependency) ----------------
static uint32_t crc32(const uint8_t* d, size_t n) {
    static uint32_t tab[256]; static bool init = false;
    if (!init) { for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1; tab[i] = c; } init = true; }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) c = tab[(c ^ d[i]) & 255] ^ (c >> 8);
    return c ^ 0xffffffffu;
}
static void chunk(std::vector<uint8_t>& out, const char* type, const uint8_t* d, size_t n) {
    uint32_t len = uint32_t(n);
    out.push_back(len >> 24); out.push_back(len >> 16); out.push_back(len >> 8); out.push_back(len);
    size_t start = out.size();
    out.insert(out.end(), type, type + 4); out.insert(out.end(), d, d + n);
    uint32_t c = crc32(out.data() + start, n + 4);
    out.push_back(c >> 24); out.push_back(c >> 16); out.push_back(c >> 8); out.push_back(c);
}
bool writePNG(const std::string& path, const uint32_t* bgra, int w, int h) {
    if (w <= 0 || h <= 0) return false;
    std::vector<uint8_t> raw; raw.reserve(size_t(w) * h * 4 + h);
    for (int y = 0; y < h; ++y) {
        raw.push_back(0); // filter none
        const uint32_t* row = bgra + size_t(y) * w;
        for (int x = 0; x < w; ++x) { uint32_t c = row[x]; raw.push_back(R(c)); raw.push_back(G(c)); raw.push_back(B(c)); raw.push_back(A(c)); }
    }
    std::vector<uint8_t> z;
    z.push_back(0x78); z.push_back(0x01);
    size_t pos = 0;
    while (pos < raw.size() || pos == 0) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        bool last = pos + n >= raw.size();
        z.push_back(last ? 1 : 0); z.push_back(n & 255); z.push_back((n >> 8) & 255);
        z.push_back(uint8_t(~(n & 255))); z.push_back(uint8_t(~((n >> 8) & 255)));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n); pos += n;
        if (last) break;
    }
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    uint32_t ad = (b << 16) | a;
    z.push_back(ad >> 24); z.push_back(ad >> 16); z.push_back(ad >> 8); z.push_back(ad);
    std::vector<uint8_t> out = {137, 80, 78, 71, 13, 10, 26, 10};
    uint8_t ihdr[13] = {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w),
                        uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 6, 0, 0, 0};
    chunk(out, "IHDR", ihdr, 13);
    chunk(out, "IDAT", z.data(), z.size());
    chunk(out, "IEND", nullptr, 0);
    std::ofstream f(path, std::ios::binary); if (!f) return false;
    f.write((const char*)out.data(), out.size()); return true;
}

} // namespace ft
