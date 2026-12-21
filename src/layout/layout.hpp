//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout.hpp
/// \brief       Layout engine: band stacking, data expansion and paging.
///
///              Produces a list of rendered pages, each holding placed
///              text elements in absolute page coordinates. The render
///              backends (SVG/PDF/...) consume `layout_result` and know
///              nothing about bands or the data source.
///
///              First milestone supports: PageHeader, PageFooter,
///              ReportHeader, ReportFooter, DataHeader, DataFooter and
///              Data bands. Group/sub-detail/tear-off bands are reserved
///              for a later stage.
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
#ifndef SCHEDA_LAYOUT_LAYOUT_HPP_
#define SCHEDA_LAYOUT_LAYOUT_HPP_

#include <map>
#include <string>
#include <vector>

#include "core/types.hpp"
#include "model/report.hpp"

namespace scheda
{

/// Cursor over a data source used to expand the Data band.
/// The engine only needs forward iteration and column lookup.
class row_source
{
public:
    virtual ~row_source() = default;

    /// Advance to the next row; false when the end is reached.
    virtual bool next() = 0;

    /// Restart the cursor from its first row so the report can be rendered
    /// more than once. The base implementation does nothing (sources driven
    /// by external callbacks may not be restartable); every built-in source
    /// re-implements it.
    virtual void rewind() {}

    /// Value of `column` in the current row ("" when absent).
    virtual string value(const string &column) const = 0;

