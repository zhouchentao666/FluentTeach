#include "ft_app.h"
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <string>
#include <vector>
#ifdef __linux__
#include <malloc.h>
#endif

namespace ft {

#define kAccent g_accent
#define kWhite theme(rgba(0xf2,0xf6,0xfb), rgba(0x1e,0x26,0x32))
#define kSub   theme(rgba(0x9e,0xa9,0xb9), rgba(0x66,0x72,0x84))

static float inkTextY(float y, float h, const char* t, const Font& f, float scale) {
    int px = std::max(6, int(std::lround(f.px * scale)));
    float ix0=0, iy0=0, ix1=0, iy1=0;
    if (!textInkBox(t, px, &ix0, &iy0, &ix1, &iy1)) return y + (h - f.px*scale)*.5f;
    return y + h*.5f - (iy0 + iy1)*.5f;
}
static float inkTextX(float x, float w, const char* t, const Font& f, float scale) {
    int px = std::max(6, int(std::lround(f.px * scale)));
    float ix0=0, iy0=0, ix1=0, iy1=0;
    if (!textInkBox(t, px, &ix0, &iy0, &ix1, &iy1)) return x + w*.5f;
    return x + w*.5f - (ix0 + ix1)*.5f;
}
static void bigText(Painter& p, const char* t, float cx, float cy, float scale, uint32_t col, float maxW = 0.f) {
    int px=std::max(8,int(std::lround(kFontSmall.px*scale)));
    float ts=float(px)/float(kFontSmall.px);
    float tw=p.textW(t,kFontSmall,ts);
    if (maxW > 0.f && tw > maxW) { px=std::max(8,int(px*maxW/tw)); ts=float(px)/float(kFontSmall.px); tw=p.textW(t,kFontSmall,ts); }
    float ix0=0,iy0=0,ix1=tw,iy1=0;
    textInkBox(t,px,&ix0,&iy0,&ix1,&iy1);
    p.text(cx-(ix0+ix1)*.5f,cy-(iy0+iy1)*.5f,t,col,kFontSmall,ts);
}

// ---------------------------------------------------------------------------
// Tool catalogue, modelled on ParkerEasiNote's offline "more" panel:
// 5 groups, one row of icon+text per group, no scrolling.
// Tools requiring a server / account / phone / cloud model / external site
// are NOT implemented and NOT shown (AI, web extensions, NoBook labs, etc.).
// ---------------------------------------------------------------------------
struct ToolDef { int id; const char* zh; const char* en; int icon; };
struct ToolGroup { const char* zh; const char* en; const ToolDef* defs; int n; };
static const ToolDef gClass[] = {
    {TK_TIMER,"计时","Timer",208}, {TK_MINIBOARD,"板中板","Board",207},
    {TK_ROLLCALL,"点学号","Roll number",16}, {TK_CAMERA,"视频展台","Presenter",13}};
static const ToolDef gChinese[] = {
    {TK_HANZI,"汉字","Hanzi",5}, {TK_PINYIN,"拼音","Pinyin",16}, {TK_POEM,"古诗","Poems",1}};
static const ToolDef gMath[] = {
    {TK_GEOMETRY,"几何","Geometry",5}, {TK_FUNCTION,"函数","Function",16}, {TK_FORMULA,"公式","Formula",202}};
static const ToolDef gScience[] = {
    {TK_CHEMISTRY,"化学","Chemistry",202}, {TK_PLANETS,"3D 星球","Planets",4}};
static const ToolDef gCreate[] = {
    {TK_MINDMAP,"思维导图","Mind map",5}, {TK_PIANO,"钢琴","Piano",3}};
static const ToolGroup kGroups[] = {
    {"课堂","Classroom",gClass,4}, {"语文","Chinese",gChinese,3},
    {"数学","Math",gMath,3}, {"理科","Science",gScience,2}, {"创作","Creation",gCreate,2}};
static const ToolDef* findTool(int t) {
    for (const auto& g : kGroups) for (int i=0;i<g.n;++i) if (g.defs[i].id==t) return &g.defs[i];
    return nullptr;
}
static const char* toolTitle(int t) {
    const ToolDef* d = findTool(t);
    return d ? T(d->zh,d->en) : "";
}
static const char* toolZh(int t) { const ToolDef* d=findTool(t); return d?d->zh:""; }
static const char* toolEn(int t) { const ToolDef* d=findTool(t); return d?d->en:""; }

// ---------------- tiny arithmetic expression compiler -----------------------
// Recursive descent -> RPN. No exceptions, no heap recursion at eval time,
// no external library. Supports x, numbers, pi, e, + - * / ^, parentheses and
// sin cos tan sqrt abs ln log exp. Invalid input simply fails to compile.
struct ExprParser {
    const char* s; int i = 0; bool ok = true;
    std::vector<FuncToken> out;
    explicit ExprParser(const char* p):s(p){}
    void skip(){ while(s[i]==' ') ++i; }
    bool eat(char c){ skip(); if(s[i]==c){++i;return true;} return false; }
    void push(int op,double v=0){ FuncToken t; t.op=op; t.val=v; out.push_back(t); }
    bool primary(){
        skip(); char c=s[i];
        if((c>='0'&&c<='9')||c=='.'){
            char* e=nullptr; double v=strtod(s+i,&e);
            if(e==s+i){ok=false;return false;} i=int(e-s); push(0,v); return true;
        }
        if(c=='('){ ++i; if(!expr())return false; if(!eat(')')){ok=false;return false;} return true; }
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')){
            char name[16]; int n=0;
            while(((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z'))&&n<15) name[n++]=s[i++];
            name[n]=0;
            auto cmp=[&](const char* q){return strcmp(name,q)==0;};
            if(cmp("x")||cmp("X")){push(1);return true;}
            if(cmp("pi")){push(0,3.141592653589793);return true;}
            if(cmp("e")){push(0,2.718281828459045);return true;}
            int fn=0;
            if(cmp("sin"))fn=20; else if(cmp("cos"))fn=21; else if(cmp("tan"))fn=22;
            else if(cmp("sqrt"))fn=23; else if(cmp("abs"))fn=24;
            else if(cmp("ln"))fn=25; else if(cmp("log"))fn=26; else if(cmp("exp"))fn=27;
            if(!fn){ok=false;return false;}
            if(!eat('(')){ok=false;return false;}
            if(!expr())return false;
            if(!eat(')')){ok=false;return false;}
            push(fn); return true;
        }
        ok=false; return false;
    }
    bool power(){ if(!primary())return false; if(eat('^')){ if(!unary())return false; push(6); } return true; }
    bool unary(){ skip(); if(eat('-')){ if(!unary())return false; push(7); return true; }
                  if(eat('+')) return unary(); return power(); }
    bool term(){ if(!unary())return false;
        for(;;){
            if(eat('*')){ if(!unary())return false; push(4); }
            else if(eat('/')){ if(!unary())return false; push(5); }
            else {
                // IMPLICIT multiplication: "2x+3", "3(x+1)", "2sin(x)",
                // "(x+1)(x-1)" are the way people actually type functions.
                skip(); char c=s[i];
                bool start = (c>='0'&&c<='9') || c=='.' || c=='(' ||
                             (c>='a'&&c<='z') || (c>='A'&&c<='Z');
                if(!start) return true;
                if(!unary())return false; push(4);
            }
        } }
    bool expr(){ if(!term())return false;
        for(;;){ if(eat('+')){ if(!term())return false; push(2); }
                 else if(eat('-')){ if(!term())return false; push(3); }
                 else return true; } }
    bool compile(){ if(!expr())return false; skip(); return ok && s[i]==0 && !out.empty(); }
};
static double evalRpn(const std::vector<FuncToken>& t, double x, bool& ok) {
    double st[64]; int n=0; ok=true;
    for(const FuncToken& q:t) {
        auto bin=[&](int k){ if(n<2){ok=false;return;} double a=st[n-2],b=st[n-1]; n--;
            double v=0; switch(k){case 2:v=a+b;break;case 3:v=a-b;break;case 4:v=a*b;break;
                case 5:v=(std::fabs(b)<1e-12)?NAN:a/b;break;
                case 6:v=std::pow(a,b);break;} st[n-1]=v; };
        switch(q.op){
        case 0: case 1: if(n>=64){ok=false;return 0;} st[n++]= q.op==0?q.val:x; break;
        case 2: case 3: case 4: case 5: case 6: bin(q.op); break;
        case 7: if(n<1){ok=false;return 0;} st[n-1]=-st[n-1]; break;
        default: {
            if(n<1){ok=false;return 0;} double a=st[n-1],v=0;
            switch(q.op){case 20:v=std::sin(a);break;case 21:v=std::cos(a);break;
                case 22:v=std::tan(a);break;case 23:v=a>=0?std::sqrt(a):NAN;break;
                case 24:v=std::fabs(a);break;case 25:v=a>0?std::log(a):NAN;break;
                case 26:v=a>0?std::log10(a):NAN;break;case 27:v=std::exp(a);break;
                default: ok=false; return 0;}
            st[n-1]=v; break; }
        }
        if(n<1){ok=false;return 0;}
        if(!std::isfinite(st[n-1])){ok=false;return 0;}
        if(!ok) return 0;   // a binary/unary op failed
    }
    if(n!=1){ok=false;return 0;} return st[0];
}
static const uint32_t kCurveColors[] = {
    rgba(0x4c,0xd9,0xc8), rgba(0xff,0x77,0x7e), rgba(0xff,0xc7,0x4d),
    rgba(0x5b,0x9c,0xff), rgba(0xb9,0x8c,0xff), rgba(0x63,0xd6,0x8f)};

// ---- local data sets (all offline, no CDN, no backend) ----
// Roll-call works on STUDENT NUMBERS (1..rollMax_), never names.
static const char* kPoems[][3] = {   // title, author, lines separated by '|'
    {"静夜思","李白","床前明月光|疑是地上霜|举头望明月|低头思故乡"},
    {"春晓","孟浩然","春眠不觉晓|处处闻啼鸟|夜来风雨声|花落知多少"},
    {"登鹳雀楼","王之涣","白日依山尽|黄河入海流|欲穷千里目|更上一层楼"},
    {"悯农","李绅","锄禾日当午|汗滴禾下土|谁知盘中餐|粒粒皆辛苦"},
    {"咏鹅","骆宾王","鹅鹅鹅|曲项向天歌|白毛浮绿水|红掌拨清波"},
    {"绝句","杜甫","两个黄鹂鸣翠柳|一行白鹭上青天|窗含西岭千秋雪|门泊东吴万里船"},
    {"江雪","柳宗元","千山鸟飞绝|万径人踪灭|孤舟蓑笠翁|独钓寒江雪"},
    {"相思","王维","红豆生南国|春来发几枝|愿君多采撷|此物最相思"},
    {"早发白帝城","李白","朝辞白帝彩云间|千里江陵一日还|两岸猿声啼不住|轻舟已过万重山"},
    {"望庐山瀑布","李白","日照香炉生紫烟|遥看瀑布挂前川|飞流直下三千尺|疑是银河落九天"},
    {"回乡偶书","贺知章","少小离家老大回|乡音无改鬓毛衰|儿童相见不相识|笑问客从何处来"},
    {"凉州词","王之涣","黄河远上白云间|一片孤城万仞山|羌笛何须怨杨柳|春风不度玉门关"},
    {"出塞","王昌龄","秦时明月汉时关|万里长征人未还|但使龙城飞将在|不教胡马度阴山"},
    {"九月九日忆山东兄弟","王维","独在异乡为异客|每逢佳节倍思亲|遥知兄弟登高处|遍插茱萸少一人"},
    {"赠汪伦","李白","李白乘舟将欲行|忽闻岸上踏歌声|桃花潭水深千尺|不及汪伦送我情"},
    {"黄鹤楼送孟浩然之广陵","李白","故人西辞黄鹤楼|烟花三月下扬州|孤帆远影碧空尽|唯见长江天际流"},
    {"山行","杜牧","远上寒山石径斜|白云生处有人家|停车坐爱枫林晚|霜叶红于二月花"},
    {"清明","杜牧","清明时节雨纷纷|路上行人欲断魂|借问酒家何处有|牧童遥指杏花村"},
    {"江南春","杜牧","千里莺啼绿映红|水村山郭酒旗风|南朝四百八十寺|多少楼台烟雨中"},
    {"小池","杨万里","泉眼无声惜细流|树阴照水爱晴柔|小荷才露尖尖角|早有蜻蜓立上头"},
    {"劝学","荀子","君子曰学不可以已|青取之于蓝而青于蓝|冰水为之而寒于水|不积跬步无以至千里"},
    {"师说","韩愈","古之学者必有师|师者所以传道受业解惑也|人非生而知之者|孰能无惑"},
    {"赤壁赋","苏轼","壬戌之秋七月既望|苏子与客泛舟游于赤壁之下|清风徐来水波不兴|举酒属客诵明月之诗"},
    {"岳阳楼记","范仲淹","庆历四年春滕子京谪守巴陵郡|越明年政通人和百废具兴|先天下之忧而忧|后天下之乐而乐"},
    {"水调歌头","苏轼","明月几时有|把酒问青天|但愿人长久|千里共婵娟"}
};
static const int kPoemCount = int(sizeof(kPoems)/sizeof(kPoems[0]));
static const char* kFormulas[][2] = {
    {"求根公式","x = (-b + sqrt(b^2 - 4ac)) / 2a"},
    {"勾股定理","a^2 + b^2 = c^2"},
    {"球体积","V = 4/3 * pi * r^3"},
    {"导数定义","f'(x) = lim (f(x+h) - f(x)) / h"},
    {"等差数列","a(n) = a(1) + (n-1) * d"},
    {"二项式","(a+b)^2 = a^2 + 2ab + b^2"},
    {"圆面积","S = pi * r^2"},
    {"三角恒等","sin^2(x) + cos^2(x) = 1"},
    {"对数换底","log_a(b) = ln(b) / ln(a)"},
    {"两点距离","d = sqrt((x2-x1)^2 + (y2-y1)^2)"}
};
static const int kFormulaCount = 10;
static const char* kChem[] = {
    "2H2 + O2 = 2H2O", "C + O2 = CO2", "2CO + O2 = 2CO2",
    "CO2 + H2O = H2CO3", "CaCO3 = CaO + CO2", "CaO + H2O = Ca(OH)2",
    "2NaOH + CO2 = Na2CO3 + H2O", "HCl + NaOH = NaCl + H2O",
    "Fe + CuSO4 = FeSO4 + Cu", "Zn + H2SO4 = ZnSO4 + H2",
    "2KMnO4 = K2MnO4 + MnO2 + O2", "2H2O2 = 2H2O + O2",
    "2Al + Fe2O3 = Al2O3 + 2Fe", "Cu + 4HNO3 = Cu(NO3)2 + 2NO2 + 2H2O",
    "4NH3 + 5O2 = 4NO + 6H2O", "NaCl + NH3 + CO2 + H2O = NaHCO3 + NH4Cl",
    "2NaCl + 2H2O = 2NaOH + H2 + Cl2", "CH4 + 2O2 = CO2 + 2H2O",
    "C2H5OH + 3O2 = 2CO2 + 3H2O", "H2SO4 + BaCl2 = BaSO4 + 2HCl",
    "AgNO3 + NaCl = AgCl + NaNO3", "Na2CO3 + 2HCl = 2NaCl + H2O + CO2",
    "Fe2O3 + 6HCl = 2FeCl3 + 3H2O", "SO2 + 2NaOH = Na2SO3 + H2O",
    "N2 + 3H2 = 2NH3", "2SO2 + O2 = 2SO3", "Cl2 + H2O = HCl + HClO",
    "Al(OH)3 + 3HCl = AlCl3 + 3H2O", "CaCO3 + 2HCl = CaCl2 + H2O + CO2",
    "2Mg + CO2 = 2MgO + C"
};
static const int kChemCount = int(sizeof(kChem)/sizeof(kChem[0]));
static const char* kFuncs[] = {
    "sin(x)", "x^2", "|x|", "cos(x)", "tan(x)", "1/x", "sqrt(x)", "x^3", "ln(x)", "exp(x)"};
static const int kFuncCount = 10;
// Seewo-style bubble keyboard for the function tool (6 columns x 5 rows).
static const char* kFuncKeys[] = {
    "7","8","9","(",")","x",
    "4","5","6","+","-","^",
    "1","2","3","*","/",".",
    "0","pi","e","sqrt(","sin(","cos(",
    "abs(","ln(","log(","exp(","tan(","  "
};
static const int kFuncKeyCount = 30;
struct Planet { const char* zh; const char* en; float r; float orbit; int moons; const char* info; };
static const Planet kPlanets[] = {
    {"水星","Mercury",3,45,0,"直径 4879 km · 公转 88 天"},
    {"金星","Venus",6,68,0,"直径 12104 km · 公转 225 天"},
    {"地球","Earth",6.4f,92,1,"直径 12756 km · 公转 365 天"},
    {"火星","Mars",4,120,2,"直径 6792 km · 公转 687 天"},
    {"木星","Jupiter",18,165,95,"直径 142984 km · 公转 12 年"},
    {"土星","Saturn",15,205,146,"直径 120536 km · 公转 29 年"},
    {"天王星","Uranus",10,240,28,"直径 51118 km · 公转 84 年"},
    {"海王星","Neptune",9.6f,272,16,"直径 49528 km · 公转 165 年"},
    {"太阳","Sun",26,0,0,"直径 1392000 km · 恒星"}
};
static const int kPlanetCount = 9;
static const char* kPianoNames[] = {
    "C","C#","D","D#","E","F","F#","G","G#","A","A#","B","C"};
static const bool kPianoBlack[] = {false,true,false,true,false,false,true,false,true,false,true,false,false};
static const int kPianoCount = 13;

// ---------------------------------------------------------------------------
void App::activateTool(int t) {
    toolbox_ = false; more_ = false; popover_ = 0;
    if (t == TK_TIMER) {
        activeTool_ = TK_NONE; timerOpen_ = true; timerLastSec_ = -1;
        if (timerX_ < 0) { timerX_=(W_-timerPanelW())*.5f; timerY_=(H_-timerPanelH())*.5f; }
        toast(T("已打开计时器","Timer opened")); dirty_ = true; return;
    }
    activeTool_ = t;
    if (t != TK_TIMER) timerOpen_ = false;   // tool cards must not sit behind the timer
    if (miniX_ < 0) { miniX_=(W_-560.f*uiScale_)*.5f; miniY_=(H_-400.f*uiScale_)*.5f; }
    if (t == TK_MINDMAP && mindNodes_.empty()) {
        // Node coordinates are SCREEN-absolute (drawn in the overlay painter).
        float cx=(W_-toolCardW())*.5f+toolCardW()*.5f;
        float cy=(H_-toolCardH())*.5f-20.f*uiScale_+toolCardH()*.58f;
        auto mk=[&](float nx,float ny,int par,const char* txt){
            MindNode n; n.x=nx; n.y=ny; n.parent=par;
            snprintf(n.text,sizeof(n.text),"%s",txt); mindNodes_.push_back(n);
        };
        mk(cx,cy,-1,"主题");
        mk(cx-170.f*uiScale_,cy-70.f*uiScale_,0,"分支一");
        mk(cx+170.f*uiScale_,cy-70.f*uiScale_,0,"分支二");
        mk(cx-170.f*uiScale_,cy+70.f*uiScale_,0,"分支三");
        mk(cx+170.f*uiScale_,cy+70.f*uiScale_,0,"分支四");
    }
    if (t == TK_CAMERA) {
        camFrozen_ = false; camZoom_ = 1.f; camBurst_ = 0; camAlbumSel_ = -1;
        camAlbum_.clear();                 // album is SESSION-ONLY: never kept on disk
    }
    if (t == TK_ROLLCALL) {
        rolling_ = false; rollPool_.clear();
        // Restore already-picked numbers from the saved session (config).
        for(int i=1;i<=rollMax_;++i)
            if(std::find(rollHistory_.begin(),rollHistory_.end(),i)==rollHistory_.end())
                rollPool_.push_back(i);
        rollIdx_ = 0;
        if(rollPool_.empty()){ rollHistory_.clear();
            for(int i=1;i<=rollMax_;++i) rollPool_.push_back(i); }
    }
    if (t == TK_FUNCTION) {
        funcEditing_ = false; funcError_ = false; funcZoom_ = 1.f;
        funcInput_[0]=0; funcPanel_=false;
        funcCurves_.clear(); funcSel_=0;      // DEFAULT: empty, add your own
        toolPanelX_ = toolPanelY_ = -1.f;
        funcZoom_=1.f; funcPanX_=funcPanY_=0.f;
        funcTouches_.clear(); funcGesture_=funcPanning_=false;
    }
    dirty_ = true;
}
void App::closeTool() {
    activeTool_ = TK_NONE; toolbox_ = false;
    draggingToolbox_ = draggingMini_ = draggingMind_ = false;
    draggingToolCard_ = draggingToolPanel_ = false;
    touches_.clear(); gesture_ = false; palmActive_ = false;
    rolling_ = false; pianoPlaying_ = false; camBurst_ = 0;
    funcEditing_ = false; funcPanel_ = false;
    funcTouches_.clear(); funcGesture_ = funcPanning_ = false;
    std::vector<std::vector<uint32_t> >().swap(camAlbum_);
    std::vector<uint32_t>().swap(camFrame_); camW_=camH_=0;
    plat_->releaseCapture();
#ifdef __linux__
    malloc_trim(0);
#endif
    dirty_ = true;
}
void App::toolPick(int val) {
    if (val == 900) { toolboxTab_ = 0; dirty_ = true; return; }
    if (val == 901) { toolboxTab_ = 1; dirty_ = true; return; }
    if (val > TK_NONE && val < TK_COUNT) activateTool(val);
}

// ---------------- toolbox window ----------------
void App::drawToolbox(Painter& p) {
    if (!toolbox_) return;
    float s = uiScale_, w = toolboxW(), h = toolboxH();
    float x = toolboxX_ >= 0 ? toolboxX_ : (W_-w)*.5f;
    float y = toolboxY_ >= 0 ? toolboxY_ : (H_-h)*.5f;
    x = clampf(x, 6*s, std::max(6*s, W_-w-6*s));
    y = clampf(y, 6*s, std::max(6*s, H_-h-6*s));
    toolboxX_ = x; toolboxY_ = y;
    p.fillRound(x,y,w,h,16*s,theme(rgba(0x26,0x29,0x31,250), rgba(0xfb,0xfc,0xff,250)));
    p.strokeRound(x,y,w,h,16*s,1.4f*s,withA(kAccent,150));
    p.fillRound(x,y,w,38*s,16*s,withA(kAccent,46));
    p.fillRect(int(x),int(y+24*s),int(w),int(14*s),withA(kAccent,46));
    pushHit({x,y,w-80*s,38*s}, H_TOOLBOX_DRAG, 0);
    p.text(x+18*s, inkTextY(y,38*s,T("教学工具","Teaching tools"),kFontLarge,1.05f),
           T("教学工具","Teaching tools"), kAccent, kFontLarge, 1.05f);
    FRect cr = {x+w-34*s,y+7*s,24*s,24*s}; pushHit(cr,H_TOOLBOX_CLOSE,0);
    drawIcon(p,201,cr.x+12*s,cr.y+12*s,12*s,kSub);
    uint32_t fg = theme(kWhite,rgba(0x1e,0x26,0x32));
    if (toolboxTab_ == 0) {
        float gy = y+46*s, cw = (w-24*s)/5, rh = 74.f*s;
        for (int g=0; g<5; ++g) {
            const ToolGroup& gr = kGroups[g];
            p.text(x+14*s, gy+2*s, T(gr.zh,gr.en), kAccent);
            for (int i=0;i<gr.n;++i) {
                const ToolDef& d = gr.defs[i];
                FRect r = {x+12*s+i*cw, gy+20*s, cw-6*s, 48*s};
                pushHit(r,H_TOOL_PICK,d.id);
                bool hv = hover_==H_TOOL_PICK && hoverVal_==d.id;
                bool on = activeTool_==d.id;
                if (on || hv) p.fillRound(r.x,r.y,r.w,r.h,8*s,withA(kAccent,hv?60:34));
                drawIcon(p,d.icon,r.x+r.w*.5f,r.y+17*s,17*s,(on||hv)?kAccent:fg);
                const char* lab=T(d.zh,d.en);
                int px=std::max(8,int(std::lround(kFontSmall.px*.78f)));
                float ts=float(px)/float(kFontSmall.px);
                float tw=p.textW(lab,kFontSmall,ts);
                if(tw>r.w-4*s){px=std::max(8,int(px*(r.w-4*s)/tw));ts=float(px)/float(kFontSmall.px);tw=p.textW(lab,kFontSmall,ts);}
                float ix0=0,iy0=0,ix1=tw,iy1=0;
                textInkBox(lab,px,&ix0,&iy0,&ix1,&iy1);
                p.text(r.x+r.w*.5f-(ix0+ix1)*.5f,r.y+37*s-(iy0+iy1)*.5f,lab,(on||hv)?kAccent:kSub,kFontSmall,ts);
            }
            gy += rh;
            if (g<4) p.fillRect(int(x+14*s),int(gy-8*s),int(w-28*s),1,theme(rgba(0x4a,0x51,0x5e),rgba(0xd8,0xe0,0xeb)));
        }
    } else {
        const char* t=T("暂无自定义工具","No custom tools yet");
        p.text(inkTextX(x,w,t,kFontLarge,1.15f), y+190*s, t, fg, kFontLarge, 1.15f);
        const char* h2=T("仅提供本机可用的工具","Local offline tools only");
        p.text(inkTextX(x,w,h2,kFontSmall,.95f), y+228*s, h2, kSub);
    }
    float by=y+h-48*s, bw=(w-24*s)*.5f;
    for (int i=0;i<2;++i) {
        FRect r={x+12*s+i*bw,by,bw-6*s,36*s};
        pushHit(r,H_TOOL_PICK,900+i);
        bool on=toolboxTab_==i;
        if(on) p.fillRound(r.x,r.y,r.w,r.h,8*s,withA(kAccent,72));
        else p.fillRound(r.x,r.y,r.w,r.h,8*s,theme(rgba(0x33,0x38,0x42),rgba(0xec,0xf1,0xf8)));
        drawButton(p,r,i==0?T("精品工具","Featured"):T("自定义工具","Custom"),
                   on?kAccent:fg,rgba(0,0,0,0),on);
    }
}

// ---------------- board-in-board overlay ----------------
void App::drawToolOverlay(Painter& p) {
    float s=uiScale_;
    if (activeTool_==TK_CAMERA) {
        // FULL-SCREEN presenter (Honghe-style): live view on the left, photo
        // album on the RIGHT, capture strip along the bottom. Photos live only
        // in memory and are discarded on exit -- nothing is written to disk.
        p.fillRect(0,0,W_,H_,rgba(0x0b,0x0e,0x14,255));
        float aw=184.f*s, ax=W_-aw-12*s, ay=54*s;
        float vx=12*s, vy=54*s, vw=ax-20*s, vh=H_-54*s-86*s;
        p.fillRound(vx,vy,vw,vh,10*s,rgba(0x00,0x00,0x00,255));
        p.strokeRound(vx,vy,vw,vh,10*s,1.2f*s,withA(kAccent,110));
        const uint32_t* img=nullptr; int iw=0,ih=0;
        if(camAlbumSel_>=0 && camAlbumSel_<(int)camAlbum_.size() && !camAlbum_.empty()) {
            img=camAlbum_[size_t(camAlbumSel_)].data(); iw=176; ih=132;
        } else if(camW_>0 && camH_>0 && camFrame_.size()==size_t(camW_)*camH_) {
            img=camFrame_.data(); iw=camW_; ih=camH_;
        }
        if(img){
            p.setClip(int(vx+2*s),int(vy+2*s),int(vw-4*s),int(vh-4*s));
            p.blitScaled(img,iw,ih,vx+2*s,vy+2*s,vw-4*s,vh-4*s,
                         camAlbumSel_>=0?1.f:camZoom_);
            p.clearClip();
        }
        p.text(vx+14*s,vy+10*s,
               camAlbumSel_>=0 ? T("图集预览 · 再点缩略图返回","Album preview") :
               camDesktopFallback_ ? T("未检测到摄像头 · 合成演示画面","No camera · demo scene") :
               T("视频展台 · 本机画面","Presenter · local camera"),
               kAccent,kFontSmall,1.f);
        if(!img){
            const char* t=T("等待画面...","Waiting for a frame...");
            p.text(inkTextX(vx,vw,t,kFontLarge,1.1f),vy+vh*.45f,t,kSub,kFontLarge,1.1f);
        }
        if(camFrozen_){
            p.fillRound(vx+vw-110*s,vy+10*s,96*s,28*s,8*s,rgba(0xf5,0x76,0x7e,230));
            p.text(vx+vw-98*s,vy+16*s,T("已冻结","FROZEN"),rgba(0x1e,0x26,0x32),kFontSmall,.9f);
        }
        // ---- right-side album ----
        p.fillRound(ax,ay,aw,H_-ay-86*s,10*s,theme(rgba(0x1d,0x21,0x29,255),rgba(0xf2,0xf5,0xfa,255)));
        p.strokeRound(ax,ay,aw,H_-ay-86*s,10*s,1.f,withA(kAccent,110));
        p.text(ax+12*s,ay+8*s,T("图集","Album"),kAccent,kFontLarge,1.f);
        char cnt[32]; snprintf(cnt,sizeof(cnt),"%d",int(camAlbum_.size()));
        p.text(ax+aw-12*s-p.textW(cnt,kFontSmall,1.f),ay+12*s,cnt,kSub);
        float tw2=aw-20*s, th2=104*s, ty0=ay+38*s;
        int per=5;
        int off=clampf(camAlbumOff_,0,std::max(0,int(camAlbum_.size())-per));
        camAlbumOff_=off;
        for(int i=0;i<per && off+i<(int)camAlbum_.size();++i){
            int idx=off+i;
            FRect r={ax+10*s,ty0+i*(th2+6*s),tw2,th2};
            pushHit(r,H_TOOL_ITEM,300+idx);
            const auto& ph=camAlbum_[size_t(idx)];
            if(ph.size()==size_t(176)*132){
                p.setClip(int(r.x+2*s),int(r.y+2*s),int(r.w-4*s),int(r.h-4*s));
                p.blitScaled(ph.data(),176,132,r.x+2*s,r.y+2*s,r.w-4*s,r.h-4*s);
                p.clearClip();
            }
            p.strokeRound(r.x,r.y,r.w,r.h,7*s,camAlbumSel_==idx?2.f*s:1.f,
                          camAlbumSel_==idx?kAccent:withA(kSub,140));
            char n[16]; snprintf(n,sizeof(n),"%d",idx+1);
            p.text(r.x+6*s,r.y+4*s,n,kAccent,kFontSmall,.85f);
        }
        if(camAlbum_.empty()){
            const char* t=T("拍照后显示在这里","Photos appear here");
            p.text(ax+10*s,ty0+40*s,t,kSub,kFontSmall,.85f);
        }
        float aby=ay+H_-ay-86*s-34*s;
        auto ab=[&](FRect r,const char* lab,int v,bool on){
            pushHit(r,H_TOOL_ITEM,v);
            drawButton(p,r,lab,on?rgba(0x10,0x28,0x2a):theme(kWhite,rgba(0x1e,0x26,0x32)),
                       on?kAccent:theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),on);
        };
        ab({ax+10*s,aby,(aw-24*s)*.5f,28*s},T("上翻","Up"),120,false);
        ab({ax+14*s+(aw-24*s)*.5f,aby,(aw-24*s)*.5f,28*s},T("下翻","Down"),121,false);
        // ---- bottom capture strip ----
        float by=H_-76*s, bh=60*s;
        p.fillRound(12*s,by,W_-24*s,bh,12*s,theme(rgba(0x1d,0x21,0x29,255),rgba(0xf2,0xf5,0xfa,255)));
        p.strokeRound(12*s,by,W_-24*s,bh,12*s,1.f,withA(kAccent,110));
        auto cb=[&](float cx,float cw,const char* lab,int v,bool on){
            FRect r={cx,by+12*s,cw,36*s};
            pushHit(r,H_TOOL_ITEM,v);
            drawButton(p,r,lab,on?rgba(0x10,0x28,0x2a):theme(kWhite,rgba(0x1e,0x26,0x32)),
                       on?kAccent:theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),on);
        };
        float cx=24*s;
        cb(cx,110*s,T("拍照","Photo"),100,false); cx+=118*s;
        cb(cx,110*s,camBurst_>0?T("停止连拍","Stop burst"):T("连拍","Burst"),101,camBurst_>0); cx+=118*s;
        cb(cx,96*s,camFrozen_?T("继续","Resume"):T("冻结","Freeze"),102,camFrozen_); cx+=104*s;
        cb(cx,72*s,T("缩小","−"),103,false); cx+=80*s;
        cb(cx,72*s,T("放大","+"),104,false); cx+=80*s;
        cb(cx,88*s,T("复位","Reset"),105,false); cx+=96*s;
        cb(cx,110*s,T("清空图集","Clear"),106,false); cx+=118*s;
        cb(cx,96*s,T("退出","Exit"),107,false); cx+=104*s;
        char info[64]; snprintf(info,sizeof(info),"%.0f%%  %d %s",camZoom_*100,
            int(camAlbum_.size()),T("张","photos"));
        p.text(cx+10*s,inkTextY(by,bh,info,kFontSmall,1.f),info,kAccent,kFontSmall,1.f);
        return;
    }
    // Mini-board is now a normal floating tool CARD (see drawToolCard),
    // not a full-screen dimmed overlay: no more twitching, same drag/close
    // chrome and passthrough behaviour as every other tool.
    return;
}

// ---------------- top exit strip ----------------
// REMOVED: no tool-name banner, no "exit tool" capsule at the top.
// Every tool closes via Esc, its own close button, or an in-panel exit button.
float App::toolBarW() const { return 0.f; }
void App::drawToolBar(Painter&) {}

// ---------------- common card helpers ----------------
// Buttons are lambdas inside the member function so they can use pushHit /
// drawButton / theme without exposing private state to free functions.
// ---------------- tool card ----------------
void App::drawToolCard(Painter& p) {
    if (activeTool_==TK_NONE || activeTool_==TK_TIMER || activeTool_==TK_CAMERA) return;
    float s=uiScale_, w=toolCardW(), h=toolCardH();
    float x=toolCardX_>=0?toolCardX_:(W_-w)*.5f;
    float y=toolCardY_>=0?toolCardY_:(H_-h)*.5f-20.f*s;
    p.fillRound(x,y,w,h,14*s,theme(rgba(0x26,0x29,0x31,248),rgba(0xfb,0xfc,0xff,248)));
    p.strokeRound(x,y,w,h,14*s,1.4f*s,withA(kAccent,140));
    p.fillRound(x,y,w,40*s,14*s,withA(kAccent,40));
    p.fillRect(int(x),int(y+26*s),int(w),int(14*s),withA(kAccent,40));
    pushHit({x,y,w-40*s,40*s}, H_TOOL_CARD_DRAG, 0);
    p.text(x+16*s,inkTextY(y,40*s,toolTitle(activeTool_),kFontLarge,1.05f),
           toolTitle(activeTool_),kAccent,kFontLarge,1.05f);
    FRect cr={x+w-34*s,y+8*s,24*s,24*s}; pushHit(cr,H_TOOL_CLOSE,0);
    drawIcon(p,201,cr.x+12*s,cr.y+12*s,12*s,kSub);
    uint32_t fg=theme(kWhite,rgba(0x1e,0x26,0x32));
    float bx=x+w*.5f, by=y+h*.5f, cw=w-32*s;
    auto btn=[&](FRect r,const char* lab,bool on,int val){
        pushHit(r,H_TOOL_ITEM,val);
        uint32_t f = on ? rgba(0x10,0x28,0x2a) : theme(kWhite,rgba(0x1e,0x26,0x32));
        uint32_t bg = on ? kAccent : theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6));
        drawButton(p,r,lab,f,bg,on);
    };
    auto arrows=[&](float ay){
        btn({x+16*s,ay,110*s,32*s},T("上一个","Prev"),false,101);
        btn({x+w-126*s,ay,110*s,32*s},T("下一个","Next"),false,100);
    };
    switch(activeTool_) {
    case TK_MINIBOARD: {
        // Floating card exactly like other tools: title bar (drag), close X,
        // theme-aware chrome. Board area is a white inset that shows the
        // current page/scene ink and accepts strokes with the current pen.
        FRect br = miniBoardRect();
        p.fillRound(br.x,br.y,br.w,br.h,9*s,theme(rgba(0xf7,0xf9,0xfd,255),rgba(0xff,0xff,0xff,255)));
        p.strokeRound(br.x,br.y,br.w,br.h,9*s,1.f,withA(kAccent,90));
        p.setClip(int(br.x),int(br.y),int(br.w),int(br.h)); p.setMaxBlend(true);
        for(const Stroke& st:miniInk_) {
            Stroke q=st;
            for(InkPoint& ip:q.pts){ ip.x+=br.x; ip.y+=br.y; }
            drawStroke(p,q);
        }
        if(miniDrawing_) { Stroke q=mini_;
            for(InkPoint& ip:q.pts){ ip.x+=br.x; ip.y+=br.y; }
            drawStroke(p,q,true); }
        p.setMaxBlend(false); p.clearClip();
        const char* hint=T("用当前画笔在框内书写 · 拖动标题栏移动","Write inside · drag the title bar");
        p.text(x+16*s,inkTextY(y+h-30*s,24*s,hint,kFontSmall,.85f),hint,kSub,kFontSmall,.85f);
        btn({x+w-110*s,y+h-36*s,96*s,28*s},T("清空板","Clear"),false,116);
        break;
    }
    case TK_ROLLCALL: {
        // Student NUMBER instead of a name. Non-repeating draw from a pool.
        char num[24]; snprintf(num,sizeof(num),"%02d",rollIdx_);
        bigText(p,num,bx,y+150*s,5.f,rolling_?kSub:fg,cw);
        p.text(inkTextX(x,w,T("学号","Student No."),kFontSmall,1.1f),y+215*s,
               T("学号","Student No."),kAccent,kFontSmall,1.1f);
        char info[80]; snprintf(info,sizeof(info),T("已点 %d / %d  ·  剩余 %d","Picked %d / %d  ·  Left %d"),
                                int(rollHistory_.size()),rollMax_,int(rollPool_.size()));
        p.text(inkTextX(x,w,info,kFontSmall,1.f),y+255*s,info,kSub);
        btn({x+110*s,y+295*s,150*s,36*s},rolling_?T("停止","Stop"):T("开始点学号","Start"),rolling_,105);
        btn({x+w-260*s,y+295*s,150*s,36*s},T("重置","Reset"),false,104);
        char cap[48]; snprintf(cap,sizeof(cap),T("班级人数 %d","Class size %d"),rollMax_);
        p.text(inkTextX(x,w,cap,kFontSmall,1.f),y+345*s,cap,kAccent,kFontSmall,1.f);
        btn({x+60*s,y+370*s,110*s,30*s},"− 5",false,107);
        btn({x+180*s,y+370*s,110*s,30*s},"− 1",false,101);
        btn({x+w-290*s,y+370*s,110*s,30*s},"+ 1",false,100);
        btn({x+w-170*s,y+370*s,110*s,30*s},"+ 5",false,108);
        break;
    }
    case TK_HANZI: {
        static const char* hz[]={"一","二","三","四","五","六","七","八","九","十"};
        static const char* py[]={"yi","er","san","si","wu","liu","qi","ba","jiu","shi"};
        bigText(p,hz[hzIdx_],bx,y+150*s,4.f,fg,cw);
        bigText(p,py[hzIdx_],bx,y+220*s,1.8f,kAccent,cw);
        char n[32]; snprintf(n,sizeof(n),"%d / 10",hzIdx_+1);
        p.text(inkTextX(x,w,n,kFontSmall,1.f),y+270*s,n,kSub);
        arrows(y+300*s);
        break;
    }
    case TK_PINYIN: {
        static const char* py[]={"a","o","e","i","u","v","b","p","m","f","d","t","n","l","g","k","h","j","q","x"};
        for(int i=0;i<20;++i) {
            FRect r={x+16*s+(i%5)*(cw/5),y+56*s+(i/5)*36*s,cw/5-6*s,30*s};
            btn(r,py[i],pinyinIdx_==i,200+i);
        }
        bigText(p,py[pinyinIdx_],bx,y+265*s,3.f,kAccent,cw);
        break;
    }
    case TK_POEM: {
        // 正文铺满主体 + 右栏诗词库（参考 ParkerEasiNote 古诗工具结构）
        float lw=180.f*s, px=x+16*s, pw=w-lw-32*s;
        p.fillRound(px,y+52*s,pw,h-110*s,9*s,withA(kAccent,12));
        const char* rec=kPoems[poemIdx_][2];
        char line[128]; int li=0; const char* q=rec;
        while(*q) {
            int k=0; while(*q && *q!='|' && k<120){line[k++]=*q++;} line[k]=0; if(*q=='|')q++;
            bigText(p,line,px+pw*.5f,y+100*s+li*44.f*s,1.55f,li==0?kAccent:fg,pw-16*s);
            if(++li>=4) break;
        }
        p.text(px+pw*.5f-p.textW(kPoems[poemIdx_][1],kFontSmall,1.f)*.5f,y+52*s+li*44.f*s+18.f*s,
               kPoems[poemIdx_][1],kSub,kFontSmall,1.f);
        float lx=px+pw+12*s;
        p.text(lx,y+52*s,T("诗词库","Poems"),kAccent);
        int start=clampf(poemIdx_-3,0,std::max(0,kPoemCount-6));
        for(int i=0;i<6 && start+i<kPoemCount;++i) {
            FRect r={lx,y+76*s+i*44*s,lw,38*s};
            btn(r,kPoems[start+i][0],poemIdx_==start+i,200+start+i);
        }
        btn({lx,y+352*s,lw*.5f-3*s,32*s},T("上翻","Prev"),false,101);
        btn({lx+lw*.5f+3*s,y+352*s,lw*.5f-3*s,32*s},T("下翻","Next"),false,100);
        break;
    }
    case TK_GEOMETRY: {
        const char* nm[]={"三角形","正方形","圆形"}; const char* ne[]={"Triangle","Square","Circle"};
        for(int i=0;i<3;++i) btn({x+16*s+i*(cw/3),y+330*s,cw/3-8*s,34*s},T(nm[i],ne[i]),geometryIdx_==i,200+i);
        float gx=bx, gy=y+190*s, k=75.f*s;
        uint32_t g=kAccent;
        if(geometryIdx_==0){p.line(gx-k,gy+k,gx,gy-k,2.4f*s,g);p.line(gx,gy-k,gx+k,gy+k,2.4f*s,g);p.line(gx+k,gy+k,gx-k,gy+k,2.4f*s,g);}
        else if(geometryIdx_==1) p.strokeRound(gx-k,gy-k,2*k,2*k,4*s,2.4f*s,g);
        else p.strokeCircle(gx,gy,k,2.4f*s,g);
        p.text(inkTextX(x,w,T("点击切换图形","Tap to switch shape"),kFontSmall,.95f),y+285*s,
               T("点击切换图形","Tap to switch shape"),kSub);
        break;
    }
    case TK_FUNCTION: {
        // Seewo-style: type your own expression, keep MULTIPLE curves,
        // zoom the view in/out. Expressions are compiled to RPN once.
        float lw=160.f*s, gx=x+16*s+lw+10*s, gy=y+52*s;
        float gw=w-lw-34*s, gh=h-160*s;
        p.text(x+16*s,y+46*s,T("函数列表","Curves"),kAccent);
        for(size_t i=0;i<funcCurves_.size() && i<6;++i){
            FRect r={x+16*s,y+68*s+i*34*s,lw,29*s};
            btn(r,funcCurves_[i].expr,int(i)==funcSel_,200+int(i));
            if(!funcCurves_[i].on) p.fillRect(int(r.x+2*s),int(r.y+r.h*.5f),int(r.w-4*s),1,withA(kSub,180));
        }
        if(funcCurves_.size()<6){
            FRect ir={x+16*s,y+68*s+funcCurves_.size()*34*s,lw,34*s};
            pushHit(ir,H_TOOL_ITEM,110);
            p.fillRound(ir.x,ir.y,ir.w,ir.h,6*s,withA(kAccent,funcEditing_?46:18));
            p.strokeRound(ir.x,ir.y,ir.w,ir.h,6*s,funcEditing_?1.6f*s:1.f,
                          funcError_?rgba(0xf5,0x76,0x7e):withA(kAccent,funcEditing_?220:90));
            char shown[80]; snprintf(shown,sizeof(shown),"%s",funcInput_[0]?funcInput_:T("+ 输入函数","+ type f(x)"));
            p.text(ir.x+6*s,inkTextY(ir.y,ir.h,shown,kFontSmall,.9f),shown,
                   funcInput_[0]?fg:(funcError_?rgba(0xf5,0x76,0x7e):kSub),kFontSmall,.9f);
            if(funcEditing_ && std::fmod(t_,1.0)<.5){
                float cx0=ir.x+8*s+p.textW(shown,kFontSmall,.9f);
                p.fillRect(int(cx0),int(ir.y+8*s),int(1.4f*s),int(ir.h-16*s),kAccent);
            }
        }
        btn({x+16*s,y+h-108*s,lw,32*s},T("+ 添加函数(输入面板)","+ Add function"),false,111);
        btn({x+16*s,y+h-72*s,74*s,28*s},T("删除","Del"),false,112);
        btn({x+96*s,y+h-72*s,74*s,28*s},T("显隐","Show"),false,115);
        // (empty-state hint lives in the plot area; the input box occupies y+68*s)
        // ---- plot ----
        p.fillRound(gx,gy,gw,gh,8*s,theme(rgba(0x1b,0x1f,0x27,230),rgba(0xf2,0xf6,0xfc,230)));
        p.strokeRound(gx,gy,gw,gh,8*s,1.f,withA(kAccent,90));
        for(int i=1;i<8;++i) p.line(gx+i*gw/8,gy,gx+i*gw/8,gy+gh,1.f,theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
        for(int i=1;i<6;++i) p.line(gx,gy+i*gh/6,gx+gw,gy+i*gh/6,1.f,theme(rgba(0x45,0x4c,0x58),rgba(0xd8,0xe0,0xeb)));
        p.line(gx,gy+gh*.5f,gx+gw,gy+gh*.5f,1.4f*s,kSub);
        p.line(gx+gw*.5f,gy,gx+gw*.5f,gy+gh,1.4f*s,kSub);
        // Axis NUMBERS: x spans ±4/funcZoom_, y spans ±2.5/funcZoom_.
        // Drawn before clipping so labels never get cut at the plot edges.
        char tick[24];
        for(int i=0;i<=8;++i){
            if(i==4) continue;
            double xv = double(i-4)/funcZoom_ + funcPanX_;
            snprintf(tick,sizeof(tick),"%.2g",xv);
            float tx = clampf(gx+i*gw/8+2.f*s, gx+2*s, gx+gw-p.textW(tick,kFontSmall,.7f)-2*s);
            p.text(tx,gy+gh*.5f+3.f*s,tick,kSub,kFontSmall,.7f);
        }
        for(int j=0;j<=6;++j){
            if(j==3) continue;
            double yv = double(3-j)*5.0/6.0/funcZoom_ + funcPanY_;
            snprintf(tick,sizeof(tick),"%.2g",yv);
            float ty = clampf(gy+j*gh/6-8.f*s, gy+1*s, gy+gh-12.f*s);
            p.text(gx+3.f*s,ty,tick,kSub,kFontSmall,.7f);
        }
        {
            // Origin label follows the panned view instead of staying glued
            // to the geometric centre of the plot.
            float ox = clampf(gx+gw*.5f-funcPanX_*funcZoom_*gw/8.f+4.f*s,
                              gx+2.f*s, gx+gw-14.f*s);
            float oy = clampf(gy+gh*.5f+funcPanY_*gh*.20f*funcZoom_+3.f*s,
                              gy+2.f*s, gy+gh-13.f*s);
            p.text(ox,oy,"0",kSub,kFontSmall,.7f);
        }
        p.setClip(int(gx),int(gy),int(gw),int(gh));
        for(size_t ci=0;ci<funcCurves_.size();++ci){
            const FuncCurve& fc=funcCurves_[ci];
            if(!fc.on||fc.rpn.empty()) continue;
            uint32_t col=fc.color?fc.color:kCurveColors[ci%6];
            bool prev=false; float py=0;
            for(int i=0;i<180;++i){
                float u=float(i)/179.f, z=(u-.5f)*8.f/funcZoom_ + funcPanX_;
                bool ok=false; double v=evalRpn(fc.rpn,z,ok);
                float yv=gy+gh*.5f-(float(v)-funcPanY_)*gh*.20f*funcZoom_;
                if(ok && std::isfinite(yv) && yv>gy-gh*3 && yv<gy+gh*4){
                    float xx=gx+u*gw;
                    if(prev && std::fabs(yv-py)<gh*.85f)
                        p.line(xx-(gw/179.f),py,xx,yv,(int(ci)==funcSel_?2.6f:2.f)*s,col);
                    prev=true; py=yv;
                } else prev=false;
            }
        }
        p.clearClip();
        if(funcCurves_.empty()){
            const char* eh=T("点击「添加函数」开始","Tap Add function to start");
            p.text(gx+gw*.5f-p.textW(eh,kFontLarge,1.f)*.5f,gy+gh*.5f-10.f*s,eh,kSub,kFontLarge,1.f);
        }
        char zinfo[80]; snprintf(zinfo,sizeof(zinfo),"%.2fx  |  %d %s",
            funcZoom_,int(funcCurves_.size()),T("条曲线","curves"));
        p.text(gx+10*s,gy+gh+8*s,zinfo,kAccent,kFontSmall,1.f);
        btn({x+w-278*s,y+h-46*s,80*s,32*s},T("复位","Reset"),false,116);
        btn({x+w-190*s,y+h-46*s,80*s,32*s},T("缩小","Zoom −"),false,114);
        btn({x+w-102*s,y+h-46*s,80*s,32*s},T("放大","Zoom +"),false,113);
        break;
    }
    case TK_FORMULA: {
        float lw=190.f*s;
        p.text(x+16*s,y+50*s,T("常用公式","Templates"),kAccent);
        for(int i=0;i<kFormulaCount && i<9;++i) {
            FRect r={x+16*s,y+74*s+i*34*s,lw,29*s};
            btn(r,kFormulas[i][0],formulaIdx_==i,200+i);
        }
        float fx=x+lw+24*s, fw=w-lw-40*s;
        p.fillRound(fx,y+80*s,fw,180*s,10*s,withA(kAccent,14));
        bigText(p,kFormulas[formulaIdx_][1],fx+fw*.5f,y+160*s,1.6f,fg,fw-20*s);
        p.text(fx+12*s,y+230*s,T("可直接照此板书","Copy onto the board"),kSub);
        arrows(y+h-46*s);
        break;
    }
    case TK_CHEMISTRY: {
        float lw=150.f*s;
        p.text(x+16*s,y+50*s,T("方程式","Equations"),kAccent);
        int start=clampf(chemIdx_-3,0,std::max(0,kChemCount-8));
        for(int i=0;i<8 && start+i<kChemCount;++i) {
            FRect r={x+16*s,y+74*s+i*34*s,lw,29*s};
            char shortn[24]; snprintf(shortn,sizeof(shortn),"%02d",start+i+1);
            btn(r,shortn,chemIdx_==start+i,200+start+i);
        }
        float fx=x+lw+24*s, fw=w-lw-40*s;
        p.fillRound(fx,y+80*s,fw,170*s,10*s,withA(kAccent,14));
        bigText(p,kChem[chemIdx_],fx+fw*.5f,y+160*s,1.5f,fg,fw-20*s);
        char num[32]; snprintf(num,sizeof(num),"%d / %d",chemIdx_+1,kChemCount);
        p.text(fx+12*s,y+225*s,num,kAccent,kFontSmall,1.f);
        arrows(y+h-46*s);
        break;
    }
    case TK_PLANETS: {
        float cx=x+w*.40f, cy=y+210*s;
        p.setClip(int(x+4*s),int(y+44*s),int(w-8*s),int(h-90*s));
        for(int i=0;i<kPlanetCount-1;++i) {
            const Planet& pl=kPlanets[i];
            float ang=planetSpin_*(1.f+i*.18f)+i*.85f;
            float ox=cx+std::cos(ang)*pl.orbit*1.05f*s, oy=cy+std::sin(ang)*pl.orbit*.52f*s;
            p.strokeCircle(cx,cy,pl.orbit*1.05f*s,1.f,withA(kSub,45));
            bool on=planetIdx_==i;
            p.fillCircle(ox,oy,pl.r*s,on?kAccent:accentTint(rgba(0x5b,0x9c,0xff),.35f));
            p.strokeCircle(ox,oy,pl.r*s,on?2.f*s:1.f,on?kWhite:withA(kSub,120));
            FRect r={ox-12*s,oy-12*s,24*s,24*s}; pushHit(r,H_TOOL_ITEM,500+i);
        }
        p.fillCircle(cx,cy,26.f*s,rgba(0xff,0xc7,0x4d,255));
        p.glow(cx,cy,42.f*s,rgba(0xff,0xc7,0x4d,70));
        p.clearClip();
        const Planet& pl=kPlanets[planetIdx_];
        float px=x+w-190.f*s;
        bigText(p,T(pl.zh,pl.en),px+80*s,y+110*s,1.7f,kAccent,170*s);
        p.text(px,y+160*s,pl.info,kSub,kFontSmall,.95f);
        char m[48]; snprintf(m,sizeof(m),T("卫星 %d 颗","Moons %d"),pl.moons);
        p.text(px,y+190*s,m,fg,kFontSmall,1.f);
        btn({px,y+250*s,150*s,32*s},T("上一颗","Prev"),false,101);
        btn({px,y+292*s,150*s,32*s},T("下一颗","Next"),false,100);
        break;
    }
    case TK_MINDMAP: {
        float mnx=x+16*s, mny=y+52*s, mnw=w-32*s, mnh=h-110*s;
        p.setClip(int(mnx),int(mny),int(mnw),int(mnh));
        for(size_t i=0;i<mindNodes_.size();++i) {
            const MindNode& nd=mindNodes_[i];
            if(nd.parent>=0 && size_t(nd.parent)<mindNodes_.size()) {
                const MindNode& pa=mindNodes_[size_t(nd.parent)];
                p.line(pa.x,pa.y,nd.x,nd.y,1.8f*s,withA(kAccent,140));
            }
        }
        for(size_t i=0;i<mindNodes_.size();++i) {
            const MindNode& nd=mindNodes_[i];
            float nw=92.f*s, nh=34.f*s;
            FRect r={nd.x-nw*.5f,nd.y-nh*.5f,nw,nh};
            p.fillRound(r.x,r.y,r.w,r.h,9*s,int(i)==mindSel_?kAccent:theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)));
            p.strokeRound(r.x,r.y,r.w,r.h,9*s,1.2f*s,withA(kAccent,int(i)==mindSel_?255:110));
            const char* lab=nd.text;
            bigText(p,lab,nd.x,nd.y,1.f,int(i)==mindSel_?rgba(0x10,0x28,0x2a):fg,nw-8*s);
            pushHit(r,H_TOOL_ITEM,400+int(i));
        }
        p.clearClip();
        btn({x+16*s,y+h-46*s,120*s,32*s},T("加子节点","Add node"),false,102);
        btn({x+146*s,y+h-46*s,120*s,32*s},T("删除","Delete"),false,103);
        btn({x+276*s,y+h-46*s,120*s,32*s},T("重置","Reset"),false,104);
        p.text(x+410*s,y+h-42*s,T("拖动节点移动","Drag nodes"),kSub);
        break;
    }
    case TK_PIANO: {
        float kx=x+40.f*s, ky=y+90*s, kw=w-80.f*s, kh=170.f*s;
        float whiteW=kw/8.f;
        int white=0;
        for(int i=0;i<kPianoCount;++i) {
            bool black=kPianoBlack[i];
            float px=black?kx+(white-.5f)*whiteW:kx+white*whiteW;
            float pw=black?whiteW*.62f:whiteW-2.f*s;
            float ph=black?kh*.62f:kh;
            bool on=pianoPlaying_ && pianoPlayIdx_>=0 && pianoPlayIdx_<(int)pianoNotes_.size() && pianoNotes_[size_t(pianoPlayIdx_)]==i;
            FRect r={px,ky,pw,ph};
            pushHit(r,H_TOOL_ITEM,300+i);
            p.fillRound(r.x,r.y,r.w,r.h,4*s,on?kAccent:(black?rgba(0x21,0x26,0x30):theme(rgba(0xe9,0xee,0xf6),rgba(0xf8,0xfa,0xfe))));
            p.strokeRound(r.x,r.y,r.w,r.h,4*s,1.f,withA(kAccent,black?90:160));
            p.text(px+pw*.5f-p.textW(kPianoNames[i],kFontSmall,.8f)*.5f,ky+ph-22.f*s,
                   kPianoNames[i],black?rgba(0xd8,0xe0,0xeb):rgba(0x4a,0x55,0x66),kFontSmall,.8f);
            if(!black) white++;
        }
        char n[64]; snprintf(n,sizeof(n),T("已录 %d 个音","%d notes"),int(pianoNotes_.size()));
        p.text(x+40.f*s,y+280*s,n,fg,kFontSmall,1.05f);
        btn({x+40.f*s,y+320*s,120*s,32*s},T("回放","Replay"),false,105);
        btn({x+170*s,y+320*s,120*s,32*s},T("清空","Clear"),false,104);
        btn({x+300*s,y+320*s,140*s,32*s},T("导出 WAV","Export WAV"),false,106);
        break;
    }
    default: break;
    }
}

