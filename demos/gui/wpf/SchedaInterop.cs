//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        SchedaInterop.cs
/// \brief       P/Invoke bindings over the scheda C ABI (scheda.dll) and
///              the preview pipeline for the WPF demo.
///
///              Unlike the C++ demos (which reuse scheda_gui_helpers),
///              this demo drives the engine straight through its C ABI
///              from managed code: load template -> register the "rows"
///              model source -> append rows -> render -> preview HTML
///              string. That is exactly the chain a third-party managed
///              host would run, so it doubles as a live check of how
///              cleanly the ABI crosses the managed/native boundary.
///
///              Memory ownership follows the ABI contract: every string
///              the engine returns is engine-owned and only valid until
///              the next engine call, so it is copied immediately with
///              Marshal.PtrToStringUTF8.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
//********************************************************************
using System;
using System.Runtime.InteropServices;

namespace SchedaGuiWpf
{
    /// <summary>
    /// Minimal scheda C ABI surface needed by the demo, plus the
    /// preview pipeline (the managed twin of demo_preview_html in
    /// demos/gui/common/scheda_gui_helpers.cpp).
    /// </summary>
    internal static class SchedaInterop
    {
        private const string DllName = "scheda.dll";

        // sc_result_t values used here (0 success, negative failure).
        private const int ScOk = 0;

        // SC_COL_STRING / SC_COL_NUMBER column type tags.
        private const int ScColString = 0;
        private const int ScColNumber = 1;

        /// <summary>Column schema entry (sc_datasource_column_t).</summary>
        [StructLayout(LayoutKind.Sequential)]
        private struct ColumnSchema
        {
            [MarshalAs(UnmanagedType.LPUTF8Str)]
            public string name;
            public int type;
        }

        // -- Engine lifecycle -------------------------------------------

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr sc_report_open();

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern void sc_report_close(IntPtr report);

        // -- Template loading -------------------------------------------

        // xml_len 0 means NUL-terminated; LPUTF8Str marshalling hands the
        // engine a UTF-8 NUL-terminated copy.
        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sc_report_load_string(IntPtr report,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string xml, UIntPtr xml_len);

        // -- Model data source ------------------------------------------

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sc_report_add_datasource_model(
            IntPtr report, [MarshalAs(UnmanagedType.LPUTF8Str)] string name,
            [In] ColumnSchema[] columns, int column_count);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sc_datasource_model_add_row_json(
            IntPtr report, [MarshalAs(UnmanagedType.LPUTF8Str)] string name,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string json,
            UIntPtr json_len);

        // -- Rendering ----------------------------------------------------

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sc_report_render(IntPtr report);

        // Returns an engine-owned NUL-terminated UTF-8 string; valid only
        // until the next engine call, so copy it right away.
        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr sc_report_render_preview_html_string(
            IntPtr report);

        // -- Error information --------------------------------------------

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr sc_report_last_error(IntPtr report);

        /// <summary>
        /// Render the demo report to an interactive preview HTML document
        /// through the C ABI. Returns null on failure with `error` set.
        /// </summary>
        internal static string DemoPreviewHtml(out string error)
        {
            error = string.Empty;

            IntPtr report = sc_report_open();
            if (report == IntPtr.Zero)
            {
                error = "sc_report_open failed";
                return null;
            }

            try
            {
                if (sc_report_load_string(report, ReportXml, UIntPtr.Zero)
                    != ScOk)
                {
                    error = LastError(report);
                    return null;
                }

                // Register the model data source before appending rows:
                // the C ABI requires an explicit add_datasource_model
                // (schema) first.
                var cols = new[]
                {
                    new ColumnSchema { name = "name", type = ScColString },
                    new ColumnSchema { name = "qty", type = ScColNumber },
                    new ColumnSchema { name = "price", type = ScColNumber },
                };
                if (sc_report_add_datasource_model(report, "rows", cols,
                                                   cols.Length) != ScOk)
                {
                    error = LastError(report);
                    return null;
                }

                foreach (string row in Rows)
                {
                    if (sc_datasource_model_add_row_json(report, "rows", row,
                                                         UIntPtr.Zero) < 0)
                    {
                        error = LastError(report);
                        return null;
                    }
                }

                if (sc_report_render(report) != ScOk)
                {
                    error = LastError(report);
                    return null;
                }

                IntPtr html = sc_report_render_preview_html_string(report);
                if (html == IntPtr.Zero)
                {
                    error = LastError(report);
                    return null;
                }
                // Copy: the buffer belongs to the engine and dies with the
                // next engine call or sc_report_close.
                return Marshal.PtrToStringUTF8(html);
            }
            finally
            {
                sc_report_close(report);
            }
        }

        /// <summary>
        /// Readable text of the engine's last error (engine-owned, copied
        /// immediately).
        /// </summary>
        private static string LastError(IntPtr report)
        {
            IntPtr p = sc_report_last_error(report);
            return p == IntPtr.Zero ? "unknown error"
                                    : Marshal.PtrToStringUTF8(p);
        }

        /// <summary>
        /// The demo template: page header + data band over "rows" with a
        /// tiled "DRAFT" watermark. Twin of demo_report_xml() in
        /// scheda_gui_helpers.cpp, kept here so the demo is a single
        /// managed binary with no C++ helper involved.
        /// </summary>
        private const string ReportXml = """
            <?xml version="1.0" encoding="UTF-8"?>
            <Report name="GuiDemo">
              <Page width="595" height="842" marginLeft="40" marginTop="40" marginRight="40" marginBottom="40">
                <Watermark text="DRAFT" fontSize="44" angle="-40" opacity="18" tile="true"/>
                <ReportHeader geometry="0,0,515,48">
                  <Text geometry="0,4,515,32" content="Scheda WPF Demo" fontSize="22" bold="true" align="Center"/>
                </ReportHeader>
                <Data datasource="rows" geometry="0,0,515,26">
                  <Text geometry="0,3,300,20" content="$F{name}" fontSize="12"/>
                  <Text geometry="310,3,90,20" content="$F{qty}" fontSize="12" align="Right"/>
                  <Text geometry="410,3,105,20" content="$F{price}" fontSize="12" align="Right"/>
                </Data>
              </Page>
            </Report>
            """;

        /// <summary>Demo rows appended to the model data source.</summary>
        private static readonly string[] Rows =
        {
            """{"name":"Alice","qty":3,"price":19.90}""",
            """{"name":"Bob","qty":1,"price":45.00}""",
            """{"name":"Carol","qty":7,"price":8.25}""",
            """{"name":"Dave","qty":2,"price":99.50}""",
            """{"name":"Erin","qty":5,"price":12.40}""",
        };
    }
}
