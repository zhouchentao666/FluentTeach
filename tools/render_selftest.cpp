// Rendering regression probe: draws text at every scale used by the UI plus
// analytic-AA icon primitives into one PNG. tools/check_render.py asserts the
// edges stay sharp (no bitmap enlargement, no filled glyph boxes, no fuzzy
// stamped-circle lines). Run: ./build.sh selftest
#include "ft_core.h"
#include <cstdio>
#include <vector>

using namespace ft;

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "render_selftest.png";
    const int W = 640, H = 900;
    std::vector<uint32_t> buf(size_t(W) * H);
    Painter p(buf.data(), W, H);
    p.clear(rgba(0x21, 0x24, 0x2b, 255));
    uint32_t white = rgba(0xf2, 0xf6, 0xfb);
    // Same string at every scale factor reachable in the app.
    const float scales[] = {0.8f, 0.9f, 1.0f, 1.25f, 1.45f, 2.0f, 3.0f, 6.2f};
    const char* s = "选择 Pen 12:34";
    for (int i = 0; i < 8; ++i) {
        float sc = scales[i];
        float y = 20.f + i * 96.f;
        p.text(20.f, y, s, white, kFontLarge, sc);
        // icon primitives: diagonal capsule, ring, rounded box
        float cy = y + 34.f * sc + 14.f;
        p.line(20.f, cy + 16.f, 120.f, cy, 2.2f, rgba(0x4c, 0xd9, 0xc8));
        p.strokeCircle(160.f, cy + 8.f, 9.f, 1.8f, rgba(0x4c, 0xd9, 0xc8));
        p.fillRound(200.f, cy, 40.f, 16.f, 6.f, rgba(0x4c, 0xd9, 0xc8));
    }
    if (!writePNG(path, buf.data(), W, H)) { fprintf(stderr, "write failed\n"); return 1; }
    printf("%s\n", path);
    return 0;
}
