//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        hb_bridge.hpp
/// \brief       HarfBuzz bridge: an hb_font backed by a FreeType face.
///
///              HarfBuzz is built without its FreeType integration
///              (HB_HAVE_FREETYPE=OFF): the engine drives FreeType itself,
///              so the shaping core needs a custom hb_font_funcs that
///              answers glyph lookup, advances, kerning and font extents
///              from an existing FT_Face. Everything here is compiled
///              only with SCHEDA_WITH_HARFBUZZ; without it the header
///              defines nothing and the shaping paths collapse to the
///              per-character FreeType fallback.
///
///              The scale is set to the face's units-per-em, so advances
///              come back in font units; callers divide by units_per_em
///              to get em fractions. Glyph ids are the raw TrueType gids,
///              the same ids FreeType reports, so shaped output feeds the
///              existing /W arrays, cairo_glyph_t and FT_Load_Glyph
///              without translation.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial: FT_Face -> hb_font metrics bridge
///                              and a shared shape-text helper.
//********************************************************************
#ifndef SCHEDA_BACKENDS_HB_BRIDGE_HPP_
#define SCHEDA_BACKENDS_HB_BRIDGE_HPP_

#ifdef SCHEDA_WITH_HARFBUZZ

#include <hb.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
// FreeType 2.10 declares FT_Get_Kerning in freetype.h itself (the
// standalone FT_KERNING_H header is a 2.11+ split).

#include <cmath>
#include <vector>

namespace scheda {
namespace hb_bridge {

/// Bridge callbacks live behind hb_font_funcs; the user-data pointer is
/// the owning FT_Face. All metrics are reported in font units (the face's
/// own units-per-em), matching the scale set on the hb_font.
namespace {

hb_bool_t cb_nominal_glyph(hb_font_t *, void *font_data,
                           hb_codepoint_t unicode, hb_codepoint_t *glyph,
                           void *)
{
    FT_Face face = static_cast<FT_Face>(font_data);
    *glyph = FT_Get_Char_Index(face, unicode);
    return *glyph != 0;
}

hb_position_t cb_h_advance(hb_font_t *, void *font_data,
                           hb_codepoint_t glyph, void *)
{
    FT_Face face = static_cast<FT_Face>(font_data);
    FT_Fixed adv = 0;
    if (FT_Get_Advance(face, glyph, FT_LOAD_NO_SCALE, &adv) != 0)
        return 0;
    // FT_LOAD_NO_SCALE: font units, not 16.16 fixed-point.
    return static_cast<hb_position_t>(adv);
}

hb_position_t cb_h_kerning(hb_font_t *, void *font_data,
                           hb_codepoint_t first, hb_codepoint_t second,
                           void *)
{
    FT_Face face = static_cast<FT_Face>(font_data);
    FT_Vector kern;
    if (FT_Get_Kerning(face, first, second, FT_KERNING_UNSCALED, &kern) != 0)
        return 0;
    return static_cast<hb_position_t>(kern.x);
}

hb_bool_t cb_font_extents(hb_font_t *, void *font_data,
                          hb_font_extents_t *extents, void *)
{
    FT_Face face = static_cast<FT_Face>(font_data);
    extents->ascender = face->ascender;
    extents->descender = face->descender;
    extents->line_gap = face->height - face->ascender + face->descender;
    return true;
}

} // namespace

/// Create an hb_font over `face` with the engine's metrics bridge.
/// `blob` supplies the SFNT tables (hb_face_create consumes a reference);
/// the caller keeps both the FT_Face and the blob's backing bytes alive
/// for as long as the hb_font is used. Returns nullptr on failure.
inline hb_font_t *font_for_face(FT_Face face, hb_blob_t *blob)
{
    if (face == nullptr || blob == nullptr)
        return nullptr;

    hb_face_t *hb_face = hb_face_create(blob, 0);
    hb_font_t *font = hb_font_create(hb_face);
    hb_face_destroy(hb_face); // the font holds its own reference

    hb_font_funcs_t *funcs = hb_font_funcs_create();
    hb_font_funcs_set_nominal_glyph_func(funcs, cb_nominal_glyph, nullptr,
                                         nullptr);
    hb_font_funcs_set_glyph_h_advance_func(funcs, cb_h_advance, nullptr,
                                           nullptr);
    hb_font_funcs_set_glyph_h_kerning_func(funcs, cb_h_kerning, nullptr,
                                           nullptr);
    hb_font_funcs_set_font_h_extents_func(funcs, cb_font_extents, nullptr,
                                          nullptr);
    hb_font_set_funcs(font, funcs, face, nullptr);
    hb_font_funcs_destroy(funcs);

    const int upm = face->units_per_EM > 0 ? face->units_per_EM : 1000;
    hb_font_set_scale(font, upm, upm);
    return font;
}

/// Shape a run of code points with `font`. Fills parallel vectors:
/// `gids` (glyph ids), `src_cps` (source code point per glyph, for
/// ToUnicode maps) and `x_em` (per-glyph pen x in em, kerning and mark
/// offsets folded in). Also returns the total advance in em.
/// The buffer's direction/script/language are guessed from the text, so
/// RTL runs come back in visual order with positive advances.
inline double shape_codepoints(hb_font_t *font, const unsigned *cps,
                               std::size_t count, std::vector<unsigned> &gids,
                               std::vector<unsigned> &src_cps,
                               std::vector<double> &x_em, int units_per_em)
{
    if (font == nullptr || cps == nullptr || count == 0)
        return 0.0;

    hb_buffer_t *buf = hb_buffer_create();
    hb_buffer_add_codepoints(buf, cps, static_cast<int>(count), 0,
                             static_cast<int>(count));
    hb_buffer_guess_segment_properties(buf);
    hb_shape(font, buf, nullptr, 0);

    unsigned n = 0;
    hb_glyph_info_t *infos = hb_buffer_get_glyph_infos(buf, &n);
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buf, &n);

    const double upm = units_per_em > 0 ? units_per_em : 1000;
    double x = 0.0;
    gids.clear();
    src_cps.clear();
    x_em.clear();
    gids.reserve(n);
    src_cps.reserve(n);
    x_em.reserve(n);
    for (unsigned i = 0; i < n; ++i)
    {
        const unsigned cluster = infos[i].cluster;
        const unsigned cp = cluster < count ? cps[cluster] : 0xFFFDu;
        x += static_cast<double>(pos[i].x_offset) / upm;
        gids.push_back(infos[i].codepoint);
        src_cps.push_back(cp);
        x_em.push_back(x);
        x += static_cast<double>(pos[i].x_advance) / upm;
    }

    hb_buffer_destroy(buf);
    return x;
}

} // namespace hb_bridge
} // namespace scheda

#endif /* SCHEDA_WITH_HARFBUZZ */

#endif /* SCHEDA_BACKENDS_HB_BRIDGE_HPP_ */
