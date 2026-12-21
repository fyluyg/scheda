//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        c_api_export.cpp
/// \brief       C ABI: SVG/HTML/PDF/PNG export, printing, HTML strings.
///
///              Split from c_api.cpp (batch 3): the four file exporters,
///              the `lp`-based print spooler and the in-memory HTML /
///              preview HTML accessors.
///
/// \version     v0.3.2
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | Facade + Template Method refactor: the
///                              run_export lifecycle template collapses
///                              the guard/hook/try-catch boilerplate of
///                              every exporter, and the render_*_via
///                              factory helpers bind the built-in
///                              backends to the report's runtime options;
///                              behaviour unchanged
/// 2026-12-16 | 0.3.0 | fylu | sc_report_render_preview_html_page:
///                              single-page preview document accessor
///                              (O(one page) memory/transfer)
/// 2026-12-18 | 0.3.1 | fylu | Print spooler folded into
///                              common/plat/plat_util.hpp (print_pdf,
///                              temp-dir spool path)
/// 2026-12-18 | 0.3.2 | fylu | File I/O + SVG page-path joins folded
///                              into common (plat::write_file/join)
//********************************************************************
#include "bindings/c_api_internal.hpp"

#include "plat/plat_util.hpp"

#include <cmath>
#include <exception>
#include <string>

#include "backends/cairo_backend.hpp"
#include "backends/html_backend.hpp"
#include "backends/pdf_backend.hpp"
#include "backends/png_backend.hpp"
#include "backends/svg_backend.hpp"
#include "data/json.hpp"

// PDF/A-2b default for the two built-in PDF exporters. The compile-time
// switch (SCHEDA_PDF_PDFA) turns the archive format on for every export;
// the per-report runtime switch (sc_report_set_pdfa) ORs into it, and the
// cairo variant is unaffected (libcairo emits no OutputIntent).
#ifdef SCHEDA_PDF_PDFA
#define SCHEDA_PDFA_DEFAULT true
#else
#define SCHEDA_PDFA_DEFAULT false
#endif

namespace {

/// Fire the before-export hook; SC_OK when unregistered. A non-zero hook
/// return aborts the export before anything is written and is passed
/// through to the caller.
int fire_before_export(sc_report_t report, const char *format)
{
    if (report->hooks.before_export == nullptr)
        return SC_OK;
    const int rc = report->hooks.before_export(
        report, format, report->hooks_user_data);
    if (rc != SC_OK)
    {
        report->last_error = std::string("before_export hook aborted (") +
                             format + ")";
    }
    return rc;
}

/// Fire the after-export hook once the payload was produced successfully;
/// a non-zero return turns the export result into a failure (for file
/// exports the files are already written by then) and is passed through.
int fire_after_export(sc_report_t report, const char *format)
{
    if (report->hooks.after_export == nullptr)
        return SC_OK;
    const int rc = report->hooks.after_export(
        report, format, report->hooks_user_data);
    if (rc != SC_OK)
    {
        report->last_error = std::string("after_export hook returned (") +
                             format + ")";
    }
    return rc;
}

/// Run the registered HTML post-processor (0.17.0) over an assembled
/// document; `path` is the export target (NULL for string accessors).
/// Returns the replacement document, or the original when no processor
/// is registered / the processor returns NULL.
std::string process_html(sc_report_t report, const char *format,
                         std::string html, const char *path)
{
    if (report->html_processor.process == nullptr)
        return html;
    const char *repl = report->html_processor.process(
        report, format, html.data(), html.size(), path,
        report->html_processor_user_data);
    if (repl == nullptr)
        return html;
    return std::string(repl);
}

/// Shared precondition guard for every exporter: the report must be
/// non-null and already rendered.
int check_exportable(sc_report_t report, const char *verb)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    if (!report->rendered)
    {
        report->last_error = std::string("call sc_report_render before ") +
                             verb;
        return SC_ERR_INVALID_ARG;
    }
    return SC_OK;
}

