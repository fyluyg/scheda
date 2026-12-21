//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.rs
/// \brief       gpui demo: a GPU-rendered window paging through the
///              engine's report pages as PNG bitmaps. gpui has no web
///              view widget, so the designer is opened in the system
///              browser instead of being embedded (preview-only demo,
///              same family as the fb/lvgl demos).
///
///              NOTE: written against the gpui 0.2.x API line; the
///              crate moves fast, adapt call signatures when bumping.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | Align with the actual gpui 0.2.2 API:
///                            import gpui::prelude::* (the root does not
///                            re-export the element/fluent traits),
///                            no Button component (styled div + on_click),
///                            no Quit action (on_window_closed -> quit,
///                            subscription kept alive with detach()),
///                            ImageSource::Data replaced by
///                            ImageSource::Image(Arc<Image::from_bytes>),
///                            children() takes one IntoIterator
///                            (chained .child() instead)
//********************************************************************
mod scheda;

use gpui::*;
// The root does not re-export the prelude; the element/fluent traits
// (Styled, InteractiveElement, StatefulInteractiveElement, FluentBuilder,
// ParentElement, Render, ...) live there.
use gpui::prelude::*;

use std::process::{Child, Command};
use std::sync::Arc;

const DESIGNER_PORT: u16 = 8090;

struct DemoView {
    engine: Option<scheda::Engine>,
    page: usize,
    pages: usize,
    png: Option<Vec<u8>>,
    status: SharedString,
    designer: Option<Child>,
}

impl DemoView {
    fn new(cx: &mut Context<Self>) -> Self {
        let mut this = match scheda::Engine::render_demo() {
            Ok((engine, pages)) => Self {
                engine: Some(engine),
                page: 0,
                pages,
                png: None,
                status: SharedString::from("Ready"),
                designer: None,
            },
            Err(e) => Self {
                engine: None,
                page: 0,
                pages: 0,
                png: None,
                status: SharedString::from(format!("engine failed: {e}")),
                designer: None,
            },
        };
        if this.engine.is_some() {
            this.load_page(cx);
        }
        this
    }

    /// Render the current page at 2x for crisp output on HiDPI.
    fn load_page(&mut self, cx: &mut Context<Self>) {
        let Some(engine) = self.engine.as_ref() else {
            return;
        };
        match engine.page_png(self.page, 192) {
            Ok(bytes) => {
                self.png = Some(bytes);
                self.status = SharedString::from(format!(
                    "Page {} of {} — rendered by the engine",
                    self.page + 1,
                    self.pages
                ));
            }
            Err(e) => {
                self.png = None;
                self.status = SharedString::from(format!("render failed: {e}"));
            }
        }
        cx.notify();
    }

    fn prev(&mut self, _: &ClickEvent, _: &mut Window, cx: &mut Context<Self>) {
        if self.page > 0 {
            self.page -= 1;
            self.load_page(cx);
        }
    }

    fn next(&mut self, _: &ClickEvent, _: &mut Window, cx: &mut Context<Self>) {
        if self.page + 1 < self.pages {
            self.page += 1;
            self.load_page(cx);
        }
    }

    /// Spawn the designer server next to the demo binary and open it in
    /// the system browser (gpui cannot embed a web view).
    fn open_designer(&mut self, _: &ClickEvent, _: &mut Window, cx: &mut Context<Self>) {
        if self.designer.is_none() {
            let exe_name = if cfg!(windows) {
                "scheda_designer.exe"
            } else {
                "scheda_designer"
            };
            let Ok(exe) = std::env::current_exe() else {
                self.status = SharedString::from("designer: cannot locate the demo binary");
                cx.notify();
                return;
            };
            let Some(dir) = exe.parent() else {
                self.status = SharedString::from("designer: cannot locate the demo directory");
                cx.notify();
                return;
            };
            let path = dir.join(exe_name);
            if !path.exists() {
                self.status = SharedString::from(format!(
                    "designer: {} not found next to the demo binary",
                    exe_name
                ));
                cx.notify();
                return;
            }
            match Command::new(&path)
                .args([DESIGNER_PORT.to_string(), String::from("designer_out")])
                .current_dir(dir)
                .spawn()
            {
                Ok(child) => self.designer = Some(child),
                Err(e) => {
                    self.status = SharedString::from(format!("designer: {e}"));
                    cx.notify();
                    return;
                }
            }
        }

        let url = format!("http://127.0.0.1:{DESIGNER_PORT}/");
        let open = if cfg!(windows) {
            Command::new("cmd").args(["/C", "start", &url]).spawn()
        } else {
            Command::new("xdg-open").arg(&url).spawn()
        };
        self.status = match open {
            Ok(_) => SharedString::from(format!("Designer: {url}")),
            Err(e) => SharedString::from(format!(
                "designer is running, but opening the browser failed: {e}"
            )),
        };
        cx.notify();
    }
}

