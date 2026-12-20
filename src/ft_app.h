#pragma once
#include "ft_core.h"

namespace ft {

enum Tool {
    T_SELECT = 0, T_PEN, T_SOFT, T_HIGHLIGHT, T_LASER, T_SHAPE, T_ERASE,
    T_UNDO, T_REDO, T_CLEAR, T_MORE, T_BOARD, T_DESKTOP, T_SLIDES, T_FREEZE, T_SETTINGS, T_COUNT
};
enum Mode { M_FLOAT = 0, M_BOARD, M_SLIDES, M_DESKTOP };
enum ShapeKind { S_LINE = 0, S_RECT, S_ELLIPSE, S_ARROW, S_SMART };

struct InkPoint { float x, y, p; double t; };
struct Stroke {
    int tool = T_PEN;
    uint32_t color = 0;
    float width = 3.f;
    int page = 0;
    int scene = 0;               // 0 float/desktop, 1 board, 2 slides
    int shape = -1;              // >=0 => regular shape (start/end in pts)
    double born = 0;
    std::vector<InkPoint> pts;
};
struct LaserDot { float x, y; double t; };

// hit-test ids collected during render (immediate-mode UI)
enum HitId {
    H_NONE = 0, H_TOOL = 1000, H_COLOR = 1100, H_WIDTH = 1200, H_SHAPE = 1300,
    H_MODE = 1400, H_BG = 1500, H_DOCK = 1600, H_LANG = 1700,
    H_SETTINGS, H_HELP, H_MORE, H_CLOSE_PANEL, H_PREV, H_NEXT, H_EXPORT,
    H_SAVE, H_OPEN, H_TOGGLE_SMART, H_TOGGLE_PALM, H_TOGGLE_PSPEED, H_TOGGLE_PRESSURE,
    H_TOGGLE_THEME, H_OPACITY, H_SCALE, H_ERASEPAGE, H_QUIT,
    H_TBAR_DRAG, H_PALETTE_TOGGLE,
    H_PEN_BTN, H_ERASE_BTN, H_COLLAPSE, H_EXPAND,
    H_PEN_TYPE, H_ERASE_MODE, H_ERASE_SIZE, H_CLEAR_ALL,
    H_TIMER_OPEN, H_TIMER_MODE, H_TIMER_RUN, H_TIMER_RESET, H_TIMER_PLUS, H_TIMER_MINUS, H_TIMER_CLOSE,
    H_TIMER_FULL, H_TIMER_DRAG, H_PILL_DRAG, H_ACCENT,
    H_PPT_EXIT, H_TIMER_SPIN, H_SETTINGS_DRAG, H_SETTINGS_TAB, H_SETTINGS_SCROLL,
    H_TIMER_PRESET, H_TOGGLE_AUTOSTART, H_SELECT_MODE,
    // context toolbar shown when strokes are selected (Seewo-style)
    H_SEL_MOVE, H_SEL_CLONE, H_SEL_RESIZE, H_SEL_COLOR, H_SEL_DELETE,
    H_SEL_COLOR_PICK, H_SEL_HANDLE,
    // Teaching toolbox (local-only tools; anything needing a server / phone
    // connection is deliberately absent, not shown and not implemented)
    H_TOOLBOX_OPEN, H_TOOLBOX_CLOSE, H_TOOLBOX_DRAG, H_TOOL_PICK,
    H_TOOL_CLOSE, H_TOOL_ITEM, H_TOOL_MINI_DRAG, H_TOOL_CARD_DRAG,
    H_EXPORT_DIR_EDIT, H_EXPORT_DIR_DEFAULT, H_EXPORT_DIR_PICK,
    H_DIR_UP, H_DIR_ITEM, H_DIR_SELECT, H_DIR_CANCEL, H_DIR_PAGE, H_DIR_BG
};
// Tool set mirrors ParkerEasiNote's offline toolbox (6 groups of classroom /
// subject / creation tools). Anything needing a server, an account, a phone,
// a cloud model or an external website is deliberately absent.
enum TeachTool {
    TK_NONE = 0,
    TK_TIMER, TK_MINIBOARD, TK_ROLLCALL, TK_CAMERA,          // 课堂
    TK_HANZI, TK_PINYIN, TK_POEM,                            // 语文
    TK_GEOMETRY, TK_FUNCTION, TK_FORMULA,                    // 数学
    TK_CHEMISTRY, TK_PLANETS,                                // 理科
    TK_MINDMAP, TK_PIANO,                                    // 创作
    TK_COUNT
};
struct MindNode { float x = 0, y = 0; int parent = -1; char text[20] = ""; };
// Compiled expression for the multi-curve function tool (RPN, no exceptions).
struct FuncToken { int op = 0; double val = 0; };
struct FuncCurve { char expr[64] = ""; std::vector<FuncToken> rpn; bool on = true; uint32_t color = 0; };
struct TouchPt { int pid = 0; float x = 0, y = 0; };
struct Hit { FRect r; int id; int value; };

struct Spring { float v = 0.f, x = 0.f;
    void step(float target, float dt, float k = 190.f, float c = 24.f) {
        v += (target - x) * k * dt - v * c * dt; x += v * dt;
    }
};

class App {
public:
    void init(Platform* p, int w, int h);
    void onEvent(const Event& e);
    void frame(double dt, double now);
    bool needsRender() const;
    void render();
    void resize(int w, int h);
    void touchSelfTest();       // --selftest-touch: gesture / palm regression

private:
    // ---- core ----
    Platform* plat_ = nullptr;
    Painter out_ = Painter(nullptr, 0, 0);
    std::vector<uint32_t> sceneBuf_;
    Painter scene_ = Painter(nullptr, 0, 0);
    int W_ = 0, H_ = 0;
    double t_ = 0;
    std::vector<Hit> hits_, prevHits_, auxHits_, prevAuxHits_;
    std::vector<Hit>* hitsTarget_ = nullptr;
    bool auxOpen_ = false;
    float spinDragY_ = 0.f; bool spinDragging_ = false;
    int hover_ = H_NONE, hoverVal_ = 0;
    float mx_ = -100, my_ = -100;
    bool pressed_ = false; int downId_ = 0, downVal_ = 0; float downX_ = 0, downY_ = 0;
    bool dirty_ = true;
    Spring springPanel_, springMore_, springHint_;
    std::string toast_; double toastUntil_ = 0;

