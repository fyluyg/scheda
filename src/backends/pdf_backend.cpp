//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pdf_backend.cpp
/// \brief       PDF render backend implementation.
///
///              Produces a self-contained PDF 1.4 file: a Catalog, a Pages
///              node, the standard-14 Helvetica fonts (regular / bold /
///              oblique / bold-oblique), one Page + Contents stream per
///              rendered page and a classic xref table + trailer. ASCII text
///              is WinAnsi-encoded; CJK text is drawn with an embedded
///              TrueType font (CIDFontType2 + Identity-H + ToUnicode) found
///              on the host at render time, so Chinese stays searchable and
///              copy-pasteable. Opacity is applied through /ExtGState.
///              Raster images (PNG / JPEG, file paths or data URIs) are
///              embedded as image XObjects, deduplicated by source: JPEG
///              rides through /DCTDecode, PNG through /FlateDecode with the
///              Predictor-15 parameters that reproduce the PNG scanline
///              filters (see pdf_image.cpp).
///              With the PDF/A switch on, the document additionally carries
///              the PDF/A-2b identification: an XMP metadata stream
///              (pdfaid:part=2, conformance=B) on /Root/Metadata, a sRGB
///              OutputIntent on /Root/OutputIntents and /MarkInfo /Marked
///              false. All content colour is DeviceRGB/DeviceGray, which
///              A-2b allows with the embedded sRGB intent.
///
/// \version     v0.5.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | PDF/A substitute fonts resolve on Windows
///                            (C:\Windows\Fonts arial family)
/// 2026-12-12 | 0.2.0 | fylu | Embed a CJK TrueType font for Chinese text
/// 2026-12-13 | 0.3.0 | fylu | Embed raster images as XObjects (P7b)
/// 2026-12-14 | 0.4.0 | fylu | PDF/A-2b: XMP + OutputIntent + MarkInfo
/// 2026-12-16 | 0.5.0 | fylu | Class-based refactor: pdf_document over the
///                              string_document base — the page_h/gs_order/
///                              cjk parameter chains become document state,
///                              the emit primitives append to the per-page
///                              content buffer; output bytes unchanged
//********************************************************************
#include "backends/pdf_backend.hpp"

#include "backends/barcode_render.hpp"
#include "backends/backend_text.hpp"
#include "backends/pdf_internal.hpp"
#include "backends/srgb_profile_data.hpp"
#include "backends/string_document.hpp"

#include "plat/plat_util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <vector>

namespace scheda {

using namespace pdf_detail;
using backend_text::anchor_x;
using backend_text::baseline_y;
using backend_text::decode_utf8;
using backend_text::plain_text;
using backend_text::runs_total_width;
using backend_text::split_runs;
using backend_text::text_needs_cjk;
using backend_text::text_run;

/// PDF document builder over string_document.
///
/// Template Method: do_build() drives the document lifecycle — collect
/// the translucency/image/font resources, generate the per-page content
/// streams (Builder pattern: the emit primitives append to page_out_),
/// then emit the PDF objects and the xref/trailer.
///
/// The legacy emit parameter chains (page_h, gs_order, cjk) became
/// document state: page_h is the inherited string_document member, the
/// primitives read gs_order_/cjk_ptr_ instead of threading them through
/// every call.
class pdf_document : public string_document
{
public:
    pdf_document(const layout_result &result, const string &cjk_font_path,
                 bool pdfa)
        : result_(result), cjk_font_path_(cjk_font_path), pdfa_(pdfa)
    {
    }

protected:
    void do_build() override;

private:
    const layout_result &result_;
    const string &cjk_font_path_;
    bool pdfa_;

    // ── Resources collected before emission starts ──
    std::set<int> opacities_;
    std::map<int, int> gs_order_;
    std::vector<string> img_sources_;
    std::map<string, int> img_names_; // source -> 1-based /Im number
    std::vector<image_xobject> img_xobjs_;
    std::vector<std::set<int>> used_imgs_;
    bool used_cjk_ = false;
    ttf_font cjk_;
    bool cjk_ok_ = false;
    std::set<unsigned> cjk_gids_;
    std::map<unsigned, unsigned> cjk_gid_to_cp_;
    const ttf_font *cjk_ptr_ = nullptr;
    ttf_font base_ttf_[4];
    bool base_ok_[4] = {false, false, false, false};
    std::vector<string> contents_;

    /// Per-page content buffer the emit primitives append to; moved
    /// into contents_ once the page is complete.
    string page_out_;

    /// Object numbering shared by emit_objects() and emit_xref().
    std::vector<std::size_t> offsets_;
    int object_count_ = 0;

    void collect_opacities();
    void load_images();
    void load_cjk_font();
    void load_pdfa_substitutes();
    void generate_page_contents();
    void emit_document();
    void emit_objects();
    void emit_xref();
    void write_obj(int num, const string &body);
    void write_stream_obj(int num, const string &head,
                          const std::vector<unsigned char> &data);

