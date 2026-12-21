//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        duilib_demo.cpp
/// \brief       DuiLib demo: embed the scheda designer and the interactive
///              preview in a WebView2 control hosted by a DuiLib window.
///
///              Build: Windows, link against your DuiLib build (see the
///              sibling CMakeLists.txt / README.md). WebView2 SDK required.
///              The designer server is spawned as scheda_designer.exe; the
///              preview is the engine-rendered /api/preview_html document
///              (a blank A4 page when no template is loaded). The skin
///              lives in skin/main.xml: a caption bar with
///              min/max/restore/close buttons (images from skin/*.png), a
///              toolbar row and an empty <Control name="browser"/>
///              placeholder that hosts the WebView2 child window. The
///              caption-bar buttons are wired by WindowImplBase
///              (minbtn/maxbtn/restorebtn/closebtn are built-in names),
///              the demo only handles btnToggle.
///
///              NOTE: DuiLib API names vary slightly between releases;
///              adjust WindowImplBase overrides to your local copy. Built
///              and run-verified on Windows 22H2 (VS 2026, WebView2 SDK
///              1.0.2739.15).
///
/// \version     v0.4.6
/// \author      fylu
/// \date        2026-12-19
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | Single toggle button replaces the
///                            Designer/Preview pair; its text names
///                            the mode a click switches to
/// 2026-12-18 | 0.3.0 | fylu | Caption bar with min/max/restore/close
///                            image buttons (wired by WindowImplBase);
///                            skin resolved through an absolute resource
///                            path (exe dir\skin); WebView2 init failure
///                            now surfaces a message box
/// 2026-12-18 | 0.3.1 | fylu | Force DuiLib's deferred layout before
///                            reading the browser placeholder rect
///                            (layout_now): the browser child window now
///                            shows on first paint instead of waiting
///                            for a manual maximize, and follows
///                            window resizes immediately
/// 2026-12-18 | 0.4.0 | fylu | Faster startup: designer process spawned
///                            in wWinMain, WebView2 warm-up deferred
///                            (kMsgInitWebView) until the window is
///                            visible, navigate waits for the listen
///                            port; maximize repaints the web view
///                            (RedrawWindow) and re-syncs on
///                            WM_EXITSIZEMOVE
/// 2026-12-18 | 0.4.1 | fylu | Maximize no longer leaves the caption /
///                            toolbar strip unpainted (desktop showing
///                            through beyond the old width): reposition
///                            must NOT SetPos the root (that clears the
///                            update flag and keeps DuiLib's offscreen
///                            buffer at the stale size); it re-asserts
///                            NeedUpdate and forces a synchronous
///                            WM_PAINT so DuiLib rebuilds the buffer, then
///                            re-places the browser child from the fresh
///                            placeholder rect
/// 2026-12-18 | 0.4.2 | fylu | open_preview navigates to the designer SPA
///                            with ?mode=preview (FastReport-style: the
///                            preview shows the template the designer
///                            currently holds, and Print goes through the
///                            GDI /api/print channel) instead of the old
///                            engine-rendered NavigateToString page
/// 2026-12-18 | 0.4.3 | fylu | open_preview reverted to the engine-
///                            rendered built-in demo report
///                            (scheda_gui::demo_preview_html): the toggle
///                            switches between the designer and the fixed
///                            Scheda GUI Demo preview. The preview's print
///                            button posts 'scheda-print' through the
///                            WebView2 WebMessage bridge and the host
///                            prints via scheda_gui::demo_print (GDI
///                            channel: no browser header/footer, all
///                            pages)
/// 2026-12-18 | 0.4.4 | fylu | open_preview shows the template the
///                            designer currently holds, not the fixed
///                            built-in demo: it probes GET /api/model
///                            (WinHTTP) and navigates to the engine-
///                            rendered /api/preview_html document, whose
///                            Print button POSTs /api/print same-origin
///                            (native OS print dialog, no browser print
///                            preview). The built-in demo report remains
///                            the fallback when no template is loaded
///                            (its print bridge still handled natively)
/// 2026-12-19 | 0.4.5 | fylu | open_preview uses the shared
///                            scheda_gui::designer_has_model probe (the
///                            local WinHTTP copy is removed) and shows an
///                            empty page when no template is loaded
///                            instead of the built-in demo report
/// 2026-12-19 | 0.4.6 | fylu | open_preview always navigates to
///                            /api/preview_html: with no template loaded
///                            the engine renders an empty report - a
///                            blank A4 page with the preview toolbar
///                            (was a bare empty page). The local
///                            wait_port moved to scheda_gui_helpers
//********************************************************************
#include <windows.h>
#include <objbase.h> // CoInitializeEx (WebView2 needs COM)

#include "scheda_gui_helpers.hpp"

#include "webview2_embed.hpp"

#include "scheda_icon.h" // embedded icon: IDI_SCHEDA_ICON resource

