//! Synchronous main-thread API for Cocktail Tessel. Colors use 0xRRGGBB.
use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::marker::PhantomData;
use std::panic::{AssertUnwindSafe, catch_unwind, resume_unwind};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Rect(pub f32, pub f32, pub f32, pub f32);
#[repr(i32)]
#[derive(Clone, Copy)]
pub enum Align {
    Left,
    Center,
    Right,
}

type Raw = *mut c_void;
unsafe extern "C" {
    fn ct_run(
        title: *const c_char,
        w: c_int,
        h: c_int,
        font: *const c_char,
        draw: extern "C" fn(Raw, Raw),
        data: Raw,
    ) -> c_int;
    fn ct_error() -> *const c_char;
    fn ct_width(f: Raw) -> c_int;
    fn ct_height(f: Raw) -> c_int;
    fn ct_backend(f: Raw) -> *const c_char;
    fn ct_quit(f: Raw);
    fn ct_fill(f: Raw, r: Rect, rgb: u32);
    fn ct_fill_rounded(f: Raw, r: Rect, rgb: u32, radius: f32);
    fn ct_text(f: Raw, r: Rect, text: *const c_char, px: c_int, rgb: u32, align: c_int);
    fn ct_button(f: Raw, id: u64, r: Rect, label: *const c_char) -> c_int;
}

pub struct Frame<'a>(Raw, PhantomData<&'a mut ()>);
impl Frame<'_> {
    pub fn width(&self) -> i32 {
        unsafe { ct_width(self.0) }
    }
    pub fn height(&self) -> i32 {
        unsafe { ct_height(self.0) }
    }
    pub fn backend(&self) -> &str {
        unsafe { CStr::from_ptr(ct_backend(self.0)) }
            .to_str()
            .unwrap_or("unknown")
    }
    pub fn quit(&self) {
        unsafe { ct_quit(self.0) }
    }
    pub fn fill(&self, r: Rect, rgb: u32) {
        unsafe { ct_fill(self.0, r, rgb) }
    }
    pub fn fill_rounded(&self, r: Rect, rgb: u32, radius: f32) {
        unsafe { ct_fill_rounded(self.0, r, rgb, radius) }
    }
    pub fn text(&self, r: Rect, text: &str, px: i32, rgb: u32, align: Align) {
        let s = CString::new(text).expect("embedded NUL");
        unsafe { ct_text(self.0, r, s.as_ptr(), px, rgb, align as i32) }
    }
    pub fn button(&self, id: u64, r: Rect, label: &str) -> bool {
        let s = CString::new(label).expect("embedded NUL");
        unsafe { ct_button(self.0, id, r, s.as_ptr()) != 0 }
    }
}

struct State<F> {
    draw: F,
    panic: Option<Box<dyn std::any::Any + Send>>,
}
extern "C" fn dispatch<F: FnMut(Frame<'_>)>(raw: Raw, data: Raw) {
    // ct_run invokes this synchronously and never retains the state pointer.
    let s = unsafe { &mut *data.cast::<State<F>>() };
    if let Err(payload) = catch_unwind(AssertUnwindSafe(|| (s.draw)(Frame(raw, PhantomData)))) {
        s.panic = Some(payload);
        unsafe { ct_quit(raw) }
    }
}

/// Run one window on the main thread until closed.
pub fn run<F: FnMut(Frame<'_>)>(
    title: &str,
    w: i32,
    h: i32,
    font: &str,
    draw: F,
) -> Result<(), String> {
    let title = CString::new(title).map_err(|e| e.to_string())?;
    let font = CString::new(font).map_err(|e| e.to_string())?;
    let mut state = State { draw, panic: None };
    let rc = unsafe {
        ct_run(
            title.as_ptr(),
            w,
            h,
            font.as_ptr(),
            dispatch::<F>,
            (&raw mut state).cast(),
        )
    };
    if let Some(payload) = state.panic {
        resume_unwind(payload)
    }
    if rc != 0 {
        return Err(unsafe { CStr::from_ptr(ct_error()) }
            .to_string_lossy()
            .into_owned());
    }
    Ok(())
}

#[test]
fn invalid_dimensions() {
    assert!(run("test", 0, 1, "", |_| panic!()).is_err());
}
