//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report_json.hpp
/// \brief       JSON object-model serialisation + path-based editing.
///
///              The designer's authoritative model interchange. The report
///              model is exported as a JSON object tree (one object per
///              band/item, properties through the reflection tables) and
///              edited through path-based operations ("page.bands[0].
///              items[2]"), so the front-end never touches XML directly and
///              the engine stays the single source of validation.
///
///              Model shape:
///                { "name", "page": {width,height,margins,bands:[
///                    {type,geometry,props,items:[{kind,geometry,props}],
///                     bands:[...nested SubDetail bands...]}]},
///                  "fonts": {id:{...}}, "styles": {name:{...}},
///                  "connections": [...], "queries": [...] }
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
#ifndef SCHEDA_MODEL_REPORT_JSON_HPP_
#define SCHEDA_MODEL_REPORT_JSON_HPP_

#include "data/json.hpp"
#include "model/report.hpp"

namespace scheda
{

/// Export the report model into the JSON object tree.
void model_to_json(const report_model &m, json_value &out);

/// Import the JSON object tree into a report model.
/// \return true on success; on failure `error` is set.
bool model_from_json(const json_value &v, report_model &out, string &error);

/// Resolve a path ("page.bands[0].items[2]") to the item it addresses.
/// \param is_page  set to true when the path is "page" itself (returns null).
/// \return nullptr when the path is invalid.
item *model_resolve(report_model &m, const string &path, bool *is_page);

/// Append a new band (empty, 40pt tall) to `parent_path` (a band path for
/// nested SubDetail bands, or "page" for page-level bands).
/// \return true on success; `new_path` receives the new band's path.
bool model_add_band(report_model &m, const string &parent_path,
                    const string &type_name, string &new_path, string &error);

/// Append a new item of `kind` ("Text"/"Shape"/"Image"/"Chart"/"Barcode")
/// to the band addressed by `parent_path`. A non-empty `upgrade` records
/// the original authoring tag (see sc_report_register_element_alias) as
/// the item's upgrade marker without changing its built-in kind.
bool model_add_item(report_model &m, const string &parent_path,
                    const string &kind, string &new_path, string &error,
                    const string &upgrade = "");

/// Set a reflected property on the item addressed by `path`. For "page" the
/// page properties (name/width/height/margin*) are addressed directly.
bool model_set_prop(report_model &m, const string &path, const string &name,
                    const string &value, string &error);

/// Move/resize the item (or band) addressed by `path`. For bands `y` is
/// engine-managed (the accumulated offset of the bands above): after the
/// call the band list is reflowed and the supplied `y` is replaced by the
/// recomputed offset; only `x`/`w`/`h` are honoured for bands.
bool model_set_geometry(report_model &m, const string &path, const rect &g,
                        string &error);

/// Align the items addressed by `paths` (each an "items[i]" leaf path,
/// relative to its own band) as one atomic group. `mode` is "left"/
/// "hcenter"/"right" (horizontal) or "top"/"vcenter"/"bottom" (vertical),
/// applied against the union bounding box of the items. Resolves every
/// path before moving anything so a bad path never leaves a partial
/// alignment behind.
bool model_align_items(report_model &m, const std::vector<string> &paths,
                        const string &mode, string &error);

/// Serialise one item into a JSON object (the same shape model_to_json
/// emits for items). Used with item_from_json for the universal deep
/// copy behind duplicateItem.
void item_to_json(const item &it,
                    const std::map<string,
                                    std::vector<std::pair<string, string>>> &styles,
                    json_value &out);

/// Rebuild an item from the JSON shape item_to_json produced. `styles` may
/// be null; on failure `error` is set and `out` is left untouched.
bool item_from_json(
    const json_value &v, std::unique_ptr<item> &out,
    const std::map<string, std::vector<std::pair<string, string>>> *styles,
    string &error);

/// Clone the item addressed by `path` (JSON round-trip = universal deep
/// copy for every kind) and insert the copy right after it inside the
/// same band, offset by 10pt in both axes. `new_path` receives the copy's
/// path.
bool model_duplicate_item(report_model &m, const string &path,
                            string &new_path, string &error);

/// Remove the band or item addressed by `path` from its parent container.
bool model_remove(report_model &m, const string &path, string &error);

/// Reorder the item addressed by `path` inside its band's item list so it
/// paints above (dir="front") or below (dir="back") its siblings. The
/// render backends draw items in list order, so this controls z-order.
bool model_move_item(report_model &m, const string &path, const string &dir,
                        string &error);

/// Move the item addressed by `path` (an "items[i]" leaf) into the band
/// addressed by `band_path`, appending it at the end of that band's item
/// list. The item keeps its size and gets the given top-left position
/// relative to the target band. Moving inside the same band is allowed
/// (equivalent to a reorder + setGeometry).
bool model_move_item_to_band(report_model &m, const string &path,
                                const string &band_path, double x, double y,
                                string &error);

/// Swap the band addressed by `path` (a "bands[i]" segment, page-level or
/// nested inside a SubDetailBand) with its neighbour in direction "up" or
/// "down", then recompute the accumulated y offsets of its container
/// (y = prefix sum of the sibling heights, the serialisation invariant).
/// Fails when the band is already at the container edge.
bool model_move_band(report_model &m, const string &path, const string &dir,
                        string &error);

/// Insert or replace the named data connection (from its JSON object form).
bool model_set_connection(report_model &m, const json_value &v,
                            string &error);

/// Remove the named data connection.
bool model_remove_connection(report_model &m, const string &name,
                                string &error);

/// Insert or replace the named query (from its JSON object form).
bool model_set_query(report_model &m, const json_value &v, string &error);

/// Remove the named query.
bool model_remove_query(report_model &m, const string &name, string &error);

/// Replace the global script list (JSON array of strings) or edit one
/// script ({"index": n, "text": ...}, 1-based; index size+1 appends).
bool model_set_scripts(report_model &m, const json_value &v, string &error);

/// The designer schema: property tables for every item kind, band types,
/// item kinds, shape/chart types and barcode symbologies, as a JSON value.
/// Drives the front-end property inspector without hard-coding the model.
void model_schema_json(json_value &out);

} // namespace scheda

#endif /* SCHEDA_MODEL_REPORT_JSON_HPP_ */
