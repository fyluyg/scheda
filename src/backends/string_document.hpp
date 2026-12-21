//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        string_document.hpp
/// \brief       Base class of the string-producing render backends.
///
///              The HTML, SVG and PDF backends all build their output by
///              appending primitives into one growing string. This base
///              owns that buffer and drives the document lifecycle
///              through `build()` (Template Method): reset the buffer,
///              let the derived backend emit its document through
///              `do_build()`, hand the finished string back. Derived
///              backends expose the Builder pattern: every emit call
///              appends to `out_`; `page_h` carries the current page
///              height so coordinate flipping (the PDF backend) stays a
///              member instead of a parameter threaded through every
///              emit call.
///
///              The shared formatting primitives (number and entity
///              escaping) are free functions so both the backends and
///              their stateless helpers use them unqualified.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Extracted from the html/svg/pdf backends:
///                              shared output buffer + fixed-point number
///                              formatting + XML entity escaping
//********************************************************************
#ifndef SCHEDA_BACKENDS_STRING_DOCUMENT_HPP_
#define SCHEDA_BACKENDS_STRING_DOCUMENT_HPP_

#include "core/types.hpp"

#include <charconv>
#include <cstdio>
#include <utility>

namespace scheda {

/// Fixed-point formatting with trailing-zero trim: `%g` emits scientific
/// notation for very small/large magnitudes, which is invalid in
/// SVG/CSS/PDF numbers. to_chars(fixed, 6) produces the same digits as
/// `%.6f` without the printf machinery (locale handling + format
/// parsing): several times faster on the hot render paths, and
/// round-trips identical bytes. Header-implemented on purpose: the emit
/// primitives of every backend call it on their hot paths (same rationale
/// as png_internal.hpp).
inline string format(double v)
{
    char buf[40];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v,
                                   std::chars_format::fixed, 6);
    string s;
    if (res.ec != std::errc())
    {
        std::snprintf(buf, sizeof(buf), "%.6f", v);
        s = buf;
    }
    else
        s.assign(buf, res.ptr);
    const std::size_t dot = s.find('.');
    if (dot != string::npos)
    {
        const std::size_t end = s.find_last_not_of('0');
        if (end != string::npos && end >= dot)
            s.erase(end + 1);
    }
    if (!s.empty() && s.back() == '.')
        s.pop_back();
    return s;
}

/// XML entity escaping (& < > "), shared by the HTML and SVG backends
/// (PDF uses its own string-literal escapes).
inline string escape_xml(const string &s)
{
    string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out;
}

/// Base class of the string-producing document backends (HTML/SVG/PDF).
class string_document
{
public:
    virtual ~string_document() = default;

    /// Template Method: the invariant part of the document lifecycle —
    /// a fresh buffer, the derived backend's skeleton, the finished
    /// document. Derived classes only implement do_build().
    string build()
    {
        out_.clear();
        do_build();
        return take();
    }

protected:
    string out_;          ///< Builder accumulation buffer.
    double page_h = 0.0;  ///< Height of the page currently being emitted.
                          ///< Named after the legacy emit parameter so the
                          ///< backends drop the parameter, not the name.

    /// Derived backends implement the document skeleton here; every
    /// emit call appends to out_.
    virtual void do_build() = 0;

    /// Hand the finished document to the caller.
    string take() { return std::move(out_); }
};

} // namespace scheda

#endif /* SCHEDA_BACKENDS_STRING_DOCUMENT_HPP_ */
