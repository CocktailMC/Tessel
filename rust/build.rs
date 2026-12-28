use std::path::Path;

fn main() {
    println!("cargo:rerun-if-env-changed=TESSEL_LIB_DIR");
    let dir = std::env::var("TESSEL_LIB_DIR").unwrap_or_else(|_| {
        let root = Path::new(env!("CARGO_MANIFEST_DIR"));
        let hint = root.join("tessel-libdir.txt");
        let path = if hint.is_file() {
            println!("cargo:rerun-if-changed={}", hint.display());
            let relative =
                std::fs::read_to_string(hint).expect("read installed Tessel library path");
            root.join(relative.trim_end())
        } else {
            root.join("../build")
        };
        path.display().to_string()
    });
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
        println!("cargo:rustc-link-arg=-Wl,-rpath,{dir}");
    }
    println!("cargo:rustc-link-search=native={dir}");
    println!("cargo:rustc-link-lib=dylib=tessel_flow");
    if std::env::var_os("CARGO_FEATURE_NATIVE").is_some() {
        println!("cargo:rustc-link-lib=dylib=tessel");
    }
}
