//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        MainWindow.xaml.cs
/// \brief       WPF demo: embed the scheda designer and the interactive
///              preview in a WebView2 control hosted by a WPF window.
///
///              The designer server runs as the scheda_designer.exe
///              child process (started from the demo's own directory);
///              the preview is rendered by the engine through the C ABI
///              (see SchedaInterop.cs) and loaded with NavigateToString.
///
///              One toggle button, two modes: a click switches to the
///              other one, and the label always names the mode a click
///              switches to. A failed switch leaves the mode untouched.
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
using System.Diagnostics;
using System.IO;
using System.Windows;
using Microsoft.Web.WebView2.Core;

namespace SchedaGuiWpf
{
    public partial class MainWindow : Window
    {
        private const int DesignerPort = 8090;

        /// <summary>Designer server child process; null while stopped.</summary>
        private Process _designer;

        /// <summary>false = designer shown, true = preview shown.</summary>
        private bool _inPreview;

        public MainWindow()
        {
            InitializeComponent();
        }

        /// <summary>
        /// Initialise WebView2 against the installed runtime and open the
        /// designer right away so the demo shows something immediately.
        /// </summary>
        private async void OnLoaded(object sender, RoutedEventArgs e)
        {
            try
            {
                await WebView.EnsureCoreWebView2Async();
            }
            catch (Exception ex)
            {
                SetStatus("WebView2 initialisation failed: " + ex.Message);
                return;
            }
            OpenDesigner();
        }

        /// <summary>
        /// One button, two modes: a click switches to the other one.
        /// </summary>
        private void OnToggle(object sender, RoutedEventArgs e)
        {
            if (_inPreview)
                OpenDesigner();
            else
                OpenPreview();
        }

        private void OnClosed(object sender, EventArgs e)
        {
            StopDesigner();
            WebView.Dispose();
        }

        private void OpenDesigner()
        {
            if (!StartDesigner())
            {
                SetStatus("Failed to start the designer server");
                return;
            }
            string url = $"http://127.0.0.1:{DesignerPort}/";
            WebView.CoreWebView2.Navigate(url);
            SetStatus("Designer: " + url);
            SetMode(false);
        }

        private void OpenPreview()
        {
            string html = SchedaInterop.DemoPreviewHtml(out string error);
            if (html == null)
            {
                SetStatus("Preview failed: " + error);
                return;
            }
            WebView.CoreWebView2.NavigateToString(html);
            SetStatus("Interactive preview rendered by the engine");
            SetMode(true);
        }

        /// <summary>
        /// Spawn scheda_designer.exe from the demo's own directory
        /// (mirrors the Windows branch of scheda_gui_helpers.cpp:
        /// window-less child process, terminated on stop).
        /// </summary>
        private bool StartDesigner()
        {
            StopDesigner();

            string exe = Path.Combine(AppContext.BaseDirectory,
                                      "scheda_designer.exe");
            if (!File.Exists(exe))
                return false;
            try
            {
                _designer = Process.Start(new ProcessStartInfo
                {
                    FileName = exe,
                    Arguments = $"{DesignerPort} \"designer_out\"",
                    WorkingDirectory = AppContext.BaseDirectory,
                    UseShellExecute = false,
                    CreateNoWindow = true,
                });
                return _designer != null;
            }
            catch
            {
                return false;
            }
        }

        private void StopDesigner()
        {
            if (_designer == null)
                return;
            try
            {
                if (!_designer.HasExited)
                    _designer.Kill();
            }
            catch
            {
                // The process is already gone; nothing to clean up.
            }
            _designer.Dispose();
            _designer = null;
        }

        private void SetStatus(string text)
        {
            StatusText.Text = text;
        }

        /// <summary>
        /// Mirror the current mode: the toggle label always names the
        /// mode a click switches to.
        /// </summary>
        private void SetMode(bool preview)
        {
            _inPreview = preview;
            ToggleBtn.Content = preview ? "Designer (embedded)"
                                        : "Preview (engine)";
        }
    }
}
