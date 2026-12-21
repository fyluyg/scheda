//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        build.rs
/// \brief       Tauri build script; the scheda library itself is NOT
///              linked here — it is loaded at run time with libloading
///              (see src/scheda.rs), so the binary stays relocatable.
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
fn main() {
    tauri_build::build()
}
