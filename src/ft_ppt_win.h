// Real slideshow integration for Windows, in the spirit of Inkeys' ROT-based connection.
// No VSTO add-in / no CoCreateInstance("PowerPoint.Application"):
// we enumerate the Running Object Table, bind to live Presentation dispatch objects,
// and read the current slideshow window / slide index through IDispatch.
// Works with PowerPoint and WPS Presentation (wpp) side by side, and survives broken
// COM registration because it only needs the already-running objects.
#pragma once
#ifdef _WIN32
#include "ft_core.h"
#include <windows.h>
#include <objbase.h>
#include <oaidl.h>
#include <oleauto.h>

namespace ft {

class PptLink {
public:
    ~PptLink() { if (view_) view_->Release(); if (coInited_) CoUninitialize(); }

    // Drive the real slideshow (used by our page controls / wheel / PageUp-Down).
    bool go(int dir) {
        if (!view_) return false;
        return invokeMethod(view_, dir > 0 ? L"Next" : L"Previous");
    }

    // End the running slideshow (SlideShowView.Exit). Best effort: some WPS
    // builds expose it on SlideShowWindow instead of View.
    bool exitShow() {
        if (view_ && invokeMethod(view_, L"Exit")) { view_->Release(); view_ = nullptr; return true; }
        return false;
    }

    bool poll(PptInfo& out, double now) {
        if (now - last_ < .22) { out = cache_; return true; }   // throttle COM enumeration
        last_ = now;
        if (!coInited_) {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (hr == RPC_E_CHANGED_MODE) coReady_ = true;
            else if (FAILED(hr)) return false;
            else { coInited_ = true; coReady_ = true; }
        }
        if (!coReady_) return false;
        IRunningObjectTable* rot = nullptr;
        if (FAILED(GetRunningObjectTable(0, &rot)) || !rot) return false;
        IEnumMoniker* en = nullptr;
        if (FAILED(rot->EnumRunning(&en)) || !en) { rot->Release(); return false; }
        IBindCtx* bc = nullptr; CreateBindCtx(0, &bc);

        PptInfo best, foreground;
        IMoniker* mk = nullptr; ULONG got = 0;
        while (en->Next(1, &mk, &got) == S_OK) {
            if (!mk) break;
            IUnknown* unk = nullptr;
            if (SUCCEEDED(rot->GetObject(mk, &unk)) && unk) {
                IDispatch* pres = nullptr;
                if (SUCCEEDED(unk->QueryInterface(IID_IDispatch, (void**)&pres)) && pres) {
                    VARIANT vWin{};
                    if (prop(pres, L"SlideShowWindow", &vWin) && vWin.vt == VT_DISPATCH && vWin.pdispVal) {
                        PptInfo cur;
                        readShow(vWin.pdispVal, pres, cur);
                        // A stale Presentation can still expose a SlideShowWindow
                        // object after the show ended. Require a real slide/window.
                        cur.showActive = cur.slideIndex > 0 ||
                            (cur.hwnd && IsWindow((HWND)(intptr_t)cur.hwnd));
                        if (cur.showActive) {
                            readName(mk, bc, pres, cur);
                            if (!best.showActive) best = cur;
                            if (cur.hwnd && IsWindow((HWND)(intptr_t)cur.hwnd)) {
                                HWND fg = GetForegroundWindow();
                                if (fg == (HWND)(intptr_t)cur.hwnd ||
                                    GetAncestor(fg, GA_ROOT) == (HWND)(intptr_t)cur.hwnd)
                                    foreground = cur;
                            }
                        }
                    }
                    VariantClear(&vWin);
                    pres->Release();
                }
                unk->Release();
            }
            mk->Release();
        }
        if (foreground.showActive) best = foreground;
        if (bc) bc->Release();
        en->Release();
        rot->Release();
        cache_ = best;
        out = best;
        return true;
    }

