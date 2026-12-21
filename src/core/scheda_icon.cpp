//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda_icon.cpp
/// \brief       Embedded scheda icon: PNG/ICO byte access + HICON
///              creation on Windows. See include/scheda_icon.h.
//********************************************************************
#include "scheda_icon.h"

// Generated at build time from resources/scheda_icon.png and
// resources/scheda_icon.ico (tools/gen_icon_data.cmake): replacing
// either file and rebuilding re-embeds the new artwork automatically.
#include "scheda_icon_data.inc"

#ifdef _WIN32
#include <windows.h>
#endif

namespace scheda
{

const unsigned char *icon_png_data() noexcept
{
    return scheda_embedded_png;
}

size_t icon_png_size() noexcept
{
    return scheda_embedded_png_len;
}

const unsigned char *icon_ico_data() noexcept
{
    return scheda_embedded_ico;
}

size_t icon_ico_size() noexcept
{
    return scheda_embedded_ico_len;
}

#ifdef _WIN32

namespace
{

// Small fixed cache (no allocation, noexcept-safe): one slot per
// requested size; callers ask for 16 (taskbar/small) and 32/256 (large).
struct IconCacheEntry
{
    unsigned size;
    HICON icon;
};

IconCacheEntry g_icon_cache[4] = {};

} // namespace

HICON icon_load_hicon(unsigned size) noexcept
{
    for (const IconCacheEntry &entry : g_icon_cache)
    {
        if (entry.icon != nullptr && entry.size == size)
            return entry.icon;
    }

    // The embedded blob is a whole .ico file (ICONDIR + 16-byte
    // ICONDIRENTRY table). CreateIconFromResourceEx wants a single
    // RT_ICON payload, so pick the best entry by hand:
    //   exact size match, else the smallest larger one, else the
    //   largest one. DIB entries (BITMAPINFOHEADER + BGRA + mask) are
    //   produced by tools/make_icon_ico.ps1 precisely because the
    //   PNG-compressed variant is rejected by CreateIconFromResourceEx.
    const BYTE *data = scheda_embedded_ico;
    const size_t len = scheda_embedded_ico_len;
    if (len < 6)
        return nullptr;
    const unsigned count =
        static_cast<unsigned>(data[4]) | (static_cast<unsigned>(data[5]) << 8);
    if (count == 0 || 6u + 16u * count > len)
        return nullptr;

    const BYTE *best = nullptr;
    DWORD best_size = 0;
    unsigned best_w = 0;
    const BYTE *largest = nullptr;
    DWORD largest_size = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        const BYTE *entry = data + 6 + 16u * i;
        unsigned w = entry[0];
        unsigned h = entry[1];
        if (w == 0)
            w = 256; // 0 encodes 256 in ICONDIRENTRY
        if (h == 0)
            h = 256;
        const DWORD payload =
            static_cast<DWORD>(entry[8]) |
            (static_cast<DWORD>(entry[9]) << 8) |
            (static_cast<DWORD>(entry[10]) << 16) |
            (static_cast<DWORD>(entry[11]) << 24);
        const DWORD offset =
            static_cast<DWORD>(entry[12]) |
            (static_cast<DWORD>(entry[13]) << 8) |
            (static_cast<DWORD>(entry[14]) << 16) |
            (static_cast<DWORD>(entry[15]) << 24);
        if (payload == 0 || offset >= len || payload > len - offset)
            continue; // malformed entry
        if (payload > largest_size)
        {
            largest = data + offset;
            largest_size = payload;
        }
        if (size != 0 && w == size)
        {
            best = data + offset;
            best_size = payload;
            break; // exact match wins immediately
        }
        if (size != 0 && w > size)
        {
            if (best == nullptr || w < best_w)
            {
                // Track "smallest larger" by the entry width itself.
                best = data + offset;
                best_size = payload;
                best_w = w;
                // keep scanning for a closer larger one
            }
        }
    }
    if (best == nullptr)
    {
        best = largest; // size==0 or nothing bigger: take the largest
        best_size = largest_size;
    }
    if (best == nullptr)
        return nullptr;

    HICON icon = CreateIconFromResourceEx(
        const_cast<BYTE *>(best), best_size, TRUE, 0x00030000, 0, 0,
        LR_DEFAULTCOLOR);
    if (icon == nullptr)
        return nullptr;
    for (IconCacheEntry &entry : g_icon_cache)
    {
        if (entry.icon == nullptr)
        {
            entry.size = size;
            entry.icon = icon;
            break;
        }
    }
    return icon;
}

#endif // _WIN32

} // namespace scheda
