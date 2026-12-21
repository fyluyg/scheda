//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        win32_demo.cpp
/// \brief       Pure Win32 API demo: embed the scheda designer and the
///              interactive preview in a WebView2 control.
///
///              Build: MSVC, WebView2 SDK (NuGet Microsoft.Web.WebView2).
///              The designer server is spawned as scheda_designer.exe (see
///              scheda_gui_helpers.cpp); the preview shows the loaded
///              template through the designer's /api/preview_html document
///              (an empty page when no template is loaded).
///
///              NOTE: built and run-verified on Windows 22H2 (VS 2026,
///              WebView2 SDK 1.0.2739.15).
///
/// \version     v0.3.2
/// \author      fylu
/// \date        2026-12-19
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | Single toggle button replaces the
///                            Designer/Preview pair; its label names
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
/// 2026-12-19 | 0.3.1 | fylu | open_preview always navigates to
///                            /api/preview_html (waits for the listen
///                            port first): with no template loaded the
///                            engine renders an empty report - a blank
///                            A4 page with the preview toolbar
/// 2026-12-19 | 0.3.2 | fylu | open_designer waits for the listen port
///                            before navigating (the first paint used to
///                            be a connection-refused error page)
//********************************************************************
#include "scheda_gui_helpers.hpp"

#include "webview2_embed.hpp"

#include "scheda_icon.h" // embedded icon: icon_load_hicon / IDI_SCHEDA_ICON

#include <windows.h>
#include <commctrl.h>
#include <objbase.h> // CoInitializeEx (WebView2 needs COM)

#include <string>

namespace
{

typedef struct Win32_demo_context_s
{
    const int kDesignerPort;
    const UINT IDC_TOGGLE;

    HINSTANCE hInst;
    webview2::Embed *hEmbed;
    HWND hToggleBtn;
    bool in_preview;
} Win32_demo_context_t;

Win32_demo_context_t *Win32_demo_context(void)
{
    // Plain aggregate init: MSVC has no GNU-style designated initializers.
    static Win32_demo_context_t context = {8090, 1001, nullptr, nullptr,
                                            nullptr, false};

    return &context;
}

void open_designer()
{
    Win32_demo_context_t *context = Win32_demo_context();

    // The designer server survives the designer/preview switches: re-
    // spawning it on every toggle would wipe the loaded template. Start
    // it once (first entry) and reuse it afterwards.
    if (!scheda_gui::designer_server::instance().running() &&
        !scheda_gui::start_designer(context->kDesignerPort, "designer_out"))
    {
        MessageBoxW(nullptr, L"Failed to start the designer server",
                    L"scheda", MB_ICONERROR);
        return;
    }
    // The child just spawned may still be booting: wait for the
    // listen socket or the first paint is a connection-refused
    // error page (the preview path does the same).
    scheda_gui::wait_port(context->kDesignerPort, 3000);
    std::string url = scheda_gui::designer_url(context->kDesignerPort);
    std::wstring wide(url.begin(), url.end());
    context->hEmbed->navigate(wide.c_str());
    context->in_preview = false;
    if (context->hToggleBtn != nullptr)
        SetWindowTextW(context->hToggleBtn, L"Preview (engine)");
}

void open_preview()
{
    Win32_demo_context_t *context = Win32_demo_context();
    // Preview the template the designer currently holds, rendered by the
    // engine into its interactive preview document (GET
    // /api/preview_html). Served by the designer itself, so the
    // document's Print button POSTs /api/print same-origin: the native
    // OS print dialog, never the browser's print preview. With no
    // template loaded the engine renders an empty report: a blank A4
    // page with the same preview toolbar.
    scheda_gui::wait_port(context->kDesignerPort, 3000);
    const std::string url = scheda_gui::designer_url(context->kDesignerPort) +
                            "api/preview_html";
    std::wstring wide(url.begin(), url.end());
    context->hEmbed->navigate(wide.c_str());
    context->in_preview = true;
    if (context->hToggleBtn != nullptr)
        SetWindowTextW(context->hToggleBtn, L"Designer (embedded)");
}

/// One button, two modes: a click switches to the other one.
void on_toggle()
{
    Win32_demo_context_t *context = Win32_demo_context();
    if (context->in_preview)
    {
        open_designer();
    }
    else
    {
        open_preview();
    }
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    Win32_demo_context_t *context = Win32_demo_context();
    switch (msg)
    {
    case WM_CREATE:
    {
        // One toggle button switches between designer and preview; its
        // label always names the mode a click switches to.
        context->hToggleBtn = CreateWindowW(
            L"BUTTON", L"Preview (engine)", WS_VISIBLE | WS_CHILD, 8, 8,
            170, 28, hwnd,
            reinterpret_cast<HMENU>(
                static_cast<std::uintptr_t>(context->IDC_TOGGLE)),
            context->hInst, nullptr);
        context->hEmbed = new webview2::Embed();
        if (!context->hEmbed->init(hwnd))
        {
            MessageBoxW(hwnd, L"WebView2 initialisation failed", L"scheda",
                        MB_ICONERROR);
            return -1;
        }
        open_designer();
        return 0;
    }
    case WM_SIZE:
        if (context->hEmbed)
            context->hEmbed->resize();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == context->IDC_TOGGLE)
            on_toggle();
        return 0;
    case WM_DESTROY:
        scheda_gui::stop_designer();
        delete context->hEmbed;
        context->hEmbed = nullptr;
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int)
{
    // WebView2 (and its COM callbacks) needs a COM apartment on this
    // thread; STA is required by the WebView2 loader. init() pumps the
    // message queue while waiting for the async callbacks.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Win32_demo_context_t *context = Win32_demo_context();
    context->hInst = inst;

    WNDCLASSW wc{};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    // Class icon (title bar / small taskbar): the HICON is created
    // from the ICO embedded in libscheda, not from a file.
    wc.hIcon = scheda::icon_load_hicon(32);
    wc.lpszClassName = L"SchedaWin32Demo";
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Scheda Win32 Demo",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                1024, 720, nullptr, nullptr, inst, nullptr);
    if (hwnd == nullptr)
        return 1;

    // Taskbar icons (small + big); the large one is also used by
    // Alt-Tab. Same embedded source as the class icon above.
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                 reinterpret_cast<LPARAM>(scheda::icon_load_hicon(16)));
    SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                 reinterpret_cast<LPARAM>(scheda::icon_load_hicon(32)));

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