impl Drop for DemoView {
    fn drop(&mut self) {
        if let Some(mut child) = self.designer.take() {
            let _ = child.kill();
            let _ = child.wait();
        }
    }
}

impl Render for DemoView {
    fn render(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let png = self.png.clone();
        let status = self.status.clone();
        let page = self.page;
        let pages = self.pages;

        // gpui 0.2.2 has no Button component: a styled div with on_click
        // is the canonical button (see gpui's painting.rs example). The
        // disabled state is visual only — the actions themselves check
        // the page bounds.
        fn nav_button(
            label: &str,
            enabled: bool,
            cx: &mut Context<DemoView>,
            action: fn(
                &mut DemoView,
                &ClickEvent,
                &mut Window,
                &mut Context<DemoView>,
            ),
        ) -> impl IntoElement {
            let listener = cx.listener(action);
            div()
                .id(SharedString::from(label.to_string()))
                .child(label.to_string())
                .bg(rgb(0xffffff))
                .text_color(rgb(0x1f2937))
                .border_1()
                .border_color(rgb(0xcbd5e1))
                .rounded_md()
                .px_3()
                .py_1()
                .when(enabled, |this| this.on_click(listener))
                .when(!enabled, |this| this.opacity(0.4))
        }

        div()
            .flex()
            .flex_col()
            .size_full()
            .bg(rgb(0xf8fafc))
            .text_color(rgb(0x1f2937))
            .font_family("system-ui")
            .child(
                // Toolbar: page navigation, designer launcher, status.
                div()
                    .flex()
                    .items_center()
                    .gap_2()
                    .px_2()
                    .py_1()
                    .bg(rgb(0xffffff))
                    .border_b_1()
                    .border_color(rgb(0xe5eaf1))
                    .child(nav_button("Prev", page > 0, cx, Self::prev))
                    .child(nav_button(
                        "Next",
                        page + 1 < pages,
                        cx,
                        Self::next,
                    ))
                    .child(nav_button(
                        "Open Designer",
                        true,
                        cx,
                        Self::open_designer,
                    ))
                    .child(
                        div()
                            .ml_auto()
                            .text_sm()
                            .text_color(rgb(0x64748b))
                            .child(status),
                    ),
            )
            .child(
                // Page bitmap: the engine's PNG for the current page.
                div()
                    .flex_1()
                    .justify_center()
                    .items_center()
                    .child(match png {
                        Some(bytes) => img(ImageSource::Image(Arc::new(
                            Image::from_bytes(ImageFormat::Png, bytes),
                        )))
                        .max_h_full()
                        .into_any(),
                        None => div().child("no page rendered").into_any(),
                    }),
            )
    }
}

fn main() {
    Application::new().run(|cx: &mut App| {
        cx.activate(true);
        cx.open_window(
            WindowOptions {
                window_bounds: Some(WindowBounds::Windowed(Bounds::centered(
                    None,
                    size(px(1024.), px(720.)),
                    cx,
                ))),
                titlebar: Some(TitlebarOptions {
                    title: Some(SharedString::from("Scheda gpui Demo")),
                    ..Default::default()
                }),
                ..Default::default()
            },
            |_window, cx| cx.new(|cx| DemoView::new(cx)),
        )
        .unwrap();
        // gpui 0.2.2 has no Quit action: closing the window ends the
        // app through the platform quit routine. The subscription must
        // be detached — dropping it would cancel the callback
        // (Subscription is #[must_use]).
        cx.on_window_closed(|cx| cx.quit()).detach();
    });
}
