//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report.hpp
/// \brief       Report object model: page, bands and items.
///
///              Class hierarchy: items, bands (item containers) and pages
///              (band containers), without Qt base classes:
///
///                item ─┬─ content_item ─ text_item
///                      └─ band            (container of items)
///                page   (container of bands)
///
///              Band type ordering is fixed so that imported `.xml`
///              templates map 1:1.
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
#ifndef SCHEDA_MODEL_REPORT_HPP_
#define SCHEDA_MODEL_REPORT_HPP_

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/reflection.hpp"
#include "core/types.hpp"

namespace scheda
{

/// Band types, in conventional report order.
enum class band_type : int
{
    page_header = 0,
    report_header = 1,
    data_header = 2,
    group_header = 3,
    data = 4,
    sub_detail_header = 5,
    sub_detail_band = 6,
    sub_detail_footer = 7,
    group_footer = 8,
    data_footer = 9,
    report_footer = 10,
    tear_off_band = 11,
    page_footer = 12,
};

/// Human-readable band tag used in the native XML format.
const char *band_type_name(band_type t);

/// Parse a band tag name into a band_type; false when unknown.
bool band_type_from_name(const string &name, band_type &out);

/// Bit flags used by item::borders.
namespace border_side
{
    constexpr int top = 1;
    constexpr int bottom = 2;
    constexpr int left = 4;
    constexpr int right = 8;
} // namespace border_side

/// Human-readable shape tag used in the native XML format.
const char *shape_type_name(shape_type t);

/// Parse a shape tag name; false when unknown.
bool shape_type_from_name(const string &name, shape_type &out);

/// Human-readable chart type name.
const char *chart_type_name(chart_type t);

/// Parse a chart type name ("bar", "line", "pie"); false when unknown.
bool chart_type_from_name(const string &name, chart_type &out);

/// Human-readable barcode symbology name (Zint BARCODE_* id); nullptr when
/// the id has no friendly name.
const char *barcode_symbology_name(int symbology);

/// Parse a barcode symbology name ("code128", "qrcode", ...); false when
/// unknown. `out` receives the Zint BARCODE_* id.
bool barcode_symbology_from_name(const string &name, int &out);

/// Base report element.
class item
{
public:
    string name;   ///< objectName
    rect geometry; ///< position/size in logical points
    bool visible = true;
    string print_when; ///< expression deciding visibility; empty = always

    /// Plugin element alias marker (see sc_report_register_element_alias):
    /// when a plugin-registered authoring tag is registered as
    /// an alias of a built-in kind, the reader builds the built-in item and
    /// records the original tag here. The HTML backend emits it as a
    /// `data-upgrade` attribute so a plugin upgrades only the marked
    /// container, and the XML writer reproduces the element under this tag
    /// for round-trips. Empty for a plain built-in item; never a library
    /// name the engine interprets — the engine renders the item exactly as
    /// the aliased built-in kind, offline included.
    string upgrade;

    /// Hyperlink URL attached to the item (may contain $D{} / $V{}
    /// tokens, substituted at layout time). Rendered by the HTML, SVG and
    /// PDF backends; the PNG/Cairo backends have no interaction and
    /// ignore it. Only Text and Image honour the link.
    string link;

    /// Drill-down JSON (plan E): {"report": "detail.xml", "params":
    /// {"order": "$D{order}"}}. Clicking the item navigates the viewer to
    /// the sub-report (resolved relative to the current template) with the
    /// params substituted from the current row context. Honoured by Text,
    /// Shape, Chart and Table items (each data cell becomes a link); the
    /// HTML backend renders it as a viewer navigation link, the other
    /// backends have no interaction and ignore it.
    string drill;

    /// Referenced <Style> name ("" = none). The style supplies defaults that
    /// explicit attributes on the item override.
    string style;
    /// Inner content padding in logical points (left/top/right/bottom), like
    /// Dui's `padding="l,t,r,b"` sugar.
    int padding_left = 0;
    int padding_top = 0;
    int padding_right = 0;
    int padding_bottom = 0;

    /// Common visual style shared by every item. Borders and background are
    /// drawn by the render backend around the item's geometry.
    int borders = 0; ///< border_side bit flags
    color border_color = color::rgb(0, 0, 0);
    double border_line_size = 1.0;
    int border_style = static_cast<int>(line_style::solid);
    color background_color = color::rgb(255, 255, 255);
    int background_mode = 0; ///< 0 transparent, 1 opaque
    int opacity = 100;       ///< 0..100

