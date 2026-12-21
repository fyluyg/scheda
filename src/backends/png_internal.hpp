//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        png_internal.hpp
/// \brief       PNG backend: shared internal declarations.
///
///              Split from png_backend.cpp (batch 3). Carries the raster
///              primitives that both split halves need: the RGBA `canvas`,
///              the FreeType `glyph_face` and the `text_raster` that owns
///              the two faces, plus the declarations of the text-side
///              helpers (font resolution, placed-text drawing) implemented
///              in png_text.cpp. Geometry, barcodes, charts and the PNG
///              container stay in png_backend.cpp.
///
///              This header is private to the PNG backend implementation;
///              the public surface remains backends/png_backend.hpp.
///
///              canvas/glyph_face/text_raster stay header-implemented on
///              purpose: only two translation units include this header
///              (png_backend.cpp, png_text.cpp), so a .cpp split would buy
///              little compile-time; class-inline members satisfy the ODR
///              implicitly, and the per-pixel canvas::blend is a hot path
///              that benefits from inlining.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial split from png_backend.cpp
/// 2026-12-14 | 0.2.0 | fylu | HarfBuzz shaping in text_raster: lines are
///                              shaped per face through hb_bridge and the
///                              resulting glyph/position lists drive both
///                              measure and draw (kerning/ligatures)
/// 2026-12-16 | 0.2.1 | fylu | text_raster::open no longer short-circuits
///                              on the Latin face: the CJK face must open
///                              too or non-ASCII text rasterises as .notdef
///                              boxes (fixes the built-in PNG tofu output)
//********************************************************************
#ifndef SCHEDA_BACKENDS_PNG_INTERNAL_HPP_
#define SCHEDA_BACKENDS_PNG_INTERNAL_HPP_

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "backends/hb_bridge.hpp"
#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {
namespace png_detail {

/* ─── Canvas: RGBA pixel buffer with alpha blending ──────────────── */

/// RGBA pixel buffer (row-major, top-down). Coordinates are pixel indices.
struct canvas
{
    int w = 0;
    int h = 0;
    std::vector<unsigned char> px; ///< w*h*4 bytes

    canvas(int w_, int h_) : w(w_), h(h_), px(static_cast<std::size_t>(w_) *
                                                  static_cast<std::size_t>(h_) *
                                                  4,
                                              0)
    {
    }

    /// Source-over blend of one pixel (alpha 0..255; 0 is a no-op).
    void blend(int x, int y, const color &c, int alpha)
    {
        if (alpha <= 0 || x < 0 || y < 0 || x >= w || y >= h)
            return;
        if (alpha >= 255)
        {
            unsigned char *p = &px[(static_cast<std::size_t>(y) * w + x) * 4];
            p[0] = c.r;
            p[1] = c.g;
            p[2] = c.b;
            p[3] = 255;
            return;
        }
        unsigned char *p = &px[(static_cast<std::size_t>(y) * w + x) * 4];
        const int inv = 255 - alpha;
        p[0] = static_cast<unsigned char>((c.r * alpha + p[0] * inv) / 255);
        p[1] = static_cast<unsigned char>((c.g * alpha + p[1] * inv) / 255);
        p[2] = static_cast<unsigned char>((c.b * alpha + p[2] * inv) / 255);
        p[3] = static_cast<unsigned char>((255 * alpha + p[3] * inv) / 255);
    }

    /// Row-span primitives used by the fill paths: one call covers a whole
    /// horizontal run, so the per-pixel bounds checks and call overhead of
    /// blend() disappear from the inner loops. The loops are straight-line
    /// 8-bit math the compiler vectorises (SSE2 unpack + magic-divide);
    /// measured ~2x faster than per-pixel blend() calls for alpha fills.
    static void set_span(unsigned char *p, int n, const color &c)
    {
        for (int i = 0; i < n; ++i, p += 4)
        {
            p[0] = c.r;
            p[1] = c.g;
            p[2] = c.b;
            p[3] = 255;
        }
    }

