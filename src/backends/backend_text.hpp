//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        backend_text.hpp
/// \brief       Text metrics shared by the render backends.
///
///              The PDF and cairo backends must agree on text geometry
///              (baselines, advance widths, alignment anchors), so the
///              measurement lives here: UTF-8 decoding, run splitting
///              (ASCII vs embedded CJK font), width approximation and
///              the baseline/anchor helpers. A backend that draws text
///              with different widths would silently disagree with the
///              layout engine and the other backends.
///
/// \version     v0.2.1
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Extracted from pdf_backend.cpp so the
///                              cairo backend shares the same metrics
/// 2026-12-14 | 0.2.0 | fylu | HarfBuzz shaping: CJK runs shape through
///                              hb_font_funcs bridged to FreeType (hb_bridge),
///                              carrying shaped glyph ids / advances /
///                              ToUnicode source code points in text_run
/// 2026-12-21 | 0.2.1 | fylu | text_run carries the CJK run's original
///                              UTF-8 (`utf8`) so the cairo backend can
///                              shape it itself: cairo-ft glyph indices
///                              are not FreeType glyph ids
//********************************************************************
#ifndef SCHEDA_BACKENDS_BACKEND_TEXT_HPP_
#define SCHEDA_BACKENDS_BACKEND_TEXT_HPP_

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H

#include <cstdio>
#include <vector>

#include "backends/hb_bridge.hpp"
#include "core/types.hpp"
#include "layout/layout.hpp"
#include "plat/plat_util.hpp"

namespace scheda
{
namespace backend_text
{

/// FreeType-backed metrics for the embedded CJK font. FreeType supplies the
/// glyph lookup (cmap), glyph advances and the font-descriptor metrics; the
/// raw TrueType bytes are still embedded verbatim as /FontFile2 so the PDF
/// remains self-contained and searchable.
struct ttf_font
{
    std::vector<unsigned char> data; ///< raw bytes for /FontFile2
    FT_Library library = nullptr;    ///< FreeType library handle
    FT_Face face = nullptr;          ///< FreeType face handle
    int units_per_em = 1000;
    int ascent = 880;
    int descent = -120;
    int x_min = 0;
    int y_min = 0;
    int x_max = 1000;
    int y_max = 1000;
#ifdef SCHEDA_WITH_HARFBUZZ
    /// HarfBuzz font bridged to `face` (hb_bridge). Declared after `data`
    /// so it is destroyed first and its blob reference outlives nothing.
    hb_font_t *hb_font = nullptr;
#endif

    ~ttf_font()
    {
#ifdef SCHEDA_WITH_HARFBUZZ
        if (hb_font != nullptr)
        {
            hb_font_destroy(hb_font);
            hb_font = nullptr;
        }
#endif
        if (face != nullptr)
            FT_Done_Face(face);
        if (library != nullptr)
            FT_Done_FreeType(library);
    }

    bool load(const string &path)
    {
        // Idempotent retry: a failed attempt may have left a
        // half-initialised FreeType library/face behind, so release them
        // first (the PDF backend probes several candidate paths).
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
        if (library != nullptr)
        {
            FT_Done_FreeType(library);
            library = nullptr;
        }

        if (!scheda::plat::read_file(path, data))
            return false;
        if (data.size() < 12)
            return false;

        if (FT_Init_FreeType(&library) != 0)
            return false;
        if (FT_New_Memory_Face(library, data.data(),
                                static_cast<FT_Long>(data.size()), 0,
                                &face) != 0)
            return false;

        units_per_em = face->units_per_EM;
        ascent = face->ascender;
        descent = face->descender;
        x_min = face->bbox.xMin;
        y_min = face->bbox.yMin;
        x_max = face->bbox.xMax;
        y_max = face->bbox.yMax;
        if (units_per_em <= 0)
            units_per_em = 1000;

#ifdef SCHEDA_WITH_HARFBUZZ
        // The blob borrows `data` (read-only mode never frees it), and
        // the FT_Face stays alive for as long as the hb_font does.
        hb_blob_t *blob =
            hb_blob_create(reinterpret_cast<const char *>(data.data()),
                            static_cast<unsigned>(data.size()),
                            HB_MEMORY_MODE_READONLY, nullptr, nullptr);
        hb_font = hb_bridge::font_for_face(face, blob);
        hb_blob_destroy(blob);
#endif
        return true;
    }