    /// Emit primitives (Builder): append to the given content buffer;
    /// they read the document state (page_h/gs_order_/cjk_ptr_)
    /// instead of receiving it as parameters.
    void begin_opacity(int opacity, string &out, bool &opened);
    void end_opacity(bool opened, string &out);
    void emit_shape(const placed_shape &s, string &out);
    void emit_background(const rect &box, const placed_style &s, string &out);
    void emit_borders(const rect &box, const placed_style &s, string &out);
    void emit_text(const placed_text &t, string &out);
    void emit_barcode(const placed_barcode &bc, string &out);
    void emit_chart(const placed_chart &c, string &out);
    void emit_plugin_placeholder(const placed_plugin &p, string &out);
    void emit_image(const placed_image &im, int img_no,
                    const image_xobject &xobj, string &out);
    void generate_page_content(const rendered_page &page, int page_index);
};

namespace {

/// Minimal MD5 (RFC 1321) over a byte range: the PDF/A-2b trailer /ID
/// (ISO 19005-2 clause 6.1.3) wants a file identifier and the classic
/// choice is the MD5 of the document content. Self-contained so the PDF
/// backend has no extra dependency.
string md5_hex(const unsigned char *data, std::size_t len)
{
    constexpr uint32_t k_k[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf,
        0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af,
        0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e,
        0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
        0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6,
        0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
        0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122,
        0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039,
        0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97,
        0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d,
        0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
        0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    constexpr int k_s[64] = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

    uint32_t a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe,
             d0 = 0x10325476;

    // Padding: 0x80, zeros, then the 64-bit little-endian bit length.
    const std::size_t padded = ((len + 8) / 64 + 1) * 64;
    std::vector<unsigned char> buf(padded, 0);
    std::memcpy(buf.data(), data, len);
    buf[len] = 0x80;
    const uint64_t bits = static_cast<uint64_t>(len) * 8u;
    for (int i = 0; i < 8; ++i)
        buf[padded - 8 + i] =
            static_cast<unsigned char>((bits >> (8 * i)) & 0xFF);

    for (std::size_t off = 0; off < padded; off += 64)
    {
        uint32_t m[16];
        for (int i = 0; i < 16; ++i)
        {
            const unsigned char *p = buf.data() + off + i * 4;
            m[i] = static_cast<uint32_t>(p[0]) |
                   (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16) |
                   (static_cast<uint32_t>(p[3]) << 24);
        }
        uint32_t a = a0, b = b0, c = c0, d = d0;
        for (int i = 0; i < 64; ++i)
        {
            uint32_t f;
            int g;
            if (i < 16)
            {
                f = (b & c) | (~b & d);
                g = i;
            }
            else if (i < 32)
            {
                f = (d & b) | (~d & c);
                g = (5 * i + 1) % 16;
            }
            else if (i < 48)
            {
                f = b ^ c ^ d;
                g = (3 * i + 5) % 16;
            }
            else
            {
                f = c ^ (b | ~d);
                g = (7 * i) % 16;
            }
            const uint32_t tmp = d;
            d = c;
            c = b;
            const uint32_t sum = a + f + k_k[i] + m[g];
            b += (sum << k_s[i]) | (sum >> (32 - k_s[i]));
            a = tmp;
        }
        a0 += a;
        b0 += b;
        c0 += c;
        d0 += d;
    }

    const uint32_t words[4] = {a0, b0, c0, d0};
    static const char k_hex[] = "0123456789abcdef";
    string out;
    out.reserve(32);
    for (uint32_t w : words)
    {
        for (int i = 0; i < 4; ++i)
        {
            const unsigned char byte = static_cast<unsigned char>(w >> (8 * i));
            out.push_back(k_hex[byte >> 4]);
            out.push_back(k_hex[byte & 0xF]);
        }
    }
    return out;
}

/// WinAnsiEncoding codes 0x80..0x9F → Unicode (ISO 32000-1 Annex D);
/// 0 marks an undefined code. Codes outside 0x80..0x9F map 1:1 (Latin-1).
constexpr unsigned k_winansi_high[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
    0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

/// PDF/A font embedding: the standard-14 fonts must not be referenced
/// without an embedded font program (ISO 19005-2 clause 6.2.11.4), so the
/// four Helvetica faces map onto metric-compatible open substitutes
/// (Liberation Sans first, then DejaVu — both TrueType, both present on
/// the mainstream Linux distributions and CI runners). Returns "" when
/// no candidate exists on the host.
string pdfa_substitute_font(int face_index)
{
#ifdef _WIN32
    static const char *const k_candidates[4][2] = {
        {"arial.ttf", "LiberationSans-Regular.ttf"},
        {"arialbd.ttf", "LiberationSans-Bold.ttf"},
        {"ariali.ttf", "LiberationSans-Italic.ttf"},
        {"arialbi.ttf", "LiberationSans-BoldItalic.ttf"}};
    static const char *const k_dirs[] = {"C:\\Windows\\Fonts"};
#else
    static const char *const k_candidates[4][2] = {
        {"LiberationSans-Regular.ttf", "DejaVuSans.ttf"},
        {"LiberationSans-Bold.ttf", "DejaVuSans-Bold.ttf"},
        {"LiberationSans-Italic.ttf", "DejaVuSans-Oblique.ttf"},
        {"LiberationSans-BoldItalic.ttf", "DejaVuSans-BoldOblique.ttf"}};

    static const char *const k_dirs[] = {
        "/usr/share/fonts/truetype/liberation",
        "/usr/share/fonts/truetype/dejavu",
        "/usr/local/share/fonts/truetype/liberation",
        "/usr/local/share/fonts/truetype/dejavu"};
#endif
    for (const char *dir : k_dirs)
    {
        for (const char *name : k_candidates[face_index])
        {
            const string path = scheda::plat::join(dir, name);
            std::ifstream probe(path, std::ios::binary);
            if (probe)
                return path;
        }
    }
    return string();
}

/// PDF name-safe font name: the FreeType PostScript name when available
/// (TrueType fonts expose it in the name table), otherwise the family name
/// with whitespace and name-delimiter characters removed — PDF names
/// cannot contain spaces, and `/BaseFont /Liberation Sans` is unparsable.
string font_base_name(FT_Face face)
{
    if (face != nullptr)
    {
        const char *ps = FT_Get_Postscript_Name(face);
        if (ps != nullptr && ps[0] != '\0')
            return string(ps);
    }
    string s = (face != nullptr && face->family_name != nullptr)
                   ? string(face->family_name)
                   : string("SchedaSans");
    s.erase(std::remove_if(s.begin(), s.end(),
                           [](char c) {
                               return c == ' ' || c == '(' || c == ')' ||
                                      c == '/' || c == '%' || c == '<' ||
                                      c == '>';
                           }),
            s.end());
    return s.empty() ? string("SchedaSans") : s;
}

/// /Widths array for WinAnsi codes 32..255, in 1000ths of the font size.
/// Undefined codes contribute 0; readers ignore them anyway.
string widths_winansi(const ttf_font &f)
{
    string out = "[";
    for (int code = 32; code <= 255; ++code)
    {
        unsigned cp = static_cast<unsigned>(code);
        if (code >= 128 && code <= 159)
            cp = k_winansi_high[code - 128];
        else if (code == 173)
            cp = 0;
        double w = 0.0;
        if (cp != 0)
            w = f.advance_em(f.glyph_for(cp)) * 1000.0;
        if (code > 32)
            out += ' ';
        out += format(w);
    }
    out += ']';
    return out;
}

/// Escape a WinAnsi string for a PDF literal string object.
string escape_pdf(const string &s)
{
    string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '\\':
            out += "\\\\";
            break;
        case '(':
            out += "\\(";
            break;
        case ')':
            out += "\\)";
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out;
}

/// Collapse a string to printable ASCII so it can be drawn with a WinAnsi
/// standard-14 font (used for barcode HRT text, which has no CJK fallback).
string ascii_or_qmark(const string &s)
{
    string out;
    out.reserve(s.size());
    for (unsigned char c : s)
        out.push_back((c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : '?');
    return out;
}

/// Standard-14 Helvetica resource name for a bold/italic combination.
const char *font_resource(bool bold, bool italic)
{
    if (bold && italic)
        return "/F4";
    if (bold)
        return "/F2";
    if (italic)
        return "/F3";
    return "/F1";
}

/// Backend-safe text: the layout engine stores the HTML-stripped text in
/// `plain` (`<br>` as '\n'); hand-built display lists may only fill `text`,
/// so fall back when `plain` is empty. (Shared in backend_text.hpp.)

void emit_rgb(const color &c, string &out)
{
    out += format(c.r / 255.0);
    out += ' ';
    out += format(c.g / 255.0);
    out += ' ';
    out += format(c.b / 255.0);
    out += ' ';
}

void emit_fill_color(const color &c, string &out)
{
    emit_rgb(c, out);
    out += "rg\n";
}

void emit_stroke_color(const color &c, string &out)
{
    emit_rgb(c, out);
    out += "RG\n";
}

void emit_line_width(double w, string &out)
{
    out += format(w);
    out += " w\n";
}

void emit_dash(line_style s, string &out)
{
    switch (s)
    {
    case line_style::dashed:
        out += "[4 3] 0 d\n";
        break;
    case line_style::dotted:
        out += "[1 2] 0 d\n";
        break;
    case line_style::dash_dot:
        out += "[5 3 1 3] 0 d\n";
        break;
    case line_style::dash_dot_dot:
        out += "[5 3 1 3 1 3] 0 d\n";
        break;
    default:
        out += "[] 0 d\n";
        break;
    }
}

} // namespace

/// Wrap the following drawing operators in an ExtGState when the opacity is
/// translucency; `opened` reports whether a matching `Q` is required.
void pdf_document::begin_opacity(int opacity, string &out, bool &opened)
{
    if (opacity >= 0 && opacity < 100)
    {
        const auto it = gs_order_.find(opacity);
        if (it != gs_order_.end())
        {
            out += "q\n/GS";
            out += std::to_string(it->second);
            out += " gs\n";
            opened = true;
            return;
        }
    }
    opened = false;
}

void pdf_document::end_opacity(bool opened, string &out)
{
    if (opened)
        out += "Q\n";
}

namespace {

/// Rectangle path (optionally with rounded corners). `x`,`y` are the
/// bottom-left corner in PDF coordinates.
void emit_rect_path(double x, double y, double w, double h, double r,
                    string &out)
{
    if (r <= 0.0)
    {
        out += format(x);
        out += ' ';
        out += format(y);
        out += ' ';
        out += format(w);
        out += ' ';
        out += format(h);
        out += " re\n";
        return;
    }

    const double rr =
        r < (w < h ? w : h) / 2.0 ? r : (w < h ? w : h) / 2.0;
    out += format(x + rr);
    out += ' ';
    out += format(y);
    out += " m\n";
    out += format(x + w - rr);
    out += ' ';
    out += format(y);
    out += " l\n";
    // bottom-right corner
    out += format(x + w);
    out += ' ';
    out += format(y);
    out += ' ';
    out += format(x + w);
    out += ' ';
    out += format(y + rr);
    out += ' ';
    out += format(x + w);
    out += ' ';
    out += format(y + rr);
    out += " c\n";
    // right edge
    out += format(x + w);
    out += ' ';
    out += format(y + h - rr);
    out += " l\n";
    // top-right corner
    out += format(x + w);
    out += ' ';
    out += format(y + h);
    out += ' ';
    out += format(x + w);
    out += ' ';
    out += format(y + h);
    out += ' ';
    out += format(x + w - rr);
    out += ' ';
    out += format(y + h);
    out += " c\n";
    // top edge
    out += format(x + rr);
    out += ' ';
    out += format(y + h);
    out += " l\n";
    // top-left corner
    out += format(x);
    out += ' ';
    out += format(y + h);
    out += ' ';
    out += format(x);
    out += ' ';
    out += format(y + h);
    out += ' ';
    out += format(x);
    out += ' ';
    out += format(y + h - rr);
    out += " c\n";
    // left edge
    out += format(x);
    out += ' ';
    out += format(y + rr);
    out += " l\n";
    // bottom-left corner
    out += format(x);
    out += ' ';
    out += format(y);
    out += ' ';
    out += format(x);
    out += ' ';
    out += format(y);
    out += ' ';
    out += format(x + rr);
    out += ' ';
    out += format(y);
    out += " c\n";
    out += "h\n";
}

/// Ellipse path from four cubic Bézier curves. `cx`,`cy` is the centre in
/// PDF coordinates.
void emit_ellipse_path(double cx, double cy, double rx, double ry,
                       string &out)
{
    const double k = 0.5522847498;
    out += format(cx + rx);
    out += ' ';
    out += format(cy);
    out += " m\n";
    out += format(cx + rx);
    out += ' ';
    out += format(cy + k * ry);
    out += ' ';
    out += format(cx + k * rx);
    out += ' ';
    out += format(cy + ry);
    out += ' ';
    out += format(cx);
    out += ' ';
    out += format(cy + ry);
    out += " c\n";
    out += format(cx - k * rx);
    out += ' ';
    out += format(cy + ry);
    out += ' ';
    out += format(cx - rx);
    out += ' ';
    out += format(cy + k * ry);
    out += ' ';
    out += format(cx - rx);
    out += ' ';
    out += format(cy);
    out += " c\n";
    out += format(cx - rx);
    out += ' ';
    out += format(cy - k * ry);
    out += ' ';
    out += format(cx - k * rx);
    out += ' ';
    out += format(cy - ry);
    out += ' ';
    out += format(cx);
    out += ' ';
    out += format(cy - ry);
    out += " c\n";
    out += format(cx + k * rx);
    out += ' ';
    out += format(cy - ry);
    out += ' ';
    out += format(cx + rx);
    out += ' ';
    out += format(cy - k * ry);
    out += ' ';
    out += format(cx + rx);
    out += ' ';
    out += format(cy);
    out += " c\n";
    out += "h\n";
}

} // namespace

void pdf_document::emit_shape(const placed_shape &s, string &out)
{
    bool opened = false;
    begin_opacity(s.opacity, out, opened);

    switch (s.shape)
    {
    case shape_type::horizontal_line:
    {
        if (s.stroke.style != line_style::none)
        {
            const double y = page_h - (s.box.y + s.box.h / 2.0);
            emit_stroke_color(s.stroke.c, out);
            emit_line_width(s.stroke.width, out);
            emit_dash(s.stroke.style, out);
            out += format(s.box.x);
            out += ' ';
            out += format(y);
            out += " m ";
            out += format(s.box.right());
            out += ' ';
            out += format(y);
            out += " l S\n";
        }
        break;
    }
    case shape_type::vertical_line:
    {
        if (s.stroke.style != line_style::none)
        {
            const double x = s.box.x + s.box.w / 2.0;
            emit_stroke_color(s.stroke.c, out);
            emit_line_width(s.stroke.width, out);
            emit_dash(s.stroke.style, out);
            out += format(x);
            out += ' ';
            out += format(page_h - s.box.y);
            out += " m ";
            out += format(x);
            out += ' ';
            out += format(page_h - s.box.bottom());
            out += " l S\n";
        }
        break;
    }
    case shape_type::ellipse:
    case shape_type::rectangle:
    default:
    {
        const bool do_fill = s.fill.solid;
        const bool do_stroke = s.stroke.style != line_style::none;
        if (!do_fill && !do_stroke)
            break;

        const double x = s.box.x;
        const double y = page_h - s.box.y - s.box.h;
        if (s.shape == shape_type::ellipse)
            emit_ellipse_path(x + s.box.w / 2.0, y + s.box.h / 2.0,
                              s.box.w / 2.0, s.box.h / 2.0, out);
        else
            emit_rect_path(x, y, s.box.w, s.box.h, s.corner_radius, out);

        if (do_fill)
            emit_fill_color(s.fill.c, out);
        if (do_stroke)
        {
            emit_stroke_color(s.stroke.c, out);
            emit_line_width(s.stroke.width, out);
            emit_dash(s.stroke.style, out);
        }
        if (do_fill && do_stroke)
            out += "B\n";
        else if (do_fill)
            out += "f\n";
        else
            out += "S\n";
        break;
    }
    }

    end_opacity(opened, out);
}

void pdf_document::emit_background(const rect &box, const placed_style &s,
                                   string &out)
{
    if (s.background_mode != 1)
        return;
    emit_fill_color(s.background_color, out);
    const double x = box.x;
    const double y = page_h - box.y - box.h;
    out += format(x);
    out += ' ';
    out += format(y);
    out += ' ';
    out += format(box.w);
    out += ' ';
    out += format(box.h);
    out += " re f\n";
}

void pdf_document::emit_borders(const rect &box, const placed_style &s,
                                string &out)
{
    if (s.borders == 0)
        return;
    emit_stroke_color(s.border_color, out);
    emit_line_width(s.border_line_size, out);
    emit_dash(static_cast<line_style>(s.border_style), out);

    const double x0 = box.x;
    const double x1 = box.right();
    const double y0 = page_h - box.y;         // top
    const double y1 = page_h - box.bottom();  // bottom

    auto line = [&](double ax, double ay, double bx, double by) {
        out += format(ax);
        out += ' ';
        out += format(ay);
        out += " m ";
        out += format(bx);
        out += ' ';
        out += format(by);
        out += " l S\n";
    };
    if ((s.borders & border_side::top) != 0)
        line(x0, y0, x1, y0);
    if ((s.borders & border_side::bottom) != 0)
        line(x0, y1, x1, y1);
    if ((s.borders & border_side::left) != 0)
        line(x0, y0, x0, y1);
    if ((s.borders & border_side::right) != 0)
        line(x1, y0, x1, y1);
}

void pdf_document::emit_text(const placed_text &t, string &out)
{
    // Split into visual lines; `<br>` in allowHtml content already became
    // '\n' during layout.
    const string &plain = plain_text(t);
    std::vector<string> lines;
    {
        std::size_t start = 0;
        while (start <= plain.size())
        {
            const std::size_t nl = plain.find('\n', start);
            lines.push_back(
                plain.substr(start, nl == string::npos ? string::npos
                                                       : nl - start));
            if (nl == string::npos)
                break;
            start = nl + 1;
        }
    }

    const double line_h = t.typeface.size_pt * 1.4;
    // Baseline of the first line in layout (top-origin) coordinates.
    double line_y = baseline_y(t);
    if (lines.size() > 1)
    {
        // Multi-line block: align the whole block inside the box.
        const double asc = t.typeface.size_pt * 0.72;
        const double block_h = lines.size() * line_h;
        if (t.valign == static_cast<int>(alignment::vcenter))
            line_y = t.content_box.y + t.content_box.h / 2.0 - block_h / 2.0 +
                     asc;
        else if (t.valign == static_cast<int>(alignment::bottom))
            line_y = t.content_box.y + t.content_box.h - block_h + asc;
        else
            line_y = t.content_box.y + asc;
    }

    // Per-line geometry, reused by the underline pass.
    struct line_geo
    {
        double x = 0.0;
        double width = 0.0;
        double y = 0.0;
    };
    std::vector<line_geo> geos;
    geos.reserve(lines.size());

    emit_fill_color(t.foreground, out);

    // Each line draws in its own text block: a rotated block wraps the line
    // in a translate + rotate + translate sequence whose net effect is a
    // rotation around the item box centre (matching the SVG/HTML backends
    // and the designer canvas):  T(c) * R(a) * T(anchor - c)
    const double rad = t.angle * 3.14159265358979323846 / 180.0;
    const double ca = std::cos(rad);
    const double sa = std::sin(rad);
    // Rotation centre in PDF coordinates (y flips).
    const double cx = t.box.x + t.box.w / 2.0;
    const double cy = page_h - (t.box.y + t.box.h / 2.0);

    for (const string &line : lines)
    {
        const std::vector<text_run> runs = split_runs(t, cjk_ptr_, line);
        const double width = runs_total_width(runs);
        const double x = anchor_x(t, width);
        const double y = page_h - line_y;
        geos.push_back({x, width, y});

        if (t.angle != 0.0)
        {
            out += "q\n";
            out += "1 0 0 1 ";
            out += format(cx);
            out += ' ';
            out += format(cy);
            out += " cm\n";
            out += format(ca);
            out += ' ';
            out += format(sa);
            out += ' ';
            out += format(-sa);
            out += ' ';
            out += format(ca);
            out += " 0 0 cm\n";
            out += "1 0 0 1 ";
            out += format(x - cx);
            out += ' ';
            out += format(y - cy);
            out += " cm\n";
        }
        out += "BT\n";

        const bool single_ascii = runs.size() == 1 && !runs[0].cjk;
        if (single_ascii)
        {
            out += font_resource(t.typeface.bold, t.typeface.italic);
            out += ' ';
            out += format(t.typeface.size_pt);
            out += " Tf\n";
            if (t.angle != 0.0)
            {
                out += "0 0 Td\n";
            }
            else
            {
                out += format(x);
                out += ' ';
                out += format(y);
                out += " Td\n";
            }
            out += '(';
            out += escape_pdf(runs[0].payload);
            out += ") Tj\n";
        }
        else
        {
            double run_x = 0.0;
            for (const text_run &run : runs)
            {
                out += run.cjk ? "/F5" : font_resource(t.typeface.bold,
                                                       t.typeface.italic);
                out += ' ';
                out += format(t.typeface.size_pt);
                out += " Tf\n";
                if (t.angle != 0.0)
                {
                    out += "1 0 0 1 ";
                    out += format(run_x);
                    out += " 0 Tm\n";
                }
                else
                {
                    out += "1 0 0 1 ";
                    out += format(x + run_x);
                    out += ' ';
                    out += format(y);
                    out += " Tm\n";
                }
                if (run.cjk)
                {
#ifdef SCHEDA_WITH_HARFBUZZ
                    if (!run.gids.empty())
                    {
                        // Shaped run: TJ array pairing each glyph with its
                        // adjustment against the natural /W advance, so
                        // kerning and mark positioning survive. The /W
                        // array holds the FreeType advances and the bridge
                        // reports the same values, so the adjustment is
                        // simply the shaped advance delta per glyph.
                        out += '[';
                        for (std::size_t i = 0; i < run.gids.size(); ++i)
                        {
                            char hexbuf[8];
                            std::snprintf(hexbuf, sizeof(hexbuf), "%04X",
                                          run.gids[i] & 0xFFFFu);
                            out += '<';
                            out += hexbuf;
                            out += '>';
                            if (i > 0)
                            {
                                const double natural =
                                    cjk_ptr_->advance_em(run.gids[i - 1]) * 1000.0;
                                const double actual =
                                    (run.glyph_x_em[i] -
                                     run.glyph_x_em[i - 1]) *
                                    1000.0;
                                const double adj = actual - natural;
                                if (adj != 0.0)
                                {
                                    out += ' ';
                                    out += format(adj);
                                }
                            }
                        }
                        out += "] TJ\n";
                    }
                    else
#endif
                    {
                        out += '<';
                        out += run.payload;
                        out += "> Tj\n";
                    }
                }
                else
                {
                    out += '(';
                    out += escape_pdf(run.payload);
                    out += ") Tj\n";
                }
                run_x += run.width_pt;
            }
        }
        out += "ET\n";
        if (t.angle != 0.0)
            out += "Q\n";
        line_y += line_h;
    }

    if (t.typeface.underline)
    {
        emit_stroke_color(t.foreground, out);
        emit_line_width(t.typeface.size_pt * 0.06, out);
        for (const line_geo &g : geos)
        {
            const double uy = g.y - t.typeface.size_pt * 0.12;
            out += format(g.x);
            out += ' ';
            out += format(uy);
            out += " m ";
            out += format(g.x + g.width);
            out += ' ';
            out += format(uy);
            out += " l S\n";
        }
    }
}

/// Render a barcode as filled rectangles plus its human-readable text.
/// The bars share a single fill colour; the HRT is drawn with Helvetica.
void pdf_document::emit_barcode(const placed_barcode &bc, string &out)
{
    barcode_draw d;
    string err;
    if (!barcode_layout(bc, d, err))
        return;

    emit_background(bc.box, bc.style, out);

    emit_fill_color(bc.foreground, out);
    for (const rect &r : d.bars)
    {
        out += format(r.x);
        out += ' ';
        out += format(page_h - r.y - r.h);
        out += ' ';
        out += format(r.w);
        out += ' ';
        out += format(r.h);
        out += " re f\n";
    }

    if (!d.text.empty())
    {
        const double size = 8.0;
        // Helvetica averages ~0.5em per glyph; this only needs to centre the
        // short human-readable caption inside the reserved text area.
        const double width = 0.5 * size * static_cast<double>(d.text.size());
        const double x = d.text_area.x + d.text_area.w / 2.0 - width / 2.0;
        const double y = page_h - d.text_area.y - d.text_area.h + 2.0;
        emit_fill_color(bc.foreground, out);
        out += "BT\n/F1 ";
        out += format(size);
        out += " Tf\n";
        out += format(x);
        out += ' ';
        out += format(y);
        out += " Td\n(";
        out += escape_pdf(ascii_or_qmark(d.text));
        out += ") Tj\nET\n";
    }

    emit_borders(bc.box, bc.style, out);
}

namespace {

/// Draw a small centered Helvetica label (ASCII only, CJK collapses to '?').
void emit_ascii_label(double cx, double y_pdf, double size, const string &s,
                      const color &c, string &out)
{
    const double width = 0.5 * size * static_cast<double>(s.size());
    const double x = cx - width / 2.0;
    emit_fill_color(c, out);
    out += "BT\n/F1 ";
    out += format(size);
    out += " Tf\n";
    out += format(x);
    out += ' ';
    out += format(y_pdf);
    out += " Td\n(";
    out += escape_pdf(ascii_or_qmark(s));
    out += ") Tj\nET\n";
}

void emit_pie_slice(double cx, double cy, double radius, double a0, double a1,
                    string &out)
{
    out += format(cx);
    out += ' ';
    out += format(cy);
    out += " m\n";
    const int steps = 32;
    for (int k = 0; k <= steps; ++k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        out += format(cx + radius * std::cos(a));
        out += ' ';
        out += format(cy + radius * std::sin(a));
        out += " l\n";
    }
    out += "h\n";
}

/// Device pixels for a 0-100 pseudo-3D depth value (clamped at 100).
double depth_px(double depth)
{
    return (depth > 100.0 ? 100.0 : depth) * 0.16;
}

/// Colour blended 25% toward white (pseudo-3D top faces).
color lighten(const color &c)
{
    color out;
    out.a = c.a;
    out.r = static_cast<unsigned char>(c.r + (255 - c.r) * 0.25);
    out.g = static_cast<unsigned char>(c.g + (255 - c.g) * 0.25);
    out.b = static_cast<unsigned char>(c.b + (255 - c.b) * 0.25);
    return out;
}

/// Colour blended 35% toward black (pseudo-3D side faces).
color darken(const color &c)
{
    color out;
    out.a = c.a;
    out.r = static_cast<unsigned char>(c.r * 0.65);
    out.g = static_cast<unsigned char>(c.g * 0.65);
    out.b = static_cast<unsigned char>(c.b * 0.65);
    return out;
}

/// Emit a closed polygon path from `n` x/y pairs and fill it.
void emit_poly_fill(const double *pts, int n, string &out)
{
    out += format(pts[0]);
    out += ' ';
    out += format(pts[1]);
    out += " m\n";
    for (int i = 2; i < n; i += 2)
    {
        out += format(pts[i]);
        out += ' ';
        out += format(pts[i + 1]);
        out += " l\n";
    }
    out += "h\nf\n";
}

/// Emit an elliptical arc band: the top rim along the ellipse from `a0`
/// to `a1`, then the bottom rim extruded downward by `d`, closed.
void emit_pie_side(double cx, double cy, double rx, double ry, double a0,
                   double a1, double d, string &out)
{
    const int steps = 32;
    for (int k = 0; k <= steps; ++k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        out += format(cx + rx * std::cos(a));
        out += ' ';
        out += format(cy + ry * std::sin(a));
        out += (k == 0 ? " m\n" : " l\n");
    }
    for (int k = steps; k >= 0; --k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        out += format(cx + rx * std::cos(a));
        out += ' ';
        out += format(cy + ry * std::sin(a) + d);
        out += " l\n";
    }
    out += "h\n";
}

/// Emit an elliptical sector: centre to the ellipse rim from `a0` to
/// `a1`, closed through the centre.
void emit_ellipse_slice(double cx, double cy, double rx, double ry,
                        double a0, double a1, string &out)
{
    out += format(cx);
    out += ' ';
    out += format(cy);
    out += " m\n";
    const int steps = 32;
    for (int k = 0; k <= steps; ++k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        out += format(cx + rx * std::cos(a));
        out += ' ';
        out += format(cy + ry * std::sin(a));
        out += " l\n";
    }
    out += "h\n";
}

double chart_max(const placed_chart &c)
{
    double m = 1.0;
    for (const chart_series &s : c.series)
        for (const double v : s.values)
            if (v > m)
                m = v;
    return m;
}

double chart_stacked_max(const placed_chart &c)
{
    double m = 1.0;
    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        double total = 0.0;
        for (const chart_series &s : c.series)
            if (i < s.values.size())
                total += s.values[i];
        if (total > m)
            m = total;
    }
    return m;
}

color chart_palette(std::size_t i)
{
    static const color palette[] = {
        color::rgb(52, 152, 219),  color::rgb(231, 76, 60),
        color::rgb(46, 204, 113),  color::rgb(241, 196, 15),
        color::rgb(155, 89, 182),  color::rgb(230, 126, 34),
        color::rgb(26, 188, 156),  color::rgb(149, 165, 166),
    };
    return palette[i % (sizeof(palette) / sizeof(palette[0]))];
}

} // namespace

/// Placeholder for a plugin-owned element: dashed grey frame + tag label.
/// Static exports cannot render the element's semantics (the plugin owns
/// them), but the box must stay visible; the HTML backend hands the
/// substituted fragment to the plugin instead.
void pdf_document::emit_plugin_placeholder(const placed_plugin &p, string &out)
{
    const double x = p.box.x;
    const double y = page_h - p.box.y - p.box.h;
    emit_stroke_color(color::rgb(154, 160, 166), out);
    emit_line_width(0.5, out);
    emit_dash(line_style::dashed, out);
    out += format(x);
    out += ' ';
    out += format(y);
    out += ' ';
    out += format(p.box.w);
    out += ' ';
    out += format(p.box.h);
    out += " re S\n";
    emit_ascii_label(x + p.box.w / 2.0, y + 9.0, 7.0, "[" + p.tag + "]",
                     color::rgb(154, 160, 166), out);
}

void pdf_document::emit_chart(const placed_chart &c, string &out)
{
    if (c.categories.empty() || c.series.empty())
        return;

    emit_background(c.box, c.style, out);

    if (!c.title.empty())
        emit_ascii_label(c.box.x + c.box.w / 2.0, page_h - c.box.y - 12.0, 9.0,
                         c.title, color::rgb(51, 51, 51), out);

    const double pi = 3.14159265358979323846;
    const bool is_pie = c.type == chart_type::pie;
    const bool has_legend = c.show_legend && c.series.size() > 1 && !is_pie;
    const double top = c.title.empty() ? 6.0 : 22.0;
    const double legend_h = has_legend ? 14.0 : 0.0;
    const double bottom = is_pie ? 6.0 : 24.0;
    rect plot = c.box;
    plot.x += 26.0;
    plot.y += top + legend_h;
    plot.w -= 26.0 + 8.0;
    plot.h -= top + legend_h + bottom;
    if (plot.w < 8.0)
        plot.w = 8.0;
    if (plot.h < 8.0)
        plot.h = 8.0;

    const double n = static_cast<double>(c.categories.size());
    const double base_y = page_h - plot.bottom();

    if (has_legend)
    {
        // Colour swatches plus ASCII series names under the title.
        double lx = c.box.x + 26.0;
        const double ly = page_h - (c.box.y + top + 8.0);
        for (std::size_t si = 0; si < c.series.size(); ++si)
        {
            emit_fill_color(c.series[si].fill, out);
            out += format(lx);
            out += ' ';
            out += format(ly);
            out += " 8 8 re f\n";
            emit_ascii_label(lx + 12.0, ly + 6.0, 7.0,
                             c.series[si].name.substr(0, 14),
                             color::rgb(51, 51, 51), out);
            lx += 20.0 +
                  static_cast<double>(std::min<std::size_t>(
                      c.series[si].name.size(), 14)) * 4.4;
        }
    }

    if (is_pie)
    {
        const chart_series &s0 = c.series.front();
        double total = 0.0;
        for (const double v : s0.values)
            total += v;
        if (total <= 0.0)
            return;

        const double cx = plot.x + plot.w / 2.0;
        const double cy = page_h - (plot.y + plot.h / 2.0);
        const double radius = std::min(plot.w, plot.h) / 2.0;
        // Pseudo-3D: elliptical disc with a dark side band extruded
        // downward; depth = 0 keeps the flat circular slice byte-identical.
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double ry = d > 0.0 ? std::max(2.0, radius - d) : radius;
        double angle = -pi / 2.0;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double v = i < s0.values.size() ? s0.values[i] : 0.0;
            const double sweep = v / total * 2.0 * pi;
            const color slice = chart_palette(i);
            if (d > 0.0)
            {
                emit_fill_color(darken(slice), out);
                emit_pie_side(cx, cy, radius, ry, angle, angle + sweep, d,
                              out);
                out += "f\n";
                emit_fill_color(slice, out);
                emit_ellipse_slice(cx, cy, radius, ry, angle, angle + sweep,
                                   out);
                out += "f\n";
            }
            else
            {
                emit_fill_color(slice, out);
                emit_pie_slice(cx, cy, radius, angle, angle + sweep, out);
                out += "f\n";
            }
            angle += sweep;
        }
        return;
    }

    if (c.type == chart_type::line)
    {
        const double slot = plot.w / n;
        // Single maximum across all series, hoisted out of the per-point
        // loops (chart_max rescans every series and value on each call).
        const double cmax = chart_max(c);
        // Pseudo-3D ribbon offset (downward on screen = -d in PDF units).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        for (const chart_series &s : c.series)
        {
            if (d > 0.0 && c.categories.size() > 1)
            {
                emit_fill_color(lighten(s.fill), out);
                for (std::size_t i = 0; i < c.categories.size(); ++i)
                {
                    const double v = i < s.values.size() ? s.values[i] : 0.0;
                    const double x =
                        plot.x + slot * (static_cast<double>(i) + 0.5);
                    const double y =
                        page_h - (plot.bottom() - v / cmax * plot.h);
                    out += (i == 0 ? "" : " ");
                    out += format(x);
                    out += ' ';
                    out += format(y);
                    out += (i == 0 ? " m\n" : " l\n");
                }
                for (std::size_t k = c.categories.size(); k-- > 0;)
                {
                    const double v = k < s.values.size() ? s.values[k] : 0.0;
                    const double x =
                        plot.x + slot * (static_cast<double>(k) + 0.5);
                    const double y =
                        page_h - (plot.bottom() - v / cmax * plot.h) - d;
                    out += format(x);
                    out += ' ';
                    out += format(y);
                    out += " l\n";
                }
                out += "h\nf\n";
            }
            emit_stroke_color(s.fill, out);
            emit_line_width(1.5, out);
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = page_h - (plot.bottom() - v / cmax * plot.h);
                out += (i == 0 ? "" : " ");
                out += format(x);
                out += ' ';
                out += format(y);
                out += (i == 0 ? " m\n" : " l\n");
            }
            out += "S\n";
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = page_h - (plot.bottom() - v / cmax * plot.h);
                emit_fill_color(s.fill, out);
                emit_ellipse_path(x, y, 2.5, 2.5, out);
                out += "f\n";
            }
        }
    }
    else if (c.type == chart_type::scatter)
    {
        const double slot = plot.w / n;
        const double cmax = chart_max(c);
        // Pseudo-3D cylinders (side + bottom + top ellipse).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        for (const chart_series &s : c.series)
        {
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = page_h - (plot.bottom() - v / cmax * plot.h);
                if (d > 0.0)
                {
                    const double ry = 2.8 * 0.55;
                    emit_fill_color(darken(s.fill), out);
                    emit_ellipse_path(x, y - d, 2.8, ry, out);
                    out += "f\n";
                    out += format(x - 2.8);
                    out += ' ';
                    out += format(y - ry - d);
                    out += " 5.6 ";
                    out += format(d + 2.0 * ry);
                    out += " re f\n";
                    emit_fill_color(s.fill, out);
                    emit_ellipse_path(x, y, 2.8, ry, out);
                    out += "f\n";
                }
                else
                {
                    emit_fill_color(s.fill, out);
                    emit_ellipse_path(x, y, 2.8, 2.8, out);
                    out += "f\n";
                }
            }
        }
    }
    else if (c.type == chart_type::stacked_bar)
    {
        const double slot = plot.w / n;
        const double bar_w = slot * 0.7;
        const double mx = chart_stacked_max(c);
        // Pseudo-3D (see the flat byte-identity rationale in emit_bar of
        // chart_render.cpp; PDF coordinates run upward, so dy adds up).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double dx = d * 0.5;
        const double dy = d * 0.6;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double x = plot.x + slot * (static_cast<double>(i) + 0.5) -
                             bar_w / 2.0;
            double acc = 0.0;
            color top_fill = c.series.front().fill;
            bool top_valid = false;
            for (const chart_series &s : c.series)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double h = v / mx * plot.h;
                const double face_h = std::max(0.0, h - dy);
                if (d > 0.0 && face_h > 0.0)
                {
                    const double side[8] = {x + bar_w, base_y + acc,
                                            x + bar_w + dx, base_y + acc + dy,
                                            x + bar_w + dx,
                                            base_y + acc + dy + face_h,
                                            x + bar_w, base_y + acc + face_h};
                    emit_fill_color(darken(s.fill), out);
                    emit_poly_fill(side, 8, out);
                    emit_fill_color(s.fill, out);
                }
                else
                {
                    emit_fill_color(s.fill, out);
                }
                out += format(x);
                out += ' ';
                out += format(base_y + acc);
                out += ' ';
                out += format(bar_w);
                out += ' ';
                out += format(face_h);
                out += " re f\n";
                acc += h;
                if (face_h > 0.0)
                {
                    top_fill = s.fill;
                    top_valid = true;
                }
            }
            if (d > 0.0 && top_valid)
            {
                const double top_face[8] = {x, base_y + acc,
                                            x + dx, base_y + acc + dy,
                                            x + bar_w + dx, base_y + acc + dy,
                                            x + bar_w, base_y + acc};
                emit_fill_color(lighten(top_fill), out);
                emit_poly_fill(top_face, 8, out);
            }
        }
    }
    else if (c.type == chart_type::horizontal_bar)
    {
        const double slot_h = plot.h / n;
        const double mx = chart_max(c);
        const double m = static_cast<double>(c.series.size());
        const double group_h = slot_h * 0.8;
        const double bar_h = group_h / m;
        // Pseudo-3D (screen-down = -dy in PDF units).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double dx = d * 0.5;
        const double dy = d * 0.6;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double group_y = base_y + slot_h * static_cast<double>(i) +
                                   (slot_h - group_h) / 2.0;
            for (std::size_t si = 0; si < c.series.size(); ++si)
            {
                const double v = i < c.series[si].values.size()
                                     ? c.series[si].values[i]
                                     : 0.0;
                const double w = v / mx * plot.w;
                const double face_w = std::max(0.0, w - dx);
                const double y = group_y + bar_h * static_cast<double>(si);
                if (d > 0.0 && face_w > 0.0)
                {
                    const double top_face[8] = {plot.x, y + bar_h,
                                                plot.x + dx, y + bar_h - dy,
                                                plot.x + face_w + dx,
                                                y + bar_h - dy,
                                                plot.x + face_w, y + bar_h};
                    const double end[8] = {plot.x + face_w, y,
                                           plot.x + face_w, y + bar_h,
                                           plot.x + face_w + dx,
                                           y + bar_h - dy,
                                           plot.x + face_w + dx, y - dy};
                    emit_fill_color(c.series[si].fill, out);
                    out += format(plot.x);
                    out += ' ';
                    out += format(y);
                    out += ' ';
                    out += format(face_w);
                    out += ' ';
                    out += format(bar_h);
                    out += " re f\n";
                    emit_fill_color(darken(c.series[si].fill), out);
                    emit_poly_fill(end, 8, out);
                    emit_fill_color(lighten(c.series[si].fill), out);
                    emit_poly_fill(top_face, 8, out);
                }
                else
                {
                    emit_fill_color(c.series[si].fill, out);
                    out += format(plot.x);
                    out += ' ';
                    out += format(y);
                    out += ' ';
                    out += format(face_w);
                    out += ' ';
                    out += format(bar_h);
                    out += " re f\n";
                }
            }
            emit_ascii_label(plot.x - 4.0,
                             group_y + group_h / 2.0 + 2.0, 7.0,
                             c.categories[i].substr(0, 12),
                             color::rgb(51, 51, 51), out);
        }
    }
    else
    {
        // Grouped vertical bars, one sub-bar per series.
        const double slot = plot.w / n;
        const double m = static_cast<double>(c.series.size());
        const double group_w = slot * 0.8;
        const double bar_w = group_w / m;
        const double mx = chart_max(c);
        // Pseudo-3D (see the flat byte-identity rationale in emit_bar of
        // chart_render.cpp; PDF coordinates run upward, so dy adds up).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double dx = d * 0.5;
        const double dy = d * 0.6;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double group_x = plot.x + slot * static_cast<double>(i) +
                                   (slot - group_w) / 2.0;
            for (std::size_t si = 0; si < c.series.size(); ++si)
            {
                const double v = i < c.series[si].values.size()
                                     ? c.series[si].values[i]
                                     : 0.0;
                const double x = group_x + bar_w * static_cast<double>(si);
                const double vh = v / mx * plot.h;
                const double face_h = std::max(0.0, vh - dy);
                if (d > 0.0 && face_h > 0.0)
                {
                    const double side[8] = {x + bar_w, base_y,
                                            x + bar_w + dx, base_y + dy,
                                            x + bar_w + dx,
                                            base_y + dy + face_h,
                                            x + bar_w, base_y + face_h};
                    emit_fill_color(darken(c.series[si].fill), out);
                    emit_poly_fill(side, 8, out);
                    emit_fill_color(c.series[si].fill, out);
                    out += format(x);
                    out += ' ';
                    out += format(base_y);
                    out += ' ';
                    out += format(bar_w);
                    out += ' ';
                    out += format(face_h);
                    out += " re f\n";
                    const double top_face[8] = {x, base_y + face_h,
                                                x + dx, base_y + face_h + dy,
                                                x + bar_w + dx,
                                                base_y + face_h + dy,
                                                x + bar_w, base_y + face_h};
                    emit_fill_color(lighten(c.series[si].fill), out);
                    emit_poly_fill(top_face, 8, out);
                }
                else
                {
                    emit_fill_color(c.series[si].fill, out);
                    out += format(x);
                    out += ' ';
                    out += format(base_y);
                    out += ' ';
                    out += format(bar_w);
                    out += ' ';
                    out += format(face_h);
                    out += " re f\n";
                }
            }
        }
    }

    // Axis labels (ASCII only in PDF).
    if (c.type != chart_type::horizontal_bar)
    {
        const double slot = plot.w / n;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double cx = plot.x + slot * (static_cast<double>(i) + 0.5);
            emit_ascii_label(cx, page_h - plot.bottom() - 9.0, 7.0,
                             c.categories[i], color::rgb(51, 51, 51), out);
        }
    }
}

