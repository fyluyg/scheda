//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        lvgl_demo.cpp
/// \brief       LVGL 9.x preview demo: show report pages inside an
///              LVGL screen - the embedded UI toolkit path.
///
///              Data flow: scheda::render_page_cairo renders one page
///              into a cairo ARGB32 image surface (premultiplied BGRA
///              in memory, alpha = 255 because the page is painted on
///              opaque white first), the pixels are handed to LVGL as
///              an lv_image_dsc_t (LV_COLOR_FORMAT_ARGB8888) and the
///              page is shown with lv_image_set_scale().
///
///              Pages flip automatically every `cycle` seconds; each
///              flip re-renders the report into the same buffer and
///              invalidates the image.
///
///              Builds only when 3rdparty/lvgl-9.3.0/ (plus lv_drivers
///              for the SDL window) are unpacked - see README.md for
///              the exact setup. On a real device swap the SDL window
///              creation for the fbdev driver; the render side below
///              is unchanged.
///
///              NOT COMPILED HERE: lvgl sources are not vendored on
///              the development machine; this file is provided
///              against the lvgl 9.3 API (README.md lists the exact
///              repos/versions and the verification steps).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version (SDL window on host,
///                              fbdev driver on the device)
//********************************************************************
#include <lvgl/lvgl.h>

// lv_drivers repo: the SDL window backend (host verification under
// WSLg). On a real device include the fbdev driver instead and create
// the display with lv_linux_fbdev_create().
#include <sdl/lv_sdl_window.h>

#include <cairo.h>

#include <unistd.h>

#include <cstdio>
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

namespace
{

const char *k_default_template =
    SCHEDA_SOURCE_DIR "/samples/42_golden/42_golden.xml";

/// Render one page into `pixels` (RGBA bytes, LV_COLOR_FORMAT_ARGB8888)
/// and return the frame size in pixels.
bool render_into(const scheda::rendered_page &page, const std::string &cjk,
                    double scale, std::vector<unsigned char> &pixels, int &w,
                    int &h, std::string &error)
{
    w = static_cast<int>(page.page_size.w * scale + 0.5);
    h = static_cast<int>(page.page_size.h * scale + 0.5);
    cairo_surface_t *surf =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surf);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);
    if (!scheda::render_page_cairo(cr, page, cjk, scale, error))
    {
        cairo_destroy(cr);
        cairo_surface_destroy(surf);
        return false;
    }
    cairo_destroy(cr);

    // Cairo ARGB32 is premultiplied BGRA in memory; LVGL 9's
    // LV_COLOR_FORMAT_ARGB8888 stores ARGB little-endian, i.e. the same
    // B,G,R,A byte order. The page is painted on opaque white, so the
    // premultiplied RGB values equal the plain RGB values - a straight
    // copy is correct. (If colours look wrong on a port, verify the
    // byte order assumption here first.)
    cairo_surface_flush(surf);
    pixels.assign(cairo_image_surface_get_data(surf),
                    cairo_image_surface_get_data(surf) +
                        static_cast<std::size_t>(
                            cairo_image_surface_get_stride(surf)) *
                            h);
    cairo_surface_destroy(surf);
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    const std::string tpl = argc > 1 ? argv[1] : k_default_template;
    const std::string cjk = argc > 2 ? argv[2] : scheda::demo::find_cjk_font();

    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(tpl, result, error))
    {
        std::fprintf(stderr, "lvgl_demo: %s\n", error.c_str());
        return 1;
    }
    if (result.pages.empty())
    {
        std::fprintf(stderr, "lvgl_demo: layout produced no pages\n");
        return 1;
    }

    lv_init();

    // Host path (WSLg): SDL window. Device path: lv_linux_fbdev_create()
    // from lv_drivers' fbdev backend instead - everything below stays.
    lv_sdl_window_create(800, 480);

    // Render the first page and hand it to LVGL as an image.
    std::vector<unsigned char> pixels;
    int w = 0, h = 0;
    double scale = 1.0;
    if (!render_into(result.pages[0], cjk, scale, pixels, w, h, error))
    {
        std::fprintf(stderr, "lvgl_demo: %s\n", error.c_str());
        return 1;
    }

    static lv_image_dsc_t img_dsc;
    img_dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
    img_dsc.header.w = static_cast<uint32_t>(w);
    img_dsc.header.h = static_cast<uint32_t>(h);
    img_dsc.header.stride = static_cast<uint32_t>(w * 4);
    img_dsc.data_size = static_cast<uint32_t>(pixels.size());
    img_dsc.data = pixels.data();

    lv_obj_t *img = lv_image_create(lv_screen_active());
    lv_image_set_src(img, &img_dsc);
    lv_obj_center(img);

    std::size_t page_index = 0;
    for (;;)
    {
        lv_timer_handler();
        usleep(5000);

        // Simple auto flip every ~3 s: re-render and invalidate.
        static unsigned int tick = 0;
        if (++tick >= 600 && result.pages.size() > 1)
        {
            tick = 0;
            page_index = (page_index + 1) % result.pages.size();
            if (render_into(result.pages[page_index], cjk, scale, pixels,
                            w, h, error))
            {
                lv_obj_invalidate(img);
            }
        }
    }
    return 0;
}
