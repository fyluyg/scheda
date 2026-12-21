//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        gtk_demo.cpp
/// \brief       GTK3 preview demo: a window that draws report pages
///              through scheda::render_page_cairo - the host-context
///              preview path meant for embedded GUIs (GTK/Qt/EFL
///              supply the window's cairo_t, the engine draws).
///
///              Runs on WSLg as an ordinary X11/Wayland window (no
///              framebuffer involved). Needs the DESKTOP cairo build:
///              cmake -DSCHEDA_BACKEND_CAIRO=ON -DSCHEDA_CAIRO_SYSTEM=ON
///
///              Sibling demos: fb/ (bare Linux framebuffer, no
///              window system) and lvgl/ (LVGL UI toolkit).
///
///              Usage: scheda_gtk_demo [template.xml] [cjk.ttf]
///              Keys:  PgUp/PgDn  page, +/- or scroll wheel  zoom,
///                     q / Escape  quit
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version (renamed from cairo_preview: this demo IS the GTK preview; fb/lvgl demos carry the bare-graphics forms)
//********************************************************************
#include <gtk/gtk.h>

#include <string>
#include <vector>

#include "backends/cairo_backend.hpp"
#include "demo/cjk_font.hpp"
#include "demo/golden_scaffold.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

#ifndef SCHEDA_SOURCE_DIR
#define SCHEDA_SOURCE_DIR ".."
#endif

namespace {

const char *k_default_template =
    SCHEDA_SOURCE_DIR "/samples/42_golden/42_golden.xml";

struct app_state
{
    scheda::layout_result result;
    std::string cjk_path;
    std::string error;
    int page_index = 0;
    double zoom = 0.85;
    GtkWidget *window = nullptr;
};

bool load_report(app_state &st, const std::string &template_path)
{
    return scheda::demo::golden_render(template_path, st.result, st.error);
}

/// Draw the current page into the widget's cairo context.
gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
    app_state &st = *static_cast<app_state *>(user_data);
    (void)widget;

    const scheda::rendered_page &page = st.result.pages[st.page_index];

    // White background, then the page (centred, at the current zoom).
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);

    const double page_w = page.page_size.w * st.zoom;
    const double page_h = page.page_size.h * st.zoom;
    const int win_w = gtk_widget_get_allocated_width(widget);
    const int win_h = gtk_widget_get_allocated_height(widget);
    cairo_translate(cr, (win_w - page_w) / 2.0, (win_h - page_h) / 2.0);

    std::string error;
    if (!scheda::render_page_cairo(cr, page, st.cjk_path, st.zoom, error))
    {
        // Draw the error across the top so it is not silently invisible.
        cairo_set_source_rgb(cr, 0.8, 0.0, 0.0);
        cairo_move_to(cr, 8.0, 16.0);
        cairo_show_text(cr, error.c_str());
    }
    return TRUE;
}

void update_title(app_state &st)
{
    char title[128];
    std::snprintf(title, sizeof(title),
                  "scheda gtk demo - page %d/%zu - zoom %d%%",
                  st.page_index + 1, st.result.pages.size(),
                  static_cast<int>(st.zoom * 100.0 + 0.5));
    gtk_window_set_title(GTK_WINDOW(st.window), title);
}

void set_zoom(app_state &st, double zoom)
{
    if (zoom < 0.1 || zoom > 8.0)
        return;
    st.zoom = zoom;
    update_title(st);
    gtk_widget_queue_draw(st.window);
}

gboolean on_key(GtkWidget *, GdkEventKey *event, gpointer user_data)
{
    app_state &st = *static_cast<app_state *>(user_data);

    switch (event->keyval)
    {
    case GDK_KEY_q:
    case GDK_KEY_Escape:
        gtk_main_quit();
        return TRUE;
    case GDK_KEY_Page_Down:
        if (st.page_index + 1 < static_cast<int>(st.result.pages.size()))
        {
            ++st.page_index;
            update_title(st);
            gtk_widget_queue_draw(st.window);
        }
        return TRUE;
    case GDK_KEY_Page_Up:
        if (st.page_index > 0)
        {
            --st.page_index;
            update_title(st);
            gtk_widget_queue_draw(st.window);
        }
        return TRUE;
    case GDK_KEY_plus:
    case GDK_KEY_equal:
        set_zoom(st, st.zoom * 1.25);
        return TRUE;
    case GDK_KEY_minus:
        set_zoom(st, st.zoom / 1.25);
        return TRUE;
    default:
        return FALSE;
    }
}

gboolean on_scroll(GtkWidget *, GdkEventScroll *event, gpointer user_data)
{
    app_state &st = *static_cast<app_state *>(user_data);

    if (event->direction == GDK_SCROLL_UP)
        set_zoom(st, st.zoom * 1.1);
    else if (event->direction == GDK_SCROLL_DOWN)
        set_zoom(st, st.zoom / 1.1);
    return TRUE;
}

} // namespace

int main(int argc, char **argv)
{
    app_state st;
    const std::string template_path =
        argc > 1 ? argv[1] : k_default_template;
    st.cjk_path = argc > 2 ? argv[2] : scheda::demo::find_cjk_font();

    if (!load_report(st, template_path))
    {
        std::fprintf(stderr, "gtk_demo: %s\n", st.error.c_str());
        return 1;
    }
    if (st.result.pages.empty())
    {
        std::fprintf(stderr, "gtk_demo: layout produced no pages\n");
        return 1;
    }

    gtk_init(&argc, &argv);

    st.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(st.window), "scheda gtk demo");
    gtk_window_set_default_size(
        GTK_WINDOW(st.window),
        static_cast<int>(st.result.pages[0].page_size.w * st.zoom),
        static_cast<int>(st.result.pages[0].page_size.h * st.zoom));

    GtkWidget *area = gtk_drawing_area_new();
    gtk_container_add(GTK_CONTAINER(st.window), area);
    gtk_widget_add_events(area,
                          GDK_KEY_PRESS_MASK | GDK_SCROLL_MASK);

    g_signal_connect(area, "draw", G_CALLBACK(on_draw), &st);
    g_signal_connect(st.window, "key-press-event", G_CALLBACK(on_key), &st);
    g_signal_connect(st.window, "scroll-event", G_CALLBACK(on_scroll), &st);
    g_signal_connect(st.window, "destroy", G_CALLBACK(gtk_main_quit),
                     nullptr);

    gtk_widget_show_all(st.window);
    update_title(st);
    gtk_main();
    return 0;
}
