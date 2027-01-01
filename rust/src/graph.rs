//! Ownership and typed ports for the v1 graph ABI. Graph results are copied.
//! Recording owns a separate immutable buffer for replay without a second copy.
use std::ffi::{CStr, CString, c_char, c_void};
use std::mem::MaybeUninit;
use std::ptr::NonNull;

type Raw = *mut c_void;
const ABI: u32 = 0x0001_0000;
pub type Result<T> = std::result::Result<T, Error>;

#[derive(Debug)]
pub struct Error {
    pub code: i32,
    pub message: String,
}
impl std::fmt::Display for Error {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(&self.message)
    }
}
impl std::error::Error for Error {}
fn check(status: i32) -> Result<()> {
    if status == 0 {
        return Ok(());
    }
    let message = unsafe { CStr::from_ptr(ctg_error()) }
        .to_string_lossy()
        .into_owned();
    Err(Error {
        code: status,
        message,
    })
}
fn string(s: &str) -> Result<CString> {
    CString::new(s).map_err(|e| Error {
        code: 1,
        message: e.to_string(),
    })
}
macro_rules! handles {
    ($($t:ident),*)=>{$(
        #[repr(C)]
        #[derive(Debug,Clone,Copy)]
        pub struct $t { id:u64 }
    )*};
}
handles!(
    ValueIn,
    ValueOut,
    EventIn,
    EventOut,
    Scope,
    I64EventIn,
    I64EventOut,
    TextValueIn,
    TextValueOut,
    TextEventIn,
    TextEventOut,
    ModelIn,
    ModelOut
);
#[repr(C)]
#[derive(Clone, Copy)]
pub struct ModelFilter {
    pub items: ModelIn,
    pub query: TextValueIn,
    pub out: ModelOut,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct ModelPosition {
    pub scope: Scope,
    pub items: ModelIn,
    pub scroll: I64EventIn,
    pub first: ValueOut,
    pub count: ValueOut,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct KeyedList {
    pub scope: Scope,
    pub items: ModelIn,
    pub first: ValueIn,
    pub scroll: I64EventOut,
    /// Stable item key, independent of the current display index.
    pub activate: I64EventOut,
}
/// Chinese search results with a stable selection in the original model.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct SearchPanel {
    pub list: KeyedList,
    pub source: ModelIn,
    pub selected: ValueIn,
    pub summary: TextValueOut,
    pub selection: TextValueOut,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct TextField {
    pub scope: Scope,
    pub value: TextValueOut,
    pub inserted: TextEventOut,
    pub submit: EventOut,
}
#[repr(C)]
pub struct TextLength {
    pub input: TextValueIn,
    pub out: ValueOut,
}
#[repr(C)]
pub struct LastText {
    pub input: TextEventIn,
    pub value: TextValueOut,
}
#[repr(C)]
pub struct CountText {
    pub input: TextEventIn,
    pub value: ValueOut,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct List {
    pub scope: Scope,
    pub first: ValueIn,
    pub scroll: I64EventOut,
    pub activate: I64EventOut,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct IndexState {
    pub input: I64EventIn,
    pub value: ValueOut,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Panel {
    pub scope: Scope,
    pub reset: EventIn,
    pub value: ValueOut,
}
#[repr(C)]
pub struct Counter {
    pub inc: EventIn,
    pub value: ValueOut,
}
#[repr(C)]
pub struct Sum {
    pub left: ValueIn,
    pub right: ValueIn,
    pub out: ValueOut,
}
#[repr(C)]
pub struct Delay {
    pub input: ValueIn,
    pub out: ValueOut,
}
#[repr(C)]
pub struct Merge {
    pub left: EventIn,
    pub right: EventIn,
    pub out: EventOut,
}
#[repr(C)]
pub struct State {
    pub frame: u64,
    pub revision: u64,
    pub pending: u32,
    reserved: u32,
}
#[repr(u32)]
#[derive(Clone, Copy, Default)]
pub enum Policy {
    Immediate = 0,
    #[default]
    Batched = 1,
    Deferred = 2,
}
#[repr(u32)]
pub enum Input {
    Move,
    Down,
    Up,
    Leave,
    Blur,
    Tab,
    Enter,
    Space,
    Cancel,
    ArrowUp = 10,
    ArrowDown,
    PageUp,
    PageDown,
    ListHome,
    ListEnd,
}
/// A single edit routed to keyboard focus. Positions count Unicode scalars.
#[derive(Clone, Copy, Debug)]
pub enum TextEdit<'a> {
    Insert(&'a str),
    Backspace,
    DeleteForward,
    Left {
        extend: bool,
    },
    Right {
        extend: bool,
    },
    Home {
        extend: bool,
    },
    End {
        extend: bool,
    },
    SelectAll,
    Place {
        offset: i32,
        extend: bool,
    },
    /// Transient IME candidate. A start of -1 places the caret at the end.
    Compose {
        text: &'a str,
        start: i32,
        length: i32,
    },
}

// Same layout as ctg_bytes, but an input must remain borrowed through the call.
#[repr(C)]
struct InputBytes<'a> {
    data: *const c_char,
    size: usize,
    borrow: std::marker::PhantomData<&'a [u8]>,
}
impl<'a> From<&'a str> for InputBytes<'a> {
    fn from(s: &'a str) -> Self {
        s.as_bytes().into()
    }
}
impl<'a> From<&'a [u8]> for InputBytes<'a> {
    fn from(s: &'a [u8]) -> Self {
        Self {
            data: s.as_ptr().cast(),
            size: s.len(),
            borrow: std::marker::PhantomData,
        }
    }
}
#[repr(C)]
struct Bytes {
    data: *const c_char,
    size: usize,
}
impl Bytes {
    fn copy(self) -> Vec<u8> {
        // The private Bytes descriptor is consumed before any other graph call.
        unsafe { std::slice::from_raw_parts(self.data.cast(), self.size) }.to_vec()
    }
    fn text(self) -> Result<String> {
        String::from_utf8(self.copy()).map_err(|e| Error {
            code: 6,
            message: e.to_string(),
        })
    }
}
#[repr(C)]
struct BorrowedItem<'a> {
    key: u32,
    label: InputBytes<'a>,
}
fn borrow_items<'a>(rows: &[(u32, &'a str)]) -> Vec<BorrowedItem<'a>> {
    rows.iter()
        .map(|&(key, label)| BorrowedItem {
            key,
            label: label.into(),
        })
        .collect()
}
#[repr(C)]
struct ReturnedItem {
    key: u32,
    label: Bytes,
}
unsafe extern "C" {
    fn ctg_create(abi: u32, out: *mut Raw) -> i32;
    fn ctg_destroy(g: Raw);
    fn ctg_error() -> *const c_char;
    fn ctg_panel(g: Raw, k: *const c_char, t: *const c_char, n: i64, out: *mut Panel) -> i32;
    fn ctg_indexed_list(
        g: Raw,
        k: *const c_char,
        prefix: *const c_char,
        count: i64,
        height: u32,
        limit: u32,
        out: *mut List,
    ) -> i32;
    fn ctg_text_list(
        g: Raw,
        k: *const c_char,
        labels: *const *const c_char,
        count: usize,
        height: u32,
        limit: u32,
        out: *mut List,
    ) -> i32;
    fn ctg_scroll_position(g: Raw, k: *const c_char, count: i64, out: *mut IndexState) -> i32;
    fn ctg_last_index(g: Raw, k: *const c_char, initial: i64, out: *mut IndexState) -> i32;
    fn ctg_model_source(
        g: Raw,
        k: *const c_char,
        rows: *const BorrowedItem<'_>,
        n: usize,
        out: *mut ModelOut,
    ) -> i32;
    fn ctg_model_lines(g: Raw, k: *const c_char, text: InputBytes<'_>, out: *mut ModelOut) -> i32;
    fn ctg_model_file(g: Raw, k: *const c_char, path: *const c_char, out: *mut ModelOut) -> i32;
    fn ctg_set_model(g: Raw, model: ModelOut, rows: *const BorrowedItem<'_>, n: usize) -> i32;
    fn ctg_model_filter(g: Raw, k: *const c_char, out: *mut ModelFilter) -> i32;
    fn ctg_model_position(g: Raw, k: *const c_char, out: *mut ModelPosition) -> i32;
    fn ctg_keyed_list(
        g: Raw,
        k: *const c_char,
        height: u32,
        limit: u32,
        out: *mut KeyedList,
    ) -> i32;
    fn ctg_wire_model(g: Raw, a: ModelOut, b: ModelIn, p: u32, id: *mut u64) -> i32;
    fn ctg_read_model_size(g: Raw, model: ModelOut, out: *mut usize) -> i32;
    fn ctg_read_model_item(g: Raw, model: ModelOut, index: usize, out: *mut ReturnedItem) -> i32;
    fn ctg_label(g: Raw, k: *const c_char, title: *const c_char) -> i32;
    fn ctg_text_label(g: Raw, k: *const c_char, out: *mut TextValueIn) -> i32;
    fn ctg_search_panel(g: Raw, k: *const c_char, out: *mut SearchPanel) -> i32;
    fn ctg_bind_search(g: Raw, query: TextValueOut, activate: I64EventOut) -> i32;
    fn ctg_focus_search(g: Raw, accepted: *mut u32) -> i32;
    fn ctg_text_field(
        g: Raw,
        k: *const c_char,
        label: *const c_char,
        initial: InputBytes<'_>,
        out: *mut TextField,
    ) -> i32;
    fn ctg_text_length(g: Raw, k: *const c_char, out: *mut TextLength) -> i32;
    fn ctg_last_text(g: Raw, k: *const c_char, out: *mut LastText) -> i32;
    fn ctg_count_text(g: Raw, k: *const c_char, out: *mut CountText) -> i32;
    fn ctg_button(g: Raw, k: *const c_char, t: *const c_char, out: *mut EventOut) -> i32;
    fn ctg_number(g: Raw, k: *const c_char, t: *const c_char, out: *mut ValueIn) -> i32;
    fn ctg_events(g: Raw, k: *const c_char, out: *mut EventOut) -> i32;
    fn ctg_source(g: Raw, k: *const c_char, n: i64, out: *mut ValueOut) -> i32;
    fn ctg_counter(g: Raw, k: *const c_char, n: i64, out: *mut Counter) -> i32;
    fn ctg_sum(g: Raw, k: *const c_char, out: *mut Sum) -> i32;
    fn ctg_delay(g: Raw, k: *const c_char, n: i64, out: *mut Delay) -> i32;
    fn ctg_merge(g: Raw, k: *const c_char, out: *mut Merge) -> i32;
    fn ctg_wire_event(g: Raw, a: EventOut, b: EventIn, p: u32, id: *mut u64) -> i32;
    fn ctg_wire_i64_event(g: Raw, a: I64EventOut, b: I64EventIn, p: u32, id: *mut u64) -> i32;
    fn ctg_wire_value(g: Raw, a: ValueOut, b: ValueIn, p: u32, id: *mut u64) -> i32;
    fn ctg_wire_text_value(g: Raw, a: TextValueOut, b: TextValueIn, p: u32, id: *mut u64) -> i32;
    fn ctg_wire_text_event(g: Raw, a: TextEventOut, b: TextEventIn, p: u32, id: *mut u64) -> i32;
    fn ctg_read_text(g: Raw, h: TextValueOut, out: *mut Bytes) -> i32;
    fn ctg_needs_update(g: Raw, out: *mut u32) -> i32;
    fn ctg_edit_text(
        g: Raw,
        kind: u32,
        text: InputBytes<'_>,
        start: i32,
        length: i32,
        flags: u32,
        accepted: *mut u32,
    ) -> i32;
    fn ctg_get_state(g: Raw, out: *mut State) -> i32;
    fn ctg_validate(g: Raw) -> i32;
    fn ctg_set(g: Raw, h: ValueOut, v: i64) -> i32;
    fn ctg_read(g: Raw, h: ValueOut, out: *mut i64) -> i32;
    fn ctg_emit(g: Raw, h: EventOut) -> i32;
    fn ctg_tick(g: Raw) -> i32;
    fn ctg_route(g: Raw, kind: u32, x: f32, y: f32, flags: u32) -> i32;
    fn ctg_scroll(g: Raw, x: f32, y: f32, lines: i32) -> i32;
    fn ctg_update(g: Raw, w: i32, h: i32) -> i32;
    fn ctg_invoke(g: Raw, k: *const c_char) -> i32;
    fn ctg_push_focus(g: Raw, s: Scope) -> i32;
    fn ctg_pop_focus(g: Raw) -> i32;
    fn ctg_unmount(g: Raw, s: Scope) -> i32;
    fn ctg_rewire(
        g: Raw,
        revision: u64,
        wire: u64,
        source: *const c_char,
        policy: u32,
        preview: u32,
        out: *mut u64,
    ) -> i32;
    fn ctg_inspect(g: Raw, values: u32, out: *mut Bytes) -> i32;
    fn ctg_svg(g: Raw, out: *mut Bytes) -> i32;
    fn ctg_record(g: Raw, payloads: u32) -> i32;
    fn ctg_stop(g: Raw, out: *mut Bytes) -> i32;
    fn ctg_load_recording(g: Raw, path: *const c_char, out: *mut Bytes) -> i32;
    fn ctg_open_recording(path: *const c_char, owner: *mut Raw, out: *mut Bytes) -> i32;
    fn ctg_close_recording(owner: Raw);
    fn ctg_save_new_recording(path: *const c_char, tape: InputBytes<'_>) -> i32;
    fn ctg_replay(g: Raw, tape: *const c_char, n: usize) -> i32;
    fn ctg_run(g: Raw, title: *const c_char, w: i32, h: i32, font: *const c_char) -> i32;
}

// FFI out-parameters are initialized exactly on success.
macro_rules! get {
    ($f:ident,$($arg:expr),+) => {{
        let mut output=MaybeUninit::uninit();
        unsafe {
            check($f($($arg,)+output.as_mut_ptr()))?;
            Ok(output.assume_init())
        }
    }}
}
/// An immutable recording. Its bytes remain valid across graph calls.
pub struct Recording {
    owner: NonNull<c_void>,
    bytes: Bytes,
}
impl Recording {
    pub fn open(path: &str) -> Result<Self> {
        let mut owner = std::ptr::null_mut();
        let bytes: Result<Bytes> = get!(ctg_open_recording, string(path)?.as_ptr(), &mut owner);
        Ok(Self {
            bytes: bytes?,
            owner: NonNull::new(owner).expect("ctg_open_recording returned null"),
        })
    }
    pub fn as_bytes(&self) -> &[u8] {
        // A successful open provides a nonempty immutable allocation.
        // Only this owner can close it, after the last borrow ends.
        unsafe { std::slice::from_raw_parts(self.bytes.data.cast(), self.bytes.size) }
    }
}
impl Drop for Recording {
    fn drop(&mut self) {
        unsafe { ctg_close_recording(self.owner.as_ptr()) }
    }
}

pub struct Graph(NonNull<c_void>);
impl Drop for Graph {
    fn drop(&mut self) {
        unsafe { ctg_destroy(self.0.as_ptr()) }
    }
}
impl Graph {
    pub fn new() -> Result<Self> {
        let raw: Result<Raw> = get!(ctg_create, ABI);
        Ok(Self(NonNull::new(raw?).expect("ctg_create returned null")))
    }
    fn ptr(&self) -> Raw {
        self.0.as_ptr()
    }
    pub fn panel(&mut self, k: &str, title: &str, n: i64) -> Result<Panel> {
        get!(
            ctg_panel,
            self.ptr(),
            string(k)?.as_ptr(),
            string(title)?.as_ptr(),
            n
        )
    }
    pub fn button(&mut self, k: &str, title: &str) -> Result<EventOut> {
        get!(
            ctg_button,
            self.ptr(),
            string(k)?.as_ptr(),
            string(title)?.as_ptr()
        )
    }
    /// Generate prefix + index only for visible rows. A limit of zero fills the viewport.
    pub fn indexed_list(
        &mut self,
        key: &str,
        prefix: &str,
        count: i64,
        height: u32,
        limit: u32,
    ) -> Result<List> {
        get!(
            ctg_indexed_list,
            self.ptr(),
            string(key)?.as_ptr(),
            string(prefix)?.as_ptr(),
            count,
            height,
            limit
        )
    }
    /// The runtime owns a copy of each label when this call succeeds.
    pub fn text_list(
        &mut self,
        key: &str,
        labels: &[&str],
        height: u32,
        limit: u32,
    ) -> Result<List> {
        let owned = labels
            .iter()
            .map(|s| string(s))
            .collect::<Result<Vec<_>>>()?;
        let pointers: Vec<_> = owned.iter().map(|s| s.as_ptr()).collect();
        get!(
            ctg_text_list,
            self.ptr(),
            string(key)?.as_ptr(),
            pointers.as_ptr(),
            pointers.len(),
            height,
            limit
        )
    }
    pub fn scroll_position(&mut self, key: &str, count: i64) -> Result<IndexState> {
        get!(
            ctg_scroll_position,
            self.ptr(),
            string(key)?.as_ptr(),
            count
        )
    }
    pub fn last_index(&mut self, key: &str, initial: i64) -> Result<IndexState> {
        get!(ctg_last_index, self.ptr(), string(key)?.as_ptr(), initial)
    }
    /// Copies the initial rows. Labels may repeat, keys must be unique.
    pub fn model_source(&mut self, key: &str, rows: &[(u32, &str)]) -> Result<ModelOut> {
        let items = borrow_items(rows);
        get!(
            ctg_model_source,
            self.ptr(),
            string(key)?.as_ptr(),
            items.as_ptr(),
            items.len()
        )
    }
    /// Copy UTF-8 lines (optional BOM, LF or CRLF) keyed by one-based line number.
    pub fn model_lines(&mut self, key: &str, text: &[u8]) -> Result<ModelOut> {
        get!(
            ctg_model_lines,
            self.ptr(),
            string(key)?.as_ptr(),
            text.into()
        )
    }
    /// Load a stable regular file with the same row semantics as `model_lines`.
    pub fn model_file(&mut self, key: &str, path: &str) -> Result<ModelOut> {
        get!(
            ctg_model_file,
            self.ptr(),
            string(key)?.as_ptr(),
            string(path)?.as_ptr()
        )
    }
    /// Queue a replacement snapshot for a model source.
    pub fn set_model(&mut self, source: ModelOut, rows: &[(u32, &str)]) -> Result<()> {
        let items = borrow_items(rows);
        check(unsafe { ctg_set_model(self.ptr(), source, items.as_ptr(), items.len()) })
    }
    pub fn model_filter(&mut self, key: &str) -> Result<ModelFilter> {
        get!(ctg_model_filter, self.ptr(), string(key)?.as_ptr())
    }
    pub fn model_position(&mut self, key: &str) -> Result<ModelPosition> {
        get!(ctg_model_position, self.ptr(), string(key)?.as_ptr())
    }
    /// Bind the original model to source and filtered rows to list.items.
    pub fn search_panel(&mut self, key: &str) -> Result<SearchPanel> {
        get!(ctg_search_panel, self.ptr(), string(key)?.as_ptr())
    }
    /// Associate a query and a result list for the search shortcut before the first update.
    pub fn bind_search(&mut self, query: TextValueOut, activate: I64EventOut) -> Result<()> {
        check(unsafe { ctg_bind_search(self.ptr(), query, activate) })
    }
    /// Return true if the matching query received focus and a select-all edit.
    pub fn focus_search(&mut self) -> Result<bool> {
        let accepted: Result<u32> = get!(ctg_focus_search, self.ptr());
        Ok(accepted? != 0)
    }
    /// A non-interactive label driven by a text value slot.
    pub fn text_label(&mut self, key: &str) -> Result<TextValueIn> {
        get!(ctg_text_label, self.ptr(), string(key)?.as_ptr())
    }
    pub fn keyed_list(&mut self, key: &str, height: u32, limit: u32) -> Result<KeyedList> {
        get!(
            ctg_keyed_list,
            self.ptr(),
            string(key)?.as_ptr(),
            height,
            limit
        )
    }
    pub fn wire_model(&mut self, a: ModelOut, b: ModelIn, p: Policy) -> Result<u64> {
        get!(ctg_wire_model, self.ptr(), a, b, p as u32)
    }
    pub fn model_size(&self, model: ModelOut) -> Result<usize> {
        get!(ctg_read_model_size, self.ptr(), model)
    }
    /// Read one visible or off-screen row of the committed model by display index.
    pub fn model_item(&self, model: ModelOut, index: usize) -> Result<(u32, String)> {
        let result: Result<ReturnedItem> = get!(ctg_read_model_item, self.ptr(), model, index);
        let item = result?;
        Ok((item.key, item.label.text()?))
    }
    pub fn label(&mut self, key: &str, title: &str) -> Result<()> {
        check(unsafe { ctg_label(self.ptr(), string(key)?.as_ptr(), string(title)?.as_ptr()) })
    }
    pub fn text_field(&mut self, key: &str, label: &str, initial: &str) -> Result<TextField> {
        get!(
            ctg_text_field,
            self.ptr(),
            string(key)?.as_ptr(),
            string(label)?.as_ptr(),
            initial.into()
        )
    }
    pub fn text_length(&mut self, key: &str) -> Result<TextLength> {
        get!(ctg_text_length, self.ptr(), string(key)?.as_ptr())
    }
    pub fn last_text(&mut self, key: &str) -> Result<LastText> {
        get!(ctg_last_text, self.ptr(), string(key)?.as_ptr())
    }
    pub fn count_text(&mut self, key: &str) -> Result<CountText> {
        get!(ctg_count_text, self.ptr(), string(key)?.as_ptr())
    }
    pub fn number(&mut self, k: &str, title: &str) -> Result<ValueIn> {
        get!(
            ctg_number,
            self.ptr(),
            string(k)?.as_ptr(),
            string(title)?.as_ptr()
        )
    }
    pub fn events(&mut self, k: &str) -> Result<EventOut> {
        get!(ctg_events, self.ptr(), string(k)?.as_ptr())
    }
    pub fn source(&mut self, k: &str, n: i64) -> Result<ValueOut> {
        get!(ctg_source, self.ptr(), string(k)?.as_ptr(), n)
    }
    pub fn counter(&mut self, k: &str, n: i64) -> Result<Counter> {
        get!(ctg_counter, self.ptr(), string(k)?.as_ptr(), n)
    }
    pub fn sum(&mut self, k: &str) -> Result<Sum> {
        get!(ctg_sum, self.ptr(), string(k)?.as_ptr())
    }
    pub fn delay(&mut self, k: &str, n: i64) -> Result<Delay> {
        get!(ctg_delay, self.ptr(), string(k)?.as_ptr(), n)
    }
    pub fn merge(&mut self, k: &str) -> Result<Merge> {
        get!(ctg_merge, self.ptr(), string(k)?.as_ptr())
    }
    pub fn wire_event(&mut self, a: EventOut, b: EventIn, p: Policy) -> Result<u64> {
        get!(ctg_wire_event, self.ptr(), a, b, p as u32)
    }
    pub fn wire_i64_event(&mut self, a: I64EventOut, b: I64EventIn, p: Policy) -> Result<u64> {
        get!(ctg_wire_i64_event, self.ptr(), a, b, p as u32)
    }
    pub fn wire_value(&mut self, a: ValueOut, b: ValueIn, p: Policy) -> Result<u64> {
        get!(ctg_wire_value, self.ptr(), a, b, p as u32)
    }
    pub fn wire_text_value(&mut self, a: TextValueOut, b: TextValueIn, p: Policy) -> Result<u64> {
        get!(ctg_wire_text_value, self.ptr(), a, b, p as u32)
    }
    pub fn wire_text_event(&mut self, a: TextEventOut, b: TextEventIn, p: Policy) -> Result<u64> {
        get!(ctg_wire_text_event, self.ptr(), a, b, p as u32)
    }
    pub fn read_text(&self, v: TextValueOut) -> Result<String> {
        let b: Result<Bytes> = get!(ctg_read_text, self.ptr(), v);
        b?.text()
    }
    pub fn read(&self, v: ValueOut) -> Result<i64> {
        get!(ctg_read, self.ptr(), v)
    }
    pub fn state(&self) -> Result<State> {
        get!(ctg_get_state, self.ptr())
    }
    /// Includes focus and preedit changes, which require update() even without a graph tick.
    pub fn needs_update(&self) -> Result<bool> {
        let dirty: Result<u32> = get!(ctg_needs_update, self.ptr());
        Ok(dirty? != 0)
    }
    pub fn validate(&mut self) -> Result<()> {
        check(unsafe { ctg_validate(self.ptr()) })
    }
    pub fn emit(&mut self, e: EventOut) -> Result<()> {
        check(unsafe { ctg_emit(self.ptr(), e) })
    }
    pub fn set(&mut self, v: ValueOut, n: i64) -> Result<()> {
        check(unsafe { ctg_set(self.ptr(), v, n) })
    }
    pub fn tick(&mut self) -> Result<()> {
        check(unsafe { ctg_tick(self.ptr()) })
    }
    pub fn update(&mut self, w: i32, h: i32) -> Result<()> {
        check(unsafe { ctg_update(self.ptr(), w, h) })
    }
    pub fn invoke(&mut self, key: &str) -> Result<()> {
        check(unsafe { ctg_invoke(self.ptr(), string(key)?.as_ptr()) })
    }
    pub fn route(&mut self, k: Input, x: f32, y: f32, shift: bool, repeat: bool) -> Result<()> {
        check(unsafe {
            ctg_route(
                self.ptr(),
                k as u32,
                x,
                y,
                shift as u32 | (repeat as u32) << 1,
            )
        })
    }
    /// Returns false when no focused field consumes the edit.
    pub fn edit_text(&mut self, edit: TextEdit<'_>) -> Result<bool> {
        use TextEdit::*;
        let (kind, text, start, length, extend) = match edit {
            Insert(text) => (0, text, -1, 0, false),
            Backspace => (1, "", -1, 0, false),
            DeleteForward => (2, "", -1, 0, false),
            Left { extend } => (3, "", -1, 0, extend),
            Right { extend } => (4, "", -1, 0, extend),
            Home { extend } => (5, "", -1, 0, extend),
            End { extend } => (6, "", -1, 0, extend),
            SelectAll => (7, "", -1, 0, false),
            Place { offset, extend } => (8, "", offset, 0, extend),
            Compose {
                text,
                start,
                length,
            } => (9, text, start, length, false),
        };
        self.send_edit(kind, text, start, length, extend)
    }
    /// Undo a committed replacement in the focused field. An empty history is a no-op.
    pub fn undo_text(&mut self) -> Result<bool> {
        self.send_edit(16, "", -1, 0, false)
    }
    /// Redo a replacement without generating another insertion event.
    pub fn redo_text(&mut self) -> Result<bool> {
        self.send_edit(17, "", -1, 0, false)
    }
    /// Move to the start of the segment on the left, optionally keeping the anchor.
    pub fn segment_left(&mut self, extend: bool) -> Result<bool> {
        self.send_edit(24, "", -1, 0, extend)
    }
    /// Move to the end of the segment on the right, optionally keeping the anchor.
    pub fn segment_right(&mut self, extend: bool) -> Result<bool> {
        self.send_edit(25, "", -1, 0, extend)
    }
    fn send_edit(
        &mut self,
        kind: u32,
        text: &str,
        start: i32,
        length: i32,
        extend: bool,
    ) -> Result<bool> {
        let accepted: Result<u32> = get!(
            ctg_edit_text,
            self.ptr(),
            kind,
            text.into(),
            start,
            length,
            u32::from(extend)
        );
        Ok(accepted? != 0)
    }
    pub fn push_focus(&mut self, s: Scope) -> Result<()> {
        check(unsafe { ctg_push_focus(self.ptr(), s) })
    }
    pub fn scroll(&mut self, x: f32, y: f32, lines: i32) -> Result<()> {
        check(unsafe { ctg_scroll(self.ptr(), x, y, lines) })
    }
    pub fn pop_focus(&mut self) -> Result<()> {
        check(unsafe { ctg_pop_focus(self.ptr()) })
    }
    pub fn unmount(&mut self, s: Scope) -> Result<()> {
        check(unsafe { ctg_unmount(self.ptr(), s) })
    }
    pub fn rewire(
        &mut self,
        rev: u64,
        wire: u64,
        src: &str,
        p: Policy,
        preview: bool,
    ) -> Result<u64> {
        get!(
            ctg_rewire,
            self.ptr(),
            rev,
            wire,
            string(src)?.as_ptr(),
            p as u32,
            preview as u32
        )
    }
    pub fn inspect(&self, values: bool) -> Result<String> {
        let b: Result<Bytes> = get!(ctg_inspect, self.ptr(), values as u32);
        b?.text()
    }
    pub fn svg(&self) -> Result<String> {
        let b: Result<Bytes> = get!(ctg_svg, self.ptr());
        b?.text()
    }
    pub fn record(&mut self, payloads: bool) -> Result<()> {
        check(unsafe { ctg_record(self.ptr(), payloads as u32) })
    }
    fn stopped_bytes(&mut self) -> Result<&[u8]> {
        let b: Result<Bytes> = get!(ctg_stop, self.ptr());
        let b = b?;
        // A successful stop always returns a nonempty tape. The exclusive
        // borrow prevents graph calls from replacing its storage.
        Ok(unsafe { std::slice::from_raw_parts(b.data.cast(), b.size) })
    }
    pub fn stop(&mut self) -> Result<Vec<u8>> {
        Ok(self.stopped_bytes()?.to_vec())
    }
    /// Stop first, then save without copying or overwriting a file.
    /// Use stop() instead if a failed save needs to be retried.
    pub fn stop_to_new_file(&mut self, path: &str) -> Result<()> {
        Self::save_new_recording(path, self.stopped_bytes()?)
    }
    /// Load at most 64 MiB. Replay checks the recording against the graph.
    pub fn load_recording(&mut self, path: &str) -> Result<Vec<u8>> {
        let b: Result<Bytes> = get!(ctg_load_recording, self.ptr(), string(path)?.as_ptr());
        Ok(b?.copy())
    }
    /// Save completed bytes without replacing an existing file.
    pub fn save_new_recording(path: &str, tape: &[u8]) -> Result<()> {
        check(unsafe { ctg_save_new_recording(string(path)?.as_ptr(), tape.into()) })
    }
    pub fn replay(&mut self, tape: &[u8]) -> Result<()> {
        check(unsafe { ctg_replay(self.ptr(), tape.as_ptr().cast(), tape.len()) })
    }
    pub fn replay_file(&mut self, path: &str) -> Result<()> {
        self.replay(Recording::open(path)?.as_bytes())
    }
    pub fn run(&mut self, title: &str, w: i32, h: i32, font: &str) -> Result<()> {
        check(unsafe {
            ctg_run(
                self.ptr(),
                string(title)?.as_ptr(),
                w,
                h,
                string(font)?.as_ptr(),
            )
        })
    }
}

#[test]
fn safe_handles_and_rewire() -> Result<()> {
    let mut g = Graph::new()?;
    let x = g.source("x", 2)?;
    let y = g.source("y", 3)?;
    let sum = g.sum("sum")?;
    let w = g.wire_value(x, sum.left, Policy::Batched)?;
    g.wire_value(y, sum.right, Policy::Batched)?;
    g.validate()?;
    assert_eq!(g.read(sum.out)?, 5);
    assert!(g.rewire(0, w, "sum.out", Policy::Batched, false).is_err());
    assert_eq!(g.state()?.revision, 0);
    g.rewire(0, w, "y.out", Policy::Batched, false)?;
    assert_eq!(g.read(sum.out)?, 6);
    let mut other = Graph::new()?;
    assert!(other.events("bad\0key").is_err());
    assert_eq!(other.read(x).unwrap_err().code, 3);
    Ok(())
}

#[test]
fn typed_list_ports_and_replay() -> Result<()> {
    fn scene() -> Result<(Graph, ValueOut, ValueOut)> {
        let mut g = Graph::new()?;
        let items = g.indexed_list("items", "项目 ", 1_000_000, 32, 2)?;
        let offset = g.scroll_position("offset", 1_000_000)?;
        let selected = g.last_index("selection", -1)?;
        g.wire_i64_event(items.scroll, offset.input, Policy::Batched)?;
        g.wire_value(offset.value, items.first, Policy::Batched)?;
        g.wire_i64_event(items.activate, selected.input, Policy::Batched)?;
        Ok((g, offset.value, selected.value))
    }
    let (mut g, offset, selected) = scene()?;
    g.record(true)?;
    g.update(420, 180)?;
    g.scroll(40., 40., 812345)?;
    g.update(420, 180)?;
    assert_eq!(g.read(offset)?, 812345);
    assert!(g.invoke("items/rows/0").is_err());
    g.invoke("items/rows/812346")?;
    g.update(420, 180)?;
    assert_eq!(g.read(selected)?, 812346);
    g.route(Input::Tab, 0., 0., false, false)?;
    g.route(Input::ListEnd, 0., 0., false, false)?;
    g.update(420, 180)?;
    assert_eq!(g.read(offset)?, 999998);
    g.route(Input::PageUp, 0., 0., false, false)?;
    g.route(Input::Enter, 0., 0., false, false)?;
    g.update(420, 180)?;
    assert_eq!(g.read(offset)?, 999996);
    assert_eq!(g.state()?.pending, 1);
    g.update(420, 180)?;
    assert_eq!(g.read(selected)?, 999997);
    let tape = g.stop()?;
    let (mut replay, _, selection) = scene()?;
    replay.replay(&tape)?;
    assert_eq!(replay.read(selection)?, 999997);
    assert_eq!(replay.svg()?, g.svg()?);
    Ok(())
}

#[test]
fn copied_text_and_scope_lifetime() -> Result<()> {
    let mut g = Graph::new()?;
    let first = g.source("first", 0)?;
    assert!(g.text_list("bad", &["a\0b"], 32, 0).is_err());
    let list = {
        let label = String::from("a & b");
        g.text_list("menu", &[&label, "菜单"], 32, 0)?
    };
    g.wire_value(first, list.first, Policy::Batched)?;
    g.update(320, 240)?;
    assert!(g.svg()?.contains("a &amp; b"));
    assert!(g.svg()?.contains("菜单"));
    g.push_focus(list.scope)?;
    g.unmount(list.scope)?;
    g.update(320, 240)?;
    assert!(!g.svg()?.contains("菜单"));
    assert!(g.invoke("menu/rows/1").is_err());
    assert!(g.push_focus(list.scope).is_err());
    Ok(())
}

#[test]
fn committed_text_and_transient_composition() -> Result<()> {
    use TextEdit::*;
    let mut g = Graph::new()?;
    assert!(g.text_field("q", "输入", "a\0b").is_err());
    let q = g.text_field("q", "输入", &String::from("红"))?;
    let size = g.text_length("size")?;
    let last = g.last_text("last")?;
    let count = g.count_text("count")?;
    g.wire_text_value(q.value, size.input, Policy::Batched)?;
    g.wire_text_event(q.inserted, last.input, Policy::Deferred)?;
    g.wire_text_event(q.inserted, count.input, Policy::Immediate)?;
    g.update(420, 180)?;
    let initial = g.read_text(q.value)?;
    assert!(!g.edit_text(Insert("ignored"))?);
    assert_eq!(Graph::new()?.read_text(q.value).unwrap_err().code, 3);
    g.push_focus(q.scope)?;
    g.update(420, 180)?;
    assert!(g.edit_text(Insert("a\0b")).is_err());
    assert!(g.edit_text(Insert("a\nb")).is_err());
    assert!(!g.needs_update()?);
    assert!(g.edit_text(Compose {
        text: "lan",
        start: -1,
        length: 0
    })?);
    assert!(!g.edit_text(Backspace)?);
    assert!(g.needs_update()?);
    assert_eq!(g.state()?.pending, 0);
    g.update(420, 180)?;
    assert_eq!(g.read_text(q.value)?, initial);
    assert!(g.svg()?.contains("红lan"));
    assert!(!g.inspect(false)?.contains("lan"));
    assert!(g.edit_text(Compose {
        text: "",
        start: 0,
        length: 0
    })?);
    g.edit_text(SelectAll)?;
    for _ in 0..2 {
        let fragment = String::from("蓝🍵");
        assert!(g.edit_text(Insert(&fragment))?);
    }
    g.update(420, 180)?;
    assert_eq!(g.read_text(q.value)?, "蓝🍵蓝🍵");
    assert_eq!(g.read(size.out)?, 4);
    assert_eq!(g.read(count.value)?, 2);
    assert!(g.read_text(last.value)?.is_empty() && g.needs_update()?);
    g.update(420, 180)?;
    assert_eq!(g.read_text(last.value)?, "蓝🍵");
    assert!(!g.needs_update()?);
    assert!(g.undo_text()?);
    assert!(g.undo_text()?);
    g.update(420, 180)?;
    assert_eq!(g.read_text(q.value)?, initial);
    assert!(g.redo_text()?);
    g.update(420, 180)?;
    assert_eq!(g.read_text(q.value)?, "蓝🍵");
    assert_eq!(g.read(count.value)?, 2);
    assert!(!g.needs_update()?);
    assert_eq!(initial, "红");
    Ok(())
}

#[test]
fn segment_selection_and_replay() -> Result<()> {
    let mut g = Graph::new()?;
    let field = g.text_field("q", "搜索", "")?;
    g.record(true)?;
    g.update(320, 140)?;
    assert!(!g.segment_left(false)?);
    g.route(Input::Tab, 0., 0., false, false)?;
    assert!(g.edit_text(TextEdit::Insert("文档/a🍵.md"))?);
    assert!(g.segment_left(false)? && g.segment_left(false)?);
    assert!(g.segment_right(true)?);
    assert!(g.edit_text(TextEdit::Insert("报告"))?);
    g.update(320, 140)?;
    assert_eq!(g.read_text(field.value)?, "文档/报告.md");
    let tape = g.stop()?;
    assert!(String::from_utf8_lossy(&tape).contains("\ntext 8 5 0 1 0:\n"));
    let mut copy = Graph::new()?;
    let other = copy.text_field("q", "搜索", "")?;
    copy.replay(&tape)?;
    assert_eq!(copy.read_text(other.value)?, g.read_text(field.value)?);
    assert_eq!(copy.inspect(true)?, g.inspect(true)?);
    Ok(())
}

#[test]
fn recording_paths_and_bounds() -> Result<()> {
    let mut g = Graph::new()?;
    assert_eq!(g.load_recording("a\0b").unwrap_err().code, 1);
    assert_eq!(g.load_recording(".").unwrap_err().code, 6);
    assert_eq!(Graph::save_new_recording("a\0b", b"x").unwrap_err().code, 1);
    assert_eq!(Graph::save_new_recording(".", b"").unwrap_err().code, 4);
    assert!(Recording::open("a\0b").is_err());
    assert!(Recording::open(".").is_err());
    assert_eq!(g.replay_file(".").unwrap_err().code, 6);
    g.record(true)?;
    assert_eq!(g.stop_to_new_file("a\0b").unwrap_err().code, 1);
    assert_eq!(g.stop().unwrap_err().code, 5);
    Ok(())
}

#[test]
fn stopping_to_a_new_file_preserves_bytes_and_rejects_collisions() -> Result<()> {
    let dir = std::env::temp_dir().join(format!("tessel-stop-{}", std::process::id()));
    std::fs::create_dir(&dir).unwrap();
    let file = dir.join("记录.tape");
    let path = file.to_str().unwrap();
    let mut g = Graph::new()?;
    g.source("number", 42)?;
    g.record(true)?;
    let expected = g.stop()?;
    g.record(true)?;
    g.stop_to_new_file(path)?;
    g.record(false)?;
    assert_eq!(g.stop_to_new_file(path).unwrap_err().code, 6);
    assert_eq!(g.stop().unwrap_err().code, 5);
    assert_eq!(g.load_recording(path)?, expected);
    std::fs::remove_file(file).unwrap();
    std::fs::remove_dir(dir).unwrap();
    Ok(())
}

#[test]
fn lines_copy_and_validate_before_creating_a_source() -> Result<()> {
    let mut g = Graph::new()?;
    assert_eq!(g.model_file("data", "a\0b").unwrap_err().code, 1);
    assert_eq!(g.model_file("data", ".").unwrap_err().code, 6);
    let error = g.model_lines("data", b"one\n\xff").unwrap_err();
    assert!(error.message.contains("line 2"));
    let mut buffer = b"\xef\xbb\xbfabc\r\n\nabc".to_vec();
    let model = g.model_lines("data", &buffer)?;
    buffer.fill(0);
    g.tick()?;
    assert_eq!(g.model_size(model)?, 3);
    assert_eq!(g.model_item(model, 0)?, (1, "abc".into()));
    assert_eq!(g.model_item(model, 1)?, (2, String::new()));
    assert_eq!(g.model_item(model, 2)?, (3, "abc".into()));
    Ok(())
}

#[test]
fn search_status_tracks_selection_and_original_order() -> Result<()> {
    use Policy::Batched;
    let mut g = Graph::new()?;
    let all = g.model_source("all", &[(10, "红"), (0, "蓝")])?;
    let hits = g.model_source("hits", &[(10, "红")])?;
    let first = g.source("start", 0)?;
    let selected = g.source("selected", 0)?;
    let panel = g.search_panel("panel")?;
    let label = g.text_label("copy")?;
    g.wire_model(all, panel.source, Batched)?;
    g.wire_model(hits, panel.list.items, Batched)?;
    g.wire_value(first, panel.list.first, Batched)?;
    g.wire_value(selected, panel.selected, Batched)?;
    g.wire_text_value(panel.selection, label, Batched)?;
    g.update(480, 400)?;
    assert_eq!(g.read_text(panel.summary)?, "匹配 1 行，共 2 行");
    let hidden = g.read_text(panel.selection)?;
    assert_eq!(hidden, "已选第 2 行（不在结果中）    蓝");
    assert_eq!(g.svg()?.matches(&hidden).count(), 2);
    g.set_model(all, &[(0, "绿"), (10, "红")])?;
    g.set_model(hits, &[(0, "绿")])?;
    g.update(480, 400)?;
    assert_eq!(g.read_text(panel.selection)?, "已选第 1 行    绿");
    assert!(!g.inspect(false)?.contains("绿"));
    Ok(())
}

#[test]
fn model_ownership_filter_and_replay() -> Result<()> {
    use Policy::Batched;
    fn scene() -> Result<(Graph, ModelOut, ModelOut, ModelPosition, IndexState)> {
        let mut g = Graph::new()?;
        let model = {
            let initial = String::from("铅笔");
            g.model_source("data", &[(3, &initial), (1, "苹果"), (2, "铅笔")])?
        };
        let field = g.text_field("q", "搜索", "")?;
        let rows = g.keyed_list("items", 32, 2)?;
        g.bind_search(field.value, rows.activate)?;
        let filter = g.model_filter("filter")?;
        let pos = g.model_position("offset")?;
        let selected = g.last_index("selected", -1)?;
        g.wire_model(model, filter.items, Batched)?;
        g.wire_text_value(field.value, filter.query, Batched)?;
        g.wire_model(filter.out, rows.items, Batched)?;
        g.wire_model(filter.out, pos.items, Batched)?;
        g.wire_i64_event(rows.scroll, pos.scroll, Batched)?;
        g.wire_value(pos.first, rows.first, Batched)?;
        g.wire_i64_event(rows.activate, selected.input, Batched)?;
        Ok((g, model, filter.out, pos, selected))
    }
    let (mut g, model, hits, pos, selected) = scene()?;
    g.record(true)?;
    g.update(320, 200)?;
    let saved = g.model_item(model, 0)?;
    assert_eq!(saved, (3, "铅笔".into()));
    assert_eq!(Graph::new()?.model_size(model).unwrap_err().code, 3);
    assert!(g.set_model(model, &[(2, "重复"), (2, "键")]).is_err());
    assert!(g.set_model(model, &[(4, "\0")]).is_err());
    assert!(g.set_model(hits, &[]).is_err());
    assert!(!g.needs_update()?);
    g.scroll(40., 90., i32::MAX)?;
    g.update(320, 200)?;
    assert_eq!(g.read(pos.first)?, 2);
    g.route(Input::Tab, 0., 0., false, false)?;
    assert!(g.edit_text(TextEdit::Insert("笔"))?);
    g.update(320, 200)?;
    assert_eq!(g.model_size(hits)?, 2);
    assert_eq!(g.read(pos.first)?, 0);
    assert_eq!(g.model_item(hits, 1)?, (2, "铅笔".into()));
    g.invoke("items/rows/2")?;
    g.update(320, 200)?;
    assert_eq!(g.read(selected.value)?, 2);
    g.route(Input::ArrowDown, 0., 0., false, false)?;
    assert!(g.focus_search()? && g.edit_text(TextEdit::Insert("苹果"))?);
    g.update(320, 200)?;
    assert_eq!(g.model_size(hits)?, 1);
    assert_eq!(g.model_item(hits, 0)?.0, 1);
    assert!(g.focus_search()? && g.edit_text(TextEdit::Insert("笔"))?);
    g.update(320, 200)?;
    g.set_model(model, &[(u32::MAX, "钢笔"), (0, "")])?;
    assert_eq!(g.model_size(model)?, 3);
    g.update(320, 200)?;
    assert_eq!(g.model_item(hits, 0)?, (u32::MAX, "钢笔".into()));
    assert_eq!(g.model_item(model, 1)?, (0, String::new()));
    assert!(g.model_item(hits, 1).is_err());
    g.set_model(model, &[])?;
    g.update(320, 200)?;
    assert_eq!(g.read(pos.count)?, 0);
    assert_eq!(saved.1, "铅笔");
    let tape = g.stop()?;
    let (mut copy, _, out, _, choice) = scene()?;
    copy.replay(&tape)?;
    assert_eq!(copy.model_size(out)?, 0);
    assert_eq!(copy.read(choice.value)?, 2);
    assert_eq!(copy.inspect(true)?, g.inspect(true)?);
    Ok(())
}