/// Fit one raster image into its box and draw it through an image XObject.
/// keep_aspect_ratio/center mirror the SVG preserveAspectRatio semantics
/// (xMidYMid meet / xMinYMin meet); otherwise the image is stretched.
void pdf_document::emit_image(const placed_image &im, int img_no,
                              const image_xobject &xobj, string &out)
{
    double x = im.box.x;
    double y = im.box.y;
    double w = im.box.w;
    double h = im.box.h;
    if (im.keep_aspect_ratio && xobj.width > 0 && xobj.height > 0)
    {
        const double sx = w / static_cast<double>(xobj.width);
        const double sy = h / static_cast<double>(xobj.height);
        const double s = std::min(sx, sy);
        const double dw = static_cast<double>(xobj.width) * s;
        const double dh = static_cast<double>(xobj.height) * s;
        if (im.center)
        {
            x += (w - dw) / 2.0;
            y += (h - dh) / 2.0;
        }
        w = dw;
        h = dh;
    }
    const double py = page_h - y - h; // PDF origin: bottom-left corner

    bool opened = false;
    out += "q\n";
    begin_opacity(im.style.opacity, out, opened);
    emit_background(im.box, im.style, out);
    out += format(w);
    out += " 0 0 ";
    out += format(h);
    out += ' ';
    out += format(x);
    out += ' ';
    out += format(py);
    out += " cm /Im";
    out += std::to_string(img_no);
    out += " Do\n";
    emit_borders(im.box, im.style, out);
    end_opacity(opened, out);
    out += "Q\n";
}