    /// Anchoring to the containing band: when set, the layout keeps the
    /// item's distance to the band's right/bottom edge (measured in the
    /// design-time coordinates) instead of its left/top offset, so the item
    /// follows the container when the page size changes.
    bool anchor_right = false;
    bool anchor_bottom = false;

    /// Stage-F conditional highlighting (Crystal Reports Highlighting
    /// Expert / FastReport Highlight): a JSON array of rules, each
    /// `{"when":expr, "foreground":"#rrggbb", "background":"#rrggbb",
    /// "bold":bool, "italic":bool, "underline":bool}`. The layout engine
    /// applies the first rule whose `when` evaluates true. Currently
    /// honoured by Text items.
    string highlight;

    virtual ~item() = default;
    virtual const char *kind() const = 0;
    virtual const prop_table &props() const = 0;
};

/// Item that carries textual content.
class content_item : public item
{
public:
    string content;
};

/// Text element (the workhorse of a first report).
class text_item : public content_item
{
public:
    font typeface;
    color foreground = color::rgb(0, 0, 0);
    int halign = static_cast<int>(alignment::left);
    int valign = static_cast<int>(alignment::top);
    double angle = 0.0;
    bool auto_width = false; ///< autocalcwidth: size the cell to its text
    bool allow_html = false; ///< render content as inline HTML (HTML backend)
    string format;           ///< numeric/date mask ("#,##0.00", "0.00%", ...);
                                ///< empty = no formatting

    const char *kind() const override { return "Text"; }
    const prop_table &props() const override;
};

/// Geometric shape element (line, rectangle or ellipse).
class shape_item : public item
{
public:
    shape_type shape = shape_type::rectangle;
    color stroke_color = color::rgb(0, 0, 0);
    double stroke_width = 1.0;
    int stroke_style = static_cast<int>(line_style::solid);
    color fill_color = color::rgb(0, 0, 0);
    bool filled = false;
    int corner_radius = 0;

    const char *kind() const override { return "Shape"; }
    const prop_table &props() const override;
};

/// Image element referencing an external file or a `$D{}`/`$V{}`-resolved
/// path/URL. Pixels are not decoded by the engine; the render backends emit
/// a reference (SVG <image> / HTML <img>) instead.
class image_item : public item
{
public:
    string source;     ///< path/URL, may contain $D{} / $V{} tokens
    bool scale = true; ///< stretch to the item geometry
    bool keep_aspect_ratio = true;
    bool center = true;

    const char *kind() const override { return "Image"; }
    const prop_table &props() const override;
};

/// Chart element. `category`, `series` and `value` are expressions evaluated
/// over the active row set (group rows inside a GroupFooter, all rows
/// otherwise); the engine groups rows by category (and by series when the
/// series expression is set) and sums their values, then the backends draw a
/// bar/line/pie chart. `series` empty keeps the single-series behaviour.
class chart_item : public item
{
public:
    chart_type type = chart_type::bar;
    string title;
    string category; ///< expression producing the category label
    string series;   ///< expression producing the series name
    string value;    ///< expression producing a numeric value
    color series_color = color::rgb(52, 152, 219);
    bool show_legend = true; ///< draw a legend for multi-series charts
    bool show_labels = true; ///< draw value labels on bars/slices
    double depth = 0.0;      ///< pseudo-3D depth 0-100 (0 = flat)

    const char *kind() const override { return "Chart"; }
    const prop_table &props() const override;
};

/// Plugin extension element: an XML element the engine does not know,
/// recognised by a plugin through the XML extension callback (see
/// sc_report_set_xml_extension). The engine keeps the raw XML fragment
/// plus the universal item geometry/style and renders a placeholder;
/// the plugin owns the element's semantics (HTML upgrade, offline
/// rendering via the before_export hook).
class plugin_item : public item
{
public:
    string tag; ///< element name (the plugin's authoring tag)
    string xml; ///< raw element fragment (attributes + children), `$D{}`
                ///< tokens resolved during layout like any item string