    // ---- config ----
    Mode mode_ = M_FLOAT;
    Tool tool_ = T_SOFT;
    ShapeKind shape_ = S_SMART;
    uint32_t color_ = rgba(0x4c, 0xd9, 0xc8);
    int penColor_ = -1;            // palette INDEX explicitly chosen; -1 = default red
    float width_ = 4.f;
    bool dark_ = true;
    float uiScale_ = 1.f;
    int dock_ = 0;                 // 0 floating center bottom, 1 bottom bar, 2 left float
    float opacity_ = .94f;
    int bgStyle_ = 0;              // 0 dots, 1 grid, 2 plain
    int bgColor_ = 0;
    bool smartDraw_ = true, palmErase_ = true, penSpeedErase_ = false, pressure_ = true;
    bool topmost_ = true, clickThrough_ = false, frozen_ = false;
    std::vector<uint32_t> frozenFrame_;   // real captured desktop, held while frozen
    void toggleFreeze();
    bool freezePending_ = false;   // capture AFTER the clean frame has been presented
    int freezeDelay_ = 0;
    void captureFreezeFrame();
    uint32_t accentTint(uint32_t base, float mix) const;  // theme-colour-aware tool palette
    bool autostart_ = false;
    int page_ = 0, pageCount_ = 3;
    int langListSel_ = 0;

    // ---- ink ----
    std::vector<Stroke> strokes_, redo_;
    Stroke cur_;
    bool drawing_ = false;
    int curPid_ = 0;
    float panX_ = 0, panY_ = 0, zoom_ = 1.f;
    bool panning_ = false;
    std::vector<LaserDot> laser_;
    double lastInput_ = 0;
    double evtT_ = 0;            // real clock of the event currently being handled
    PptInfo ppt_;
    bool pptActive_ = false;
    double pptManualUntil_ = 0;  // user-driven page switches briefly outrank auto-follow