/// Build the content stream for one page (no objects, only operators).
/// The emit primitives append to page_out_; `img_names_` maps each image
/// source to its 1-based /Im number (sources that failed to load are
/// absent and simply skipped), the numbers actually drawn land in
/// used_imgs_[page_index] for the page resources.
void pdf_document::generate_page_content(const rendered_page &page,
                                         int page_index)
{
    string &out = page_out_;
    page_h = page.page_size.h;
    out.clear();

    if (!page.shapes.empty())
    {
        out += "% --- shapes ---\n";
        for (const placed_shape &s : page.shapes)
        {
            out += "q\n";
            emit_shape(s, out);
            out += "Q\n";
        }
    }

    if (!page.images.empty())
    {
        out += "% --- images ---\n";
        for (const placed_image &im : page.images)
        {
            if (im.source.empty())
                continue;
            const auto it = img_names_.find(im.source);
            if (it == img_names_.end())
                continue; // source failed to load: dropped with a warning
            const int no = it->second;
            emit_image(im, no,
                       img_xobjs_[static_cast<std::size_t>(no - 1)], out);
            used_imgs_[static_cast<std::size_t>(page_index)].insert(no);
        }
    }

    if (!page.texts.empty())
    {
        out += "% --- text ---\n";
        for (const placed_text &t : page.texts)
        {
            bool opened = false;
            out += "q\n";
            begin_opacity(t.style.opacity, out, opened);
            emit_background(t.box, t.style, out);
            emit_text(t, out);
            emit_borders(t.box, t.style, out);
            end_opacity(opened, out);
            out += "Q\n";
        }
    }

    if (!page.barcodes.empty())
    {
        out += "% --- barcodes ---\n";
        for (const placed_barcode &bc : page.barcodes)
        {
            out += "q\n";
            emit_barcode(bc, out);
            out += "Q\n";
        }
    }

    if (!page.charts.empty())
    {
        out += "% --- charts ---\n";
        for (const placed_chart &ch : page.charts)
        {
            out += "q\n";
            emit_chart(ch, out);
            out += "Q\n";
        }
    }

    if (!page.plugins.empty())
    {
        out += "% --- plugin elements (placeholders) ---\n";
        for (const placed_plugin &p : page.plugins)
        {
            out += "q\n";
            emit_plugin_placeholder(p, out);
            out += "Q\n";
        }
    }

    contents_.push_back(std::move(out));
}

