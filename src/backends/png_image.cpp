//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        png_image.cpp
/// \brief       PNG pixel decoding for the built-in PNG raster backend.
///
///              Unlike the PDF backend, which passes PNG streams through
///              as XObjects, the raster backend needs actual pixels to
///              blend. This file decodes the sources carried by
///              placed_image (file paths or data URIs) into a top-down
///              RGBA buffer:
///                - the chunk walk collects IHDR / PLTE / tRNS / IDAT;
///                - the concatenated IDAT stream inflates through zlib;
///                - the scanline filters (None/Sub/Up/Average/Paeth) are
///                  undone with the PNG spec predictors;
///                - the pixels expand to RGBA: 8-bit gray, RGB, palette
///                  (+tRNS alpha), gray+alpha and RGBA, non-interlaced.
///              Adam7 and 16-bit variants are rejected — the same
///              acceptance boundary as the PDF backend. JPEG is not
///              supported here (no decoder dependency in the engine).
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | Base64 decode folded into common
///                           (util/base64.hpp, shared with the PDF
///                           backend and the designer)
/// 2026-12-18 | 0.1.2 | fylu | Image file read folded into common
///                           (plat/plat_util.hpp)
//********************************************************************
#include "backends/png_internal.hpp"

#include "plat/plat_util.hpp"
#include "util/base64.hpp"

#include <zlib.h>

#include <cstdlib>
#include <cstring>