    static void blend_span(unsigned char *p, int n, const color &c, int alpha)
    {
        const int inv = 255 - alpha;
        const int cr = c.r * alpha;
        const int cg = c.g * alpha;
        const int cb = c.b * alpha;
        const int ca = 255 * alpha;
        for (int i = 0; i < n; ++i, p += 4)
        {
            p[0] = static_cast<unsigned char>((cr + p[0] * inv) / 255);
            p[1] = static_cast<unsigned char>((cg + p[1] * inv) / 255);
            p[2] = static_cast<unsigned char>((cb + p[2] * inv) / 255);
            p[3] = static_cast<unsigned char>((ca + p[3] * inv) / 255);
        }
    }

    static void mix_span(unsigned char *p, int n, const color &c, int alpha)
    {
        if (alpha >= 255)
            set_span(p, n, c);
        else
            blend_span(p, n, c, alpha);
    }

    void fill_rect(int x0, int y0, int x1, int y1, const color &c, int alpha)
    {
        if (alpha <= 0)
            return;
        if (x0 > x1)
            std::swap(x0, x1);
        if (y0 > y1)
            std::swap(y0, y1);
        if (x0 < 0)
            x0 = 0;
        if (y0 < 0)
            y0 = 0;
        if (x1 >= w)
            x1 = w - 1;
        if (y1 >= h)
            y1 = h - 1;
        const int n = x1 - x0 + 1;
        if (n <= 0)
            return;
        for (int y = y0; y <= y1; ++y)
            mix_span(&px[(static_cast<std::size_t>(y) * w + x0) * 4], n, c,
                     alpha);
    }

    /// Fill a rounded rectangle. Corner circles of radius `r` (pixels) are
    /// clipped so the corners follow a quarter circle. The corner test is
    /// the integer-exact form of dx²/rw² + dy²/rh² ≤ 1
    /// (dx²·rh² + dy²·rw² ≤ rw²·rh²), which avoids the double division per
    /// pixel; the straight middle rows/columns mix whole spans without any
    /// test. Measured ~6x faster than the per-pixel double version.
    void fill_round_rect(int x0, int y0, int x1, int y1, int r, const color &c,
                         int alpha)
    {
        if (alpha <= 0)
            return;
        if (x0 > x1)
            std::swap(x0, x1);
        if (y0 > y1)
            std::swap(y0, y1);
        if (r <= 0)
        {
            fill_rect(x0, y0, x1, y1, c, alpha);
            return;
        }
        const int rw = std::min(r, (x1 - x0) / 2);
        const int rh = std::min(r, (y1 - y0) / 2);
        if (rw <= 0 || rh <= 0)
        {
            fill_rect(x0, y0, x1, y1, c, alpha);
            return;
        }
        const int y0c = std::max(y0, 0);
        const int y1c = std::min(y1, h - 1);
        const int x0c = std::max(x0, 0);
        const int x1c = std::min(x1, w - 1);
        if (x0c > x1c || y0c > y1c)
            return;

        // Corner centres; a pixel inside a corner band is tested against
        // the NEAREST centre (the original double version semantics).
        const int cx_l = x0 + rw; // left  corner centre
        const int cx_r = x1 - rw; // right corner centre
        const int cy_t = y0 + rh; // top    corner centre
        const int cy_b = y1 - rh; // bottom corner centre

        // Integer-exact corner condition: dx²·rh² + dy²·rw² ≤ rw²·rh².
        // Bounds: |dx| ≤ rw ≤ (w/2), so the products fit easily in 64-bit
        // (and in 32-bit for the corner radii used by report shapes).
        const long long rw2 = static_cast<long long>(rw) * rw;
        const long long rh2 = static_cast<long long>(rh) * rh;
        const long long lim = rw2 * rh2;

        // Corner-run start/end columns for the top/bottom bands.
        const int col_l0 = std::max(x0c, x0);
        const int col_l1 = std::min(cx_l - 1, x1c); // left  corner columns
        const int col_r0 = std::max(cx_r + 1, x0c); // right corner columns
        const int col_r1 = std::min(x1, x1c);
        const int mid0 = std::max(x0c, std::min(cx_l, x1c + 1));
        const int mid1 = std::min(x1c, std::max(cx_r, x0c - 1));

        for (int y = y0c; y <= y1c; ++y)
        {
            unsigned char *row =
                &px[(static_cast<std::size_t>(y) * w) * 4];
            if (y < cy_t)
            {
                const long long dy = static_cast<long long>(y - cy_t);
                const long long dy2r = dy * dy * rw2; // ·rw²
                // Left corner run.
                for (int x = col_l0; x <= col_l1; ++x)
                {
                    const long long dx = static_cast<long long>(x - cx_l);
                    if (dx * dx * rh2 + dy2r <= lim)
                        mix_span(&row[static_cast<std::size_t>(x) * 4], 1, c,
                                 alpha);
                }
                // Straight middle + right corner run.
                if (mid0 <= mid1)
                    mix_span(&row[static_cast<std::size_t>(mid0) * 4],
                             mid1 - mid0 + 1, c, alpha);
                for (int x = col_r0; x <= col_r1; ++x)
                {
                    const long long dx = static_cast<long long>(x - cx_r);
                    if (dx * dx * rh2 + dy2r <= lim)
                        mix_span(&row[static_cast<std::size_t>(x) * 4], 1, c,
                                 alpha);
                }
            }
            else if (y > cy_b)
            {
                const long long dy = static_cast<long long>(y - cy_b);
                const long long dy2r = dy * dy * rw2;
                for (int x = col_l0; x <= col_l1; ++x)
                {
                    const long long dx = static_cast<long long>(x - cx_l);
                    if (dx * dx * rh2 + dy2r <= lim)
                        mix_span(&row[static_cast<std::size_t>(x) * 4], 1, c,
                                 alpha);
                }
                if (mid0 <= mid1)
                    mix_span(&row[static_cast<std::size_t>(mid0) * 4],
                             mid1 - mid0 + 1, c, alpha);
                for (int x = col_r0; x <= col_r1; ++x)
                {
                    const long long dx = static_cast<long long>(x - cx_r);
                    if (dx * dx * rh2 + dy2r <= lim)
                        mix_span(&row[static_cast<std::size_t>(x) * 4], 1, c,
                                 alpha);
                }
            }
            else
            {
                // Middle band: every column passes the test (dy = 0,
                // dx²·rh² ≤ lim ⟺ |dx| ≤ rw holds across the row).
                mix_span(&row[static_cast<std::size_t>(x0c) * 4],
                         x1c - x0c + 1, c, alpha);
            }
        }
    }