/// Export lifecycle (Template Method): guard, before-export hook, the
/// payload production, after-export hook and the uniform failure
/// reporting. `produce` returns SC_OK when the backend step succeeded.
template <typename Produce>
int run_export(sc_report_t report, const char *format, const char *verb,
               const char *failure, int failure_code, Produce produce)
{
    const int guard = check_exportable(report, verb);
    if (guard != SC_OK)
        return guard;
    try
    {
        const int hook_rc = fire_before_export(report, format);
        if (hook_rc != SC_OK)
            return hook_rc;
        const int rc = produce();
        if (rc != SC_OK)
            return rc;
        return fire_after_export(report, format);
    }
    catch (...)
    {
        report->last_error = failure;
        return failure_code;
    }
}

/// String-accessor variant of the export lifecycle: fills the given
/// cache and returns its C pointer, or nullptr on any failure.
/// `produce` fills and returns the report's cache string.
template <typename Produce>
const char *run_string_export(sc_report_t report, const char *format,
                              const char *failure, Produce produce)
{
    if (report == nullptr || !report->rendered)
        return nullptr;
    try
    {
        if (fire_before_export(report, format) != SC_OK)
            return nullptr;
        const std::string &cache = produce();
        if (fire_after_export(report, format) != SC_OK)
            return nullptr;
        return cache.c_str();
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return nullptr;
    }
    catch (...)
    {
        report->last_error = failure;
        return nullptr;
    }
}

/// Factory helpers (Facade): render with the built-in backends bound to
/// the report's runtime options (CJK font path, PDF/A switch, the HTML
/// post-processor), so exporters stop repeating the option chains.
std::string render_pdf_via(const sc_report_t report, bool honor_pdfa)
{
    return scheda::render_pdf(report->result, report->cjk_font_path,
                              honor_pdfa &&
                                  (report->pdfa || SCHEDA_PDFA_DEFAULT));
}

std::string render_html_via(const sc_report_t report, const char *format,
                            const char *path)
{
    return process_html(report, format, scheda::render_html(report->result),
                        path);
}

std::string render_preview_html_via(const sc_report_t report,
                                    const char *format, const char *path)
{
    return process_html(report, format,
                        scheda::render_preview_html(report->result), path);
}

/// Single-page preview factory: same pipeline, but the backend emits only
/// `page_index` (0-based) into the document.
std::string render_preview_html_page_via(const sc_report_t report,
                                         const char *format,
                                         const char *path, int page_index)
{
    return process_html(report, format,
                        scheda::render_preview_html_page(report->result,
                                                         page_index),
                        path);
}

} // namespace

extern "C" {

int sc_report_set_pdfa(sc_report_t report, int enable)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    report->pdfa = (enable != 0);
    return SC_OK;
}

int sc_report_export_svg(sc_report_t report, const char *dir,
                         const char *base_name)
{
    using namespace scheda::capi_detail;

    if (dir == nullptr)
        return SC_ERR_INVALID_ARG;
    return run_export(report, "svg", "export", "unknown error exporting SVG",
                      SC_ERR_IO, [&]() -> int {
        const std::string base =
            (base_name != nullptr && base_name[0] != '\0') ? base_name
                                                           : "page";
        int n = 0;
        for (const scheda::rendered_page &page : report->result.pages)
        {
            ++n;
            const std::string path = scheda::plat::join(
                dir, base + "_" + std::to_string(n) + ".svg");
            if (!scheda::plat::write_file(path, scheda::render_svg(page)))
            {
                report->last_error = "failed to write " + path;
                return SC_ERR_IO;
            }
        }
        return SC_OK;
    });
}

int sc_report_export_pdf(sc_report_t report, const char *path)
{
    using namespace scheda::capi_detail;

    if (path == nullptr)
        return SC_ERR_INVALID_ARG;
    return run_export(report, "pdf", "export", "unknown error exporting PDF",
                      SC_ERR_IO, [&]() -> int {
        if (!scheda::plat::write_file(path, render_pdf_via(report, true)))
        {
            report->last_error = "failed to write ";
            report->last_error += path;
            return SC_ERR_IO;
        }
        return SC_OK;
    });
}