    /// Glyph id for a code point; 0 (`.notdef`) when absent or non-BMP.
    unsigned glyph_for(unsigned cp) const
    {
        if (cp > 0xFFFFu)
            return 0;
        return FT_Get_Char_Index(face, cp);
    }

    /// Advance width in em (fraction of the font size).
    double advance_em(unsigned gid) const
    {
        if (face == nullptr)
            return 0.0;
        FT_Fixed adv = 0;
        if (FT_Get_Advance(face, gid, FT_LOAD_NO_SCALE, &adv) != 0)
            return 0.0;
        // With FT_LOAD_NO_SCALE no scaling is performed, so FT_Get_Advance
        // returns the advance in font units (not 16.16 fixed-point).
        const double font_units = static_cast<double>(adv);
        return font_units / static_cast<double>(units_per_em);
    }
};

/// Decode a UTF-8 string into Unicode code points. Ill-formed sequences
/// collapse to U+FFFD so the renderer never reads past the buffer.
inline std::vector<unsigned> decode_utf8(const string &s)
{
    std::vector<unsigned> cps;
    cps.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        unsigned cp = 0;
        int len = 1;
        if (c < 0x80)
        {
            cp = c;
        }
        else if ((c & 0xE0) == 0xC0)
        {
            cp = c & 0x1Fu;
            len = 2;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            cp = c & 0x0Fu;
            len = 3;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            cp = c & 0x07u;
            len = 4;
        }
        else
        {
            cp = 0xFFFDu;
        }

        bool valid = (i + len <= s.size());
        for (int k = 1; valid && k < len; ++k)
        {
            const unsigned char b = static_cast<unsigned char>(s[i + k]);
            if ((b & 0xC0) != 0x80)
            {
                valid = false;
                break;
            }
            cp = (cp << 6) | (b & 0x3Fu);
        }
        if (valid)
        {
            const bool overlong = (len == 2 && cp < 0x80) ||
                                    (len == 3 && cp < 0x800) ||
                                    (len == 4 && cp < 0x10000);
            const bool surrogate = cp >= 0xD800 && cp <= 0xDFFF;
            if (overlong || surrogate || cp > 0x10FFFF)
                valid = false;
        }
        if (!valid)
        {
            cp = 0xFFFDu;
            len = 1;
        }
        cps.push_back(cp);
        i += static_cast<std::size_t>(len);
    }
    return cps;
}

/// Encode one code point as UTF-8; non-BMP and invalid input collapse
/// to '?'.
inline void append_utf8(string &out, unsigned cp)
{
    if (cp < 0x80u)
    {
        out.push_back(static_cast<char>(cp));
    }
    else if (cp < 0x800u)
    {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    else if (cp < 0x10000u)
    {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    else
    {
        out.push_back('?');
    }
}

/// Whether a text needs the embedded CJK font (any non-ASCII code point).
inline bool text_needs_cjk(const string &s)
{
    for (unsigned cp : decode_utf8(s))
    {
        if (cp >= 0x80u)
            return true;
    }
    return false;
}

/// Backend-safe text: the layout engine stores the HTML-stripped text in
/// `plain` (`<br>` as '\n'); hand-built display lists may only fill `text`,
/// so fall back when `plain` is empty.
inline const string &plain_text(const placed_text &t)
{
    return t.plain.empty() ? t.text : t.plain;
}

/// One contiguous run of the same font inside a placed text line.
struct text_run
{
    bool cjk = false; ///< true -> embedded font, false -> Helvetica/toy
    string payload;   ///< literal text or hex glyph ids (no-hb path)
    string utf8;      ///< original UTF-8 text of a CJK run, for
                        ///< consumers that shape it themselves (cairo)
    double width_pt = 0.0;
#ifdef SCHEDA_WITH_HARFBUZZ
    /// HarfBuzz-shaped CJK run (empty when shaping is unavailable or the
    /// run is ASCII): parallel vectors of glyph ids, the source code point
    /// behind each glyph (ToUnicode) and the per-glyph pen x in em with
    /// kerning/mark offsets folded in. Consumers prefer these over
    /// `payload`; the PDF backend derives its TJ adjustments from them.
    std::vector<unsigned> gids;
    std::vector<unsigned> gid_cps;
    std::vector<double> glyph_x_em;
#endif
};

/// Split text into alternating ASCII and embedded-CJK runs.
/// The CJK fallback font intentionally carries no Latin glyphs, so ASCII
/// stays on the standard font and only code points >= U+0080 use the
/// embedded font. When no CJK font is available the whole line collapses to
/// a single ASCII run and non-ASCII code points become '?', matching the old
/// fallback.
///
/// With HarfBuzz enabled each CJK run shapes as a whole, so ligatures,
/// kerning and complex scripts come out as proper glyph sequences; the
/// per-character FreeType path is the fallback when shaping is unavailable.
inline std::vector<text_run> split_runs(const placed_text &t,
                                        const ttf_font *cjk,
                                        const string &text)
{
    std::vector<text_run> runs;
    const double em = t.typeface.size_pt;

    // Append one ASCII character to the current run.
    auto push_ascii = [&](text_run &run, unsigned cp)
    {
        char ch = ' ';
        if (cp >= 0x20u && cp < 0x80u)
            ch = static_cast<char>(cp);
        else if (cp >= 0x80u)
            ch = '?';
        run.payload.push_back(ch);
        run.width_pt += 0.5 * em;
    };

    // Finalise a CJK run just ended: shape it when possible, otherwise
    // fall back to per-character gids and FreeType advances.
    std::vector<unsigned> pending;
    auto flush_cjk = [&](text_run &run)
    {
        // The original UTF-8 travels alongside the shaped payload: the
        // cairo backend shapes the text itself (its glyph indices are
        // not FreeType glyph ids), the PDF backend embeds the gids.
        for (unsigned cp : pending)
            append_utf8(run.utf8, cp);
#ifdef SCHEDA_WITH_HARFBUZZ
        if (cjk != nullptr && cjk->hb_font != nullptr)
        {
            run.width_pt =
                hb_bridge::shape_codepoints(cjk->hb_font, pending.data(),
                                            pending.size(), run.gids,
                                            run.gid_cps, run.glyph_x_em,
                                            cjk->units_per_em) *
                em;
            pending.clear();
            return;
        }
#endif
        for (unsigned cp : pending)
        {
            const unsigned gid = cjk->glyph_for(cp);
            char buf[8];
            std::snprintf(buf, sizeof(buf), "%04X", gid & 0xFFFFu);
            run.payload += buf;
            run.width_pt += cjk->advance_em(gid) * em;
        }
        pending.clear();
    };

    for (unsigned cp : decode_utf8(text))
    {
        const bool is_cjk = cjk != nullptr && cp >= 0x80u;
        if (!runs.empty() && runs.back().cjk != is_cjk && runs.back().cjk)
            flush_cjk(runs.back());
        if (runs.empty() || runs.back().cjk != is_cjk)
        {
            text_run run;
            run.cjk = is_cjk;
            runs.push_back(run);
        }
        if (is_cjk)
            pending.push_back(cp);
        else
            push_ascii(runs.back(), cp);
    }
    if (!runs.empty() && runs.back().cjk)
        flush_cjk(runs.back());
    return runs;
}

/// Total advance of a list of runs, in points.
inline double runs_total_width(const std::vector<text_run> &runs)
{
    double w = 0.0;
    for (const text_run &run : runs)
        w += run.width_pt;
    return w;
}

/// Approximate baseline Y in layout (top-origin) coordinates.
inline double baseline_y(const placed_text &t)
{
    // Helvetica-style metrics: ascent 0.72em, descent 0.21em.
    const double asc = t.typeface.size_pt * 0.72;
    const double desc = t.typeface.size_pt * 0.21;
    switch (t.valign)
    {
    case static_cast<int>(alignment::vcenter):
        return t.content_box.y + t.content_box.h / 2.0 + (asc - desc) / 2.0;
    case static_cast<int>(alignment::bottom):
        return t.content_box.y + t.content_box.h - desc;
    default: // top
        return t.content_box.y + asc;
    }
}

/// Text start X, taking the horizontal alignment into account.
inline double anchor_x(const placed_text &t, double width)
{
    switch (t.halign)
    {
    case static_cast<int>(alignment::hcenter):
        return t.content_box.x + t.content_box.w / 2.0 - width / 2.0;
    case static_cast<int>(alignment::right):
        return t.content_box.x + t.content_box.w - width;
    default: // left / justify
        return t.content_box.x;
    }
}

} // namespace backend_text
} // namespace scheda

#endif /* SCHEDA_BACKENDS_BACKEND_TEXT_HPP_ */