namespace {

/// Escape a URI for a PDF literal string: backslash and parentheses are
/// the only specials.
string pdf_escape_uri(const string &uri)
{
    string out;
    out.reserve(uri.size() + 4);
    for (char c : uri)
    {
        if (c == '\\' || c == '(' || c == ')')
            out += '\\';
        out += c;
    }
    return out;
}

} // namespace

// ── Public thin wrapper (the header API is unchanged) ─────────────

string render_pdf(const layout_result &result, const string &cjk_font_path,
                  bool pdfa)
{
    return pdf_document(result, cjk_font_path, pdfa).build();
}

// ── pdf_document lifecycle ────────────────────────────────────────

/// Template Method: collect the resources, generate the per-page content
/// streams, then emit the objects and the xref/trailer.
void pdf_document::do_build()
{
    collect_opacities();
    load_images();
    load_cjk_font();
    load_pdfa_substitutes();
    generate_page_contents();
    emit_document();
}

/// Collect the distinct translucency values used anywhere in the report.
void pdf_document::collect_opacities()
{
    for (const rendered_page &page : result_.pages)
    {
        for (const placed_shape &s : page.shapes)
        {
            if (s.opacity >= 0 && s.opacity < 100)
                opacities_.insert(s.opacity);
        }
        for (const placed_text &t : page.texts)
        {
            if (t.style.opacity >= 0 && t.style.opacity < 100)
                opacities_.insert(t.style.opacity);
        }
        for (const placed_image &im : page.images)
        {
            if (im.style.opacity >= 0 && im.style.opacity < 100)
                opacities_.insert(im.style.opacity);
        }
    }
}

