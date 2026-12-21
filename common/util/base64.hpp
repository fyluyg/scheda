//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        base64.hpp
/// \brief       Standard base64 (RFC 4648) encode/decode, header-only.
///
///              One implementation for every user: the engine image
///              backends (data-URI sources), the designer export API,
///              the advanced plugin (inline .glb payloads) and the
///              glb-capture helper (CDP screenshots). The decoder
///              tolerates `=` padding and ASCII whitespace (data URIs
///              are sometimes line-wrapped); any other invalid
///              character fails the decode.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-18 | 0.1.0 | fylu | Promoted from the engine image backends +
///                            designer/api_util + advanced plugin (one
///                            alphabet table, one decoder)
//********************************************************************
#ifndef SCHEDA_UTIL_BASE64_HPP
#define SCHEDA_UTIL_BASE64_HPP

#include <string>
#include <vector>

namespace scheda
{
namespace util
{

/// Encode `len` bytes at `data` (RFC 4648, standard alphabet, `=`
/// padding).
inline std::string base64_encode(const unsigned char *data, std::size_t len)
{
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((len + 2) / 3 * 4);
    for (std::size_t i = 0; i < len; i += 3)
    {
        const unsigned a = data[i];
        const unsigned b = i + 1 < len ? data[i + 1] : 0;
        const unsigned c = i + 2 < len ? data[i + 2] : 0;
        out.push_back(tbl[a >> 2]);
        out.push_back(tbl[((a & 0x03) << 4) | (b >> 4)]);
        out.push_back(i + 1 < len ? tbl[((b & 0x0F) << 2) | (c >> 6)] : '=');
        out.push_back(i + 2 < len ? tbl[c & 0x3F] : '=');
    }
    return out;
}

/// Encode `in` (RFC 4648, standard alphabet, `=` padding).
inline std::string base64_encode(const std::string &in)
{
    return base64_encode(reinterpret_cast<const unsigned char *>(in.data()),
                         in.size());
}

/// Decode `in` into raw bytes (`=` padding and ASCII whitespace are
/// skipped). False on any other invalid character.
inline bool base64_decode(const std::string &in,
                          std::vector<unsigned char> &out)
{
    out.clear();
    out.reserve(in.size() / 4 * 3 + 3);
    int acc = 0;
    int bits = 0;
    for (const char ch : in)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        int v = -1;
        if (c >= 'A' && c <= 'Z')
            v = c - 'A';
        else if (c >= 'a' && c <= 'z')
            v = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            v = c - '0' + 52;
        else if (c == '+')
            v = 62;
        else if (c == '/')
            v = 63;
        else if (c == '=' || c == '\r' || c == '\n' || c == ' ' || c == '\t')
            continue;
        if (v < 0)
            return false;
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((acc >> bits) & 0xFF));
        }
    }
    return true;
}

/// Decode `in` into a string (same rules as the byte overload).
inline bool base64_decode(const std::string &in, std::string &out)
{
    std::vector<unsigned char> bytes;
    if (!base64_decode(in, bytes))
        return false;
    out.assign(bytes.begin(), bytes.end());
    return true;
}

} // namespace util
} // namespace scheda

#endif // SCHEDA_UTIL_BASE64_HPP