    /// All column names of this source, when the backend can enumerate
    /// them. The base implementation returns nothing; sources that do not
    /// override it can still be consumed column-by-column. Used by SubReport
    /// items that inherit the parent row to copy every column across.
    virtual std::vector<string> columns() const
    {
        return std::vector<string>();
    }
};

/// Common visual style captured during layout for the render backends.
struct placed_style
{
    int borders = 0;
    color border_color;
    double border_line_size = 1.0;
    int border_style = static_cast<int>(line_style::solid);
    color background_color;
    int background_mode = 0; ///< 0 transparent, 1 opaque
    int opacity = 100;
};

/// A text element placed at an absolute page position.
struct placed_text
{
    string text;      ///< substituted content (raw inline HTML when allow_html)
    string plain;     ///< backend-safe text: HTML tags stripped, <br> as \n
    rect box;         ///< absolute outer box (background/borders)
    rect content_box; ///< box inset by padding (text drawing area)
    font typeface;
    color foreground;
    int halign;
    int valign;
    double angle;
    bool allow_html = false;
    placed_style style;
    /// Resolved hyperlink URL ("" = none); HTML/SVG/PDF backends wrap
    /// the text in a clickable link.
    string link;
    /// Resolved drill-down navigation URL ("" = none, plan E); the HTML
    /// backend renders it as a viewer navigation link (report + params),
    /// the other backends have no interaction and ignore it.
    string drill;
};

/// A geometric shape placed at an absolute page position.
struct placed_shape
{
    rect box;
    shape_type shape;
    pen stroke;
    brush fill;
    int corner_radius = 0;
    int opacity = 100;
    /// Resolved drill-down navigation URL ("" = none, plan E).
    string drill;
};

/// An image reference placed at an absolute page position.
struct placed_image
{
    rect box;
    string source;
    bool scale = true;
    bool keep_aspect_ratio = true;
    bool center = true;
    placed_style style;
    /// Resolved hyperlink URL ("" = none); HTML/SVG/PDF backends wrap
    /// the image in a clickable link.
    string link;
    /// Stable model-path id ("page.bands[i].items[j]"): lets a plugin
    /// match browser-collected state against the model item.
    string id;
    /// Item name (objectName): the HTML container carries it as data-name
    /// so a plugin-side declarative directive can target this element.
    string name;
};

/// A barcode placed at an absolute page position. `value` is the resolved
/// data string; the backends encode it with Zint and draw the bars.
struct placed_barcode
{
    rect box;
    string value;
    int symbology = 20;
    double scale = 1.0;
    bool show_text = true;
    color foreground;
    int border_width = 0;
    placed_style style;
};

/// One series of a placed chart: a name, a colour and one value per
/// category (parallel to `placed_chart::categories`).
struct chart_series
{
    string name; ///< legend label ("" for a single series)
    color fill;  ///< colour of the series
    std::vector<double> values;
};

/// A chart placed at an absolute page position. `categories` holds the
/// aggregated category labels; each entry of `series` carries one value per
/// category. A chart built without a series expression has exactly one
/// (unnamed) series, keeping the original single-series behaviour.
struct placed_chart
{
    rect box;
    string title;
    chart_type type = chart_type::bar;
    color series_color;
    std::vector<string> categories;
    std::vector<chart_series> series;
    bool show_legend = true;
    bool show_labels = true;
    placed_style style;
    /// Resolved drill-down navigation URL ("" = none, plan E).
    string drill;
    /// Pseudo-3D depth 0-100 (0 = flat, per chart_item::depth).
    double depth = 0.0;
    /// Authoring tag from a plugin element alias (item::upgrade): the HTML
    /// container carries it as data-upgrade so a plugin upgrades only the
    /// marked chart (plugin alias tag → its library upgrade); empty for a plain <Chart>.
    string upgrade;
    /// Item name (objectName): the HTML container carries it as data-name
    /// so a plugin-side declarative directive can target this element.
    string name;
};

/// One row of a placed table snapshot: the plain text of the rendered
/// cells, evaluated and formatted exactly like the placed primitives.
struct placed_table_row
{
    std::vector<string> cells;
    string drill;            ///< resolved navigation URL ("" = none, plan E)
    bool is_summary = false; ///< total row appended for summary columns
};

/// A top-level TableItem recorded during layout alongside its expanded
/// primitives. The HTML backend wraps the table's shapes/texts (the
/// `*_begin`/`*_end` index spans into the page arrays) in a neutral
/// scheda-table container carrying this snapshot; a plugin may upgrade
/// it into an interactive grid while the placed primitives stay the
/// no-plugin fallback. Only top-level tables with plain text cells are
/// recorded (nested cell tables keep the fully static rendering).
struct placed_table
{
    rect box;
    std::vector<string> headers;
    std::vector<double> col_widths;
    std::vector<placed_table_row> rows;
    std::size_t shapes_begin = 0; ///< page.shapes span of this table
    std::size_t shapes_end = 0;
    std::size_t texts_begin = 0; ///< page.texts span of this table
    std::size_t texts_end = 0;
    /// Authoring tag from a plugin element alias (item::upgrade): the HTML
    /// container carries it as data-upgrade so a plugin upgrades only the
    /// marked table (plugin alias tag → its library upgrade); empty for a plain
    /// <Table>, which stays static even when the plugin is loaded.
    string upgrade;
    /// Item name (objectName): the HTML container carries it as data-name
    /// so a plugin-side declarative directive can target this element.
    string name;
};

/// A plugin-owned element (plugin_item) placed at an absolute page
/// position. The backends render only a neutral placeholder frame with
/// the element tag; the HTML backend wraps it in a div.scheda-extension
/// container carrying the substituted fragment and the row snapshot,
/// which a plugin upgrades into its interactive element (per the plugin's
/// alias tag). Without a plugin the placeholder stays visible.
struct placed_plugin
{
    rect box;
    string tag;   ///< element name (the plugin's authoring tag)
    string xml;   ///< fragment with $D{}/$V{}/$P{} tokens substituted
    string drill; ///< resolved drill-down navigation URL ("" = none)
    /// `$D{}` columns referenced by `xml`, in first-reference order.
    std::vector<string> cols;
    /// Row snapshots parallel to `cols`: inside a Data band the current
    /// row; in Report/Page bands every data row (same rule the chart
    /// aggregation uses); empty when no rows are available.
    std::vector<std::vector<string>> rows;
    placed_style style;
    /// Stable model-path id ("page.bands[i].items[j]", "subreport:"-
    /// prefixed inside SubReports): the HTML container's data-ext-id,
    /// the key browser-collected state is stored under.
    string id;
    /// Item name (objectName): the HTML container carries it as data-name
    /// so a plugin-side declarative directive can target this element.
    string name;
};

/// One fully laid-out page.
struct rendered_page
{
    size page_size;
    std::vector<placed_shape> shapes;
    std::vector<placed_image> images;
    std::vector<placed_barcode> barcodes;
    std::vector<placed_chart> charts;
    std::vector<placed_text> texts;
    /// Top-level tables (see placed_table): parallel snapshot of the
    /// table semantics, recorded for the neutral scheda-table container.
    std::vector<placed_table> tables;
    /// Plugin-owned elements (see placed_plugin): rendered as neutral
    /// placeholders; the HTML container carries the upgrade payload.
    std::vector<placed_plugin> plugins;
};

/// Result of layout: the ordered page list.
struct layout_result
{
    std::vector<rendered_page> pages;
};

/// Report variables used to expand `$V{name}` tokens.
using variables_map = std::map<string, string>;

/// Run the layout engine over a report model.
/// \param rows:      data source for the Data band; may be nullptr when the
///                   report has no Data band. A Data band with a null source
///                   is an error.
/// \param variables: report variables for `$V{}` expansion; may be nullptr.
/// \param params:    report parameter values for `$P{}` expansion (plan F);
///                   may be nullptr. Values supplied here win over the model
///                   defaults; a parameter with neither is a layout error.
/// \return true on success.
bool layout_report(const report_model &model, row_source *rows,
                    const variables_map *variables, layout_result &out,
                    string &error,
                    const variables_map *params = nullptr);

/// Multi-source variant that also resolves SubDetail data sources by name.
/// `sources` maps a data source name to its cursor; the primary Data band's
/// `datasource` name is looked up here as well. `params` carries `$P{}`
/// values (plan F, see layout_report).
bool layout_report_multi(const report_model &model,
                            const std::map<string, row_source *> &sources,
                            const variables_map *variables,
                            const string *language, layout_result &out,
                            string &error,
                            const variables_map *params = nullptr);

} // namespace scheda

#endif /* SCHEDA_LAYOUT_LAYOUT_HPP_ */