    void hline(int x0, int x1, int y, const color &c, int alpha, int width)
    {
        if (y < 0 || y >= h)
            return;
        if (width <= 0)
            width = 1;
        const int half = width / 2;
        for (int dy = -half; dy < width - half; ++dy)
            fill_rect(x0, y + dy, x1, y + dy, c, alpha);
    }

    void vline(int y0, int y1, int x, const color &c, int alpha, int width)
    {
        if (x < 0 || x >= w)
            return;
        if (width <= 0)
            width = 1;
        const int half = width / 2;
        for (int dx = -half; dx < width - half; ++dx)
            fill_rect(x, y0, x + dx, y1, c, alpha);
    }

    /// Pattern-driven horizontal line (dash patterns like the SVG backend:
    /// dashed 4/3, dotted 1/2, dash_dot 5/3/1/3, dash_dot_dot 5/3/1/3/1/3).
    void hline_styled(int x0, int x1, int y, const color &c, int alpha,
                      int width, line_style style)
    {
        if (style == line_style::solid || style == line_style::none ||
            style == line_style::doubled)
        {
            hline(x0, x1, y, c, alpha, width);
            if (style == line_style::doubled)
            {
                hline(x0, x1, y - width * 2, c, alpha, width);
                hline(x0, x1, y + width * 2, c, alpha, width);
            }
            return;
        }
        static const int k_dashed[] = {4, 3};
        static const int k_dotted[] = {1, 2};
        static const int k_dash_dot[] = {5, 3, 1, 3};
        static const int k_dash_dot_dot[] = {5, 3, 1, 3, 1, 3};
        const int *pat = k_dashed;
        int n = 2;
        if (style == line_style::dotted)
        {
            pat = k_dotted;
        }
        else if (style == line_style::dash_dot)
        {
            pat = k_dash_dot;
            n = 4;
        }
        else if (style == line_style::dash_dot_dot)
        {
            pat = k_dash_dot_dot;
            n = 6;
        }
        int x = x0;
        int i = 0;
        while (x <= x1)
        {
            const int run = pat[i % n];
            if (i % 2 == 0)
                hline(x, std::min(x + run - 1, x1), y, c, alpha, width);
            x += run;
            ++i;
        }
    }