int sc_report_export_png(sc_report_t report, const char *dir, int dpi,
                         const char *base_name)
{
    if (dir == nullptr)
        return SC_ERR_INVALID_ARG;
    const double scale = (dpi > 0 ? dpi : 96) / 72.0;
    return run_export(report, "png", "export", "unknown error exporting PNG",
                      SC_ERR_IO, [&]() -> int {
        const std::string base =
            (base_name != nullptr && base_name[0] != '\0') ? base_name
                                                           : "page";
        int n = 0;
        for (const scheda::rendered_page &page : report->result.pages)
        {
            ++n;
            const std::string path = std::string(dir) + "/" + base + "_" +
                                     std::to_string(n) + ".png";
            if (!scheda::render_png_page(page, scale,
                                         report->cjk_font_path,
                                         report->png_font_path, path))
            {
                report->last_error = "failed to write " + path;
                return SC_ERR_IO;
            }
        }
        return SC_OK;
    });
}

int sc_report_export_html(sc_report_t report, const char *path)
{
    using namespace scheda::capi_detail;

    if (path == nullptr)
        return SC_ERR_INVALID_ARG;
    return run_export(report, "html", "export",
                      "unknown error exporting HTML", SC_ERR_IO,
                      [&]() -> int {
        if (!scheda::plat::write_file(
                path, render_html_via(report, "html", path)))
        {
            report->last_error = "failed to write ";
            report->last_error += path;
            return SC_ERR_IO;
        }
        return SC_OK;
    });
}

int sc_report_print(sc_report_t report, const char *options_json)
{
    using namespace scheda::capi_detail;

    std::string printer;
    long copies = 1;
    bool dry_run = false;
    std::string output;
    if (options_json != nullptr && options_json[0] != '\0')
    {
        scheda::json_value opts;
        std::string jerr;
        if (!scheda::json_parse(options_json, opts, jerr) || !opts.is_object())
        {
            report->last_error = "invalid print options JSON: " + jerr;
            return SC_ERR_INVALID_ARG;
        }
        const auto get_str = [&](const char *key) -> std::string {
            const auto it = opts.object.find(key);
            return it != opts.object.end() &&
                           it->second.type == scheda::json_value::kind::string
                       ? it->second.string_value
                       : std::string();
        };
        const auto get_num = [&](const char *key, double dflt) -> double {
            const auto it = opts.object.find(key);
            return it != opts.object.end() &&
                           it->second.type == scheda::json_value::kind::number
                       ? it->second.number
                       : dflt;
        };
        const auto get_bool = [&](const char *key, bool dflt) -> bool {
            const auto it = opts.object.find(key);
            return it != opts.object.end() &&
                           it->second.type == scheda::json_value::kind::boolean
                       ? it->second.boolean
                       : dflt;
        };
        printer = get_str("printer");
        {
            // double → long is UB for NaN/Inf/out-of-range values: validate
            // before casting (mirrors the port field check in model_edit).
            const double n = get_num("copies", 1.0);
            copies = std::isfinite(n) && n >= 1.0 && n <= 2147483647.0
                         ? static_cast<long>(n)
                         : 0;
        }
        dry_run = get_bool("dryRun", false);
        output = get_str("output");
    }
    if (copies < 1)
    {
        report->last_error = "print copies must be >= 1";
        return SC_ERR_INVALID_ARG;
    }

    return run_export(report, "print", "print", "unknown error printing",
                      SC_ERR_PRINT, [&]() -> int {
        // Spool as PDF: the spooler handles all further conversion.
        const std::string pdf = render_pdf_via(report, false);
        if (pdf.empty())
        {
            report->last_error = "PDF spool generation failed";
            return SC_ERR_IO;
        }
        std::string path = output;
        if (path.empty())
        {
            // Per-platform temp dir (plat::temp_dir): %TEMP% on Windows,
            // /tmp on POSIX.
            path = scheda::plat::join(
                scheda::plat::temp_dir(),
                dry_run ? "scheda_print_dryrun.pdf"
                        : "scheda_print_spool.pdf");
        }
        if (!scheda::plat::write_file(path, pdf))
        {
            report->last_error = "failed to write " + path;
            return SC_ERR_IO;
        }
        if (dry_run)
            return SC_OK;

        // print_pdf: the shell's "print"/"printto" verb on Windows
        // (asynchronous, `copies` is a driver concern), `lp` on POSIX
        // (waited, exit status reported).
        std::string perr;
        if (scheda::plat::print_pdf(path, printer,
                                    static_cast<int>(copies), perr) != 0)
        {
            report->last_error = perr.empty() ? "print failed" : perr;
            return SC_ERR_PRINT;
        }
        return SC_OK;
    });
}

