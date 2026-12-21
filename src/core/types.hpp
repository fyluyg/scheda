//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        types.hpp
/// \brief       Core value types for the scheda report engine.
///
///              Geometry, colour, font and pen/brush types that replace
///              the Qt equivalents (QRectF / QColor / QFont / QPen /
///              QBrush). All types are plain data and carry no Qt
///              dependency.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_CORE_TYPES_HPP_
#define SCHEDA_CORE_TYPES_HPP_

#include <cstdint>
#include <string>

namespace scheda
{

/// UTF-8 string used throughout the engine.
using string = std::string;

/// 2-D size in logical report units (points).
struct size
{
    double w = 0.0;
    double h = 0.0;
};

/// 2-D point in logical report units (points).
struct point
{
    double x = 0.0;
    double y = 0.0;
};

/// Axis-aligned rectangle (x, y = top-left corner).
struct rect
{
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;

    double right() const { return x + w; }
    double bottom() const { return y + h; }
};

/// 32-bit RGBA colour.
struct color
{
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;

    static color rgb(std::uint8_t r_, std::uint8_t g_, std::uint8_t b_)
    {
        return color{r_, g_, b_, 255};
    }
};

/// Font description (family resolved by the render backend).
struct font
{
    string family = "sans-serif";
    double size_pt = 10.0;
    bool bold = false;
    bool italic = false;
    bool underline = false;
};

/// Stroke pattern for lines and shape outlines.
enum class line_style : int
{
    none = 0,
    solid = 1,
    dashed = 2,
    dotted = 3,
    dash_dot = 4,
    dash_dot_dot = 5,
    doubled = 6,
};

/// Primitive shapes supported by the shape item.
enum class shape_type : int
{
    horizontal_line = 0,
    vertical_line = 1,
    ellipse = 2,
    rectangle = 3,
};

/// Chart kinds supported by the chart item.
enum class chart_type : int
{
    bar = 0,            ///< grouped vertical bars (one or more series)
    line = 1,           ///< polyline per series
    pie = 2,            ///< pie slices (single series)
    stacked_bar = 3,    ///< vertical bars stacked per category
    horizontal_bar = 4, ///< grouped horizontal bars
    scatter = 5,        ///< dot per value (x = category slot, y = value)
};

/// Stroke style for lines and shape outlines.
struct pen
{
    color c;
    double width = 1.0;
    line_style style = line_style::solid;
};

/// Fill style for shapes.
struct brush
{
    color c;
    bool solid = true; ///< false renders the shape unfilled (outline only)
};

/// Text horizontal/vertical alignment (report subset).
enum class alignment : int
{
    left = 0,
    hcenter = 1,
    right = 2,
    justify = 3,
    top = 0,
    vcenter = 1,
    bottom = 2,
};

} // namespace scheda

#endif /* SCHEDA_CORE_TYPES_HPP_ */
