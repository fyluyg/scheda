//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        gtk_webkit_demo.cpp
/// \brief       Linux GTK demo: embed the scheda designer and the interactive
///              preview in a WebKitGTK web view.
///
///              Build (Linux): needs gtk+-3.0 + webkit2gtk-4.1 dev packages.
///              The designer server runs in-process on a background thread
///              (scheda_designer::serve); the preview shows the loaded
///              template through the designer's /api/preview_html document
///              (a blank A4 page when no template is loaded).
///
/// \version     v0.4.2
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
/// 2026-12-16 | 0.3.0 | fylu | UI state wrapped in a demo_ui singleton
///                            with private mode state and accessors
/// 2026-12-19 | 0.4.0 | fylu | on_preview shows the template the designer
///                            currently holds (engine-rendered
///                            /api/preview_html, whose Print button goes
///                            through the native /api/print channel)
///                            instead of the fixed built-in demo report;
///                            no template loaded = empty page;
///                            on_designer no longer re-spawns the server
///                            on every switch: the loaded template
///                            survives Designer/Preview toggling
/// 2026-12-19 | 0.4.1 | fylu | on_preview always navigates to
///                            /api/preview_html (waits for the listen
///                            port first): with no template loaded the
///                            engine renders an empty report - a blank
///                            A4 page with the preview toolbar
/// 2026-12-19 | 0.4.2 | fylu | on_designer waits for the listen port
///                            before navigating (the first paint used to
///                            be a connection-refused error page)
//********************************************************************
#include "scheda_gui_helpers.hpp"

#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include <cstdio>
#include <string>

namespace
{

const int kDesignerPort = 8090;

/// The demo's mutable UI state. GTK callbacks are plain C function
/// pointers, so they reach the state through demo_ui::instance() instead
/// of loose globals. The web view and the status label are packed by
/// main() and stay public; the toggle button and the current mode are
/// private, mutated only through the member functions below.
class demo_ui
{
public:
    static demo_ui &instance()
    {
        static demo_ui ui;
        return ui;
    }

    GtkWidget *webview = nullptr;
    GtkWidget *status = nullptr;

    void set_status(const std::string &text)
    {
        gtk_label_set_text(GTK_LABEL(status), text.c_str());
    }

    /// Attach the toolbar button (created by main) before the first
    /// switch; afterwards set_mode() keeps its label in sync.
    void attach_toggle(GtkWidget *btn) { toggle_btn_ = btn; }

    /// Mirror the current mode: the toggle label always names the mode a
    /// click switches to.
    void set_mode(bool preview)
    {
        in_preview_ = preview;
        if (toggle_btn_ != nullptr)
            gtk_button_set_label(GTK_BUTTON(toggle_btn_),
                                 preview ? "Designer (embedded)"
                                         : "Preview (engine)");
    }

    bool in_preview() const { return in_preview_; }

private:
    GtkWidget *toggle_btn_ = nullptr;
    bool in_preview_ = false; ///< false = designer shown, true = preview
};

// Log page loads so headless runs can prove the embedded web view reached
// the designer (useful on machines without an interactive desktop).
void on_load_changed(WebKitWebView *, WebKitLoadEvent event, gpointer)
{
    if (event == WEBKIT_LOAD_FINISHED)
    {
        std::printf("webview load finished\n");
    }
    std::fflush(stdout);
}

void on_load_failed(WebKitWebView *, WebKitLoadEvent, gchar *uri,
                    GError *err, gpointer)
{
    std::printf("webview load FAILED: %s (%s)\n", uri != nullptr ? uri : "?",
                err != nullptr ? err->message : "?");
    std::fflush(stdout);
}

void on_designer(GtkWidget *, gpointer)
{
    demo_ui &ui = demo_ui::instance();
    // The designer server survives the designer/preview switches:
    // re-spawning it on every toggle would wipe the loaded template.
    // Start it once (first entry) and reuse it afterwards.
    if (!scheda_gui::designer_server::instance().running() &&
        !scheda_gui::start_designer(kDesignerPort, "designer_out"))
    {
        ui.set_status("Failed to start the designer server");
        return;
    }
    // The child just spawned may still be booting: wait for the
    // listen socket or the first paint is a connection-refused
    // error page (the preview path does the same).
    scheda_gui::wait_port(kDesignerPort, 3000);
    const std::string url = scheda_gui::designer_url(kDesignerPort);
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(ui.webview), url.c_str());
    ui.set_status("Designer: " + url);
    ui.set_mode(false);
}

void on_preview(GtkWidget *, gpointer)
{
    demo_ui &ui = demo_ui::instance();
    // Preview the template the designer currently holds, rendered by the
    // engine into its interactive preview document (GET
    // /api/preview_html). Served by the designer itself, so the
    // document's Print button POSTs /api/print same-origin: the native
    // OS print dialog, never the browser's print preview. With no
    // template loaded the engine renders an empty report: a blank A4
    // page with the same preview toolbar.
    scheda_gui::wait_port(kDesignerPort, 3000);
    const std::string url = scheda_gui::designer_url(kDesignerPort) +
                            "api/preview_html";
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(ui.webview), url.c_str());
    ui.set_status("Preview of the loaded template");
    ui.set_mode(true);
}

/// One button, two modes: a click switches to the other one.
void on_toggle(GtkWidget *, gpointer)
{
    if (demo_ui::instance().in_preview())
        on_designer(nullptr, nullptr);
    else
        on_preview(nullptr, nullptr);
}

gboolean on_window_delete(GtkWidget *, GdkEvent *, gpointer)
{
    scheda_gui::stop_designer();
    gtk_main_quit();
    return TRUE;
}

} // namespace

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);

    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "Scheda GTK Demo");
    gtk_window_set_default_size(GTK_WINDOW(window), 1024, 720);
    g_signal_connect(window, "delete-event", G_CALLBACK(on_window_delete),
                     nullptr);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    // Toolbar: one toggle button switches between designer and preview;
    // its label always names the mode a click switches to.
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(bar, 8);
    gtk_widget_set_margin_end(bar, 8);
    gtk_widget_set_margin_top(bar, 8);
    gtk_widget_set_margin_bottom(bar, 8);

    demo_ui &ui = demo_ui::instance();

    GtkWidget *toggle = gtk_button_new_with_label("Preview (engine)");
    g_signal_connect(toggle, "clicked", G_CALLBACK(on_toggle), nullptr);
    ui.attach_toggle(toggle);
    ui.status = gtk_label_new("Ready");

    gtk_box_pack_start(GTK_BOX(bar), toggle, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(bar), ui.status, FALSE, FALSE, 0);

    ui.webview = webkit_web_view_new();
    g_signal_connect(ui.webview, "load-changed", G_CALLBACK(on_load_changed), nullptr);
    g_signal_connect(ui.webview, "load-failed", G_CALLBACK(on_load_failed),  nullptr);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), ui.webview, TRUE, TRUE, 0);

    gtk_container_add(GTK_CONTAINER(window), box);

    // Open the designer right away so the demo shows something immediately.
    on_designer(nullptr, nullptr);

    gtk_widget_show_all(window);
    gtk_main();

    scheda_gui::stop_designer();
    return 0;
}