/// Load every distinct image source once (deduplicated by source string,
/// so a repeated logo embeds a single XObject). Sources that cannot be
/// loaded are skipped with a warning; their placed images are dropped.
void pdf_document::load_images()
{
    for (const rendered_page &page : result_.pages)
    {
        for (const placed_image &im : page.images)
        {
            if (im.source.empty() || img_names_.count(im.source) != 0)
                continue;
            image_xobject xobj;
            string error;
            if (!load_image_xobject(im.source, xobj, error))
            {
                std::fprintf(stderr, "scheda: PDF image skipped: %s\n",
                             error.c_str());
                continue;
            }
            img_names_[im.source] = static_cast<int>(img_sources_.size()) + 1;
            img_sources_.push_back(im.source);
            img_xobjs_.push_back(std::move(xobj));
        }
    }

    // 1-based ordering of each opacity, shared by content and resources.
    {
        int n = 1;
        for (int op : opacities_)
            gs_order_[op] = n++;
    }
}

/// Detect and load the embedded CJK font once, and record the glyphs
/// actually used so the /W and /ToUnicode tables stay minimal.
void pdf_document::load_cjk_font()
{
    for (const rendered_page &page : result_.pages)
    {
        for (const placed_text &t : page.texts)
        {
            if (text_needs_cjk(plain_text(t)))
            {
                used_cjk_ = true;
                break;
            }
        }
        if (used_cjk_)
            break;
    }

    if (used_cjk_)
    {
        cjk_ok_ = !cjk_font_path_.empty() && cjk_.load(cjk_font_path_);
        if (!cjk_ok_)
        {
            // No (or unreadable) explicit path: probe well-known system
            // locations, mirroring the PNG backend's resolve_font list.
            // Without an embedded face the CJK text collapses to '?'
            // placeholders, so this keeps the PDF readable on hosts that
            // never configured a font path.
            static const char *const k_fallbacks[] = {
                "C:\\Windows\\Fonts\\msyh.ttc",   // Windows: MS YaHei
                "C:\\Windows\\Fonts\\simsun.ttc", // Windows: SimSun
                "/System/Library/Fonts/PingFang.ttc", // macOS
                "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
                "/usr/share/fonts/truetype/droid/DroidSansFallback.ttf",
                "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
                "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
            };
            for (const char *cand : k_fallbacks)
            {
                if (cjk_.load(cand))
                {
                    cjk_ok_ = true;
                    break;
                }
            }
        }
        if (cjk_ok_)
        {
            for (const rendered_page &page : result_.pages)
            {
                for (const placed_text &t : page.texts)
                {
                    if (!text_needs_cjk(plain_text(t)))
                        continue;
#ifdef SCHEDA_WITH_HARFBUZZ
                    // Shaped runs carry glyph ids and the source code
                    // point behind each glyph (ligatures map to their
                    // first character), matching what emit_text draws.
                    const std::vector<text_run> runs =
                        split_runs(t, &cjk_, plain_text(t));
                    for (const text_run &run : runs)
                    {
                        if (!run.cjk)
                            continue;
                        for (std::size_t i = 0; i < run.gids.size(); ++i)
                        {
                            const unsigned gid = run.gids[i];
                            if (gid == 0u)
                                continue;
                            cjk_gids_.insert(gid);
                            if (cjk_gid_to_cp_.find(gid) ==
                                cjk_gid_to_cp_.end())
                                cjk_gid_to_cp_[gid] = run.gid_cps[i];
                        }
                    }
#else
                    for (unsigned cp : decode_utf8(plain_text(t)))
                    {
                        if (cp < 0x80u)
                            continue;
                        const unsigned gid = cjk_.glyph_for(cp);
                        if (gid == 0u)
                            continue;
                        cjk_gids_.insert(gid);
                        if (cjk_gid_to_cp_.find(gid) == cjk_gid_to_cp_.end())
                            cjk_gid_to_cp_[gid] = cp;
                    }
#endif
                }
            }
        }
    }
    cjk_ptr_ = cjk_ok_ ? &cjk_ : nullptr;
}