    const char *kind() const override { return "Plugin"; }
    const prop_table &props() const override;
};

/// Barcode element encoded with the vendored Zint library. The value may
/// contain `$D{}` / `$V{}` tokens resolved during layout.
class barcode_item : public item
{
public:
    string value;                           ///< data to encode
    int symbology = 20;                     ///< Zint BARCODE_CODE128
    double scale = 1.0;                     ///< module scale factor
    bool show_text = true;                  ///< human-readable text
    color foreground = color::rgb(0, 0, 0); ///< bar colour
    int border_width = 0;                   ///< quiet zone in modules

    const char *kind() const override { return "Barcode"; }
    const prop_table &props() const override;
};

/// Sub-report element: an external template laid out recursively at this
/// position. The child report is rendered against the current data context
/// (the parent row, or a named data source when `datasource` is set), then
/// its primitives are translated into the item box and clipped to it.
class subreport_item : public item
{
public:
    string source;     ///< template path, may contain $D{} / $V{} tokens
    string datasource; ///< child data source name ("" = inherit parent row)

    const char *kind() const override { return "SubReport"; }
    const prop_table &props() const override;
};

/// One column of a TableItem.
struct table_column
{
    string header; ///< header cell text (may contain $V{} tokens)
    string value;  ///< per-row value expression, usually $D{column}
    double width = 60.0;
    /// Summary aggregation for the total row ("" = none):
    /// "sum" | "avg" | "min" | "max" | "count".
    string summary;
    /// Nested items rendered inside each data cell of this column instead
    /// of the plain value text (plan C: limited to Table and Text).
    /// Shared pointers so columns stay copyable (table_resolved_columns
    /// returns by value); layout only reads them.
    std::vector<std::shared_ptr<item>> cell_items;
};

/// Table element: a built-in grid expanded during layout into header and
/// data-row cells (placed_text/placed_shape primitives, so every backend
/// renders it without extra code). Rows come from the band's data context:
/// inside a Data band the current row, elsewhere the whole row set (a
/// ReportFooter table therefore lists every row). Columns with a non-empty
/// `summary` append one total row (bold, header background) aggregating
/// the row set with the same semantics as the $S{} builtins.
class table_item : public item
{
public:
    std::vector<table_column> columns;
    /// JSON text form of `columns` (reflection entry point for the
    /// designer; parsed lazily when `columns` is empty).
    string columns_json;
    double row_height = 20.0;
    bool zebra = false; ///< alternate row background
    color zebra_color = color::rgb(238, 238, 238);
    /// First-cell label of the summary row (translated statically).
    string summary_label = "Total";

    const char *kind() const override { return "Table"; }
    const prop_table &props() const override;
};

/// Cross-tab element: rows_field × cols_field matrix, each crossing cell
/// aggregating `value` over the matching rows. Expanded during layout into
/// a Grid of placed cells like TableItem (every backend renders it without
/// extra code). Row/column keys keep their first-appearance order (the
/// engine does not sort — data providers may pre-sort like the single-level
/// grouping). Row and column totals render when enabled; cells beyond the
/// item box are truncated.
class cross_tab_item : public item
{
public:
    string rows_field; ///< row key expression, usually $D{product}
    string cols_field; ///< column key expression, usually $D{month}
    string value;      ///< cell value expression, usually $D{qty}
    string op = "sum"; ///< aggregation: "sum" | "count" | "avg"
    bool show_row_totals = true;
    bool show_col_totals = true;
    double row_header_width = 80.0;
    double col_width = 50.0;
    double cell_height = 20.0;
    string label; ///< top-left corner label ("" = none)

    const char *kind() const override { return "CrossTab"; }
    const prop_table &props() const override;
};

/// Container band (page header, data, footer, ...).
class band : public item
{
public:
    band_type type = band_type::data;
    string datasource; ///< registered data source name (Data band)
    string group_key;  ///< grouping column (Data band)
    /// Master-detail linkage for a SubDetail band: a child row is rendered
    /// when detail_field's value equals the current master row's master_field.
    string master_field;
    string detail_field;
    bool auto_height = false;
    bool print_if_empty = false;
    /// Band-level visibility expression (Data band): evaluated per row
    /// before placement and aggregation; a false/empty result hides the
    /// whole row. Empty = always visible.
    string print_when;
    bool keep_together = false; ///< keep this band on the same page as the
                                ///< next section (moves both to a new page
                                ///< when they do not fit together)
    bool zebra = false;         ///< alternate row background
    color zebra_color = color::rgb(238, 238, 238);
    std::vector<std::unique_ptr<item>> items;
    /// Nested bands owned by a SubDetail band (its DataHeader/Data/DataFooter).
    std::vector<std::unique_ptr<band>> bands;

