//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        qt_demo.cpp
/// \brief       Qt demo: embed the scheda designer and the interactive
///              preview in a QWebView.
///
///              Build: Qt 5.15+ or Qt 6 with the WebView module (Linux:
///              qt6-webview-dev; Windows: the Qt installer's Qt WebView
///              component - Qt 6.12 no longer ships Qt WebEngine). On
///              Windows the backend is the system WebView2 runtime, the
///              same engine as the win32/MFC demos. The designer server
///              runs in-process on a background thread on POSIX and is
///              spawned as scheda_designer.exe on Windows (see
///              scheda_gui_helpers.cpp). The preview shows the loaded
///              template through the designer's /api/preview_html
///              document (a blank A4 page when no template is loaded).
///
/// \version     v0.4.0
/// \author      fylu
/// \date        2026-12-19
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | Single toggle button replaces the
///                            Designer/Preview pair; its label names
///                            the mode a click switches to
/// 2026-12-19 | 0.3.0 | fylu | onPreview shows the template the designer
///                            currently holds (engine-rendered
///                            /api/preview_html, whose Print button goes
///                            through the native /api/print channel)
///                            instead of the fixed built-in demo report;
///                            no template loaded = empty page;
///                            onDesigner no longer re-spawns the server
///                            on every switch: the loaded template
///                            survives Designer/Preview toggling
/// 2026-12-19 | 0.3.1 | fylu | onPreview always navigates to
///                            /api/preview_html (waits for the listen
///                            port first): with no template loaded the
///                            engine renders an empty report - a blank
///                            A4 page with the preview toolbar
/// 2026-12-19 | 0.3.2 | fylu | onDesigner waits for the listen port
///                            before navigating (the first paint used to
///                            be a connection-refused error page)
/// 2026-12-19 | 0.4.0 | fylu | QWebEngineView replaced by QWebView: Qt
///                            6.12 ships no WebEngine package and the
///                            platform WebView (WebView2 on Windows)
///                            needs nothing extra to install; Qt 6.12
///                            turned QWebView into a QWindow, hosted
///                            through QWidget::createWindowContainer
//********************************************************************
#include "scheda_gui_helpers.hpp"

#include "scheda_icon.h" // embedded icon: icon_png_data/icon_png_size

#include <QApplication>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QMainWindow>
#include <QPixmap>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>
#include <QUrl>
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
// Qt 6.12 reworked QWebView into a QWindow (the widget-based class left
// together with the WebEngine package); a window container hosts it in
// the widget hierarchy.
#  include <QWebView>
#  include <QtWebView/qtwebviewfunctions.h> // QtWebView::initialize
#else
// Qt 5.15 .. 6.11: QWebView is a plain QWidget.
#  include <QtWebView/QtWebView>
#endif

namespace
{

const int kDesignerPort = 8090;

class DemoWindow : public QMainWindow
{
public:
    DemoWindow()
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        : m_web(new QWebView())
#else
        : m_web(new QWebView(this))
#endif
    {
        setWindowTitle(QStringLiteral("Scheda Qt Demo"));
        resize(1024, 720);

        // Toolbar: one toggle button switches between designer and
        // preview; its label always names the mode a click switches to.
        QToolBar *bar = addToolBar(QStringLiteral("main"));
        m_toggle = new QPushButton(QStringLiteral("Preview (engine)"), this);
        bar->addWidget(m_toggle);
        connect(m_toggle, &QPushButton::clicked, this, &DemoWindow::onToggle);
        statusBar()->showMessage(QStringLiteral("Ready"));

#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        // QWebView is a QWindow in Qt 6.12: the container widget hosts
        // it inside the window layout.
        setCentralWidget(QWidget::createWindowContainer(m_web, this));
#else
        setCentralWidget(m_web);
#endif
        onDesigner();
    }

    ~DemoWindow() override
    {
        scheda_gui::stop_designer();
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        // createWindowContainer does not own the QWindow: destroy it
        // with the demo window.
        delete m_web;
#endif
    }

private:
    /// One button, two modes: a click switches to the other one.
    void onToggle()
    {
        if (m_in_preview)
        {
            onDesigner();
        }
        else
        {
            onPreview();
        }
    }

    void onDesigner()
    {
        // The designer server survives the designer/preview switches:
        // re-spawning it on every toggle would wipe the loaded template.
        // Start it once (first entry) and reuse it afterwards.
        if (!scheda_gui::designer_server::instance().running() &&
            !scheda_gui::start_designer(kDesignerPort, "designer_out"))
        {
            statusBar()->showMessage(
                QStringLiteral("Failed to start the designer server"));
            return;
        }
        // The child just spawned may still be booting: wait for the
        // listen socket or the first paint is a connection-refused
        // error page (the preview path does the same).
        scheda_gui::wait_port(kDesignerPort, 3000);
        const QString url =
            QString::fromStdString(scheda_gui::designer_url(kDesignerPort));
        m_web->setUrl(QUrl(url));
        statusBar()->showMessage(QStringLiteral("Designer: ") + url);
        m_in_preview = false;
        m_toggle->setText(QStringLiteral("Preview (engine)"));
    }

    void onPreview()
    {
        // Preview the template the designer currently holds, rendered by
        // the engine into its interactive preview document (GET
        // /api/preview_html). Served by the designer itself, so the
        // document's Print button POSTs /api/print same-origin: the
        // native OS print dialog, never the browser's print preview. With
        // no template loaded the engine renders an empty report: a blank
        // A4 page with the same preview toolbar.
        scheda_gui::wait_port(kDesignerPort, 3000);
        const QString url = QString::fromStdString(
            scheda_gui::designer_url(kDesignerPort) + "api/preview_html");
        m_web->setUrl(QUrl(url));
        statusBar()->showMessage(
            QStringLiteral("Preview of the loaded template"));
        m_in_preview = true;
        m_toggle->setText(QStringLiteral("Designer (embedded)"));
    }

    QWebView *m_web;
    QPushButton *m_toggle = nullptr;
    bool m_in_preview = false; ///< false = designer shown, true = preview
};

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    // Window icon decoded from the PNG embedded in libscheda (no icon
    // file is deployed next to the executable).
    app.setWindowIcon(QIcon(QPixmap::fromImage(QImage::fromData(
        scheda::icon_png_data(),
        static_cast<int>(scheda::icon_png_size())))));
    // One-time WebView backend setup; must run before the first
    // QWebView is created.
    QtWebView::initialize();
    DemoWindow window;
    window.show();
    return app.exec();
}
