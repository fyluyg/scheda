//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        fb_demo.cpp
/// \brief       Pure Linux framebuffer preview demo.
///
///              Renders report pages through the cairo backend into an
///              image surface, converts the pixels to the framebuffer's
///              colour format and writes them straight into the mmap'd
///              video memory of /dev/fb0 - no window system, no toolkit,
///              no X11/Wayland. This is the embedded "bare graphics"
///              preview path (the one WSL cannot exercise for real).
///
///              The cairo render is the shared drawing path
///              (render_page_cairo); the demo only owns the fb driver
///              glue: open -> vinfo/finfo -> mmap -> put frames.
///
///              Any sample template works: sibling .json/.csv/.db data
///              files next to the template are bound automatically
///              (the viewer convention, demo/data_sources.hpp); the
///              default golden template uses its built-in model rows.
///
///              Usage: scheda_fb_demo [template.xml] [cjk.ttf]
///                       [--dev /dev/fb0] [--cycle <sec>]
///                       [--dump out.png] [--scale <f>]
///                --dev    framebuffer device (default /dev/fb0)
///                --cycle  page flip interval in seconds (default 3;
///                         0 = draw the first page once and exit)
///                --dump   write the first frame to a PNG instead of
///                         opening the device (host-side verification:
///                         WSL has no framebuffer device)
///                --scale  zoom override (default: fit to screen)
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | cycle sleep folded into scheda::plat::sleep_ms
/// 2026-12-21 | 0.1.2 | fylu | any sample template renders now: sibling
///                           JSON/CSV/SQLite data files are bound
///                           automatically (demo/data_sources.hpp), the
///                           golden model rows back the default template
//********************************************************************
#include <cairo.h>

#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "backends/cairo_backend.hpp"
#include "demo/cjk_font.hpp"
#include "demo/data_sources.hpp"
#include "demo/golden_scaffold.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "plat/plat_util.hpp"
#include "xml/report_xml.hpp"

#ifndef SCHEDA_SOURCE_DIR
#define SCHEDA_SOURCE_DIR ".."
#endif

namespace
{

const char *k_default_template =
    SCHEDA_SOURCE_DIR "/samples/42_golden/42_golden.xml";

/// One Linux framebuffer device: open, probe, mmap, put pixels.
/// Writes are made through the mmap'd video memory; each put() is a
/// full-screen frame.
struct framebuffer
{
    int fd = -1;
    unsigned char *map = nullptr;
    unsigned long map_len = 0;
    unsigned int w = 0, h = 0; ///< visible resolution
    unsigned int stride = 0;   ///< bytes per row (line_length)
    unsigned int bpp = 0;
    unsigned int r_off = 0, g_off = 0, b_off = 0;

