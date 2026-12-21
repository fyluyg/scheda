//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        webview2_embed.hpp
/// \brief       Minimal WebView2 wrapper shared by the Win32, MFC and DuiLib
///              scheda GUI demos.
///
///              Requirements:
///                - Microsoft WebView2 SDK (NuGet: Microsoft.Web.WebView2)
///                - WebView2 Runtime (preinstalled on Windows 10/11)
///              Add the SDK's include directory to WEBVIEW2_SDK_INCLUDE and
///              link WebView2Loader.dll.lib.
///
///              NOTE: built and run-verified with the Win32 / MFC / DuiLib
///              demos on Windows 22H2 (VS 2026, WebView2 SDK 1.0.2739.15).
///              The host UI thread must initialise STA before init(); init()
///              pumps messages while the async creation callbacks arrive.
///
///              on_message() wires the WebView2 WebMessage bridge: page
///              script window.chrome.webview.postMessage(text) reaches the
///              host callback. Pages hosted with NavigateToString (about:
///              blank origin) have no server to fetch, so this is how an
///              engine-rendered preview asks the host to print.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | WebMessage bridge: on_message() wires
///                            add_WebMessageReceived so page script
///                            window.chrome.webview.postMessage()
///                            reaches a host callback
//********************************************************************
#ifndef WEBVIEW2_EMBED_HPP
#define WEBVIEW2_EMBED_HPP

#ifndef _WIN32
#error "webview2_embed.hpp is Windows-only"
#endif

#include <windows.h>
#include <wrl.h>

#include <WebView2.h>

#include <functional>
#include <string>

namespace webview2
{

/// Owns a WebView2 environment + controller filling a host HWND.
/// init() blocks (max ~10 s) until the controller is ready; navigation
/// requests made before that are queued and applied on readiness.
class Embed
{
public:
    Embed() : m_ready(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~Embed()
    {
        if (m_controller)
            m_controller->Close();
        if (m_ready)
            CloseHandle(m_ready);
    }
    Embed(const Embed &) = delete;
    Embed &operator=(const Embed &) = delete;

    bool init(HWND host)
    {
        m_host = host;
        HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, nullptr, nullptr,
            Microsoft::WRL::Callback<
                ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Environment *env) -> HRESULT
                {
                    if (FAILED(hr) || env == nullptr)
                    {
                        m_last_hr = hr;
                        SetEvent(m_ready);
                        return hr;
                    }
                    return env->CreateCoreWebView2Controller(
                        m_host,
                        Microsoft::WRL::Callback<
                            ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [this](HRESULT hr,
                                    ICoreWebView2Controller *controller)
                                -> HRESULT
                            {
                                if (SUCCEEDED(hr) && controller != nullptr)
                                {
                                    m_controller = controller;
                                    // A freshly created controller is
                                    // invisible by default; without this
                                    // the host window stays blank white.
                                    m_controller->put_IsVisible(TRUE);
                                    m_controller->get_CoreWebView2(
                                        &m_webview);
                                    // The host may have registered a
                                    // WebMessage handler before init
                                    // finished; wire it now that the
                                    // web view exists.
                                    if (m_message_fn)
                                        wire_message();
                                    resize();
                                    if (!m_pending.empty())
                                    {
                                        m_webview->Navigate(
                                            m_pending.c_str());
                                        m_pending.clear();
                                    }
                                }
                                else
                                {
                                    m_last_hr = hr;
                                }
                                SetEvent(m_ready);
                                return S_OK;
                            })
                            .Get());
                })
                .Get());
        if (FAILED(hr))
        {
            m_last_hr = hr;
            return false;
        }
        // The creation callbacks are delivered through the thread's COM
        // apartment (the demos initialise STA). A plain wait would never
        // see them: pump the message queue while waiting, up to 10 s.
        for (;;)
        {
            const DWORD r = MsgWaitForMultipleObjects(
                1, &m_ready, FALSE, 10000, QS_ALLINPUT);
            if (r == WAIT_OBJECT_0)
                break; // m_ready signaled (success or failure recorded)
            if (r != WAIT_OBJECT_0 + 1)
                return false; // timeout
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return m_controller != nullptr;
    }

    /// HRESULT of the failed creation step (S_OK when init succeeded or
    /// was never attempted) - diagnostic hook for the demos.
    HRESULT last_hr() const { return m_last_hr; }

    /// Size the web view to the host's client area.
    void resize()
    {
        if (!m_controller)
            return;
        RECT rc{};
        GetClientRect(m_host, &rc);
        m_controller->put_Bounds(rc);
    }

    void navigate(const wchar_t *url)
    {
        if (m_webview)
            m_webview->Navigate(url);
        else
            m_pending = url;
    }

    /// Show a self-contained UTF-8 HTML document.
    void set_html(const std::string &utf8)
    {
        const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1,
                                            nullptr, 0);
        std::wstring wide(static_cast<std::size_t>(len > 0 ? len : 1), L'\0');
        if (len > 0)
            MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(),
                                len);
        if (m_webview)
            m_webview->NavigateToString(wide.c_str());
    }

    /// Register the WebMessage handler: page script
    /// window.chrome.webview.postMessage(text) reaches fn (UTF-8). May be
    /// called before init() finished - the handler is wired as soon as
    /// the web view exists. Call with an empty std::function to detach.
    void on_message(const std::function<void(const std::string &)> &fn)
    {
        m_message_fn = fn;
        if (m_webview && fn)
            wire_message();
    }

    HWND host() const { return m_host; }

private:
    /// Subscribe add_WebMessageReceived once (init finished + handler
    /// registered); the token keeps the callback alive for unwiring.
    void wire_message()
    {
        if (m_msg_wired || m_webview == nullptr)
            return;
        m_webview->add_WebMessageReceived(
            Microsoft::WRL::Callback<
                ICoreWebView2WebMessageReceivedEventHandler>(
                [this](ICoreWebView2 *,
                       ICoreWebView2WebMessageReceivedEventArgs *args)
                    -> HRESULT
                {
                    LPWSTR raw = nullptr;
                    if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) &&
                            raw != nullptr)
                    {
                        // TryGetWebMessageAsString allocates with
                        // CoTaskMemAlloc; free it after conversion.
                        const int len = WideCharToMultiByte(
                            CP_UTF8, 0, raw, -1, nullptr, 0, nullptr,
                            nullptr);
                        std::string utf8(
                            static_cast<std::size_t>(len > 0 ? len - 1
                                                              : 0),
                            '\0');
                        if (len > 1)
                            WideCharToMultiByte(CP_UTF8, 0, raw, -1,
                                                utf8.data(), len, nullptr,
                                                nullptr);
                        CoTaskMemFree(raw);
                        if (m_message_fn)
                            m_message_fn(utf8);
                    }
                    return S_OK;
                })
                .Get(),
            &m_msg_token);
        m_msg_wired = true;
    }

    HWND m_host = nullptr;
    HANDLE m_ready = nullptr;
    HRESULT m_last_hr = S_OK;
    std::wstring m_pending;
    std::function<void(const std::string &)> m_message_fn;
    EventRegistrationToken m_msg_token{};
    bool m_msg_wired = false;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> m_controller;
    Microsoft::WRL::ComPtr<ICoreWebView2> m_webview;
};

} // namespace webview2

#endif // WEBVIEW2_EMBED_HPP