namespace scheda {
namespace png_detail {

namespace {

unsigned be32(const unsigned char *p)
{
    return (static_cast<unsigned>(p[0]) << 24) |
           (static_cast<unsigned>(p[1]) << 16) |
           (static_cast<unsigned>(p[2]) << 8) | static_cast<unsigned>(p[3]);
}

unsigned be16(const unsigned char *p)
{
    return (static_cast<unsigned>(p[0]) << 8) | static_cast<unsigned>(p[1]);
}

/// Read the source into raw bytes: a `data:` URI payload (base64) or a
/// file path. \return false on I/O errors (`error` filled).
bool read_source(const string &source, std::vector<unsigned char> &raw,
                 string &error)
{
    if (source.compare(0, 5, "data:") == 0)
    {
        const std::size_t comma = source.find(',');
        if (comma == string::npos || comma + 1 > source.size())
        {
            error = "malformed data URI (no comma)";
            return false;
        }
        const string payload = source.substr(comma + 1);
        if (!scheda::util::base64_decode(payload, raw))
        {
            error = "invalid base64 payload in data URI";
            return false;
        }
        return true;
    }
    if (!scheda::plat::read_file(source, raw))
    {
        error = "cannot open image " + source;
        return false;
    }
    if (raw.empty())
    {
        error = "empty image file " + source;
        return false;
    }
    return true;
}

/// Inflate `idat` into `out`, which must be exactly the expected size.
/// \return false when the stream does not end cleanly at that size.
bool inflate_z(const std::vector<unsigned char> &idat,
               std::vector<unsigned char> &out, string &error)
{
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    if (inflateInit(&zs) != Z_OK)
    {
        error = "zlib inflateInit failed";
        return false;
    }
    zs.next_in = const_cast<Bytef *>(idat.data());
    zs.avail_in = static_cast<uInt>(idat.size());
    zs.next_out = out.data();
    zs.avail_out = static_cast<uInt>(out.size());
    const int rc = inflate(&zs, Z_FINISH);
    const bool ok = rc == Z_STREAM_END && zs.avail_in == 0 &&
                    zs.avail_out == 0;
    inflateEnd(&zs);
    if (!ok)
    {
        error = rc == Z_STREAM_END ? "PNG pixel data size mismatch"
                                   : "corrupt PNG deflate stream";
        return false;
    }
    return true;
}

/// Undo one row's scanline filter in place. `row` holds the raw filtered
/// bytes (filter byte already consumed), `prev` the unfiltered row above
/// (all-zero for the first row), `bpp` the bytes per pixel.
void unfilter_row(unsigned char *row, const unsigned char *prev, int len,
                  int bpp, int filter)
{
    switch (filter)
    {
    case 0: // None
        return;
    case 1: // Sub
        for (int i = 0; i < len; ++i)
            row[i] = static_cast<unsigned char>(
                row[i] + (i >= bpp ? row[i - bpp] : 0));
        return;
    case 2: // Up
        for (int i = 0; i < len; ++i)
            row[i] = static_cast<unsigned char>(row[i] + prev[i]);
        return;
    case 3: // Average
        for (int i = 0; i < len; ++i)
        {
            const int left = i >= bpp ? row[i - bpp] : 0;
            row[i] = static_cast<unsigned char>(row[i] + (left + prev[i]) / 2);
        }
        return;
    case 4: // Paeth
        for (int i = 0; i < len; ++i)
        {
            const int a = i >= bpp ? row[i - bpp] : 0;
            const int b = prev[i];
            const int c = i >= bpp ? prev[i - bpp] : 0;
            const int p = a + b - c;
            const int pa = std::abs(p - a);
            const int pb = std::abs(p - b);
            const int pc = std::abs(p - c);
            const int pr = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
            row[i] = static_cast<unsigned char>(row[i] + pr);
        }
        return;
    default:
        return; // invalid filter byte: leave the row as-is
    }
}

} // namespace

bool load_png_pixels(const string &source, decoded_png &out, string &error)
{
    out = decoded_png();

    std::vector<unsigned char> raw;
    if (!read_source(source, raw, error))
        return false;

    static const unsigned char k_signature[8] = {0x89, 0x50, 0x4E, 0x47,
                                                 0x0D, 0x0A, 0x1A, 0x0A};
    if (raw.size() < 8 + 25 || std::memcmp(raw.data(), k_signature, 8) != 0)
    {
        error = "not a PNG image (the built-in raster backend decodes "
                "PNG only)";
        return false;
    }

    int bit_depth = 0;
    int color_type = 0;
    int interlace = 0;
    std::vector<unsigned char> plte;
    std::vector<unsigned char> trns;
    std::vector<unsigned char> idat;
    idat.reserve(raw.size());

    std::size_t pos = 8;
    while (pos + 12 <= raw.size())
    {
        const unsigned length = be32(&raw[pos]);
        const std::size_t chunk = pos + 4;
        const std::size_t data_start = chunk + 4;
        if (data_start + length + 4 > raw.size())
        {
            error = "truncated PNG chunk";
            return false;
        }
        const string type(reinterpret_cast<const char *>(&raw[chunk]), 4);
        if (type == "IHDR")
        {
            if (length < 13)
            {
                error = "truncated PNG IHDR";
                return false;
            }
            out.w = static_cast<int>(be32(&raw[data_start]));
            out.h = static_cast<int>(be32(&raw[data_start + 4]));
            bit_depth = raw[data_start + 8];
            color_type = raw[data_start + 9];
            interlace = raw[data_start + 12];
        }
        else if (type == "PLTE")
        {
            plte.assign(raw.begin() + data_start,
                        raw.begin() + data_start + length);
        }
        else if (type == "tRNS")
        {
            trns.assign(raw.begin() + data_start,
                        raw.begin() + data_start + length);
        }
        else if (type == "IDAT")
        {
            idat.insert(idat.end(), raw.begin() + data_start,
                        raw.begin() + data_start + length);
        }
        else if (type == "IEND")
        {
            break;
        }
        pos = data_start + length + 4; // skip payload + CRC
    }

    if (out.w <= 0 || out.h <= 0 || bit_depth == 0)
    {
        error = "PNG has no usable IHDR";
        return false;
    }
    if (bit_depth != 8 || interlace != 0)
    {
        error = "unsupported PNG (need 8-bit, non-interlaced)";
        return false;
    }
    int channels = 0;
    switch (color_type)
    {
    case 0: channels = 1; break; // gray
    case 2: channels = 3; break; // RGB
    case 3: channels = 1; break; // palette
    case 4: channels = 2; break; // gray + alpha
    case 6: channels = 4; break; // RGBA
    default:
        error = "unsupported PNG colour type";
        return false;
    }
    if (color_type == 3 && plte.empty())
    {
        error = "palette PNG without PLTE";
        return false;
    }
    if (idat.empty())
    {
        error = "PNG has no pixel data";
        return false;
    }

    // Inflate into the exact size the filters expand to: every scanline
    // carries one filter byte followed by w*channels payload bytes.
    const std::size_t row_bytes = static_cast<std::size_t>(out.w) *
                                  static_cast<std::size_t>(channels);
    const std::size_t total =
        (row_bytes + 1) * static_cast<std::size_t>(out.h);
    std::vector<unsigned char> packed(total);
    if (!inflate_z(idat, packed, error))
        return false;

    // Undo the scanline filters in place (top-down rows).
    std::vector<unsigned char> zeros(row_bytes, 0);
    for (int y = 0; y < out.h; ++y)
    {
        unsigned char *row =
            &packed[(row_bytes + 1) * static_cast<std::size_t>(y)];
        const unsigned char *prev =
            y > 0
                ? &packed[(row_bytes + 1) * static_cast<std::size_t>(y - 1)] +
                      1
                : zeros.data();
        unfilter_row(row + 1, prev, static_cast<int>(row_bytes), channels,
                     row[0]);
    }

    // Expand to RGBA (top-down, one row at a time).
    out.rgba.assign(static_cast<std::size_t>(out.w) * out.h * 4, 255);
    for (int y = 0; y < out.h; ++y)
    {
        const unsigned char *src =
            &packed[(row_bytes + 1) * static_cast<std::size_t>(y)] + 1;
        unsigned char *dst =
            &out.rgba[static_cast<std::size_t>(y) * out.w * 4];
        switch (color_type)
        {
        case 0: // gray (+ optional tRNS gray value)
        {
            const int trns_gray =
                trns.size() >= 2 ? static_cast<int>(be16(&trns[0])) : -1;
            for (int x = 0; x < out.w; ++x, src += 1, dst += 4)
            {
                dst[0] = dst[1] = dst[2] = src[0];
                dst[3] = src[0] == trns_gray ? 0 : 255;
            }
            break;
        }
        case 2: // RGB (+ optional tRNS colour)
        {
            const bool have_trns = trns.size() >= 6;
            const int tr = have_trns ? static_cast<int>(be16(&trns[0])) : -1;
            const int tg = have_trns ? static_cast<int>(be16(&trns[2])) : -1;
            const int tb = have_trns ? static_cast<int>(be16(&trns[4])) : -1;
            for (int x = 0; x < out.w; ++x, src += 3, dst += 4)
            {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] =
                    src[0] == tr && src[1] == tg && src[2] == tb ? 0 : 255;
            }
            break;
        }
        case 3: // palette index (+ optional tRNS alpha table)
            for (int x = 0; x < out.w; ++x, src += 1, dst += 4)
            {
                const std::size_t i = src[0];
                if (i * 3 + 2 < plte.size())
                {
                    dst[0] = plte[i * 3];
                    dst[1] = plte[i * 3 + 1];
                    dst[2] = plte[i * 3 + 2];
                }
                dst[3] = i < trns.size() ? trns[i] : 255;
            }
            break;
        case 4: // gray + alpha
            for (int x = 0; x < out.w; ++x, src += 2, dst += 4)
            {
                dst[0] = dst[1] = dst[2] = src[0];
                dst[3] = src[1];
            }
            break;
        case 6: // RGBA
            for (int x = 0; x < out.w; ++x, src += 4, dst += 4)
            {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = src[3];
            }
            break;
        }
    }
    return true;
}

} // namespace png_detail
} // namespace scheda