/// PDF/A: load the embedded substitutes for the four standard-14
/// Helvetica faces (clause 6.2.11.4 forbids referencing them without
/// an embedded font program). A face whose substitute cannot be found
/// falls back to the bare Base14 entry.
void pdf_document::load_pdfa_substitutes()
{
    if (!pdfa_)
        return;
    for (int i = 0; i < 4; ++i)
    {
        const string path = pdfa_substitute_font(i);
        if (!path.empty())
            base_ok_[i] = base_ttf_[i].load(path);
    }
}

/// Generate every page's content stream first (the emit primitives
/// append to page_out_, which moves into contents_ per page).
void pdf_document::generate_page_contents()
{
    contents_.reserve(result_.pages.size());
    used_imgs_.assign(result_.pages.size(), {});
    for (std::size_t i = 0; i < result_.pages.size(); ++i)
        generate_page_content(result_.pages[i], static_cast<int>(i));
}

/// Record a plain object's file offset and emit `num 0 obj ... endobj`.
void pdf_document::write_obj(int num, const string &body)
{
    offsets_[static_cast<std::size_t>(num)] = out_.size();
    out_ += std::to_string(num);
    out_ += " 0 obj\n";
    out_ += body;
    out_ += "endobj\n";
}

/// Record a stream object's file offset and emit it with its raw bytes.
void pdf_document::write_stream_obj(int num, const string &head,
                                    const std::vector<unsigned char> &data)
{
    offsets_[static_cast<std::size_t>(num)] = out_.size();
    out_ += std::to_string(num);
    out_ += " 0 obj\n";
    out_ += head;
    out_ += "stream\n";
    out_.append(reinterpret_cast<const char *>(data.data()), data.size());
    out_ += "\nendstream\n";
    out_ += "endobj\n";
}

/// Emit the PDF header, every object and the xref/trailer.
void pdf_document::emit_document()
{
    emit_objects();
    emit_xref();
}

