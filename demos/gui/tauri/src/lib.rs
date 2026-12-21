//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        lib.rs
/// \brief       Tauri demo library: registers the preview command and
///              owns the designer child process for the window's
///              lifetime.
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
mod scheda;

/// Render the demo report to the interactive preview HTML document
/// through the C ABI; the front end loads the string into an iframe
/// via a blob URL.
#[tauri::command]
fn render_preview() -> Result<String, String> {
    let engine = scheda::engine()?;
    engine.preview_html()
}

pub fn run() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![render_preview])
        .setup(|_app| {
            // The front end's designer iframe points at this server.
            if !scheda::start_designer() {
                eprintln!("designer: failed to start (is scheda_designer \
                           next to the demo binary?)");
            }
            Ok(())
        })
        .run(tauri::generate_context!(), |_app, event| {
            if let tauri::RunEvent::Exit = event {
                scheda::stop_designer();
            }
        })
        .expect("error while running tauri application");
}
