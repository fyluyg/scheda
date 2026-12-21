//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        gdi_print.hpp
/// \brief       Native Windows print channel for the designer server.
///
///              Prints the rendered report through the OS print dialog
///              (GDI print DC) instead of the browser's print preview:
///              every page is spooled, no browser header/footer (URL,
///              date) is added, and the page count is the engine's, not
///              the browser's.
///
///              Implemented in gdi_print.cpp (Windows-only; other
///              platforms print through sc_report_print / CUPS instead).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-18 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_DESIGNER_GDI_PRINT_HPP
#define SCHEDA_DESIGNER_GDI_PRINT_HPP

#include <string>

#include "scheda.h"

namespace scheda_designer {

/// Print the rendered report through the native Windows print dialog:
/// shows PrintDlg, renders every page to a bitmap through the engine's
/// PNG exporter (WIC-decoded in memory) and blits it to the printer DC
/// with StartDoc/StartPage/StretchDIBits/EndPage/EndDoc.
///
/// \param report: open, rendered report (sc_report_render already run)
/// \param error:  receives a readable description on failure
/// \return 0 on success (job spooled), 1 when the user cancelled the
///         dialog, -1 on failure (`error` set)
int print_report_gdi(sc_report_t report, std::string &error);

} // namespace scheda_designer

#endif // SCHEDA_DESIGNER_GDI_PRINT_HPP
