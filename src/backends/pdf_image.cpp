//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pdf_image.cpp
/// \brief       Raster image embedding for the PDF backend (P7b).
///
///              placed_image sources (file paths or data URIs) are loaded
///              and prepared as PDF image XObjects:
///                - JPEG: passthrough (/Filter /DCTDecode), the whole file
///                  becomes the stream after the SOF dimensions are read;
///                - PNG:  passthrough of the IDAT deflate stream
///                  (/Filter /FlateDecode + /DecodeParms /Predictor 15),
///                  which the PDF spec defines for exactly the PNG scanline
///                  filters. Supported: 8-bit gray (type 0) and 8-bit RGB
///                  (type 2), non-interlaced. Other variants (palette,
///                  alpha, 16-bit, Adam7) are rejected: they cannot ride
///                  through Predictor 15 and the engine does not decode
///                  pixels itself.
///
///              No pixel decoding happens anywhere: the stream bytes travel
///              from the file into the PDF unchanged (plus the zlib header
///              the PNG already carries).
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | Base64 decode folded into common
///                           (util/base64.hpp, shared with the raster
///                           backends and the designer)
/// 2026-12-18 | 0.1.2 | fylu | Image file read folded into common
///                           (plat/plat_util.hpp)
//********************************************************************
#include "backends/pdf_internal.hpp"

#include "plat/plat_util.hpp"
#include "util/base64.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace scheda {
namespace pdf_detail {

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

/// Split `data:image/png;base64,....` into mime type and decoded bytes.
bool split_data_uri(const string &source, string &mime,
                    std::vector<unsigned char> &raw, string &error)
{
    if (source.compare(0, 5, "data:") != 0)
        return false; // not a data URI: caller tries the file system
    const std::size_t comma = source.find(',');
    if (comma == string::npos || comma + 1 > source.size())
    {
        error = "malformed data URI (no comma)";
        return true;
    }
    const string meta = source.substr(5, comma - 5);
    const string payload = source.substr(comma + 1);
    const std::size_t semi = meta.find(';');
    mime = semi == string::npos ? meta : meta.substr(0, semi);
    bool b64 = false;
    if (semi != string::npos)
    {
        // Look for a "base64" parameter among the attributes.
        std::size_t start = 0;
        while (start <= meta.size())
        {
            const std::size_t sep = meta.find(';', start);
            const string tok =
                meta.substr(start, sep == string::npos ? string::npos
                                                       : sep - start);
            if (tok == "base64")
                b64 = true;
            if (sep == string::npos)
                break;
            start = sep + 1;
        }
    }
    if (b64)
    {
        if (!scheda::util::base64_decode(payload, raw))
        {
            error = "invalid base64 payload in data URI";
            return true;
        }
    }
    else
    {
        raw.assign(payload.begin(), payload.end());
    }
    return true;
}

/// Parse the PNG header chunks: verify the signature and collect the IHDR
/// parameters plus the concatenated IDAT deflate stream. Only 8-bit gray
/// (type 0) and 8-bit RGB (type 2), non-interlaced, are accepted.
bool parse_png(const std::vector<unsigned char> &raw, image_xobject &out,
               string &error)
{
    static const unsigned char k_signature[8] = {0x89, 0x50, 0x4E, 0x47,
                                                 0x0D, 0x0A, 0x1A, 0x0A};
    if (raw.size() < 8 + 25 ||
        std::memcmp(raw.data(), k_signature, 8) != 0)
    {
        error = "not a PNG file";
        return false;
    }

    bool have_ihdr = false;
    int bit_depth = 0;
    int color_type = 0;
    int interlace = 0;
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
            out.width = static_cast<int>(be32(&raw[data_start]));
            out.height = static_cast<int>(be32(&raw[data_start + 4]));
            bit_depth = raw[data_start + 8];
            color_type = raw[data_start + 9];
            interlace = raw[data_start + 12];
            have_ihdr = true;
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

    if (!have_ihdr)
    {
        error = "PNG has no IHDR";
        return false;
    }
    if (bit_depth != 8 || interlace != 0 ||
        (color_type != 0 && color_type != 2))
    {
        error = "unsupported PNG (need 8-bit gray/RGB, non-interlaced)";
        return false;
    }
    if (out.width <= 0 || out.height <= 0 || idat.empty())
    {
        error = "invalid PNG dimensions or empty pixel data";
        return false;
    }
    out.colors = color_type == 0 ? 1 : 3;
    out.jpeg = false;
    out.data = std::move(idat);
    return true;
}

/// Parse the JPEG markers: verify SOI and read the dimensions from the
/// first SOF frame header. The whole file becomes the DCTDecode stream.
bool parse_jpeg(const std::vector<unsigned char> &raw, image_xobject &out,
                string &error)
{
    if (raw.size() < 4 || raw[0] != 0xFF || raw[1] != 0xD8)
    {
        error = "not a JPEG file";
        return false;
    }
    std::size_t pos = 2;
    while (pos + 4 <= raw.size())
    {
        if (raw[pos] != 0xFF)
        {
            error = "corrupt JPEG marker stream";
            return false;
        }
        const unsigned char marker = raw[pos + 1];
        if (marker == 0xFF)
        {
            ++pos; // stuffed byte
            continue;
        }
        if (marker == 0xD8 || (marker >= 0xD0 && marker <= 0xD7))
        {
            pos += 2; // standalone marker
            continue;
        }
        if (marker == 0xD9)
            break; // EOI
        const unsigned length = be16(&raw[pos + 2]);
        if (length < 2 || pos + 2 + length > raw.size())
        {
            error = "corrupt JPEG segment";
            return false;
        }
        // SOF0..SOF15 except DHT (C4), JPG (C8) and DAC (CC).
        const bool is_sof =
            (marker >= 0xC0 && marker <= 0xCF) && marker != 0xC4 &&
            marker != 0xC8 && marker != 0xCC;
        if (is_sof && length >= 8)
        {
            out.height = static_cast<int>(be16(&raw[pos + 5]));
            out.width = static_cast<int>(be16(&raw[pos + 7]));
            out.colors = raw[pos + 9] == 1 ? 1 : 3;
            break;
        }
        pos += 2 + length;
    }
    if (out.width <= 0 || out.height <= 0)
    {
        error = "JPEG has no SOF frame header";
        return false;
    }
    out.jpeg = true;
    out.data = raw;
    return true;
}

} // namespace

bool load_image_xobject(const string &source, image_xobject &out,
                        string &error)
{
    out = image_xobject();

    std::vector<unsigned char> raw;
    string mime;
    if (source.compare(0, 5, "data:") == 0)
    {
        if (!split_data_uri(source, mime, raw, error))
            return false;
    }
    else
    {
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
    }

    // Sniff the format: magic bytes first, data-URI mime second.
    const bool is_png = raw.size() >= 8 && raw[0] == 0x89 && raw[1] == 0x50 &&
                        raw[2] == 0x4E && raw[3] == 0x47;
    const bool is_jpeg = raw.size() >= 2 && raw[0] == 0xFF && raw[1] == 0xD8;
    if (is_png)
        return parse_png(raw, out, error);
    if (is_jpeg)
        return parse_jpeg(raw, out, error);
    if (mime == "image/png")
        return parse_png(raw, out, error);
    if (mime == "image/jpeg" || mime == "image/jpg")
        return parse_jpeg(raw, out, error);
    error = "unsupported image format (PNG/JPEG expected)";
    return false;
}

} // namespace pdf_detail
} // namespace scheda
