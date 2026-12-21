//********************************************************************
// Build script: locate the scheda shared library
// (../../build/lib/libscheda.so, produced by
//  cmake --build build --target scheda_shared) and link it.
//********************************************************************
use std::path::Path;

fn main() {
    let lib_dir = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../build/lib")
        .canonicalize()
        .expect("libscheda.so not found: build it first with \
                 `cmake --build build --target scheda_shared`");

    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-lib=dylib=scheda");
    // Keep the library findable at run time without LD_LIBRARY_PATH.
    println!("cargo:rustc-link-arg=-Wl,-rpath,{}", lib_dir.display());
}