// ---------------- item actions ----------------
void App::toolItem(int val) {
    switch(activeTool_) {
    case TK_MINIBOARD: if(val==116){ miniInk_.clear(); mini_=Stroke(); miniDrawing_=false; } break;
    case TK_ROLLCALL:
        if(val==105){
            if(rolling_){
                rolling_=false;
                // Commit the shown number: remove it from the pool (no repeats).
                auto it=std::find(rollPool_.begin(),rollPool_.end(),rollIdx_);
                if(it!=rollPool_.end()){ rollHistory_.push_back(rollIdx_); rollPool_.erase(it); }
            } else {
                if(rollPool_.empty()){ rollPool_.clear(); rollHistory_.clear();
                    for(int i=1;i<=rollMax_;++i) rollPool_.push_back(i); }
                rolling_=true; rollNext_=0;
            }
        }
        else if(val==104){ rollHistory_.clear(); rollPool_.clear(); rollIdx_=0; rolling_=false;
            for(int i=1;i<=rollMax_;++i) rollPool_.push_back(i); }
        else if(val==100||val==101||val==107||val==108){
            int d = val==100?1 : val==101?-1 : val==107?-5 : 5;
            int nm = clampf(rollMax_+d,10,60);
            if(nm!=rollMax_){
                rollMax_=nm;
                // Keep the already-picked numbers that are still in range.
                rollHistory_.erase(std::remove_if(rollHistory_.begin(),rollHistory_.end(),
                    [&](int q){return q>rollMax_;}),rollHistory_.end());
                rollPool_.clear(); rolling_=false; rollIdx_=0;
                for(int i=1;i<=rollMax_;++i)
                    if(std::find(rollHistory_.begin(),rollHistory_.end(),i)==rollHistory_.end())
                        rollPool_.push_back(i);
            }
        }
        break;
    case TK_CAMERA:
        if(val==100) toolCameraShot();
        else if(val==101) camBurst_ = camBurst_>0 ? 0 : 4;
        else if(val==102) camFrozen_=!camFrozen_;
        else if(val==103) camZoom_=clampf(camZoom_/1.25f,1.f,4.f);
        else if(val==104) camZoom_=clampf(camZoom_*1.25f,1.f,4.f);
        else if(val==105) camZoom_=1.f;
        else if(val==106){ camAlbum_.clear(); camAlbumSel_=-1; camAlbumOff_=0; camBurst_=0; }
        else if(val==107){ closeTool(); return; }
        else if(val==120) camAlbumOff_=std::max(0,camAlbumOff_-5);
        else if(val==121) camAlbumOff_=std::min(std::max(0,int(camAlbum_.size())-5),camAlbumOff_+5);
        else if(val>=300) { int i=val-300;
            camAlbumSel_ = (camAlbumSel_==i) ? -1 : i;
            if(camAlbumSel_>=0) camFrozen_=false; }
        break;
    case TK_HANZI:
        if(val==100) hzIdx_=(hzIdx_+1)%10; else if(val==101) hzIdx_=(hzIdx_+9)%10; break;
    case TK_PINYIN: if(val>=200) pinyinIdx_=clampf(val-200,0,19); break;
    case TK_POEM:
        if(val==100) poemIdx_=(poemIdx_+1)%kPoemCount;
        else if(val==101) poemIdx_=(poemIdx_+kPoemCount-1)%kPoemCount;
        else if(val>=200) poemIdx_=clampf(val-200,0,kPoemCount-1);
        break;
    case TK_GEOMETRY: if(val>=200) geometryIdx_=clampf(val-200,0,2); break;
    case TK_FUNCTION:
        if(val>=600 && val<600+kFuncKeyCount) funcKey(val-600);
        else if(val==590){ funcPanel_=false; funcEditing_=false; funcError_=false; }
        else if(val==591){ size_t n=strlen(funcInput_); if(n) funcInput_[n-1]=0; funcError_=false; }
        else if(val==592){ funcInput_[0]=0; funcError_=false; }
        else if(val==593){ toolFuncAdd(); if(!funcError_ && !funcInput_[0]) funcPanel_=false; }
        else if(val>=220 && val<230){ int i=val-220;
            snprintf(funcInput_,sizeof(funcInput_),"%s",kFuncs[i]);
            funcEditing_=true; funcError_=false; funcPanel_=true; }
        else if(val>=200) funcSel_=clampf(val-200,0,int(funcCurves_.size())-1);
        else if(val==110 || val==111){ funcEditing_=true; funcError_=false; funcPanel_=true; }
        else if(val==112 && funcCurves_.size()>1){
            funcCurves_.erase(funcCurves_.begin()+funcSel_);
            funcSel_=clampf(funcSel_,0,int(funcCurves_.size())-1); }
        else if(val==115 && funcSel_<(int)funcCurves_.size())
            funcCurves_[size_t(funcSel_)].on=!funcCurves_[size_t(funcSel_)].on;
        else if(val==113) funcZoom_=clampf(funcZoom_*1.25f,.25f,8.f);
        else if(val==114) funcZoom_=clampf(funcZoom_/1.25f,.25f,8.f);
        else if(val==116){ funcZoom_=1.f; funcPanX_=funcPanY_=0.f; }
        break;
    case TK_FORMULA:
        if(val>=200) formulaIdx_=clampf(val-200,0,kFormulaCount-1);
        else if(val==100) formulaIdx_=(formulaIdx_+1)%kFormulaCount;
        else if(val==101) formulaIdx_=(formulaIdx_+kFormulaCount-1)%kFormulaCount;
        break;
    case TK_CHEMISTRY:
        if(val>=200) chemIdx_=clampf(val-200,0,kChemCount-1);
        else if(val==100) chemIdx_=(chemIdx_+1)%kChemCount;
        else if(val==101) chemIdx_=(chemIdx_+kChemCount-1)%kChemCount;
        break;
    case TK_PLANETS:
        if(val>=500) planetIdx_=clampf(val-500,0,kPlanetCount-1);
        else if(val==100) planetIdx_=(planetIdx_+1)%kPlanetCount;
        else if(val==101) planetIdx_=(planetIdx_+kPlanetCount-1)%kPlanetCount;
        break;
    case TK_MINDMAP:
        if(val>=400) mindSel_=clampf(val-400,0,int(mindNodes_.size())-1);
        else if(val==102) toolMindAdd();
        else if(val==103 && !mindNodes_.empty() && mindSel_>0) {
            int d=mindSel_;
            for(MindNode& nd:mindNodes_){ if(nd.parent==d) nd.parent=mindNodes_[size_t(d)].parent;
                                          else if(nd.parent>d) nd.parent--; }
            mindNodes_.erase(mindNodes_.begin()+d); mindSel_=0;
        } else if(val==104) { mindNodes_.clear(); mindSel_=0; activateTool(TK_MINDMAP); }
        break;
    case TK_PIANO:
        if(val>=300) toolPianoPlay(val-300);
        else if(val==104) { pianoNotes_.clear(); pianoPlaying_=false; }
        else if(val==105 && !pianoNotes_.empty()) { pianoPlaying_=true; pianoPlayIdx_=0; pianoNext_=0; }
        else if(val==106) toolPianoExport();
        break;
    default: break;
    }
    dirty_=true;
}
void App::toolMindAdd() {
    if(mindNodes_.empty()) { activateTool(TK_MINDMAP); return; }
    int p=mindSel_;
    float s=uiScale_;
    float cx=(W_-toolCardW())*.5f+toolCardW()*.5f;
    float cy=(H_-toolCardH())*.5f-20.f*s+toolCardH()*.58f;
    float ang=float(mindNodes_.size()%8)*.785f;
    MindNode n; n.parent=p; n.x=mindNodes_[size_t(p)].x+std::cos(ang)*110.f*s;
    n.y=mindNodes_[size_t(p)].y+std::sin(ang)*90.f*s;
    if(n.x<cx-280.f*s||n.x>cx+280.f*s) n.x=cx+std::cos(ang)*180.f*s;
    if(n.y<cy-150.f*s||n.y>cy+150.f*s) n.y=cy+std::sin(ang)*120.f*s;
    snprintf(n.text,sizeof(n.text),T("分支%d","Node %d"),++mindSeq_);
    mindNodes_.push_back(n); mindSel_=int(mindNodes_.size())-1;
}
void App::toolPianoPlay(int key) {
    pianoNotes_.push_back(clampf(key,0,kPianoCount-1));
    plat_->playNote(clampf(key,0,kPianoCount-1));
}
void App::toolCameraShot() {
    // Honghe-style: photos go to the RIGHT-SIDE ALBUM, in memory only.
    // Exiting the presenter discards them -- deliberately no file is written.
    if(camFrame_.empty()||camW_<=0||camH_<=0){ toast(T("没有可拍的画面","No frame to capture")); return; }
    const int tw=176, th=132;
    std::vector<uint32_t> thumb(size_t(tw)*th);
    for(int y=0;y<th;++y){ int sy=std::min(camH_-1,int(y*float(camH_)/th));
        for(int x=0;x<tw;++x){ int sx=std::min(camW_-1,int(x*float(camW_)/tw));
            thumb[size_t(y)*tw+x]=camFrame_[size_t(sy)*camW_+sx]; } }
    camAlbum_.push_back(thumb);
    camAlbumSel_=-1; camFrozen_=false;
    camAlbumOff_=std::max(0,int(camAlbum_.size())-5);
    if(camAlbum_.size()>12) camAlbum_.erase(camAlbum_.begin());
    char msg[64]; snprintf(msg,sizeof(msg),T("已拍 %d 张 · 仅本次展台有效","%d photos · session only"),int(camAlbum_.size()));
    toast(msg);
}
void App::toolFuncAdd() {
    if(!funcInput_[0]){ funcEditing_=true; return; }
    funcInput_[60]=0;
    ExprParser ep(funcInput_);
    if(!ep.compile()){ funcError_=true; toast(T("表达式无法解析","Invalid expression")); return; }
    if(funcCurves_.size()>=6){ toast(T("最多 6 条曲线","Max 6 curves")); return; }
    FuncCurve c; snprintf(c.expr,sizeof(c.expr),"%.63s",funcInput_);
    c.rpn=ep.out; c.color=kCurveColors[funcCurves_.size()%6];
    funcCurves_.push_back(c); funcSel_=int(funcCurves_.size())-1;
    funcInput_[0]=0; funcError_=false; funcEditing_=false;
    toast(T("已添加曲线","Curve added"));
}
void App::toolPianoExport() {
    if(pianoNotes_.empty()){ toast(T("请先弹奏几个音","Play some notes first")); return; }
    const int rate=8000, dur=rate*35/100;   // 0.35 s per note
    int total=dur*int(pianoNotes_.size());
    std::vector<uint8_t> data(size_t(total)*2);
    for(size_t n=0;n<pianoNotes_.size();++n) {
        double f=261.626*std::pow(2.0,pianoNotes_[n]/12.0);
        for(int i=0;i<dur;++i) {
            double env=std::exp(-3.0*i/dur);
            int v=int(12000*env*std::sin(6.2831853*f*i/rate));
            size_t k=(size_t(n)*dur+i)*2;
            data[k]=uint8_t(v&255); data[k+1]=uint8_t((v>>8)&255);
        }
    }
    std::string path=homeDir()+"/FluentTeach-piano.wav";
    FILE* f=fopen(path.c_str(),"wb"); if(!f){ toast(T("保存失败","Save failed")); return; }
    uint32_t sz=uint32_t(data.size());
    auto u32=[&](uint32_t v){ fwrite(&v,4,1,f); }; auto u16=[&](uint16_t v){ fwrite(&v,2,1,f); };
    fwrite("RIFF",1,4,f); u32(sz+36); fwrite("WAVE",1,4,f);
    fwrite("fmt ",1,4,f); u32(16); u16(1); u16(1); u32(rate); u32(rate*2); u16(2); u16(16);
    fwrite("data",1,4,f); u32(sz); fwrite(data.data(),1,data.size(),f); fclose(f);
    std::string msg=T("WAV 已保存到 ","WAV saved: "); msg+=path; toast(msg.c_str());
}
// ---------------- Seewo-style function input panel -------------------------
void App::funcKey(int idx) {
    if (idx < 0 || idx >= kFuncKeyCount) return;
    const char* k = kFuncKeys[idx];
    if (!k || !k[0]) return;
    size_t n = strlen(funcInput_), m = strlen(k);
    if (n + m >= sizeof(funcInput_)-2) return;
    memcpy(funcInput_+n, k, m+1);
    funcError_ = false;
    dirty_ = true;
}
void App::settingsKey(int k) {
    if (k == VK_FT_BACKSPACE) {
        size_t n = strlen(settingsInput_); if (n) settingsInput_[n-1]=0; return;
    }
    if (k < 0x20 || k > 0x7e) return;
    char c = char(k);
    if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
          c=='/'||c=='\\'||c==':'||c=='.'||c=='_'||c=='-'||c==' ')) return;
    size_t n = strlen(settingsInput_);
    if (n < sizeof(settingsInput_)-2) { settingsInput_[n]=c; settingsInput_[n+1]=0; }
}
void App::drawFuncPanel(Painter& p) {
    if (!funcPanel_ || activeTool_ != TK_FUNCTION) return;
    float s=uiScale_, w=440.f*s, h=360.f*s;
    float x=toolPanelX_>=0?toolPanelX_:(W_-w)*.5f;
    float y=toolPanelY_>=0?toolPanelY_:(H_-h)*.5f;
    uint32_t fg=theme(kWhite,rgba(0x1e,0x26,0x32));
    p.fillRound(x,y,w,h,14*s,theme(rgba(0x26,0x29,0x31,252),rgba(0xfb,0xfc,0xff,252)));
    p.strokeRound(x,y,w,h,14*s,1.5f*s,kAccent);
    p.fillRound(x,y,w,38*s,14*s,withA(kAccent,44));
    p.fillRect(int(x),int(y+24*s),int(w),int(14*s),withA(kAccent,44));
    pushHit({x,y,w-36*s,38*s}, H_TOOL_CARD_DRAG, 1);
    p.text(x+14*s,inkTextY(y,38*s,T("输入函数","Enter f(x)"),kFontLarge,1.f),
           T("输入函数","Enter f(x)"),kAccent,kFontLarge,1.f);
    FRect cr={x+w-32*s,y+7*s,24*s,24*s}; pushHit(cr,H_TOOL_ITEM,590);
    drawIcon(p,201,cr.x+12*s,cr.y+12*s,12*s,kSub);
    // expression field
    FRect fr={x+14*s,y+46*s,w-28*s,40*s};
    p.fillRound(fr.x,fr.y,fr.w,fr.h,7*s,theme(rgba(0x1b,0x1f,0x27),rgba(0xe9,0xee,0xf6)));
    p.strokeRound(fr.x,fr.y,fr.w,fr.h,7*s,1.4f*s,funcError_?rgba(0xf5,0x76,0x7e):withA(kAccent,180));
    const char* shown = funcInput_[0] ? funcInput_ : T("f(x) =","f(x) =");
    p.text(fr.x+10*s,inkTextY(fr.y,fr.h,shown,kFontLarge,1.f),shown,
           funcInput_[0]?fg:kSub,kFontLarge,1.f);
    if(std::fmod(t_,1.0)<.5){
        float cxp=fr.x+12*s+p.textW(shown,kFontLarge,1.f);
        p.fillRect(int(cxp),int(fr.y+9*s),int(1.6f*s),int(fr.h-18*s),kAccent);
    }
    if(funcError_){
        // Keep the error INSIDE the title bar: drawing it under the input box
        // overlapped the first keyboard row (see the reported screenshot).
        const char* e=T("表达式无法解析","Invalid expression");
        p.text(x+w-14*s-p.textW(e,kFontSmall,.85f),
               inkTextY(y,38*s,e,kFontSmall,.85f),e,rgba(0xf5,0x76,0x7e),kFontSmall,.85f);
    }
    // bubble keyboard: 6 columns x 5 rows
    float gx=x+14*s, gy=y+96*s, gw=w-28*s;
    float cw=(gw-10.f*s)/6, rh=40.f*s;
    for(int i=0;i<kFuncKeyCount && i<29;++i){
        FRect r={gx+(i%6)*(cw+2*s),gy+(i/6)*(rh+3*s),cw,rh-3*s};
        pushHit(r,H_TOOL_ITEM,600+i);
        bool hv=hover_==H_TOOL_ITEM&&hoverVal_==600+i;
        p.fillRound(r.x,r.y,r.w,r.h,7*s,hv?withA(kAccent,60):theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)));
        const char* lab=kFuncKeys[i];
        p.text(inkTextX(r.x,r.w,lab,kFontSmall,.95f),
               inkTextY(r.y,r.h,lab,kFontSmall,.95f),lab,hv?kAccent:fg,kFontSmall,.95f);
    }
    // bottom action row
    float by=y+h-46*s, bw=(w-28*s-9.f*s)/4;
    struct Act { const char* zh; const char* en; int v; bool on; };
    Act acts[]={{T("退格","Back"),T("Back","Back"),591,false},
                {T("清空","Clear"),T("Clear","Clear"),592,false},
                {T("取消","Cancel"),T("Cancel","Cancel"),590,false},
                {T("确定","Add"),T("Add","Add"),593,true}};
    for(int i=0;i<4;++i){
        FRect r={x+14*s+i*(bw+3*s),by,bw,32*s};
        pushHit(r,H_TOOL_ITEM,acts[i].v);
        drawButton(p,r,acts[i].zh,acts[i].on?rgba(0x10,0x28,0x2a):fg,
                   acts[i].on?kAccent:theme(rgba(0x33,0x38,0x42),rgba(0xe9,0xee,0xf6)),acts[i].on);
    }
}