    void vline_styled(int y0, int y1, int x, const color &c, int alpha,
                      int width, line_style style)
    {
        if (style == line_style::solid || style == line_style::none ||
            style == line_style::doubled)
        {
            vline(y0, y1, x, c, alpha, width);
            if (style == line_style::doubled)
            {
                vline(y0, y1, x - width * 2, c, alpha, width);
                vline(y0, y1, x + width * 2, c, alpha, width);
            }
            return;
        }
        static const int k_dashed[] = {4, 3};
        static const int k_dotted[] = {1, 2};
        static const int k_dash_dot[] = {5, 3, 1, 3};
        static const int k_dash_dot_dot[] = {5, 3, 1, 3, 1, 3};
        const int *pat = k_dashed;
        int n = 2;
        if (style == line_style::dotted)
        {
            pat = k_dotted;
        }
        else if (style == line_style::dash_dot)
        {
            pat = k_dash_dot;
            n = 4;
        }
        else if (style == line_style::dash_dot_dot)
        {
            pat = k_dash_dot_dot;
            n = 6;
        }
        int y = y0;
        int i = 0;
        while (y <= y1)
        {
            const int run = pat[i % n];
            if (i % 2 == 0)
                vline(y, std::min(y + run - 1, y1), x, c, alpha, width);
            y += run;
            ++i;
        }
    }

    /// Filled ellipse centred at (cx, cy) with radii rx/ry (pixels).
    void fill_ellipse(int cx, int cy, int rx, int ry, const color &c, int alpha)
    {
        if (rx <= 0 || ry <= 0)
            return;
        const double rx2 = static_cast<double>(rx) * rx;
        const double ry2 = static_cast<double>(ry) * ry;
        const int x0 = std::max(cx - rx, 0);
        const int x1 = std::min(cx + rx, w - 1);
        const int y0 = std::max(cy - ry, 0);
        const int y1 = std::min(cy + ry, h - 1);
        for (int y = y0; y <= y1; ++y)
        {
            const double dy2 = static_cast<double>(y - cy) * (y - cy);
            for (int x = x0; x <= x1; ++x)
            {
                const double dx2 = static_cast<double>(x - cx) * (x - cx);
                if (dx2 / rx2 + dy2 / ry2 <= 1.0)
                    blend(x, y, c, alpha);
            }
        }
    }

    /// Outlined ellipse: pixels whose normalised radius lies within
    /// `width`/2 of 1.
    void stroke_ellipse(int cx, int cy, int rx, int ry, const color &c,
                        int alpha, int width)
    {
        if (rx <= 0 || ry <= 0)
            return;
        if (width <= 0)
            width = 1;
        const double half = width / 2.0;
        const double rx2 = static_cast<double>(rx) * rx;
        const double ry2 = static_cast<double>(ry) * ry;
        const int x0 = std::max(cx - rx - width, 0);
        const int x1 = std::min(cx + rx + width, w - 1);
        const int y0 = std::max(cy - ry - width, 0);
        const int y1 = std::min(cy + ry + width, h - 1);
        for (int y = y0; y <= y1; ++y)
        {
            for (int x = x0; x <= x1; ++x)
            {
                const double dx2 = static_cast<double>(x - cx) * (x - cx);
                const double dy2 = static_cast<double>(y - cy) * (y - cy);
                const double f = std::sqrt(dx2 / rx2 + dy2 / ry2);
                if (std::abs(f - 1.0) * std::max(rx, ry) <= half)
                    blend(x, y, c, alpha);
            }
        }
    }