    // Best-effort: keep the slideshow's native pen from drawing while we own the overlay.
    void takeOverPen(IDispatch* view) { if (view) putInt(view, L"PointerType", 1); }

private:
    static bool prop(IDispatch* d, const wchar_t* name, VARIANT* v) {
        if (!d) return false;
        DISPID id = 0;
        LPOLESTR n = const_cast<LPOLESTR>(name);
        if (FAILED(d->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id)) &&
            FAILED(d->GetIDsOfNames(IID_NULL, &n, 1, 0, &id))) return false;
        DISPPARAMS dp{};
        VariantInit(v);
        HRESULT hr = d->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &dp, v, nullptr, nullptr);
        if (FAILED(hr)) hr = d->Invoke(id, IID_NULL, 0, DISPATCH_PROPERTYGET, &dp, v, nullptr, nullptr);
        if (FAILED(hr)) { VariantClear(v); return false; }
        return true;
    }
    static bool invokeMethod(IDispatch* d, const wchar_t* name) {
        if (!d) return false;
        DISPID id = 0; LPOLESTR n = const_cast<LPOLESTR>(name);
        if (FAILED(d->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id)) &&
            FAILED(d->GetIDsOfNames(IID_NULL, &n, 1, 0, &id))) return false;
        DISPPARAMS dp{};
        HRESULT hr = d->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &dp, nullptr, nullptr, nullptr);
        if (FAILED(hr)) hr = d->Invoke(id, IID_NULL, 0, DISPATCH_METHOD, &dp, nullptr, nullptr, nullptr);
        return SUCCEEDED(hr);
    }
    static void putInt(IDispatch* d, const wchar_t* name, int value) {
        DISPID id = 0; LPOLESTR n = const_cast<LPOLESTR>(name);
        if (FAILED(d->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id))) return;
        VARIANTARG v{}; V_VT(&v) = VT_I4; V_I4(&v) = value;
        DISPID put = DISPID_PROPERTYPUT;
        DISPPARAMS dp{}; dp.cArgs = 1; dp.rgvarg = &v; dp.cNamedArgs = 1; dp.rgdispidNamedArgs = &put;
        d->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYPUT, &dp, nullptr, nullptr, nullptr);
    }
    static int asInt(const VARIANT& v) {
        switch (v.vt) {
        case VT_I4: return int(v.lVal); case VT_I2: return int(v.iVal);
        case VT_UI4: return int(v.ulVal); case VT_INT: return int(v.intVal);
        case VT_R4: return int(v.fltVal); case VT_R8: return int(v.dblVal);
        default: return 0;
        }
    }
    static void copyStr(char* dst, size_t n, const wchar_t* src) {
        dst[0] = 0;
        if (!src) return;
        WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, int(n) - 1, nullptr, nullptr);
        dst[n-1] = 0;
    }
    void readShow(IDispatch* win, IDispatch* pres, PptInfo& cur) {
        VARIANT vHwnd{};
        if (prop(win, L"HWND", &vHwnd)) { cur.hwnd = (long)asInt(vHwnd); VariantClear(&vHwnd); }
        VARIANT vView{};
        if (prop(win, L"View", &vView) && vView.vt == VT_DISPATCH && vView.pdispVal) {
            // The REAL slide index is the authoritative page for per-slide ink.
            // CurrentShowPosition is a position inside a custom show on some
            // versions / WPS, and can stay stale after a page turn.
            VARIANT vSlide{};
            if (prop(vView.pdispVal, L"Slide", &vSlide) && vSlide.vt == VT_DISPATCH && vSlide.pdispVal) {
                VARIANT vIdx{};
                if (prop(vSlide.pdispVal, L"SlideIndex", &vIdx)) { cur.slideIndex = asInt(vIdx); VariantClear(&vIdx); }
                VariantClear(&vSlide);
            }
            if (cur.slideIndex <= 0) {
                VARIANT vPos{};
                if (prop(vView.pdispVal, L"CurrentShowPosition", &vPos)) {
                    cur.slideIndex = asInt(vPos); VariantClear(&vPos);
                }
            }
            // Keep the live view dispatch so our page controls can turn the show.
            if (view_ != vView.pdispVal) {
                if (view_) view_->Release();
                view_ = vView.pdispVal;
                if (view_) view_->AddRef();
            }
            takeOverPen(vView.pdispVal);
            VariantClear(&vView);
        }
        VARIANT vSlides{};
        if (prop(pres, L"Slides", &vSlides) && vSlides.vt == VT_DISPATCH && vSlides.pdispVal) {
            VARIANT vCount{};
            if (prop(vSlides.pdispVal, L"Count", &vCount)) { cur.slideCount = asInt(vCount); VariantClear(&vCount); }
            VariantClear(&vSlides);
        }
        if (cur.slideIndex < 1) cur.slideIndex = 0;   // 0 = unknown, do not fake a slide
        if (cur.slideCount < cur.slideIndex) cur.slideCount = cur.slideIndex;
    }
    static void readName(IMoniker* mk, IBindCtx* bc, IDispatch* pres, PptInfo& cur) {
        LPOLESTR dn = nullptr;
        if (bc && SUCCEEDED(mk->GetDisplayName(bc, nullptr, &dn)) && dn) {
            char buf[256]; copyStr(buf, sizeof(buf), dn);
            CoTaskMemFree(dn);
            for (char* p = buf; *p; ++p)
                if (*p >= 'A' && *p <= 'Z') *p = char(*p + ('a' - 'A'));
            bool wps = strstr(buf, "wpp") || strstr(buf, "wps") || strstr(buf, "kingsoft");
            strcpy(cur.app, wps ? "WPS" : "PowerPoint");
            strncpy(cur.file, buf, sizeof(cur.file)-1);
        }
        VARIANT vName{};
        if (prop(pres, L"Name", &vName) && vName.vt == VT_BSTR && vName.bstrVal) {
            copyStr(cur.file, sizeof(cur.file), vName.bstrVal);
            VariantClear(&vName);
        }
        if (!cur.app[0]) strcpy(cur.app, "PowerPoint");
    }

    IDispatch* view_ = nullptr;
    bool coInited_ = false, coReady_ = false;
    double last_ = -1e9;
    PptInfo cache_{};
};

} // namespace ft
#endif