    // ---- panels ----
    bool settings_ = false, help_ = false, more_ = false;
    int popover_ = 0;              // 0 none, 1 pen panel, 2 eraser panel
    bool collapsed_ = false;       // toolbar folded into a small pill
    float toolbarX_ = -1.f, toolbarY_ = -1.f;   // -1 => auto place
    float savedToolbarX_ = -1.f, savedToolbarY_ = -1.f;
    bool slidesDocked_ = false;
    int settingsTab_ = 0; float settingsScroll_ = 0.f, settingsMaxScroll_ = 0.f;
    float lastAuxX_ = 0.f, lastAuxY_ = 0.f;
    float settingsWinW_ = 560.f, settingsWinH_ = 520.f;
    float toolbarW_ = 0, toolbarH_ = 0;
    bool draggingBar_ = false; float dragOffX_ = 0, dragOffY_ = 0;
    // double-click detection on the compact toolbar
    int lastClickId_ = 0; double lastClickT_ = -1e9; float lastClickX_ = 0, lastClickY_ = 0;
    bool isDouble(int id) const {
        return id == lastClickId_ && evtT_ - lastClickT_ < .38 &&
               std::fabs(mx_ - lastClickX_) < 24.f && std::fabs(my_ - lastClickY_) < 24.f;
    }
    // eraser options
    int eraseMode_ = 1;            // 0 area erase, 1 stroke eraser, 2 normal eraser
    int lastPenTool_ = T_SOFT;
    // Select tool sub-modes (double-click the Select button):
    // 0 operate the app behind (whiteboard: n/a), 1 move ink, 2 select ink
    int selectMode_ = 0;
    bool movingAll_ = false; float moveAllLastX_ = 0, moveAllLastY_ = 0;
    // Coalesce full-scene rebuilds: batched input events must not each redraw
    // every stroke. One rebuild per presented frame.
    bool sceneDirty_ = false;
    void markSceneDirty() { sceneDirty_ = true; dirty_ = true; }
    void buildSceneNow();
    // Normal-eraser drag: show the ball only while sliding, and throttle the
    // expensive cut pass by travelled distance (interpolating the skipped gap).
    bool eraserSliding_ = false, eraserHasLast_ = false;
    float eraserLastX_ = 0, eraserLastY_ = 0;
    bool selectRect_ = false; float selX0_=0, selY0_=0, selX1_=0, selY1_=0;
    std::vector<int> selected_;
    bool movingSelection_ = false; float selLastX_ = 0, selLastY_ = 0;
    bool selColorOpen_ = false;
    int resizeHandle_ = -1;                 // 0..3 corner being dragged, -1 idle
    float resizeAx_=0, resizeAy_=0, resizeW0_=0, resizeH0_=0;
    std::vector<Stroke> resizeOrig_;
    int eraseSize_ = 1;            // 0 small, 1 medium, 2 large
    bool areaErase_ = false; float areaX0_ = 0, areaY0_ = 0, areaX1_ = 0, areaY1_ = 0;