#include <string>
#include <cwchar>  // wcsrchr
#include <cstdio>  // swprintf_s

#include "UIlib.h"

using namespace DuiLib;

namespace
{

const int kDesignerPort = 8090;

// Posted at the end of InitWindow: embed.init() blocks (pumping) until
// the WebView2 controller is ready, and running it inside WM_CREATE
// keeps Create() from returning - the window would not even appear
// until the web view was up. Deferring it to the first message after
// the window is shown makes startup feel instant.
constexpr UINT kMsgInitWebView = WM_APP + 1;

class CMainWnd : public WindowImplBase
{
public:
    webview2::Embed embed;
    HWND browser_hwnd = nullptr;

    LPCTSTR GetWindowClassName() const override
    {
        return _T("SchedaDuiDemoWnd");
    }

    // Local DuiLib resolves the skin path straight from GetSkinFile()
    // (no GetSkinFolder hook); wWinMain points the resource path at the
    // exe's skin folder, so a bare file name is enough here.
    CDuiString GetSkinFile() override { return _T("main.xml"); }

    void Notify(TNotifyUI &msg) override
    {
        if (msg.sType == DUI_MSGTYPE_CLICK)
        {
            if (msg.pSender->GetName() == _T("btnToggle"))
                on_toggle();
        }
        WindowImplBase::Notify(msg);
    }

    void InitWindow() override
    {
        // WebView2 needs a real HWND: create a native child window exactly
        // over the "browser" placeholder control and let the embed fill it.
        CControlUI *holder = m_pm.FindControl(_T("browser"));
        if (holder == nullptr)
            return;
        // InitWindow runs inside WM_CREATE, before DuiLib ever ran its
        // deferred layout (WM_SIZE only flags NeedUpdate; the first real
        // layout happens on the first paint, after this returns). Force
        // it now so GetPos() is not the pre-layout empty rect - otherwise
        // the browser child is created 0x0 and stays invisible until a
        // manual resize.
        layout_now();
        RECT rc = holder->GetPos();
        browser_hwnd = CreateWindowExW(
            0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, rc.left, rc.top,
            rc.right - rc.left, rc.bottom - rc.top, m_hWnd, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        // Warm up the web view once the window is up (kMsgInitWebView).
        ::PostMessage(m_hWnd, kMsgInitWebView, 0, 0);
    }

    /// embed.init() blocks (pumping messages) until the WebView2
    /// controller is ready. Running it here (deferred from InitWindow,
    /// after the window is visible) lets the skin paint immediately
    /// instead of holding Create() hostage for seconds.
    void init_web()
    {
        if (web_ready || browser_hwnd == nullptr)
            return;
        // Surface WebView2 startup failures (missing runtime, bad COM
        // state, ...) instead of leaving the area silently blank.
        if (!embed.init(browser_hwnd))
        {
            wchar_t msg[128] = {};
            swprintf_s(msg, L"WebView2 init failed (HRESULT 0x%08lX)",
                       static_cast<unsigned long>(embed.last_hr()));
            MessageBoxW(m_hWnd, msg, L"scheda", MB_ICONERROR);
            return;
        }
        web_ready = true;
        open_designer();
    }

    // Re-place the browser child window whenever the placeholder moves.
    // WM_EXITSIZEMOVE re-syncs after a resize/maximize animation ends,
    // and kMsgInitWebView runs the deferred WebView2 warm-up.
    // (DuiLib signature variants: some releases use OnSize(UINT, CSize).)
    LRESULT HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) override
    {
        if (uMsg == kMsgInitWebView)
        {
            init_web();
            return 0;
        }
        LRESULT res = WindowImplBase::HandleMessage(uMsg, wParam, lParam);
        if ((uMsg == WM_SIZE || uMsg == WM_EXITSIZEMOVE) &&
                browser_hwnd != nullptr)
            reposition();
        return res;
    }

    void OnFinalMessage(HWND) override
    {
        scheda_gui::stop_designer();
        delete this;
    }

private:
    bool in_preview = false; ///< false = designer shown, true = preview
    bool web_ready = false;  ///< embed.init() finished successfully

    /// One button, two modes: a click switches to the other one.
    void on_toggle()
    {
        // Clicks can arrive before the deferred warm-up finished.
        if (!web_ready)
        {
            init_web();
            return;
        }
        if (in_preview)
        {
            open_designer();
        }
        else
        {
            open_preview();
        }
    }

    /// Mirror the toggle state on the button: its text always names the
    /// mode a click switches to.
    void set_toggle_text(const wchar_t *text)
    {
        CControlUI *btn = m_pm.FindControl(_T("btnToggle"));
        if (btn != nullptr)
            btn->SetText(text);
    }