    /// Filled pie slice: disc around (cx, cy) radius r, angle a0..a1 in
    /// degrees clockwise (0 = up), plus a line to the centre for closed
    /// wedges.
    void fill_pie(int cx, int cy, int r, double a0, double a1, const color &c,
                  int alpha)
    {
        if (r <= 0)
            return;
        const auto rad = [](double deg) { return deg * 3.14159265358979323846 / 180.0; };
        const double a0r = rad(a0 - 90.0);
        const double a1r = rad(a1 - 90.0);
        const int x0 = std::max(cx - r, 0);
        const int x1 = std::min(cx + r, w - 1);
        const int y0 = std::max(cy - r, 0);
        const int y1 = std::min(cy + r, h - 1);
        for (int y = y0; y <= y1; ++y)
        {
            for (int x = x0; x <= x1; ++x)
            {
                const double dx = static_cast<double>(x - cx);
                const double dy = static_cast<double>(y - cy);
                if (dx * dx + dy * dy > static_cast<double>(r) * r)
                    continue;
                double ang = std::atan2(dy, dx);
                // Normalise into [a0r, a0r + 2pi).
                double span = a1r - a0r;
                if (span < 0.0)
                    span += 2.0 * 3.14159265358979323846;
                double t = ang - a0r;
                while (t < 0.0)
                    t += 2.0 * 3.14159265358979323846;
                if (t <= span)
                    blend(x, y, c, alpha);
            }
        }
    }
};

/* ─── Shared pixel helpers ────────────────────────────────────────── */

/// Effective stroke/fill alpha: color alpha times the item opacity 0..100.
inline int eff_alpha(const color &c, int opacity)
{
    if (opacity >= 100)
        return c.a;
    if (opacity <= 0)
        return 0;
    return c.a * opacity / 100;
}

/* ─── Text rasterisation (FreeType) ───────────────────────────────── */

/// Decode a UTF-8 string into code points (ill-formed bytes collapse to
/// U+FFFD so the renderer never reads past the buffer).
/// Implemented in png_text.cpp.
std::vector<unsigned> decode_utf8(const string &s);

/// One FreeType face used for glyph rasterisation.
struct glyph_face
{
    FT_Face face = nullptr;
    int pixel_size = 0; ///< currently selected size (pixels)
#ifdef SCHEDA_WITH_HARFBUZZ
    string path;              ///< source file (kept for the hb blob)
    hb_font_t *hb_font = nullptr; ///< shaped view over `face`
#endif

    bool open(FT_Library lib, const string &path)
    {
        if (path.empty())
            return false;
        if (FT_New_Face(lib, path.c_str(), 0, &face) != 0)
            return false;
#ifdef SCHEDA_WITH_HARFBUZZ
        // The blob reads the same file FreeType opened (face index 0 in
        // both), so shaped glyph ids match the rasterised outlines.
        this->path = path;
        hb_blob_t *blob = hb_blob_create_from_file(path.c_str());
        if (blob != nullptr && hb_blob_get_length(blob) > 0)
        {
            hb_font = hb_bridge::font_for_face(face, blob);
            hb_blob_destroy(blob);
        }
#endif
        return true;
    }

    void close(FT_Library lib)
    {
#ifdef SCHEDA_WITH_HARFBUZZ
        if (hb_font != nullptr)
        {
            hb_font_destroy(hb_font);
            hb_font = nullptr;
        }
#endif
        if (face != nullptr)
        {
            FT_Done_Face(face);
            face = nullptr;
        }
        (void)lib;
    }

    /// Select a pixel size (repeated calls with the same size are cheap).
    void set_size(double size_px)
    {
        const int px = std::max(1, static_cast<int>(std::lround(size_px)));
        if (face == nullptr || px == pixel_size)
            return;
        // 72 dpi makes 1 point == 1 pixel; size is expressed in 1/64 pt.
        FT_Set_Char_Size(face, 0, static_cast<FT_F26Dot6>(px * 64), 0, 72);
        pixel_size = px;
    }

    /// Font units per em (for converting hb advances to pixels).
    int upm() const
    {
        return face != nullptr && face->units_per_EM > 0
                   ? face->units_per_EM
                   : 1000;
    }

    /// Baseline distance from the top of the em box (pixels).
    int ascent_px() const
    {
        if (face == nullptr || face->size == nullptr)
            return 0;
        return static_cast<int>(face->size->metrics.ascender >> 6);
    }
};

/// Glyph rasteriser owning the FreeType library and both faces.
struct text_raster
{
    FT_Library lib = nullptr;
    glyph_face latin;
    glyph_face cjk;
    bool usable = false;

    text_raster() = default;

    bool open(const string &ascii_path, const string &cjk_path)
    {
        if (FT_Init_FreeType(&lib) != 0)
            return false;
        // Both faces must be attempted regardless of order: a short-circuit
        // || would leave the CJK face unopened whenever the Latin face
        // loads, and every non-ASCII glyph would then fall back to the
        // Latin face and rasterise as .notdef boxes.
        const bool latin_ok = latin.open(lib, ascii_path);
        const bool cjk_ok = cjk.open(lib, cjk_path);
        usable = latin_ok || cjk_ok;
        if (!usable)
            close();
        return usable;
    }