    // ---- teaching toolbox (offline tools only) ----
    bool toolbox_ = false;
    float toolboxX_ = -1.f, toolboxY_ = -1.f;
    int activeTool_ = TK_NONE, toolboxTab_ = 0;
    float miniX_ = -1.f, miniY_ = -1.f;                  // 板中板
    int hzIdx_ = 0, pinyinIdx_ = 0, poemIdx_ = 0, geometryIdx_ = 0;
    int funcIdx_ = 0, formulaIdx_ = 0, chemIdx_ = 0, planetIdx_ = 0;
    float funcParam_ = 1.f, planetSpin_ = 0.f;
    // 随机点学号（不重复抽取）
    int rollIdx_ = 0; bool rolling_ = false; double rollNext_ = 0;
    int rollMax_ = 40; std::vector<int> rollPool_, rollHistory_;
    std::string exportDir_;                       // PNG export folder (Settings)
    bool settingsEditing_ = false;                // typing into the export-path field
    char settingsInput_[160] = "";
    bool dirPicker_ = false; std::string dirBrowse_;
    std::vector<std::string> dirEntries_; int dirOff_ = 0;
    // 视频展台（本机摄像头；无设备时退回桌面画面供演示）
    bool camFrozen_ = false; float camZoom_ = 1.f;
    std::vector<uint32_t> camFrame_; int camW_ = 0, camH_ = 0;
    bool camDesktopFallback_ = false;
    std::vector<std::vector<uint32_t> > camAlbum_;
    int camAlbumSel_ = -1, camAlbumOff_ = 0, camBurst_ = 0; double camBurstNext_ = 0;
    // 函数：自定义表达式、多条曲线、视图缩放
    std::vector<FuncCurve> funcCurves_; int funcSel_ = 0;
    float funcZoom_ = 1.f;
    bool funcEditing_ = false, funcError_ = false, funcPanel_ = false;
    // Function plot view: touch pan + two-finger pinch (independent of the
    // whiteboard gesture state, which only applies to the full-screen board).
    float funcPanX_ = 0.f, funcPanY_ = 0.f;
    std::vector<TouchPt> funcTouches_;
    bool funcGesture_ = false, funcPanning_ = false;
    float funcGCx_=0, funcGCy_=0, funcGDist_=1, funcGZoom_=1, funcGPanX_=0, funcGPanY_=0;
    float funcLastX_=0, funcLastY_=0; int funcPanPid_=0;
    float toolCardX_ = -1.f, toolCardY_ = -1.f;
    bool draggingToolCard_ = false, draggingToolPanel_ = false;
    // Mini-board ink is OWNED BY THE FLOATING CARD (local coordinates), so
    // dragging the card carries its ink and never leaks into desktop ink.
    std::vector<Stroke> miniInk_; Stroke mini_; bool miniDrawing_ = false;
    // Multi-touch (whiteboard): two-finger pan / pinch and palm eraser.
    std::vector<TouchPt> touches_;
    bool gesture_ = false, palmActive_ = false;
    float gCx_ = 0, gCy_ = 0, gDist_ = 1, gPanX_ = 0, gPanY_ = 0, gZoom_ = 1;
    float palmRad_ = 24, palmLastX_ = 0, palmLastY_ = 0;
    float toolPanelX_ = -1.f, toolPanelY_ = -1.f;
    char funcInput_[80] = "";
    // 思维导图
    std::vector<MindNode> mindNodes_; int mindSel_ = 0, mindSeq_ = 0;
    bool draggingMind_ = false;
    // 钢琴
    std::vector<int> pianoNotes_; bool pianoPlaying_ = false;
    int pianoPlayIdx_ = 0; double pianoNext_ = 0;
    bool draggingToolbox_ = false, draggingMini_ = false;
    float toolDragOffX_ = 0, toolDragOffY_ = 0;
    float toolboxW() const { return 620.f * uiScale_; }
    float toolboxH() const { return 470.f * uiScale_; }
    float toolCardW() const { return 620.f * uiScale_; }
    float toolCardH() const { return 460.f * uiScale_; }
    void activateTool(int t);
    void closeTool();
    void toolScreenshot();
    void drawToolbox(Painter& p);
    void drawToolOverlay(Painter& p);
    void drawToolCard(Painter& p);
    void drawToolBar(Painter& p);
    void toolPick(int val);
    void toolItem(int val);
    void toolFrame(double now);
    void toolCameraShot();
    void toolFuncAdd();
    void drawFuncPanel(Painter& p);
    void funcKey(int ch);
    void settingsKey(int ch);
    bool trackTouch(const Event& e);
    void gestureStart();
    void gestureApply();
    FRect miniBoardRect() const;
    FRect funcPlotRect() const;
    bool trackFunctionTouch(const Event& e);
    void beginMini(float x, float y, float pressure);
    void moveMini(float x, float y, float pressure);
    void endMini();
    void openDirPicker();
    void drawDirPicker(Painter& p);
    void toolPianoPlay(int key);
    void toolPianoExport();
    void toolMindAdd();
    float toolBarW() const;
    float moreMenuH() const;
    // ---- select-tool passthrough & timer ----
    bool passthrough_ = false;
    std::vector<Rect> passthroughRects_;
    bool timerOpen_ = false;
    int timerMode_ = 0;             // 0 stopwatch, 1 countdown, 2 world clock
    bool timerRunning_ = false;
    double timerElapsed_ = 0;       // accumulated seconds
    double timerStart_ = 0;         // monotonic clock at last start
    double timerDuration_ = 300;    // countdown length in seconds
    int timerLastSec_ = -1;
    bool timerFull_ = false;
    int accentIdx_ = 0;
    // settings is a standalone centered window (not a right-side drawer)
    float settingsX_ = -1.f, settingsY_ = -1.f;
    bool draggingSettings_ = false;
    // stopwatch-style wheel picker for countdown (h/m/s columns)
    int spinH_ = 0, spinM_ = 5, spinS_ = 0;
    float timerX_ = -1.f, timerY_ = -1.f;
    bool draggingTimer_ = false, draggingPill_ = false;
    int fastCount_ = 0;
    double timerValue() const;
    void syncPassthrough();