    bool open(const char *dev, std::string &error)
    {
        fd = ::open(dev, O_RDWR);
        if (fd < 0)
        {
            error = std::string("open ") + dev + ": " + std::strerror(errno);
            return false;
        }
        fb_var_screeninfo vi;
        fb_fix_screeninfo fi;
        if (::ioctl(fd, FBIOGET_VSCREENINFO, &vi) != 0 ||
            ::ioctl(fd, FBIOGET_FSCREENINFO, &fi) != 0)
        {
            error = std::string("fb ioctl: ") + std::strerror(errno);
            ::close(fd);
            fd = -1;
            return false;
        }
        w = vi.xres;
        h = vi.yres;
        bpp = vi.bits_per_pixel;
        r_off = vi.red.offset;
        g_off = vi.green.offset;
        b_off = vi.blue.offset;
        stride = fi.line_length;
        map_len = fi.smem_len;
        map = static_cast<unsigned char *>(
            ::mmap(nullptr, map_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
        if (map == MAP_FAILED)
        {
            error = std::string("mmap fb: ") + std::strerror(errno);
            ::close(fd);
            fd = -1;
            map = nullptr;
            return false;
        }
        return true;
    }

    void close()
    {
        if (map != nullptr)
            ::munmap(map, map_len);
        if (fd >= 0)
            ::close(fd);
        map = nullptr;
        fd = -1;
    }

    /// Blit one ARGB32 frame (centred, black letterbox) into video
    /// memory. Cairo image surfaces are premultiplied BGRA in memory;
    /// the page is painted on opaque white first, so alpha is 255 and
    /// only the RGB bytes matter.
    void put(cairo_surface_t *surf)
    {
        cairo_surface_flush(surf);
        const unsigned char *src = cairo_image_surface_get_data(surf);
        const int sw = cairo_image_surface_get_width(surf);
        const int sh = cairo_image_surface_get_height(surf);
        const int sstride = cairo_image_surface_get_stride(surf);

        std::memset(map, 0, static_cast<std::size_t>(stride) * h);

        const int ox = sw < static_cast<int>(w) ? (w - sw) / 2 : 0;
        const int oy = sh < static_cast<int>(h) ? (h - sh) / 2 : 0;
        const int x1 = ox + sw > static_cast<int>(w) ? w : ox + sw;
        const int y1 = oy + sh > static_cast<int>(h) ? h : oy + sh;

        for (int y = oy; y < y1; ++y)
        {
            const unsigned char *sp = src + (y - oy) * sstride;
            unsigned char *dp = map + static_cast<std::size_t>(y) * stride;
            if (bpp == 16)
            {
                // RGB565.
                uint16_t *d16 = reinterpret_cast<uint16_t *>(dp);
                for (int x = ox; x < x1; ++x)
                {
                    const unsigned char *p = sp + (x - ox) * 4;
                    const unsigned int r = p[2], g = p[1], b = p[0];
                    d16[x] = static_cast<uint16_t>(((r >> 3) << 11) |
                                                    ((g >> 2) << 5) |
                                                    (b >> 3));
                }
            }
            else if (bpp == 32)
            {
                // XRGB8888 (or BGRx depending on the hardware offsets).
                uint32_t *d32 = reinterpret_cast<uint32_t *>(dp);
                for (int x = ox; x < x1; ++x)
                {
                    const unsigned char *p = sp + (x - ox) * 4;
                    d32[x] = (static_cast<uint32_t>(p[2]) << r_off) |
                                (static_cast<uint32_t>(p[1]) << g_off) |
                                (static_cast<uint32_t>(p[0]) << b_off);
                }
            }
            else
            {
                // 24bpp packed (rare on embedded panels).
                unsigned char *d24 = dp + static_cast<std::size_t>(ox) * 3;
                for (int x = ox; x < x1; ++x)
                {
                    const unsigned char *p = sp + (x - ox) * 4;
                    *d24++ = p[2];
                    *d24++ = p[1];
                    *d24++ = p[0];
                }
            }
        }
    }
};

/// Render one page into a fresh ARGB32 image surface at `scale`.
cairo_surface_t *render_frame(const scheda::rendered_page &page,
                                const std::string &cjk_path, double scale,
                                std::string &error)
{
    const int w = static_cast<int>(page.page_size.w * scale + 0.5);
    const int h = static_cast<int>(page.page_size.h * scale + 0.5);
    cairo_surface_t *surf =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surf);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);
    if (!scheda::render_page_cairo(cr, page, cjk_path, scale, error))
    {
        cairo_destroy(cr);
        cairo_surface_destroy(surf);
        return nullptr;
    }
    cairo_destroy(cr);
    return surf;
}

} // namespace