    void close()
    {
        latin.close(lib);
        cjk.close(lib);
        if (lib != nullptr)
        {
            FT_Done_FreeType(lib);
            lib = nullptr;
        }
        usable = false;
    }

    glyph_face *face_for(unsigned cp)
    {
        if (cp >= 0x80 && cjk.face != nullptr)
            return &cjk;
        if (latin.face != nullptr)
            return &latin;
        return cjk.face != nullptr ? &cjk : nullptr;
    }

#ifdef SCHEDA_WITH_HARFBUZZ
    /// One shaped stretch of the line (same face throughout).
    struct shaped_run
    {
        glyph_face *face = nullptr;
        std::vector<unsigned> gids;
        std::vector<double> x_em; ///< per-glyph pen x in em
        double total_em = 0.0;
    };

    /// Shape the line per face, honouring face_for's fallback when one
    /// face is missing. Returns an empty vector when shaping is
    /// unavailable, so callers fall back to the per-character FreeType
    /// path; code points without any face are dropped (they are skipped
    /// by the fallback too).
    std::vector<shaped_run> shape_line(const string &text)
    {
        std::vector<shaped_run> out;
        std::vector<unsigned> pending;
        std::vector<unsigned> src; // source cps: unused by the rasteriser
        glyph_face *pf = nullptr;
        auto flush = [&]() {
            if (pf == nullptr || pending.empty())
            {
                pending.clear();
                return true;
            }
            if (pf->hb_font == nullptr)
                return false;
            shaped_run run;
            run.face = pf;
            run.total_em = hb_bridge::shape_codepoints(
                pf->hb_font, pending.data(), pending.size(), run.gids, src,
                run.x_em, pf->upm());
            out.push_back(std::move(run));
            pending.clear();
            return true;
        };
        for (unsigned cp : decode_utf8(text))
        {
            glyph_face *f = face_for(cp);
            if (f != pf && !flush())
                return {};
            pf = f;
            pending.push_back(cp);
        }
        if (!flush())
            return {};
        return out;
    }
#endif

    /// Rasterise one line of `text` into the canvas with the top-left of
    /// the text box at (x, y), using `font_px` pixel size and the chosen
    /// foreground colour. Returns the advance width in pixels.
    double draw_text(canvas &cv, int x, int y, double font_px, const string &text,
                     const color &fg, bool bold, bool underline,
                     int alpha = 255)
    {
        (void)underline; // reserved: underline not rasterised yet
#ifdef SCHEDA_WITH_HARFBUZZ
        if (lib != nullptr)
        {
            const std::vector<shaped_run> runs = shape_line(text);
            if (!runs.empty())
            {
                double pen = x;
                for (const shaped_run &run : runs)
                {
                    if (run.face == nullptr || run.face->face == nullptr)
                        continue;
                    run.face->set_size(font_px);
                    // Bold without a bold face: re-render with a 1px
                    // horizontal offset to fatten strokes.
                    const int passes = bold ? 2 : 1;
                    for (std::size_t i = 0; i < run.gids.size(); ++i)
                    {
                        FT_GlyphSlot slot = nullptr;
                        for (int pass = 0; pass < passes; ++pass)
                        {
                            FT_Load_Glyph(run.face->face, run.gids[i],
                                          FT_LOAD_RENDER);
                            slot = run.face->face->glyph;
                            const int gx =
                                static_cast<int>(pen +
                                                 run.x_em[i] * font_px) +
                                slot->bitmap_left + (pass == 0 ? 0 : 1);
                            const int gy = y + run.face->ascent_px() -
                                           slot->bitmap_top;
                            for (unsigned row = 0;
                                 row < slot->bitmap.rows; ++row)
                            {
                                const unsigned char *src =
                                    slot->bitmap.buffer +
                                    row * slot->bitmap.pitch;
                                for (unsigned col = 0;
                                     col < slot->bitmap.width; ++col)
                                {
                                    const int a =
                                        src[col] * fg.a * alpha / 65025;
                                    cv.blend(gx + static_cast<int>(col),
                                             gy + static_cast<int>(row),
                                             fg, a);
                                }
                            }
                        }
                    }
                    pen += run.total_em * font_px;
                }
                return pen - x;
            }
        }
#endif
        double pen = x;
        for (unsigned cp : decode_utf8(text))
        {
            glyph_face *f = face_for(cp);
            if (f == nullptr || f->face == nullptr)
                return pen - x;
            f->set_size(font_px);
            // Bold without a bold face: re-render with a 1px horizontal
            // offset to fatten strokes.
            const int passes = bold ? 2 : 1;
            FT_GlyphSlot slot = nullptr;
            for (int pass = 0; pass < passes; ++pass)
            {
                FT_Load_Char(f->face, cp, FT_LOAD_RENDER);
                slot = f->face->glyph;
                const int gx = static_cast<int>(pen) + slot->bitmap_left +
                               (pass == 0 ? 0 : 1);
                const int gy = y + f->ascent_px() - slot->bitmap_top;
                for (unsigned row = 0; row < slot->bitmap.rows; ++row)
                {
                    const unsigned char *src = slot->bitmap.buffer +
                                               row * slot->bitmap.pitch;
                    for (unsigned col = 0; col < slot->bitmap.width; ++col)
                    {
                        const int a = src[col] * fg.a * alpha / 65025;
                        cv.blend(gx + static_cast<int>(col),
                                 gy + static_cast<int>(row), fg, a);
                    }
                }
            }
            pen += static_cast<double>(slot->advance.x >> 6);
        }
        return pen - x;
    }

