//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.js
/// \brief       Tauri demo front end logic: single toggle button
///              switching between the designer iframe and the engine
///              preview (rendered by the Rust render_preview command).
///              A failed switch leaves the mode untouched.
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
const { invoke } = window.__TAURI__;

const toggleBtn = document.getElementById('toggle');
const statusEl = document.getElementById('status');
const designerEl = document.getElementById('designer');
const previewEl = document.getElementById('preview');

// false = designer shown, true = preview shown.
let inPreview = false;
let previewSrc = '';

function setStatus(text) {
  statusEl.textContent = text;
}

// Mirror the current mode: the toggle label always names the mode a
// click switches to.
function setMode(preview) {
  inPreview = preview;
  designerEl.hidden = preview;
  previewEl.hidden = !preview;
  toggleBtn.textContent = preview ? 'Designer (embedded)'
                                  : 'Preview (engine)';
}

toggleBtn.addEventListener('click', async () => {
  if (inPreview) {
    // Switching back needs no request: the designer is already up.
    setMode(false);
    setStatus('Designer: http://127.0.0.1:8090/');
    return;
  }
  try {
    const html = await invoke('render_preview');
    if (previewSrc)
      URL.revokeObjectURL(previewSrc);
    // The preview document is self-contained; a blob URL feeds it to
    // the iframe without touching the page's own origin.
    previewSrc = URL.createObjectURL(new Blob([html], { type: 'text/html' }));
    previewEl.src = previewSrc;
    setMode(true);
    setStatus('Interactive preview rendered by the engine');
  } catch (e) {
    setStatus('Preview failed: ' + e);
  }
});