    const char *kind() const override { return band_type_name(type); }
    const prop_table &props() const override;
};

/// A database connection declared inside the report XML (embedded SQL).
/// The engine connects and executes the referenced queries when the
/// template is loaded.
struct data_connection
{
    string name;
    string driver; ///< "sqlite", "mariadb" or "mysql"

    // sqlite
    string path; ///< database file (resolved against the template dir)

    // mariadb
    string host;
    unsigned int port = 3306;
    string user;
    string password;
    string database;
};

/// A named query over a declared connection. The result set is exposed to the
/// Data band as a data source named `name`.
struct data_query
{
    string name;       ///< data source name referenced by band `datasource`
    string connection; ///< data_connection::name
    string sql;        ///< SELECT statement
};

/// Report parameter (plan F): a named input with a prompt, an optional
/// default and a type. Parameters without a default must be supplied
/// through sc_report_set_parameter before rendering; `$P{name}` expands
/// to the effective value (supplied value, else the default). `list`
/// parameters may name a registered data source in `list_source` whose
/// rows feed a dropdown (viewer parameter panel).
struct report_parameter
{
    string name;
    string prompt;
    string default_value;
    string data_type = "string"; ///< "string" | "number" | "bool" | "list"
    string list_source;          ///< datasource name for list options ("" = none)
};

/// Watermark placement: a 9-point grid inside the page content area.
enum class watermark_align : int
{
    center = 0,
    top_left = 1,
    top_center = 2,
    top_right = 3,
    middle_left = 4,
    middle_right = 5,
    bottom_left = 6,
    bottom_center = 7,
    bottom_right = 8,
};

/// One canonical name / enum pair of `watermark_align`.
struct watermark_align_entry
{
    const char *name;
    watermark_align value;
};

/// Canonical names indexed by the enum values (center = 0 ... bottom_right = 8).
inline constexpr watermark_align_entry k_watermark_align_names[] = {
    {"Center", watermark_align::center},
    {"TopLeft", watermark_align::top_left},
    {"TopCenter", watermark_align::top_center},
    {"TopRight", watermark_align::top_right},
    {"MiddleLeft", watermark_align::middle_left},
    {"MiddleRight", watermark_align::middle_right},
    {"BottomLeft", watermark_align::bottom_left},
    {"BottomCenter", watermark_align::bottom_center},
    {"BottomRight", watermark_align::bottom_right},
};

/// Canonical name of a watermark alignment (unknown values name as Center).
inline const char *watermark_align_name(watermark_align a)
{
    const int i = static_cast<int>(a);
    const int n = static_cast<int>(
        sizeof(k_watermark_align_names) / sizeof(k_watermark_align_names[0]));
    if (i < 0 || i >= n)
        return k_watermark_align_names[0].name;
    return k_watermark_align_names[i].name;
}

/// Watermark alignment from its canonical name, case-insensitive. Sets `out`
/// and returns false when the name is unknown (strict form).
inline bool watermark_align_from_name(const string &s, watermark_align &out)
{
    for (const auto &e : k_watermark_align_names)
    {
        const char *n = e.name;
        size_t i = 0;
        for (; i < s.size() && n[i] != '\0'; ++i)
        {
            char c = s[i];
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
            char d = n[i];
            if (d >= 'A' && d <= 'Z')
                d = static_cast<char>(d - 'A' + 'a');
            if (c != d)
                break;
        }
        if (i == s.size() && n[i] == '\0')
        {
            out = e.value;
            return true;
        }
    }
    return false;
}

/// Loose form: empty or unknown names fall back to the centred mark.
inline watermark_align watermark_align_from_name(const string &s)
{
    watermark_align a = watermark_align::center;
    watermark_align_from_name(s, a);
    return a;
}

/// One watermark layer painted behind the page content (FastReport style).
/// Exactly one of `text` / `image` is used: a text watermark draws a
/// possibly rotated label, an image watermark draws a picture. `align`,
/// `offset_x` and `offset_y` place the mark inside the content area; they
/// are ignored by tiled text watermarks.
struct watermark
{
    string text;  ///< text mark; empty means an image watermark
    string image; ///< image path/URL; empty means a text watermark
    watermark_align align = watermark_align::center;
    double offset_x = 0.0; ///< anchor shift right, in points
    double offset_y = 0.0; ///< anchor shift down, in points

