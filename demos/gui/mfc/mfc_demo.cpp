//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        mfc_demo.cpp
/// \brief       MFC demo: embed the scheda designer and the interactive
///              preview in a WebView2 control hosted by an MFC frame window.
///
///              Build: MSVC with MFC ("Use MFC in a Shared DLL"), WebView2
///              SDK (NuGet Microsoft.Web.WebView2). The designer server is
///              spawned as scheda_designer.exe (see scheda_gui_helpers.cpp);
///              the preview shows the loaded template through the designer's
///              /api/preview_html document (an empty page when no template
///              is loaded).
///
///              NOTE: built and run-verified on Windows 22H2 (VS 2026,
///              WebView2 SDK 1.0.2739.15, MFC shared DLL).
///
/// \version     v0.3.3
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
/// 2026-12-19 | 0.3.0 | fylu | open_preview shows the template the
///                            designer currently holds (engine-rendered
///                            /api/preview_html, whose Print button goes
///                            through the native /api/print channel)
///                            instead of the fixed built-in demo report;
///                            no template loaded = empty page;
///                            open_designer no longer re-spawns the
///                            server on every switch: the loaded template
///                            survives Designer/Preview toggling
/// 2026-12-19 | 0.3.1 | fylu | Activate the pane right after CreateView:
///                            MFC since VS 2026 no longer does that for a
///                            manually created frame, so GetActiveView()
///                            returned null and the toggle did nothing
/// 2026-12-19 | 0.3.2 | fylu | open_preview always navigates to
///                            /api/preview_html (waits for the listen
///                            port first): with no template loaded the
///                            engine renders an empty report - a blank
///                            A4 page with the preview toolbar
/// 2026-12-19 | 0.3.3 | fylu | open_designer waits for the listen port
///                            before navigating (the first paint used to
///                            be a connection-refused error page); the
///                            toolbar button carries its text through
///                            AddStrings + a button width that fits the
///                            longest label (23 px rendered nothing)
//********************************************************************
// MFC requires Winsock2.h to be included before any Windows header
// (afxwin.h asserts it, and the WebView2 helpers pull in windows.h).
#include <winsock2.h>

#include "scheda_gui_helpers.hpp"

#include "resource.h"
#include "scheda_icon.h" // embedded icon: icon_load_hicon
#include "webview2_embed.hpp"

#include <afxwin.h>
#include <afxcview.h>
#include <afxext.h>  // CToolBar, CCreateContext
#include <afxcmn.h>  // TBBUTTON, TBSTYLE_*, I_IMAGENONE
#include <objbase.h> // CoInitializeEx (WebView2 needs COM)

namespace
{

const int kDesignerPort = 8090;

class CDemoView : public CView
{
public:
    webview2::Embed m_embed;

    bool open_designer()
    {
        // The designer server survives the designer/preview switches:
        // re-spawning it on every toggle would wipe the loaded template.
        // Start it once (first entry) and reuse it afterwards.
        if (!scheda_gui::designer_server::instance().running() &&
            !scheda_gui::start_designer(kDesignerPort, "designer_out"))
        {
            AfxMessageBox(_T("Failed to start the designer server"),
                            MB_ICONERROR);
            return false;
        }
        // The child just spawned may still be booting: wait for the
        // listen socket or the first paint is a connection-refused
        // error page (the preview path does the same).
        scheda_gui::wait_port(kDesignerPort, 3000);
        std::string url = scheda_gui::designer_url(kDesignerPort);
        std::wstring wide(url.begin(), url.end());
        m_embed.navigate(wide.c_str());
        return true;
    }

    bool open_preview()
    {
        // Preview the template the designer currently holds, rendered by
        // the engine into its interactive preview document (GET
        // /api/preview_html). Served by the designer itself, so the
        // document's Print button POSTs /api/print same-origin: the
        // native OS print dialog, never the browser's print preview. With
        // no template loaded the engine renders an empty report: a blank
        // A4 page with the same preview toolbar.
        scheda_gui::wait_port(kDesignerPort, 3000);
        const std::string url =
            scheda_gui::designer_url(kDesignerPort) + "api/preview_html";
        std::wstring wide(url.begin(), url.end());
        m_embed.navigate(wide.c_str());
        return true;
    }

    bool in_preview = false; ///< false = designer shown, true = preview

protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs)
    {
        if (CView::OnCreate(cs) == -1)
            return -1;
        if (!m_embed.init(m_hWnd))
        {
            AfxMessageBox(_T("WebView2 initialisation failed"), MB_ICONERROR);
            return -1;
        }
        (void)open_designer();
        return 0;
    }

    afx_msg void OnSize(UINT, int, int) { m_embed.resize(); }

    // CView::OnDraw is pure virtual; the WebView2 control covers the whole
    // client area, but a concrete override is still required for
    // IMPLEMENT_DYNCREATE (the class must not be abstract).
    void OnDraw(CDC *pDC) override
    {
        CRect rc;
        GetClientRect(&rc);
        pDC->FillSolidRect(rc, RGB(255, 255, 255));
    }

    DECLARE_DYNCREATE(CDemoView)
    DECLARE_MESSAGE_MAP()
};
IMPLEMENT_DYNCREATE(CDemoView, CView)