/// Emit every object in classic order (Catalog, Pages, fonts, ExtGStates,
/// CJK font block, image XObjects, Page + Contents pairs, PDF/A extras).
void pdf_document::emit_objects()
{
    // PDF/A-2b colour check: every content colour must be a device
    // colour space. The backend only ever emits DeviceRGB (rg/RG) and
    // DeviceGray (image XObjects with 1 sample), and A-2b accepts both
    // against the embedded sRGB OutputIntent, so no rework is needed -
    // the check is documented here and locked by the test suite
    // (test_pdf_a asserts the content stream operators).
    // Object numbering.
    const int catalog_obj = 1;
    const int pages_obj = 2;
    const int f1_obj = 3;
    const int f2_obj = 4;
    const int f3_obj = 5;
    const int f4_obj = 6;

    std::map<int, int> gs_obj; // opacity -> object number
    int next_obj = 7;
    for (int op : opacities_)
        gs_obj[op] = next_obj++;

    // PDF/A base-font descriptor + /FontFile2 stream pairs, one per
    // Helvetica face (numbered before the CJK block).
    int base_desc_obj[4] = {0, 0, 0, 0};
    int base_file_obj[4] = {0, 0, 0, 0};
    if (pdfa_)
    {
        for (int i = 0; i < 4; ++i)
        {
            base_desc_obj[i] = next_obj++;
            base_file_obj[i] = next_obj++;
        }
    }

    int f5_obj = 0;       // Type0 (Identity-H)
    int cjk_cid_obj = 0;  // CIDFontType2
    int cjk_desc_obj = 0; // FontDescriptor
    int cjk_file_obj = 0; // /FontFile2 stream
    int cjk_toc_obj = 0;  // /ToUnicode stream
    if (cjk_ok_)
    {
        f5_obj = next_obj++;
        cjk_cid_obj = next_obj++;
        cjk_desc_obj = next_obj++;
        cjk_file_obj = next_obj++;
        cjk_toc_obj = next_obj++;
    }

    std::vector<int> img_obj(img_xobjs_.size(), 0);
    for (std::size_t i = 0; i < img_xobjs_.size(); ++i)
        img_obj[i] = next_obj++;

    std::vector<int> page_obj(result_.pages.size(), 0);
    std::vector<int> content_obj(result_.pages.size(), 0);
    for (std::size_t i = 0; i < result_.pages.size(); ++i)
    {
        page_obj[i] = next_obj++;
        content_obj[i] = next_obj++;
    }

    // PDF/A extras: the XMP metadata stream and the sRGB ICC profile for
    // the OutputIntent. Numbered after the page objects; the Catalog
    // references them forward, which classic xref readers accept.
    int metadata_obj = 0; // XMP stream
    int icc_obj = 0;      // sRGB profile stream
    if (pdfa_)
    {
        metadata_obj = next_obj++;
        icc_obj = next_obj++;
    }

    object_count_ = next_obj;
    offsets_.assign(static_cast<std::size_t>(object_count_), 0);

    // Header 1.5: image XObjects embed PNG IDAT deflate streams with
    // /DecodeParms /Predictor 15, which PDF 1.5 introduced. Declaring
    // 1.4 while using it makes strict readers reject the images. The
    // rest of the file (classic xref table, no object streams) is
    // legal in 1.5.
    out_ += "%PDF-1.5\n";
    out_ += "%\xE2\xE3\xCF\xD3\n";

    if (!pdfa_)
    {
        write_obj(catalog_obj, "<< /Type /Catalog /Pages 2 0 R >>\n");
    }
    else
    {
        // PDF/A-2b identification: XMP metadata, sRGB OutputIntent and
        // an explicit "not tagged" MarkInfo (b-level needs no structure
        // tree; claiming /Marked true without one would fail veraPDF).
        string body = "<< /Type /Catalog /Pages 2 0 R /Metadata ";
        body += std::to_string(metadata_obj);
        body += " 0 R /OutputIntents [ << /Type /OutputIntent /S /GTS_PDFA1";
        body += " /OutputConditionIdentifier (sRGB IEC61966-2.1)";
        body += " /Info (sRGB IEC61966-2.1) /DestOutputProfile ";
        body += std::to_string(icc_obj);
        body += " 0 R >> ] /MarkInfo << /Marked false >> >>\n";
        write_obj(catalog_obj, body);
    }

    // Pages node.
    {
        string body = "<< /Type /Pages /Kids [";
        for (std::size_t i = 0; i < result_.pages.size(); ++i)
        {
            body += ' ';
            body += std::to_string(page_obj[i]);
            body += " 0 R";
        }
        body += " ] /Count ";
        body += std::to_string(result_.pages.size());
        body += " >>\n";
        write_obj(pages_obj, body);
    }

    const char *const base_fonts[4] = {
        "/Helvetica", "/Helvetica-Bold", "/Helvetica-Oblique",
        "/Helvetica-BoldOblique"};
    for (int i = 0; i < 4; ++i)
    {
        if (pdfa_ && base_ok_[i])
        {
            // Embedded TrueType substitute (PDF/A-2b clause 6.2.11.4):
            // full font program + descriptor, WinAnsi-encoded like the
            // standard-14 face it replaces, so content streams stay
            // byte-compatible with the non-archive output.
            const ttf_font &f = base_ttf_[i];
            const double s = 1000.0 / static_cast<double>(f.units_per_em);
            const bool italic = (i == 2 || i == 3);
            const bool bold = (i == 1 || i == 3);

            string desc = "<< /Type /FontDescriptor /FontName /";
            desc += font_base_name(f.face);
            desc += " /Flags ";
            desc += std::to_string(italic ? 96 : 32);
            desc += " /FontBBox [";
            desc += format(f.x_min * s);
            desc += ' ';
            desc += format(f.y_min * s);
            desc += ' ';
            desc += format(f.x_max * s);
            desc += ' ';
            desc += format(f.y_max * s);
            desc += "] /ItalicAngle ";
            desc += format(italic ? -12.0 : 0.0);
            desc += " /Ascent ";
            desc += format(f.ascent * s);
            desc += " /Descent ";
            desc += format(f.descent * s);
            desc += " /CapHeight ";
            desc += format(f.ascent * s);
            desc += " /StemV ";
            desc += format(bold ? 120.0 : 50.0);
            desc += " /FontFile2 ";
            desc += std::to_string(base_file_obj[i]);
            desc += " 0 R >>\n";
            write_obj(base_desc_obj[i], desc);

            string head = "<< /Length ";
            head += std::to_string(f.data.size());
            head += " >>\n";
            write_stream_obj(base_file_obj[i], head, f.data);

            string body = "<< /Type /Font /Subtype /TrueType /BaseFont /";
            body += font_base_name(f.face);
            body += " /FirstChar 32 /LastChar 255 /Widths ";
            body += widths_winansi(f);
            body += " /FontDescriptor ";
            body += std::to_string(base_desc_obj[i]);
            body += " 0 R /Encoding /WinAnsiEncoding >>\n";
            write_obj(3 + i, body);
        }
        else
        {
            string body = "<< /Type /Font /Subtype /Type1 /BaseFont ";
            body += base_fonts[i];
            body += " /Encoding /WinAnsiEncoding >>\n";
            write_obj(3 + i, body);
        }
    }

    // ExtGState objects for translucency.
    for (int op : opacities_)
    {
        string body = "<< /Type /ExtGState /ca ";
        body += format(op / 100.0);
        body += " /CA ";
        body += format(op / 100.0);
        body += " >>\n";
        write_obj(gs_obj[op], body);
    }

    // Embedded CJK font: Type0 + CIDFontType2 + descriptor + the raw
    // TrueType program, plus a ToUnicode CMap for text extraction.
    if (cjk_ok_)
    {
        emit_cjk_objects(cjk_, cjk_gids_, cjk_gid_to_cp_, f5_obj,
                         cjk_cid_obj, cjk_desc_obj, cjk_file_obj,
                         cjk_toc_obj, out_, offsets_);
    }

    // Image XObjects. JPEG keeps its own encoding (/DCTDecode); PNG rides
    // through /FlateDecode with /Predictor 15, the PDF spelling of the PNG
    // scanline filters, so the IDAT deflate stream is embedded unchanged.
    for (std::size_t i = 0; i < img_xobjs_.size(); ++i)
    {
        const image_xobject &x = img_xobjs_[i];
        string head = "<< /Type /XObject /Subtype /Image /Width ";
        head += std::to_string(x.width);
        head += " /Height ";
        head += std::to_string(x.height);
        head += " /ColorSpace ";
        head += x.colors == 1 ? "/DeviceGray" : "/DeviceRGB";
        head += " /BitsPerComponent 8";
        if (x.jpeg)
        {
            head += " /Filter /DCTDecode";
        }
        else
        {
            head += " /Filter /FlateDecode /DecodeParms << /Predictor 15"
                    " /Colors ";
            head += std::to_string(x.colors);
            head += " /BitsPerComponent 8 /Columns ";
            head += std::to_string(x.width);
            head += " >>";
        }
        head += " /Length ";
        head += std::to_string(x.data.size());
        head += " >>\n";
        write_stream_obj(img_obj[i], head, x.data);
    }

    // One Page + Contents object per rendered page.
    for (std::size_t i = 0; i < result_.pages.size(); ++i)
    {
        const rendered_page &page = result_.pages[i];

        string resources = "<< /Font << /F1 ";
        resources += std::to_string(f1_obj);
        resources += " 0 R /F2 ";
        resources += std::to_string(f2_obj);
        resources += " 0 R /F3 ";
        resources += std::to_string(f3_obj);
        resources += " 0 R /F4 ";
        resources += std::to_string(f4_obj);
        resources += " 0 R";
        if (cjk_ok_)
        {
            resources += " /F5 ";
            resources += std::to_string(f5_obj);
            resources += " 0 R";
        }
        resources += " >>";
        if (!opacities_.empty())
        {
            resources += " /ExtGState <<";
            for (const auto &kv : gs_order_)
            {
                resources += " /GS";
                resources += std::to_string(kv.second);
                resources += ' ';
                resources += std::to_string(gs_obj[kv.first]);
                resources += " 0 R";
            }
            resources += " >>";
        }
        if (!used_imgs_[i].empty())
        {
            resources += " /XObject <<";
            for (int no : used_imgs_[i])
            {
                resources += " /Im";
                resources += std::to_string(no);
                resources += ' ';
                resources += std::to_string(
                    img_obj[static_cast<std::size_t>(no - 1)]);
                resources += " 0 R";
            }
            resources += " >>";
        }
        resources += " >>";

        string body = "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ";
        body += format(page.page_size.w);
        body += ' ';
        body += format(page.page_size.h);
        body += "] /Resources ";
        body += resources;
        body += " /Contents ";
        body += std::to_string(content_obj[i]);
        body += " 0 R";

        // Hyperlink annotations: text/image links become /Link
        // annotations spanning the item box (PDF coordinates put the
        // origin bottom-left, hence the y flip). PDF/A-2b permits URI
        // link annotations.
        std::vector<std::pair<rect, string>> page_links;
        for (const placed_text &t : page.texts)
        {
            if (!t.link.empty())
                page_links.push_back({t.box, t.link});
        }
        for (const placed_image &im : page.images)
        {
            if (!im.link.empty())
                page_links.push_back({im.box, im.link});
        }
        if (!page_links.empty())
        {
            body += " /Annots [";
            for (const auto &lk : page_links)
            {
                body += " << /Type /Annot /Subtype /Link /Border [0 0 0]"
                        " /Rect [";
                body += format(lk.first.x);
                body += ' ';
                body += format(page.page_size.h - lk.first.bottom());
                body += ' ';
                body += format(lk.first.right());
                body += ' ';
                body += format(page.page_size.h - lk.first.y);
                body += "] /A << /S /URI /URI (";
                body += pdf_escape_uri(lk.second);
                body += ") >> >>";
            }
            body += " ]";
        }
        body += " >>\n";
        write_obj(page_obj[i], body);

        string stream = "<< /Length ";
        stream += std::to_string(contents_[i].size());
        stream += " >>\nstream\n";
        stream += contents_[i];
        // The trailing LF is the EOL marker before `endstream` (ISO 32000-1
        // 7.3.8.1): /Length counts the bytes before it, which is exactly
        // contents.size(). Without it the last byte of the content would
        // be read as the EOL and /Length would be off by one (veraPDF
        // clause 6.1.7.1 rejects that).
        stream += "\nendstream\n";
        write_obj(content_obj[i], stream);
    }

    // PDF/A metadata: the XMP stream carrying the pdfaid identification
    // and the sRGB ICC profile backing the OutputIntent.
    if (pdfa_)
    {
        static const char k_xmp[] =
            "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
            "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
            " <rdf:RDF "
            "xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
            "  <rdf:Description rdf:about=\"\"\n"
            "   xmlns:pdfaid=\"http://www.aiim.org/pdfa/ns/id/\">\n"
            "   <pdfaid:part>2</pdfaid:part>\n"
            "   <pdfaid:conformance>B</pdfaid:conformance>\n"
            "  </rdf:Description>\n"
            " </rdf:RDF>\n"
            "</x:xmpmeta>\n"
            "<?xpacket end=\"w\"?>\n";
        const std::string xmp(k_xmp);
        string head = "<< /Type /Metadata /Subtype /XML /Length ";
        head += std::to_string(xmp.size());
        head += " >>\n";
        write_stream_obj(metadata_obj, head,
                         std::vector<unsigned char>(xmp.begin(), xmp.end()));

        head = "<< /N 3 /Alternate /DeviceRGB /Length ";
        head += std::to_string(pdf::k_srgb_profile_len);
        head += " >>\n";
        write_stream_obj(icc_obj, head,
                         std::vector<unsigned char>(
                             pdf::k_srgb_profile,
                             pdf::k_srgb_profile + pdf::k_srgb_profile_len));
    }
}

/// Classic xref table + trailer with the content-MD5 file identifier.
void pdf_document::emit_xref()
{
    const std::size_t xref_pos = out_.size();
    out_ += "xref\n";
    out_ += "0 ";
    out_ += std::to_string(object_count_);
    out_ += "\n";
    out_ += "0000000000 65535 f \n";
    for (int i = 1; i < object_count_; ++i)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%010zu 00000 n \n",
                      offsets_[static_cast<std::size_t>(i)]);
        out_ += buf;
    }
    out_ += "trailer\n";
    out_ += "<< /Size ";
    out_ += std::to_string(object_count_);
    // The Catalog is always object 1 (see emit_objects' numbering).
    out_ += " /Root 1 0 R";
    // File identifiers (ISO 32000-1 14.4): PDF/A-2b clause 6.1.3 requires
    // a non-empty /ID. The classic choice is the MD5 of the content; both
    // entries carry the same digest (a new digest per incremental save is
    // irrelevant here — scheda never rewrites a file in place).
    {
        const string digest = md5_hex(
            reinterpret_cast<const unsigned char *>(out_.data()), out_.size());
        out_ += " /ID [<";
        out_ += digest;
        out_ += "> <";
        out_ += digest;
        out_ += ">]";
    }
    out_ += " >>\n";
    out_ += "startxref\n";
    out_ += std::to_string(xref_pos);
    out_ += "\n%%EOF\n";
}

} // namespace scheda
