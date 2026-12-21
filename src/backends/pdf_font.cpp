//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pdf_font.cpp
/// \brief       PDF backend: embedded CJK font objects.
///
///              Split from pdf_backend.cpp (batch 3): the FreeType-backed
///              CJK font loader (`ttf_font`, defined in pdf_internal.hpp)
///              and the emitter for the embedded font object cluster —
///              FontDescriptor, CIDFontType2, Type0/Identity-H, the raw
///              /FontFile2 TrueType stream and the ToUnicode CMap that
///              keeps the text copy-pasteable.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "backends/pdf_internal.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace scheda {
namespace pdf_detail {

void emit_cjk_objects(const ttf_font &cjk, const std::set<unsigned> &gids,
                      const std::map<unsigned, unsigned> &gid_to_cp,
                      int f5_obj, int cjk_cid_obj, int cjk_desc_obj,
                      int cjk_file_obj, int cjk_toc_obj, string &out,
                      std::vector<std::size_t> &offsets)
{
    auto write_obj = [&](int num, const string &body) {
        offsets[static_cast<std::size_t>(num)] = out.size();
        out += std::to_string(num);
        out += " 0 obj\n";
        out += body;
        out += "endobj\n";
    };

    const int upm = cjk.units_per_em > 0 ? cjk.units_per_em : 1000;

    string w_array = "/W [";
    for (unsigned gid : gids)
    {
        w_array += ' ';
        w_array += std::to_string(gid);
        w_array += " [";
        w_array +=
            std::to_string(std::lround(cjk.advance_em(gid) * 1000.0));
        w_array += ']';
    }
    w_array += " ]";

    string toc;
    toc += "/CIDInit /ProcSet findresource begin\n";
    toc += "12 dict begin\n";
    toc += "begincmap\n";
    toc += "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) "
           "/Supplement 0 >> def\n";
    toc += "/CMapName /Adobe-Identity-UCS def\n";
    toc += "/CMapType 2 def\n";
    toc += "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
    toc += std::to_string(gid_to_cp.size());
    toc += " beginbfchar\n";
    for (const auto &kv : gid_to_cp)
    {
        char g[8];
        char u[8];
        std::snprintf(g, sizeof(g), "%04X", kv.first & 0xFFFFu);
        std::snprintf(u, sizeof(u), "%04X", kv.second & 0xFFFFu);
        toc += '<';
        toc += g;
        toc += "> <";
        toc += u;
        toc += ">\n";
    }
    toc += "endbfchar\nendcmap\n";
    toc += "CMapName currentdict /CMap defineresource pop\n";
    toc += "end\nend\n";

    string desc = "<< /Type /FontDescriptor /FontName /DroidSansFallback "
                  "/Flags 32 /FontBBox [";
    desc += std::to_string(std::lround(cjk.x_min * 1000.0 / upm));
    desc += ' ';
    desc += std::to_string(std::lround(cjk.y_min * 1000.0 / upm));
    desc += ' ';
    desc += std::to_string(std::lround(cjk.x_max * 1000.0 / upm));
    desc += ' ';
    desc += std::to_string(std::lround(cjk.y_max * 1000.0 / upm));
    desc += "] /ItalicAngle 0 /Ascent ";
    desc += std::to_string(std::lround(cjk.ascent * 1000.0 / upm));
    desc += " /Descent ";
    desc += std::to_string(std::lround(cjk.descent * 1000.0 / upm));
    desc += " /CapHeight ";
    desc += std::to_string(std::lround(cjk.ascent * 1000.0 / upm));
    desc += " /StemV 80 /FontFile2 ";
    desc += std::to_string(cjk_file_obj);
    desc += " 0 R >>\n";
    write_obj(cjk_desc_obj, desc);

    string cid = "<< /Type /Font /Subtype /CIDFontType2 /BaseFont "
                 "/DroidSansFallback /CIDSystemInfo << /Registry (Adobe) "
                 "/Ordering (Identity) /Supplement 0 >> /FontDescriptor ";
    cid += std::to_string(cjk_desc_obj);
    cid += " 0 R /DW 1000 ";
    cid += w_array;
    cid += " >>\n";
    write_obj(cjk_cid_obj, cid);

    string f5 = "<< /Type /Font /Subtype /Type0 /BaseFont /DroidSansFallback "
                "/Encoding /Identity-H /DescendantFonts [";
    f5 += std::to_string(cjk_cid_obj);
    f5 += " 0 R] /ToUnicode ";
    f5 += std::to_string(cjk_toc_obj);
    f5 += " 0 R >>\n";
    write_obj(f5_obj, f5);

    string ff2 = "<< /Length ";
    ff2 += std::to_string(cjk.data.size());
    ff2 += " /Length1 ";
    ff2 += std::to_string(cjk.data.size());
    ff2 += " >>\nstream\n";
    ff2.append(reinterpret_cast<const char *>(cjk.data.data()),
               cjk.data.size());
    ff2 += "endstream\n";
    write_obj(cjk_file_obj, ff2);

    string toc_stream = "<< /Length ";
    toc_stream += std::to_string(toc.size());
    toc_stream += " >>\nstream\n";
    toc_stream += toc;
    toc_stream += "endstream\n";
    write_obj(cjk_toc_obj, toc_stream);
}

} // namespace pdf_detail
} // namespace scheda