const char *sc_report_render_html_string(sc_report_t report)
{
    return run_string_export(report, "html_string",
                             "unknown error rendering HTML",
                             [&]() -> const std::string & {
        report->html_cache =
            render_html_via(report, "html_string", nullptr);
        return report->html_cache;
    });
}

int sc_report_export_preview_html(sc_report_t report, const char *path)
{
    using namespace scheda::capi_detail;

    if (path == nullptr)
        return SC_ERR_INVALID_ARG;
    return run_export(report, "preview_html", "export",
                      "unknown error exporting preview HTML", SC_ERR_IO,
                      [&]() -> int {
        if (!scheda::plat::write_file(path, render_preview_html_via(report,
                                                      "preview_html", path)))
        {
            report->last_error = "failed to write ";
            report->last_error += path;
            return SC_ERR_IO;
        }
        return SC_OK;
    });
}

const char *sc_report_render_preview_html_string(sc_report_t report)
{
    return run_string_export(report, "preview_html_string",
                             "unknown error rendering preview HTML",
                             [&]() -> const std::string & {
        report->preview_cache =
            render_preview_html_via(report, "preview_html_string", nullptr);
        return report->preview_cache;
    });
}

const char *sc_report_render_preview_html_page(sc_report_t report,
                                               int page_index)
{
    if (report == nullptr)
    {
        return nullptr;
    }

    if (!report->rendered)
    {
        report->last_error =
            "call sc_report_render before rendering preview HTML";
        return nullptr;
    }

    if (page_index < 0 ||
        page_index >= static_cast<int>(report->result.pages.size()))
    {
        report->last_error = "page index out of range";
        return nullptr;
    }

    return run_string_export(report, "preview_html_string",
                             "unknown error rendering preview HTML",
                             [&]() -> const std::string &
                             {
                                 report->preview_cache = render_preview_html_page_via(
                                     report, "preview_html_string", nullptr, page_index);
                                 return report->preview_cache;
                             });
}

const char *sc_report_version(void)
{
    return SCHEDA_VERSION_STRING;
}

int sc_report_export_pdf_string(sc_report_t report, const char **out,
                                size_t *out_len)
{
    if (out == nullptr || out_len == nullptr)
    {
        return SC_ERR_INVALID_ARG;
    }
    return run_export(report, "pdf_string", "export",
                      "unknown error rendering PDF", SC_ERR_IO,
                      [&]() -> int
                      {
                          report->export_cache = render_pdf_via(report, true);
                          *out = report->export_cache.data();
                          *out_len = report->export_cache.size();
                          return SC_OK;
                      });
}

int sc_report_export_pdf_string_cairo(sc_report_t report, const char **out,
                                      size_t *out_len)
{
    if (out == nullptr || out_len == nullptr)
    {
        return SC_ERR_INVALID_ARG;
    }
    return run_export(report, "pdf_string_cairo", "export",
                      "unknown error rendering PDF (cairo)", SC_ERR_IO,
                      [&]() -> int
                      {
                          scheda::string error;
                          if (!scheda::render_pdf_cairo(report->result,
                                                        report->cjk_font_path,
                                                        report->export_cache, error))
                          {
                              report->last_error = error;
                              return SC_ERR_NOT_IMPLEMENTED;
                          }
                          *out = report->export_cache.data();
                          *out_len = report->export_cache.size();
                          return SC_OK;
                      });
}