    /// Measure a line's advance width (pixels).
    double measure(const string &text, double font_px, bool bold)
    {
#ifdef SCHEDA_WITH_HARFBUZZ
        if (lib != nullptr)
        {
            const std::vector<shaped_run> runs = shape_line(text);
            if (!runs.empty())
            {
                double w = 0.0;
                for (const shaped_run &run : runs)
                {
                    if (run.face == nullptr || run.face->face == nullptr)
                        continue;
                    run.face->set_size(font_px);
                    w += run.total_em * font_px;
                    if (bold)
                        w += static_cast<double>(run.gids.size());
                }
                return w;
            }
        }
#endif
        double w = 0;
        for (unsigned cp : decode_utf8(text))
        {
            glyph_face *f = face_for(cp);
            if (f == nullptr || f->face == nullptr)
                continue;
            f->set_size(font_px);
            FT_Load_Char(f->face, cp, FT_LOAD_DEFAULT);
            w += static_cast<double>(f->face->glyph->advance.x >> 6);
            if (bold)
                w += 1.0;
        }
        return w;
    }
};

/* ─── PNG image decoding (implemented in png_image.cpp) ──────────── */

/// Decoded raster image: top-down RGBA pixels, 8 bits per channel.
struct decoded_png
{
    int w = 0;
    int h = 0;
    std::vector<unsigned char> rgba; ///< w*h*4 bytes
};

/// Decode a placed_image source (file path or `data:image/png;base64,...`
/// URI) into an RGBA pixel buffer. Accepted: 8-bit gray / RGB / palette
/// / gray+alpha / RGBA, non-interlaced (tRNS honoured). Adam7, 16-bit
/// and non-PNG sources are rejected. \return false on failure (`error`
/// filled; the caller warns and skips the image).
bool load_png_pixels(const string &source, decoded_png &out, string &error);

/* ─── Font path resolution (implemented in png_text.cpp) ─────────── */

bool file_exists(const string &path);

/// Well-known Latin font locations probed when no path is configured.
extern const char *k_latin_candidates[6];

/// Well-known CJK font locations probed when no path is configured.
extern const char *k_cjk_candidates[7];

string resolve_font(const string &explicit_path, const char *const *candidates,
                    int count);

/* ─── Placed text drawing (implemented in png_text.cpp) ──────────── */

/// Split plain text on '\n' and draw each line into `content_box` honouring
/// the horizontal/vertical alignment. A non-zero angle rasterises each line
/// into a small offscreen buffer and splats it at its rotated position
/// around the item box centre, matching the SVG/HTML/PDF backends.
void draw_placed_text(const placed_text &t, double scale, canvas &cv,
                      text_raster &raster);

} // namespace png_detail
} // namespace scheda

#endif /* SCHEDA_BACKENDS_PNG_INTERNAL_HPP_ */