BEGIN_MESSAGE_MAP(CDemoView, CView)
ON_WM_CREATE()
ON_WM_SIZE()
END_MESSAGE_MAP()

class CMainFrame : public CFrameWnd
{
public:
    BOOL PreCreateWindow(CREATESTRUCT &cs) override
    {
        if (!CFrameWnd::PreCreateWindow(cs))
            return FALSE;
        cs.style &= ~FWS_ADDTOTITLE;
        return TRUE;
    }

protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs)
    {
        if (CFrameWnd::OnCreate(cs) == -1)
            return -1;

        // Toolbar with a single toggle button; its text names the mode a
        // click switches to. Text-only: no bitmap resources to load.
        // TBSTYLE_LIST puts the label next to the (absent) image: without
        // it MFC stacks the text BELOW the image slot and a 22 px button
        // clips it to nothing.
        const BOOL tb_ex = m_toolbar.CreateEx(
            this, TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_AUTOSIZE,
            WS_CHILD | WS_VISIBLE | CBRS_TOP);
        if (!tb_ex)
            return -1;
        // The button is text-only: give it a width that fits the longest
        // label ("Designer (embedded)") - the default 23 px button would
        // render the text as nothing at all.
        m_toolbar.SetSizes(CSize(150, 22), CSize(16, 15));
        m_toolbar.GetToolBarCtrl().AddStrings(_T("Preview (engine)"));
        TBBUTTON tb{};
        tb.iBitmap = I_IMAGENONE;
        tb.idCommand = IDC_TOGGLE;
        tb.fsState = TBSTATE_ENABLED;
        tb.fsStyle = TBSTYLE_BUTTON;
        tb.iString = 0; // "Preview (engine)"; set_toggle_text updates it
        // AddButtons lives on CToolBarCtrl, not on the CToolBar wrapper.
        m_toolbar.GetToolBarCtrl().AddButtons(1, &tb);
        set_toggle_text(_T("Preview (engine)"));

        CCreateContext ctx{};
        ctx.m_pNewViewClass = RUNTIME_CLASS(CDemoView);
        ctx.m_pCurrentFrame = this;
        if (!CreateView(&ctx))
            return -1;
        // CreateView creates the view but - since MFC 14.x (VS 2026) -
        // no longer activates it for a manually created frame (the
        // document-template flow would do that in InitialUpdateFrame).
        // Activate the pane explicitly so GetActiveView() works in
        // OnToggle.
        if (GetActiveView() == nullptr)
        {
            CWnd *pane = GetDescendantWindow(AFX_IDW_PANE_FIRST, TRUE);
            if (pane != nullptr && pane->IsKindOf(RUNTIME_CLASS(CView)))
                SetActiveView(static_cast<CView *>(pane));
        }
        RecalcLayout();
        return 0;
    }

    /// One button, two modes: a click switches to the other one.
    afx_msg void OnToggle()
    {
        CDemoView *view = dynamic_cast<CDemoView *>(GetActiveView());
        if (view == nullptr)
            return;
        const bool ok = view->in_preview ? view->open_designer()
                                           : view->open_preview();
        if (!ok)
            return;
        view->in_preview = !view->in_preview;
        set_toggle_text(view->in_preview ? _T("Designer (embedded)")
                                           : _T("Preview (engine)"));
    }

    afx_msg void OnDestroy()
    {
        scheda_gui::stop_designer();
        CFrameWnd::OnDestroy();
    }

    DECLARE_MESSAGE_MAP()

private:
    CToolBar m_toolbar;

    void set_toggle_text(LPCTSTR text)
    {
        m_toolbar.SetButtonText(m_toolbar.CommandToIndex(IDC_TOGGLE), text);
        m_toolbar.Invalidate();
    }
};

BEGIN_MESSAGE_MAP(CMainFrame, CFrameWnd)
ON_WM_CREATE()
ON_WM_DESTROY()
ON_COMMAND(IDC_TOGGLE, &CMainFrame::OnToggle)
END_MESSAGE_MAP()

class CDemoApp : public CWinApp
{
public:
    BOOL InitInstance() override
    {
        // WebView2 (and its COM callbacks) needs a COM apartment on the
        // UI thread; MFC does not initialise COM unless OLE is used.
        // STA is required by the WebView2 loader; init() pumps the
        // message queue while waiting for the async callbacks.
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        CMainFrame *frame = new CMainFrame();
        if (!frame->Create(nullptr, _T("Scheda MFC Demo"),
                            WS_OVERLAPPEDWINDOW, CRect(0, 0, 1024, 720)))
            return FALSE;
        // Frame/taskbar icons from the artwork embedded in libscheda
        // (the exe's IDI_SCHEDA_ICON resource comes from the same source).
        frame->SetIcon(scheda::icon_load_hicon(32), TRUE);  // big / Alt-Tab
        frame->SetIcon(scheda::icon_load_hicon(16), FALSE); // small / title
        m_pMainWnd = frame;
        frame->ShowWindow(SW_SHOW);
        frame->UpdateWindow();
        return TRUE;
    }

    int ExitInstance() override
    {
        CoUninitialize();
        return CWinApp::ExitInstance();
    }
};

} // namespace

CDemoApp theApp;