int sc_report_export_svg_string(sc_report_t report, int page_index,
                                const char **out)
{
    if (out == nullptr)
    {
        return SC_ERR_INVALID_ARG;
    }
    const int guard = check_exportable(report, "export");
    if (guard != SC_OK)
    {
        return guard;
    }
    if (page_index < 0 ||
        page_index >= static_cast<int>(report->result.pages.size()))
    {
        report->last_error = "page index out of range";
        return SC_ERR_INVALID_ARG;
    }
    return run_export(report, "svg_string", "export",
                      "unknown error rendering SVG", SC_ERR_IO,
                      [&]() -> int
                      {
                          report->export_cache =
                              scheda::render_svg(report->result.pages[page_index]);
                          *out = report->export_cache.c_str();
                          return SC_OK;
                      });
}

int sc_report_export_png_string(sc_report_t report, int page_index, int dpi,
                                const char **out, size_t *out_len)
{
    if (out == nullptr || out_len == nullptr)
    {
        return SC_ERR_INVALID_ARG;
    }
    const int guard = check_exportable(report, "export");
    if (guard != SC_OK)
        return guard;
    if (page_index < 0 ||
        page_index >= static_cast<int>(report->result.pages.size()))
    {
        report->last_error = "page index out of range";
        return SC_ERR_INVALID_ARG;
    }
    return run_export(report, "png_string", "export",
                      "unknown error rendering PNG", SC_ERR_IO,
                      [&]() -> int
                      {
                          const double scale = (dpi > 0 ? dpi : 96) / 72.0;
                          int w = 0;
                          int h = 0;
                          std::vector<unsigned char> rgba;
                          if (!scheda::render_png_pixels(report->result.pages[page_index],
                                                         scale, report->cjk_font_path,
                                                         report->png_font_path, w, h, rgba))
                          {
                              report->last_error = "invalid PNG scale";
                              return SC_ERR_INVALID_ARG;
                          }
                          const std::vector<unsigned char> png =
                              scheda::encode_png(w, h, rgba.data());
                          report->export_cache.assign(
                              reinterpret_cast<const char *>(png.data()), png.size());
                          *out = report->export_cache.data();
                          *out_len = report->export_cache.size();
                          return SC_OK;
                      });
}

int sc_report_export_png_string_cairo(sc_report_t report, int page_index,
                                      int dpi, const char **out,
                                      size_t *out_len)
{
    if (out == nullptr || out_len == nullptr)
        return SC_ERR_INVALID_ARG;
    const int guard = check_exportable(report, "export");
    if (guard != SC_OK)
        return guard;
    if (page_index < 0 ||
        page_index >= static_cast<int>(report->result.pages.size()))
    {
        report->last_error = "page index out of range";
        return SC_ERR_INVALID_ARG;
    }
    const int effective_dpi = (dpi > 0 ? dpi : 96);
    return run_export(report, "png_string_cairo", "export",
                      "unknown error rendering PNG (cairo)", SC_ERR_IO,
                      [&]() -> int {
        scheda::string error;
        std::vector<unsigned char> png;
        if (!scheda::render_png_cairo(report->result,
                                      static_cast<std::size_t>(page_index),
                                      report->cjk_font_path, effective_dpi,
                                      png, error))
        {
            report->last_error = error;
            return SC_ERR_NOT_IMPLEMENTED;
        }
        report->export_cache.assign(
            reinterpret_cast<const char *>(png.data()), png.size());
        *out = report->export_cache.data();
        *out_len = report->export_cache.size();
        return SC_OK;
    });
}

} // extern "C"