    // ---- helpers ----
    uint32_t theme(uint32_t dark, uint32_t light) const { return dark_ ? dark : light; }
    void toast(const char* s);
    void pollPpt();
    void setMode(Mode m);
    void setTool(Tool t);
    void pushHit(FRect r, int id, int val = 0) { Hit h; h.r = r; h.id = id; h.value = val; (hitsTarget_ ? *hitsTarget_ : hits_).push_back(h); }
    int hitAt(float x, float y, int* val, bool aux = false) const;
    void doAction(int id, int val);
    void rebuildScene();   // marks the scene dirty; actual redraw happens once per frame
    void drawSceneBackground(Painter& p);
    void drawStroke(Painter& p, const Stroke& s, bool preview = false);
    void drawIcon(Painter& p, int icon, float cx, float cy, float s, uint32_t c);
    void drawUi();
    void drawToolbar(Painter& p);
    void drawPopover(Painter& p);
    void drawPenPanel(Painter& p, float x, float y);
    void drawEraserPanel(Painter& p, float x, float y);
    void drawAreaRect(Painter& p);
    void drawPageCtl(Painter& p, float alpha);
    void drawSettings(Painter& p, float slide);
    void drawMore(Painter& p, float slide);
    void drawHelp(Painter& p);
    void drawTimer(Painter& p);
    void drawTimerFull(Painter& p);
    void drawButton(Painter& p, FRect r, const char* label, uint32_t fg, uint32_t bg, bool active);
    void drawToggle(Painter& p, float x, float y, bool on, int id);
    void drawSlider(Painter& p, float x, float y, float w, float v, int id, const char* label);
    void beginPoint(float x, float y, float pressure, int pid);
    void movePoint(float x, float y, float pressure);
    void endPoint();
    void finishStroke();
    void trySmartShape();
    void eraseAt(float x, float y);
    void eraseInRect();
    void rebuildFromPage();
    void switchPage(int d);
    // Settings persistence (plain key=value file in the user's home dir).
    void loadConfig();
    void saveConfig();
    std::string configString() const;
    std::string rollPickedString() const;
    std::string cfgSig_; double cfgSaveAt_ = 0;
    float timerPanelW() const { return 272.f * uiScale_; }
    float timerPanelH() const { return (timerMode_ == 1 ? 432.f : 250.f) * uiScale_; }
    void syncSpinFromDuration() {
        int iv = int(timerDuration_); spinH_ = iv/3600; spinM_ = (iv/60)%60; spinS_ = iv%60;
    }
    int strokeIndexAt(float x, float y);
    void normalEraseAt(float x, float y, float radOverride = 0.f);
    void toggleSelection(int idx);
    void selectInRect();
    void drawSelection(Painter& p);
    bool selectionBounds(float* x0, float* y0, float* x1, float* y1);
    void drawSelectionToolbar(Painter& p, float x0, float y0, float x1, float y1);
    void drawEraserCursor(Painter& p);
    void cloneSelection(); void deleteSelection();
    void colorSelection(uint32_t c);
    void applyResize(float mx, float my);
    void drawSelectPanel(Painter& p, float x, float y);
    void save(const char* path);
    void open(const char* path);
    void exportPNG();
    void clearPage();
    void undo(); void redo();
    float vx(float x) const { return (x - panX_) * zoom_; }
    float vy(float y) const { return (y - panY_) * zoom_; }
    float wx(float x) const { return x / zoom_ + panX_; }
    float wy(float y) const { return y / zoom_ + panY_; }
};

} // namespace ft