void App::toolFrame(double now) {
    if(activeTool_==TK_ROLLCALL && rolling_ && now>=rollNext_) {
        rollNext_=now+.09;
        if(!rollPool_.empty()){ static size_t ri=0; ri=(ri+7)%rollPool_.size();
            rollIdx_=rollPool_[ri]; }
        else rolling_=false;
        dirty_=true;
    }
    if(activeTool_==TK_CAMERA && !camFrozen_) {
        static double next=0;
        if(now>=next) {
            next=now+.25;
            int cw=0,ch=0; const uint32_t* px=plat_->captureCamera(&cw,&ch);
            camDesktopFallback_=!(px&&cw>0&&ch>0);
            if(!camDesktopFallback_ && px && cw>0 && ch>0){
                const int maxw=640;
                float k=std::min(1.f,float(maxw)/cw);
                int dw=std::max(1,int(cw*k)), dh=std::max(1,int(ch*k));
                camFrame_.assign(size_t(dw)*dh,0);
                for(int y=0;y<dh;++y){ int sy=std::min(ch-1,int(y*float(ch)/dh));
                    for(int x=0;x<dw;++x){ int sx=std::min(cw-1,int(x*float(cw)/dw));
                        camFrame_[size_t(y)*dw+x]=px[size_t(sy)*cw+sx]; } }
                camW_=dw; camH_=dh;
            } else if (camDesktopFallback_) {
                // No camera on this machine: synthesize a moving demo scene so
                // capture / burst / album are still usable, instead of grabbing
                // our own window (which would create an ugly mirror effect).
                const int dw=640, dh=400;
                camFrame_.assign(size_t(dw)*dh,0);
                Painter cp(camFrame_.data(),dw,dh);
                cp.clear(rgba(0x14,0x1c,0x26,255));
                cp.grid(0,0,dw,dh,40,rgba(0x3a,0x4c,0x5c,255));
                float ph=float(now);
                cp.fillCircle(320+std::cos(ph*.7)*180, 200+std::sin(ph*.9)*90, 46.f, kAccent);
                cp.strokeCircle(320+std::cos(ph*.7)*180, 200+std::sin(ph*.9)*90, 58.f, 2.f, rgba(0xff,0xc7,0x4d,255));
                cp.strokeRound(120+std::sin(ph*.5)*40,110,110,90,10.f,2.f,rgba(0x5b,0x9c,0xff,255));
                cp.line(430,300,560,120,3.f,rgba(0xf5,0x76,0x7e,255));
                cp.text(24,26,T("合成演示画面","Synthetic demo scene"),rgba(0xe9,0xf2,0xfa,255),kFontLarge,1.f);
                camW_=dw; camH_=dh;
            }
            plat_->releaseCapture();
#ifdef __linux__
            malloc_trim(0);
#endif
            dirty_=true;
        }
    }
    if(activeTool_==TK_CAMERA && camBurst_>0 && now>=camBurstNext_) {
        camBurstNext_=now+.6;
        toolCameraShot(); camBurst_--; dirty_=true;
    }
    if(activeTool_==TK_PIANO) {
        if(pianoPlaying_ && now>=pianoNext_) {
            pianoNext_=now+.36;
            if(pianoPlayIdx_<(int)pianoNotes_.size()) {
                plat_->playNote(pianoNotes_[size_t(pianoPlayIdx_)]);
                pianoPlayIdx_++; dirty_=true;
                if(pianoPlayIdx_>=(int)pianoNotes_.size()) pianoPlaying_=false;
            } else pianoPlaying_=false;
        }
    }
    if(activeTool_==TK_PLANETS) { planetSpin_+=.006f; dirty_=true; }
}

} // namespace ft