    /// DuiLib defers its layout to the next paint (the WM_SIZE handler
    /// only flags NeedUpdate), so GetPos() is the pre-layout rect during
    /// WM_CREATE. Force one synchronous layout against the current client
    /// rect so the browser placeholder reports a real position before the
    /// child window is created. Only used at init: the offscreen buffer is
    /// still NULL then, so the first real paint creates it at the right
    /// size regardless.
    void layout_now()
    {
        if (m_pm.GetRoot() == nullptr)
            return;
        RECT rc = {};
        ::GetClientRect(m_hWnd, &rc);
        if (rc.right > 0 && rc.bottom > 0)
            m_pm.GetRoot()->SetPos(rc, true);
    }

    void reposition()
    {
        CControlUI *holder = m_pm.FindControl(_T("browser"));
        if (holder == nullptr || m_pm.GetRoot() == nullptr)
            return;
        // Do NOT SetPos here: WM_SIZE already flagged the manager and the
        // root for update, and DuiLib only recreates its offscreen paint
        // buffer at the new size in the "root needs update" WM_PAINT branch
        // (CControlUI::SetPos clears that flag, which would leave the buffer
        // stale and the strip exposed by a maximize unpainted). Re-assert
        // the flags and force a synchronous WM_PAINT so DuiLib relayouts
        // and repaints the whole window; only then is the placeholder rect
        // correct for re-placing the browser child window.
        m_pm.GetRoot()->NeedUpdate();
        RedrawWindow(m_hWnd, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME |
                     RDW_ALLCHILDREN);
        RECT rc = holder->GetPos();
        SetWindowPos(browser_hwnd, nullptr, rc.left, rc.top,
                        rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER);
        embed.resize();
    }

    void open_designer()
    {
        // The designer child process is spawned in wWinMain (its boot
        // overlaps the window creation); just make sure the listen
        // socket is answering before navigating, or the first paint is
        // a connection-refused error page.
        scheda_gui::wait_port(kDesignerPort, 3000);
        std::string url = scheda_gui::designer_url(kDesignerPort);
        std::wstring wide(url.begin(), url.end());
        embed.navigate(wide.c_str());
        in_preview = false;
        set_toggle_text(L"Preview (engine)");
    }

    void open_preview()
    {
        // Preview the template the designer currently holds, rendered by
        // the engine into its interactive preview document (GET
        // /api/preview_html). Served by the designer itself, so the
        // document's Print button POSTs /api/print same-origin: the
        // native OS print dialog (printer, every page, no browser
        // header/footer), never the browser's print preview. With no
        // template loaded the engine renders an empty report: a blank
        // A4 page with the same preview toolbar.
        scheda_gui::wait_port(kDesignerPort, 3000);
        const std::string url =
            scheda_gui::designer_url(kDesignerPort) + "api/preview_html";
        std::wstring wide(url.begin(), url.end());
        embed.navigate(wide.c_str());
        in_preview = true;
        set_toggle_text(L"Designer (embedded)");
    }
};

} // namespace

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int)
{
    // WebView2 (and its COM callbacks) needs a COM apartment on this
    // thread; STA is required by the WebView2 loader. init() pumps the
    // message queue while waiting for the async callbacks.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    CPaintManagerUI::SetInstance(inst);

    // Resolve the skin and its images independent of the process working
    // directory: CPaintManagerUI's static resource path (used by both the
    // XML loader and GdiplusLoadImage) points at <exe dir>\skin.
    {
        wchar_t exe_path[MAX_PATH] = {};
        GetModuleFileNameW(inst, exe_path, MAX_PATH);
        wchar_t *slash = wcsrchr(exe_path, L'\\');
        if (slash != nullptr)
            *(slash + 1) = L'\0';
        CPaintManagerUI::SetResourcePath(
            (std::wstring(exe_path) + L"skin\\").c_str());
    }

    CMainWnd *wnd = new CMainWnd();

    // Spawn the designer child process first: its boot time (and the
    // WebView2 warm-up, deferred to kMsgInitWebView) then overlaps the
    // window creation instead of stacking in front of it.
    if (!scheda_gui::start_designer(kDesignerPort, "designer_out"))
        MessageBoxW(nullptr, L"Failed to start the designer server",
                    L"scheda", MB_ICONERROR);

    wnd->Create(nullptr, _T("Scheda DuiLib Demo"), UI_WNDSTYLE_FRAME,
                WS_EX_WINDOWEDGE);
    // Window/taskbar icon: the IDI_SCHEDA_ICON resource comes from
    // libscheda (embedded artwork, see resources/scheda.rc).
    wnd->SetIcon(IDI_SCHEDA_ICON);
    // CWindowWnd::SetIcon loads the 32px icon into BOTH icon slots;
    // replace the small slot with a true 16px copy (taskbar/caption).
    ::SendMessageW(wnd->GetHWND(), WM_SETICON, (WPARAM)FALSE,
                   (LPARAM)scheda::icon_load_hicon(16));
    wnd->CenterWindow();
    wnd->ShowModal();

    CPaintManagerUI::MessageLoop();
    CoUninitialize();
    return 0;
}