int main(int argc, char **argv)
{
    std::string tpl = k_default_template;
    std::string cjk;
    std::string dev = "/dev/fb0";
    int cycle_sec = 3;
    std::string dump_path;
    double scale_override = 0.0;

    // Positional arguments: template, then CJK font; options anywhere.
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--dev" && i + 1 < argc)
            dev = argv[++i];
        else if (a == "--cycle" && i + 1 < argc)
            cycle_sec = std::atoi(argv[++i]);
        else if (a == "--dump" && i + 1 < argc)
            dump_path = argv[++i];
        else if (a == "--scale" && i + 1 < argc)
            scale_override = std::atof(argv[++i]);
        else if (a == "--help")
        {
            std::printf("usage: scheda_fb_demo [template.xml] [cjk.ttf] "
                        "[--dev /dev/fb0] [--cycle <sec>] [--dump out.png] "
                        "[--scale <f>]\n");
            return 0;
        }
        else if (!a.empty() && a[0] != '-')
        {
            positional.push_back(a);
        }
    }
    if (!positional.empty())
        tpl = positional[0];
    cjk = positional.size() > 1 ? positional[1]
                                : scheda::demo::find_cjk_font();

    scheda::layout_result result;
    scheda::string error;
    scheda::report_model model;
    if (!scheda::read_report_xml_file(tpl, model, error))
    {
        std::fprintf(stderr, "fb_demo: %s\n", error.c_str());
        return 1;
    }

    // Data: sibling JSON/CSV/SQLite files next to the template (the
    // viewer convention) cover the general samples; the golden model
    // rows and the "gimg" variable back the default 42_golden template.
    scheda::demo::golden_rows golden;
    std::map<std::string, scheda::row_source *> sources;
    sources["golden"] = &golden;
    scheda::demo::sibling_sources owners;
    std::vector<std::string> notes;
    scheda::demo::attach_sibling_sources(tpl, sources, owners, notes);
    for (const std::string &note : notes)
        std::fprintf(stderr, "fb_demo: %s\n", note.c_str());

    std::map<std::string, std::string> vars;
    vars["gimg"] = scheda::demo::k_gimg;

    if (!scheda::layout_report_multi(model, sources, &vars, nullptr,
                                     result, error))
    {
        std::fprintf(stderr, "fb_demo: %s\n", error.c_str());
        return 1;
    }
    if (result.pages.empty())
    {
        std::fprintf(stderr, "fb_demo: layout produced no pages\n");
        return 1;
    }

    framebuffer fb;
    double scale = scale_override;
    if (!dump_path.empty())
    {
        // Host-side verification mode: no device, just a PNG frame.
        scale = scale > 0.0 ? scale : 1.0;
        cairo_surface_t *frame =
            render_frame(result.pages[0], cjk, scale, error);
        if (frame == nullptr)
        {
            std::fprintf(stderr, "fb_demo: %s\n", error.c_str());
            return 1;
        }
        const cairo_status_t st =
            cairo_surface_write_to_png(frame, dump_path.c_str());
        cairo_surface_destroy(frame);
        if (st != CAIRO_STATUS_SUCCESS)
        {
            std::fprintf(stderr, "fb_demo: PNG dump failed: %s\n",
                         cairo_status_to_string(st));
            return 1;
        }
        std::printf("fb_demo: frame dumped to %s\n", dump_path.c_str());
        return 0;
    }

    if (!fb.open(dev.c_str(), error))
    {
        std::fprintf(stderr,
                     "fb_demo: %s\n"
                     "  (no framebuffer device; on the host use --dump "
                     "out.png to verify the frame)\n",
                     error.c_str());
        return 1;
    }
    std::printf("fb_demo: %s %ux%u bpp%u, stride %u\n", dev.c_str(), fb.w,
                fb.h, fb.bpp, fb.stride);

    if (scale <= 0.0)
    {
        // Fit the first page into the panel with a small margin.
        const double sx = static_cast<double>(fb.w) /
                          result.pages[0].page_size.w;
        const double sy = static_cast<double>(fb.h) /
                          result.pages[0].page_size.h;
        scale = (sx < sy ? sx : sy) * 0.95;
        if (scale < 0.05)
            scale = 0.05;
    }

    std::size_t page_index = 0;
    for (;;)
    {
        const scheda::rendered_page &page = result.pages[page_index];
        cairo_surface_t *frame = render_frame(page, cjk, scale, error);
        if (frame == nullptr)
        {
            std::fprintf(stderr, "fb_demo: %s\n", error.c_str());
            fb.close();
            return 1;
        }
        fb.put(frame);
        cairo_surface_destroy(frame);

        if (cycle_sec <= 0 || result.pages.size() == 1)
            break;
        scheda::plat::sleep_ms(static_cast<int>(cycle_sec) * 1000);
        page_index = (page_index + 1) % result.pages.size();
    }

    fb.close();
    return 0;
}