    // Text mark style:
    double font_size = 48.0;
    color mark_color{176, 176, 176};
    double angle = -40.0;
    int opacity = 30; ///< percent (100 = opaque)
    /// Repeat the mark on a diagonal grid covering the whole content area
    /// (e.g. "CONFIDENTIAL" tiled over the page) instead of a single mark.
    bool tile = false;

    // Image mark style:
    double width = 100.0;          ///< target width in points
    double height = 100.0;         ///< target height in points
    bool keep_aspect_ratio = true; ///< fit inside the box instead of stretching
};

/// Report page: page geometry + ordered bands.
class page
{
public:
    string name;
    size page_size{595.0, 842.0}; // A4 portrait in points
    double margin_left = 40.0;
    double margin_top = 40.0;
    double margin_right = 40.0;
    double margin_bottom = 40.0;
    /// Watermarks drawn behind the page content, first listed = first
    /// painted. (Older templates set the watermarkText="..." page
    /// attributes, which the reader maps onto the first entry.)
    std::vector<watermark> watermarks;
    std::vector<std::unique_ptr<band>> bands;
};

/// Top-level report model (single page for the first milestone).
class report_model
{
public:
    string name;
    page page_;

    /// Named fonts referenced by `font="id"` on a text item.
    std::map<string, font> fonts;
    /// Named styles referenced by `style="name"` on an item; each entry is an
    /// ordered attribute list (name/value, values canonicalised on read).
    std::map<string, std::vector<std::pair<string, string>>> styles;

    /// Embedded SQL: connections and queries declared in the XML, registered
    /// as data sources when the template is loaded.
    std::map<string, data_connection> connections;
    std::map<string, data_query> queries;

    /// Translation tables: language tag (e.g. "zh_CN") mapped to a
    /// design-time string -> translated string table. The layout replaces
    /// static text with the translation of the language selected through
    /// sc_report_set_language.
    std::map<string, std::map<string, string>> translations;

    /// Global scripts (<Script> tags): executed in order before layout so
    /// they may define `$E{}` functions and initialise `$E{}` variables
    /// shared by every band and item of the report.
    std::vector<string> scripts;

    /// Report parameters (plan F, <Parameter> tags): named inputs expanded
    /// as `$P{name}` during layout. Rendering without a supplied value
    /// falls back to the default; a parameter with neither is an error.
    std::vector<report_parameter> parameters;
};

/// Resolve `basedOn` chains among the named styles: every style inherits
/// the attributes of its base style, with its own attributes winning. The
/// base attribute must have been read before styles are applied to items.
/// Returns false (with `error` set) when a style names an unknown base or
/// the chain contains a cycle.
bool resolve_style_inheritance(
    std::map<string, std::vector<std::pair<string, string>>> &styles,
    string &error);

/// A fresh item of the given kind with all engine defaults (used by the
/// serialisers to tell "kept the default" apart from an explicit override).
/// Returns nullptr for an unknown kind.
std::unique_ptr<item> make_default_item(const char *kind);

/// Parse a Table columns JSON array (the "columns" property text form:
/// [{"header","value","width"}, ...]) into typed columns.
/// Returns false (with `error` set) on malformed input; the parsed
/// columns so far are still stored in `out`.
bool table_parse_columns_json(const string &text,
                                std::vector<table_column> &out, string &error);

/// Resolve the effective column list of a Table item: the typed `columns`
/// vector when populated, otherwise a parse of `columns_json` (the
/// designer / building-API entry point). Every consumer of Table columns
/// (layout, XML/JSON serialisers) must go through this so the two storage
/// forms stay equivalent. A parse failure keeps the partial result.
std::vector<table_column> table_resolved_columns(const table_item &tb);

} // namespace scheda

#endif /* SCHEDA_MODEL_REPORT_HPP_ */
