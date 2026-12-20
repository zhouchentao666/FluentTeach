#include "ft_core.h"
#include "ft_app.h"
#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    ft::PlatformConfig cfg;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--width") && i + 1 < argc) cfg.w = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--height") && i + 1 < argc) cfg.h = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--version")) { printf("FluentTeach 1.0\n"); return 0; }
        else if (!strcmp(argv[i], "--help")) {
            printf("FluentTeach 1.0 - Fluent 2 style screen annotation, whiteboard & slide markup\n"
                   "Options: --width N --height N --version --help\n"
                   "Shortcuts: P/B/H/L pen tools, S shape, E erase, V select, F1 help, Ctrl+Z undo,\n"
                   "           Ctrl+S save, Ctrl+O open, Ctrl+E export PNG, PgUp/PgDn page.\n");
            return 0;
        }
    }
    ft::Platform* p = ft::createPlatform();
    if (!p->init(cfg)) { fprintf(stderr, "FluentTeach: cannot open display/window\n"); return 1; }
    {
        ft::App app;
        app.init(p, cfg.w, cfg.h);
        for (int i = 1; i < argc; ++i)
            if (!strcmp(argv[i], "--selftest-touch")) { app.touchSelfTest(); return 0; }
        double last = p->now();
        for (;;) {
            ft::Event e;
            if (!p->poll(e, 8)) break;                 // sleeps only when the queue is empty
            if (e.kind != ft::EV_TICK && e.kind != ft::EV_NONE) app.onEvent(e);
            // Drain every pending input before doing the (expensive) full-frame present.
            // One render per frame instead of one render per mouse-move event.
            for (int budget = 0; budget < 512; ++budget) {
                ft::Event e2;
                if (!p->poll(e2, 0)) { last = -1; break; }
                if (e2.kind == ft::EV_TICK || e2.kind == ft::EV_NONE) break;
                app.onEvent(e2);
            }
            if (last < 0) break;
            double n = p->now();
            double dt = n - last; last = n;
            if (dt > .1) dt = .1;
            app.frame(dt, n);
            if (app.needsRender()) { app.render(); p->present(); }
        }
    }
    delete p;
    return 0;
}
