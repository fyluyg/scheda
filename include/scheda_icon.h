//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda_icon.h
/// \brief       The scheda application icon, embedded in libscheda.
///
///              The icon lives in resources/ (scheda_icon.png is the
///              single source of truth; scheda_icon.ico is generated
///              from it by tools/make_icon_ico.ps1). At build time the
///              bytes are baked into scheda_icon.cpp, so any program
///              that links libscheda carries the icon with it - no
///              external files, nothing to lose.
///
///              Two ways to use it:
///               - Windows: the .rc in the library also exports the
///                 icon as the IDI_SCHEDA_ICON resource, so executables
///                 linked against libscheda get it as their file icon
///                 automatically, and can LoadIcon() it by ID.
///               - Anywhere: scheda::icon_png_data()/icon_ico_data()
///                 return the embedded bytes; scheda::icon_load_hicon()
///                 builds an HICON from the embedded ICO on Windows.
//********************************************************************
#ifndef SCHEDA_ICON_H
#define SCHEDA_ICON_H

#include <stddef.h>

// Resource ID of the icon as compiled into executables that link
// libscheda (see resources/scheda.rc). Picked out of the way of the
// demo resource ranges (IDC_* 1001+, IDR_* 130+).
#define IDI_SCHEDA_ICON 2001

#ifdef _WIN32
// Forward declarations keep windows.h out of this public header; the
// declaration mirrors DECLARE_HANDLE(HICON) in windows.h (a forward
// declaration followed by a complete definition is legal in one TU).
struct HICON__;
typedef HICON__ *HICON;
#endif

#ifdef __cplusplus
namespace scheda
{

/// Embedded PNG icon (the original 1024x1024 artwork). Suitable for web
/// favicons, Qt pixmaps, or any API that decodes PNG from memory.
const unsigned char *icon_png_data() noexcept;

/// Number of bytes returned by icon_png_data().
size_t icon_png_size() noexcept;

/// Embedded multi-size ICO container (256 down to 16 px, PNG entries).
const unsigned char *icon_ico_data() noexcept;

/// Number of bytes returned by icon_ico_data().
size_t icon_ico_size() noexcept;

#ifdef _WIN32

/// Create an HICON from the embedded ICO (CreateIconFromResourceEx,
/// no GDI+ needed). \a size picks the closest embedded resolution
/// (e.g. 16, 32, 256); 0 lets the system choose per SM_CXICON.
/// The handle is cached: the first call wins the size.
/// Returns nullptr on failure.
HICON icon_load_hicon(unsigned size = 0) noexcept;

#endif // _WIN32

} // namespace scheda
#endif // __cplusplus

#endif // SCHEDA_ICON_H
