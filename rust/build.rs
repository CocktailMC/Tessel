fn main() {
    println!("cargo:rerun-if-env-changed=TESSEL_LIB_DIR");
    let dir = std::env::var("TESSEL_LIB_DIR")
        .unwrap_or_else(|_| format!("{}/../build", env!("CARGO_MANIFEST_DIR")));
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
        println!("cargo:rustc-link-arg=-Wl,-rpath,{dir}");
    }
    println!("cargo:rustc-link-search=native={dir}");
    println!("cargo:rustc-link-lib=dylib=tessel_flow");
    if std::env::var_os("CARGO_FEATURE_NATIVE").is_some() {
        println!("cargo:rustc-link-lib=dylib=tessel");
    }
}
