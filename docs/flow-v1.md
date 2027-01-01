# Tessel Flow v1

## ABI 与所有权

C++ 直接使用模板节点、自定义模块、异步和效果时继续链接 `tessel_graph` 或 `tessel_ui`。跨动态库的应用链接 `tessel_flow`，只依赖 [graph.h](../include/tessel/graph.h) 的 C 布局。C++20 [flow.hpp](../include/tessel/flow.hpp) 和 Rust [graph.rs](../rust/src/graph.rs) 是同一 ABI 的封装。库的 Linux SONAME 为 `libtessel_flow.so.1`，只导出 `TESSEL_FLOW_1` 的 `ctg_*` 符号。独立项目可[安装 CMake 包](install.md)并链接 `Tessel::flow`。

- 传入 `CTG_ABI_V1` 创建，版本不匹配时得到 `CTG_VERSION` 和空指针。v1 固定已有函数签名、字段顺序、标识和错误码，未来不兼容布局需新版本。值槽支持有符号 64 位整数、UTF-8 文本和列表模型。事件槽支持 Unit、64 位整数和 UTF-8 文本。每种方向、槽种类和载荷类型使用独立句柄。异步任务、任意函数节点及自定义模块工厂仍通过原 C++ API 使用。
- C 调用方在单个线程拥有图，窗口在主线程运行。图拥有节点、行、作用域和槽。仅对成功创建的图调用一次 `ctg_destroy`，销毁后不可再传入该指针。C++ 由 RAII 释放，Rust 由 Drop 释放且图不跨线程。槽句柄可按值复制，跨图、错误种类、方向和失效代次在使用时重新检查。线序号只在所属图中有意义。
- 键、标题、字体路径是以零结尾的 UTF-8。图返回的 `ctg_bytes` 有效期到下一次返回字节的调用或销毁为止。需要长期保存时按 size 复制。独立打开的[录制文件](#录制文件接口)由录制句柄持有，可跨图使用。不要跨库释放内存。
- 状态码 0 代表成功。失败后立即读取当前线程的 `ctg_error()`，下一次状态调用会覆盖它。所有 C++ 异常在 ABI 边界转换为错误码。关闭 GUI 构建时 `ctg_run` 仍可链接并返回 `CTG_UNAVAILABLE`。
- 语言共有的节点包括整数值源、Unit 事件源、计数器、整数加法、延时值、事件合流、标签、数字显示、按钮、虚拟列表、单行输入框和 CounterPanel 模块。支持三种传播策略、作用域卸载、焦点域、原始输入、语义操作、帧推进、快照、SVG、录制和改线。C++ 模板图和 ABI 图各自拥有独立实例，不要混用句柄。

## 双面板验收

本页所有录制命令都需要新的输出路径，包括双面板、列表、文本和搜索示例。重复试验时请换一个文件名，已有文件会保留。保存和读取的限制见[录制文件接口](#录制文件接口)。

C++、C 和 Rust 示例分别建图。A 从 0 开始，B 从 10 开始，全部重置的事件输出扇出到两个公开 reset 输入。每一帧都通过同一个槽调度器归约。

| 帧 | 输入 | A | B |
|---|---|---:|---:|
| 0 | 首次布局 | 0 | 10 |
| 1 | 指针在 A 按下并释放 | 1 | 10 |
| 2 | Tab 后按空格 | 1 | 11 |
| 3 | 调用全部重置 | 0 | 10 |
| 4 | 同批两次激活 A | 2 | 10 |

```sh
./build/flow_cpp --record build/panels.tape
./build/flow_cpp --replay build/panels.tape
./build/flow_c23 --replay build/panels.tape
cargo run --manifest-path rust/Cargo.toml --example flow -- --replay build/panels.tape
```

[parity.py](../tests/parity.py) 对固定输入记录的每个帧前缀分别启动三个程序，比较数值、完整 JSON（含线序号、槽版本和投递顺序）和 SVG 字节，并独立检查预期数值和 XML。启用 C23、安装 Python 3 和 Cargo 时，CTest 自动构建 Rust 示例并运行三语言对照。缺少 Cargo 时仍保留 C/C++ 对照。Rust 默认 feature 还链接原即时模式库，纯图构建用 `--no-default-features`。Windows 运行时请将动态库所在目录加入 PATH。

## 跨语言虚拟列表

用四根线把滚动位置、激活项和数字显示接到列表。以下代码可在无窗口构建中运行。

```cpp
#include <tessel/flow.hpp>

int main() {
    tessel::flow::Graph g;
    auto label = g.number("chosen", "选中索引");
    auto list = g.indexedList("items", "项目 ", 1'000'000);
    auto first = g.scrollPosition("offset", 1'000'000);
    auto selected = g.lastIndex("selection");
    g.wire(list.scroll, first.in);
    g.wire(first.value, list.first);
    g.wire(list.activate, selected.in);
    g.wire(selected.value, label);
    g.update(420, 216);
    g.scroll(60, 110, 741000);
    g.update(420, 216);
    g.invoke("items/rows/741001");
    g.update(420, 216);
    return g.read(selected.value) == 741001 ? 0 : 1;
}
```

| 功能 | C23 | C++20 | Rust 2024 |
|---|---|---|---|
| 前缀加索引，按需生成 | `ctg_indexed_list` | `indexedList` | `indexed_list` |
| 复制 UTF-8 标签 | `ctg_text_list` | `textList` | `text_list` |
| 累加滚动行数 | `ctg_scroll_position` | `scrollPosition` | `scroll_position` |
| 保存最后一次激活的索引 | `ctg_last_index` | `lastIndex` | `last_index` |
| 连接整数事件槽 | `ctg_wire_i64_event` | `wire` | `wire_i64_event` |
| 按上一帧命中结果投递滚轮 | `ctg_scroll` | `scroll` | `scroll` |

- `scroll` 输出相对行数，正数向后。滚动节点从 0 开始，限制在首项和末项之间，空列表保持 0。将它的值输出接到必填的 `first`。末尾可留白。
- `activate` 输出从 0 开始的绝对索引。示例用 -1 表示还未激活任何项。滚动不会修改选中值。只有可见行能通过 `items/rows/<索引>` 激活。
- 行高须为正数，`max_rows` 为 0 时填满可用空间。两种列表都只为可见项生成行快照。文本列表在构造时复制所有标签，调用返回后可释放输入。列表实例内的标签与顺序固定，回放时需提供相同数据。
- 已有程序可继续链接更新后的 v1 库。使用上述新增符号的程序需同时部署带列表扩展的 `tessel_flow`。自定义标签函数和布局见 [C++20 扩展](scale.md)。

按 [README](../README.md) 配置 `build-graph` 后，可用同一份录制在三个程序中回放。最后一帧的首行索引和选中索引应为 `0 999999`。

```sh
./build-graph/flow_cpp --list-record build-graph/list.tape
./build-graph/flow_cpp --list-replay build-graph/list.tape
./build-graph/flow_c23 --list-replay build-graph/list.tape
TESSEL_LIB_DIR="$PWD/build-graph" cargo run --manifest-path rust/Cargo.toml --target-dir build-graph/cargo --no-default-features --example flow -- --list-replay build-graph/list.tape
```

三语言对照测试逐帧检查 15 帧列表记录，覆盖滚轮越界、指针选择、焦点保持、长按方向键、翻页、键盘激活和语义调用。原生构建可运行 `./build/flow_cpp --list "$FONT"`。Linux 桌面会话可用 `/usr/bin/python3 tests/atspi.py ./build/flow_cpp --list "$FONT"` 验证辅助技术焦点与激活，也可替换为 C23 或 Rust 原生示例。

### 键盘路由

C23 和 C++20 Flow 分别向 `ctg_route` 和 `route` 传入 `CTG_ARROW_UP`、`CTG_ARROW_DOWN`、`CTG_PAGE_UP`、`CTG_PAGE_DOWN`、`CTG_LIST_HOME`、`CTG_LIST_END`。Rust 的 `Input` 使用 `ArrowUp`、`ArrowDown`、`PageUp`、`PageDown`、`ListHome`、`ListEnd`。原来的 `CTG_DOWN`、`CTG_UP` 仍表示指针按下和释放。滚轮继续使用独立的 `ctg_scroll`。

按 [C++20 列表导航规则](scale.md#跨页键盘导航)处理跨页与确认。离屏目标和回车同批到达时，首次 `update` 后检查 `ctg_get_state` 或 `state()` 的 `pending` 字段，有待处理输入时继续推进。导航事件编号占用 10 到 15，调用新编号和回放包含这些编号的记录需要配套的新版库。

## 跨语言文本输入

运行 `./build/flow_cpp --text "$FONT"`、`./build/flow_c23 --text "$FONT"` 或 `cargo run --manifest-path rust/Cargo.toml --example flow -- --text "$FONT"`。窗口自动聚焦输入框。一次插入 `蓝🍵` 会显示 2 个字符、1 次插入。按回车增加提交次数。输入法候选词只参与绘制，确认后才改变数值。

输入框是一个独立作用域，行键为 `<key>/field`。它的 `value` 值槽保存已确认的整行文本，`inserted` 事件槽逐次发送非空插入片段，`submit` 事件槽在非重复回车时输出 Unit。选区移动、删除和预编辑都不会增加插入次数。以下示例不需要窗口或字体。

```cpp
#include <tessel/flow.hpp>

int main() {
    using namespace tessel::flow;
    Graph g;
    auto field = g.textField("query", "输入");
    auto size = g.textLength("size");
    auto inserts = g.countText("inserts");
    g.wire(field.value, size.in);
    g.wire(field.inserted, inserts.in);
    g.update(320, 100);
    g.route(CTG_TAB);
    g.editText(Edit::Compose, "lan", 1, 2);
    g.update(320, 100);
    if (!g.read(field.value).empty()) return 1;
    g.editText(Edit::Insert, "蓝🍵");
    g.update(320, 100);
    return g.read(size.out) == 2 && g.read(inserts.value) == 1 ? 0 : 1;
}
```

| 功能 | [C23](../examples/flow.c) | [C++20](../examples/flow.cpp) | [Rust 2024](../rust/examples/flow.rs) |
|---|---|---|---|
| 创建输入框 | `ctg_text_field` | `textField` | `text_field` |
| 投递编辑操作 | `ctg_edit_text` | `editText` 和 `Edit` | `edit_text` 和 `TextEdit` |
| 按段向左移动 | `CTG_EDIT_SEGMENT_LEFT` | `editText(Edit::SegmentLeft)` | `segment_left(false)?` |
| 按段向右扩选 | `CTG_EDIT_SEGMENT_RIGHT` 配合 `CTG_SHIFT` | `editText(Edit::SegmentRight, {}, -1, 0, true)` | `segment_right(true)?` |
| 撤销和重做 | `CTG_EDIT_UNDO`、`CTG_EDIT_REDO` | `editText(Edit::Undo)`、`editText(Edit::Redo)` | `undo_text()?`、`redo_text()?` |
| 接线 | `ctg_wire_text_value`、`ctg_wire_text_event` | `wire` | `wire_text_value`、`wire_text_event` |
| 读取已确认文本 | `ctg_read_text` | `read` | `read_text` |
| 文本值转字符数 | `ctg_text_length` | `textLength` | `text_length` |
| 保存最后一次插入的片段 | `ctg_last_text` | `lastText` | `last_text` |
| 统计文本事件次数 | `ctg_count_text` | `countText` | `count_text` |
| 检查是否需要刷新视图 | `ctg_needs_update` | `needsUpdate` | `needs_update` |
| 添加固定标签 | `ctg_label` | `label` | `label` |
| 添加接收文本值的只读标签 | `ctg_text_label` | `textLabel` | `text_label` |

- C 传入的初值和编辑载荷用 `ctg_bytes` 指定地址和字节数，最多 `INT32_MAX` 字节。长度不包含结尾的零字节，空串可传 `(ctg_bytes){0}`。函数返回后即可释放输入。无效 UTF-8、内嵌零和换行会被拒绝。输出字节仍遵循上文的图所有权规则。
- 光标、选区、预编辑起点、选中长度及字符统计均按 Unicode 标量计算。`CTG_EDIT_COMPOSE` 设置预编辑，起点 -1 表示末尾，空串取消。`CTG_EDIT_INSERT` 提交片段并替换当前选区。`CTG_EDIT_PLACE` 按起点移动，方向键、Home、End 和 Place 可通过 `CTG_SHIFT` 扩选。完整行为见[单行输入框](text-input.md#路由与绘制)。
- 三种语言的原生窗口都支持[长查询预览](text-input.md#长查询预览)和[鼠标拖选](text-input.md#鼠标拖选)。从预览末尾重新定位或拖选时，录制中的 Place 编辑保存原文的标量偏移。直接调用 `ctg_route` 时，指针坐标只用于行命中和交互路由。自定义后端需按字体测量结果调用 `ctg_edit_text`，拖动时附加 `CTG_SHIFT`。
- 先调用一次 `update` 建立视图，再通过 Tab、指针或焦点域聚焦。编辑返回成功时还要检查 `accepted`，C++ 和 Rust 对应布尔返回值。没有焦点、空插入或预编辑期间被抑制的操作返回假。
- [按段移动和扩选](text-input.md#按段移动和扩选)使用编辑编号 24 和 25。C 调用示例为 `ctg_edit_text(g, CTG_EDIT_SEGMENT_RIGHT, (ctg_bytes){0}, -1, 0, CTG_SHIFT, &accepted)`。只接受空文本、起点 -1 或 0、长度 0，标志可选 `CTG_SHIFT`。调用需要新版库。录制只保存解析后的 Place 编辑，已有支持 Place 的客户端可以回放。
- [撤销和重做](text-input.md#撤销和重做)通过 `ctg_edit_text` 的编辑编号 16 和 17 发送。C 调用示例为 `ctg_edit_text(g, CTG_EDIT_UNDO, (ctg_bytes){0}, -1, 0, 0, &accepted)`。历史为空时仍可接收命令。旧编号和函数签名不变。使用这两个编号或回放包含它们的录制时需要新版库。
- C++20、C23 和 Rust 2024 的原生窗口共用[剪贴板快捷键](text-input.md#剪贴板与长文本)。剪切和粘贴沿用 `CTG_EDIT_BACKSPACE` 与 `CTG_EDIT_INSERT`，不增加录制指令。无窗口回放无需系统剪贴板。
- 首次布局、预编辑变化和单独调用 `tick` 提交新图状态后，`ctg_needs_update` 都会报告需要刷新。此时图的 `pending` 可以为零。用 `update` 发布视图，`inspect(true)` 可读取选区和预编辑内容。
- 文本功能增加 v1 符号，使用时需部署配套动态库。旧客户端可继续运行。

三个示例都能独立录制或回放。下面由 C23 录制，最后一次回放会打印整行文本、最近插入的片段、统计值 `2 5 1`、完整 JSON 和 SVG。

```sh
./build-graph/flow_c23 --text-record build-graph/text.tape > build-graph/text.jsonl
./build-graph/flow_cpp --text-replay build-graph/text.tape
TESSEL_LIB_DIR="$PWD/build-graph" cargo run --manifest-path rust/Cargo.toml --target-dir build-graph/cargo --no-default-features --example flow -- --text-replay build-graph/text.tape
ctest --test-dir build-graph -R 'flow_text|graph_abi|graph_parity' --output-on-failure
```

[跨语言测试](../tests/parity.py)比较独立生成的录制文件，并在 11 个视图边界分别核对已确认文本、光标、预编辑、插入与提交次数、完整 JSON 和 SVG。Linux 桌面可运行 `/usr/bin/python3 tests/atspi.py ./build/flow_cpp --text "$FONT"`，也可将程序替换为 C23 或 Rust 示例。

## 跨语言搜索与模型替换

三种语言都能运行十万行搜索示例。输入 `42` 后应有 3970 项。按 ↓ 进入首项，按 End 再按回车，面板会显示「已选第 99942 行」及其原文。按 Ctrl+F 返回输入框，直接键入 `蓝` 替换原查询。第 99942 行是绿色条目，选择区会标出「不在结果中」。清空查询后仍保留选择。

```sh
./build/flow_cpp --search "$FONT"
./build/flow_c23 --search "$FONT"
cargo run --manifest-path rust/Cargo.toml --example flow -- --search "$FONT"
```

将输入框的已确认文本和数据源接到筛选节点。筛选结果同时驱动搜索面板的列表和滚动位置。用 `lastIndex` 保存激活事件携带的业务键，初值 -1 表示未选择。下面的无窗口示例中，两个同名项可以分别选择。键 42 在换序后移到第 1 行，选择区会更新行号和原文。

```cpp
#include <tessel/flow.hpp>

int main() {
    using namespace tessel::flow;
    Graph g;
    ListItem rows[] = {{3, "红色"}, {8, "蓝色"}, {42, "蓝色"}};
    auto data = g.modelSource("data", rows);
    auto query = g.textField("query", "搜索");
    auto filter = g.modelFilter("filter");
    auto panel = g.searchPanel("items");
    auto list = panel.list;
    auto pos = g.modelPosition("offset");
    auto selected = g.lastIndex("selection");
    g.wire(data, filter.items);
    g.wire(data, panel.source);
    g.wire(query.value, filter.query);
    g.wire(filter.out, list.items);
    g.wire(filter.out, pos.items);
    g.wire(list.scroll, pos.scroll);
    g.wire(pos.first, list.first);
    g.wire(list.activate, selected.in);
    g.wire(selected.value, panel.selected);
    g.update(480, 360);
    g.route(CTG_TAB);
    g.editText(Edit::Insert, "蓝");
    g.update(480, 360);
    g.invoke("items/rows/42");
    ListItem next[] = {{42, "深蓝"}, {8, "蓝色"}};
    g.set(data, next);
    g.update(480, 360);
    return g.read(pos.count) == 2 && g.read(selected.value) == 42 &&
           g.read(panel.selection) == "已选第 1 行    深蓝" ? 0 : 1;
}
```

| 操作 | [C23](../examples/flow.c) | [C++20](../examples/flow.cpp) | [Rust 2024](../rust/examples/flow.rs) |
|---|---|---|---|
| 创建值源 | `ctg_model_source` | `modelSource` | `model_source` |
| 从 UTF-8 行创建值源 | `ctg_model_lines` | `modelLines` | `model_lines` |
| 从 UTF-8 文件创建值源 | `ctg_model_file` | `modelFile` | `model_file` |
| 提交替换数据 | `ctg_set_model` | `set` | `set_model` |
| 子串筛选 | `ctg_model_filter` | `modelFilter` | `model_filter` |
| 滚动位置及总数 | `ctg_model_position` | `modelPosition` | `model_position` |
| 按键标识的虚拟列表 | `ctg_keyed_list` | `keyedList` | `keyed_list` |
| 搜索结果面板 | `ctg_search_panel` | `searchPanel` | `search_panel` |
| 绑定搜索快捷键 | `ctg_bind_search(g, query.value, items.activate)` | `g.bindSearch(query.value, items.activate)` | `g.bind_search(query.value, items.activate)?` |
| 聚焦并全选查询 | `ctg_focus_search(g, &accepted)` | `g.focusSearch()` | `g.focus_search()?` |
| 连接模型值槽 | `ctg_wire_model` | `wire` | `wire_model` |
| 读取项数 | `ctg_read_model_size` | `modelSize` | `model_size` |
| 按显示索引读取一项 | `ctg_read_model_item` | `modelItem` | `model_item` |

- 每次提交完整快照。C23 传入 `ctg_list_item` 数组，每项包含无符号 32 位键和按字节计长的 `ctg_bytes` 标签。Rust 传入 `&[(u32, &str)]`。库在返回前复制数据，最多接收 `UINT32_MAX` 项。标签允许为空或重复，必须是单行 UTF-8。重复键或无效标签会使整个请求失败。用空数组清空模型。
- 只有模型源可以写。提交后，下一次 `update` 或 `tick` 才能读到新值。读取模型项可访问屏幕外的结果，索引从零开始。C 返回的标签遵循图的字节缓冲区寿命。列表仅为可见项创建视觉和辅助对象。
- 筛选按区分大小写的 UTF-8 子串匹配，保留顺序和业务键。输入、退格及撤销时，筛选节点可[复用近期查询的匹配位置](scale.md#连续输入与资源回收)。每个节点最多保留 8 条，预算 4 MiB。更换模型或清空查询会清除旧缓存，空查询返回全部项。匹配项共享原始文本。`first` 是当前结果中的显示索引，`activate` 通过整数事件槽输出业务键。已选键可以暂时不在当前结果中。
- 结果内容或顺序变化时，即使数量不变也会重置首行。给列表和滚动位置连接同一个结果值槽，保持两根线的策略一致。详见[结果变化与滚动时序](scale.md#结果变化与滚动时序)。

搜索示例在第一次更新前绑定输入框和结果列表。使用搜索面板时传入 `panel.list.activate`。这两个新增的 Flow v1 函数需要配套的动态库，旧客户端可继续使用原有接口。无窗口调用时检查 `accepted` 或返回的布尔值。成功后可以在同一批次内插入文字，下一次 `update` 会发布新查询。绑定、焦点域和回放语义见[搜索快捷键](text-input.md#搜索快捷键)。

以下命令用 C++ 录制搜索和模型替换操作，再由三种语言逐视图回放。16 个视图覆盖中文预编辑、跨页选择、按下时换序、重名、快捷键换词、无匹配项和空模型。最后输出 `0 0 4294967295`，表示结果为空、首行位置为零，保留上次选中的最大无符号 32 位键。

```sh
./build-graph/flow_cpp --search-record build-graph/models.tape > build-graph/models.jsonl
./build-graph/flow_c23 --search-replay build-graph/models.tape
ctest --test-dir build-graph -R 'flow_models|graph_abi|graph_parity' --output-on-failure
```

录制期间的外部模型替换会保存完整行数据。[新版记录](#录制与回放)校验初始模型的键、顺序和内容。三个示例都能[录制文件搜索](#录制文件搜索)，也能识别之前使用两个数字框的录制头，按旧布局建图并完整校验旧视图。新面板录制需要新版示例和运行时。

### 搜索面板的槽接口

[SearchPanel](../include/tessel/search_panel.hpp) 是带中文状态提示的可挂载模块。原生 C++ 图用 `ui.mount("items", tessel::SearchPanel{})`，通过返回的 `ports` 连接。Flow 的模块作用域是 `panel.list.scope`。只需要列表时仍可单独使用 `keyedList`。

| 端点 | 方向和类型 | 作用 |
|---|---|---|
| `source` | 输入模型值 | 未筛选的原表，决定选中行号和原文 |
| `list.items` | 输入模型值 | 当前结果，须保持原表的键，决定可见行和数量 |
| `list.first` | 输入整数值 | 结果中的首行索引，从 0 开始 |
| `list.scroll`、`list.activate` | 输出整数事件 | 滚动增量和激活的业务键 |
| `selected` | 输入整数值 | 已选业务键。负值表示未选择，0 是合法键 |
| `summary`、`selection` | 输出文本值 | 结果摘要和选择提示，可读取或接到其他文本值输入 |

- 业务键、原表行号和筛选结果的序号可以不同。行号从 1 开始。当前查询隐藏选中项时，面板仍显示其原文。原表删除该键时显示「已选条目已移除」。应用可以重置选择，也可保留键，待同键数据恢复时重新解析。
- 空列表、无匹配项和未选择分别提示。空字符串标签在面板显示为「（空行）」，读取数据和命令行输出仍是空字符串。状态行无需焦点，辅助技术通过 `items/matches` 和 `items/chosen` 获取当前文本。
- 结果摘要根据实际可用宽度选择完整文案。比如「匹配 500000 行，共 1000000 行」可以缩为 `500000/1000000`，再缩为匹配行数。分子是匹配数，分母是原表总数。无法显示完整数字时只画省略号，连省略号也放不下时留空。
- 长结果在绘制时保留首尾。选择提示优先保留行号和「不在结果中」状态，再用剩余宽度显示文件名等末尾内容。标题本身放不下时可以缩为「已隐藏」或「已选」。缩放窗口只改变显示，`summary` 和 `selection` 值槽、快照、辅助名称及录制都保留完整文字，命令行仍输出原始行号和标签。
- 按 ↓ 进入结果后，Ctrl+C 可[复制当前焦点行](text-input.md#剪贴板与长文本)。这不会触发 `list.activate`，也不会把已选键改成焦点行的键。回放不访问系统剪贴板。
- 只读文本标签接受 UTF-8 值线，例如 `g.wire(panel.summary, g.textLabel("copy"))`。它随值变化重绘并更新辅助技术名称，不响应激活。原生图也可以用 `ui.textLabel("copy")` 接收文本值。该标签与固定文案的 `label` 和接收输入事件的 `textField` 分开。

## 从文件选取一行

把文件路径加在字体后面即可搜索自己的数据。三个程序使用相同的参数。以下命令在仓库根目录执行。

```sh
git -c core.quotepath=false ls-files > build/files.txt
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
./build/flow_cpp --search "$FONT" build/files.txt
./build/flow_c23 --search "$FONT" build/files.txt
cargo run --manifest-path rust/Cargo.toml --example flow -- --search "$FONT" build/files.txt
```

输入 `flow`，按 ↓ 进入结果，按回车或点击某一行。已选键是原文件行号。可以继续筛选和改选。关闭窗口时，程序把最后选中的行号、一个制表符和原文写到标准输出，即使该行已被新查询隐藏。没有选中时不输出。省略文件参数可继续运行十万行内置示例。

没有桌面时，使用 `--search-pick 文件 查询 [序号]`。查询可以是空字符串。序号从 1 开始，默认选第一条，最大为 2147483647。程序把查询发给输入框，再根据结果序号滚动，发送 ↓ 和回车，最后核对激活事件携带的键。没有对应项时成功退出且输出为空。文件读取失败、非法文本或序号格式错误时返回非零状态，诊断写入标准错误。

```sh
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF -DTESSEL_BUILD_C23=ON
cmake --build build-graph --target flow_cpp flow_c23 -j2
printf '铅笔\n蓝色钢笔\n橡皮\n蓝色钢笔\n' > build-graph/items.txt
./build-graph/flow_cpp --search-pick build-graph/items.txt 蓝 2
./build-graph/flow_c23 --search-pick build-graph/items.txt 蓝 2
TESSEL_LIB_DIR="$PWD/build-graph" cargo run --manifest-path rust/Cargo.toml \
  --no-default-features --example flow -- --search-pick build-graph/items.txt 蓝 2
```

三个命令都应输出行号 4 和 `蓝色钢笔`。用 `'' 3` 替换 `蓝 2` 则选取原文件第三行。若只有 C++ 编译器，可省略 `-DTESSEL_BUILD_C23=ON`，只构建 `flow_cpp`。

### 录制文件搜索

三个程序都支持在文件搜索命令末尾加 `--record 新文件`。可录制原生窗口的实际操作，也可录制无窗口选行。沿用上面的四行文件，下面用 C23 录制，再用 C++ 和 Rust 回放。三次都应选中第 4 行。

```sh
session="$(mktemp -d)"
./build-graph/flow_c23 --search-pick build-graph/items.txt 蓝 2 --record "$session/pick.tape"
./build-graph/flow_cpp --search-replay "$session/pick.tape" build-graph/items.txt
TESSEL_LIB_DIR="$PWD/build-graph" cargo run --manifest-path rust/Cargo.toml \
  --no-default-features --example flow -- --search-replay "$session/pick.tape" build-graph/items.txt
```

要录制窗口，先准备 GUI 构建和字体。正常关闭窗口后，下面的第二条命令可以在无窗口环境复核选行。

```sh
./build/flow_cpp --search "$FONT" build-graph/items.txt --record "$session/window.tape"
./build-graph/flow_c23 --search-replay "$session/window.tape" build-graph/items.txt
```

- 录制在选行结束或窗口关闭后独占创建文件。请指定可写的新路径。已有文件会保留，保存失败时命令返回非零状态。未选中、查询无结果或序号超出结果范围也可录制，回放成功后标准输出同样为空。
- 回放须提供相同的逻辑行和顺序。路径、可选的 UTF-8 BOM 和 LF 或 CRLF 换行方式可以不同。回放从原始行号取回最后一次选中的文本，即便随后改变了查询。省略文件参数的 `--search-replay` 仍用于内置示例。
- 文件搜索的记录省去原文件路径和整份初始行表，仍可能包含输入、预编辑、屏幕上出现的行和所选内容。只回放可信记录，分享前先检查隐私。

### 文件格式和内存

- 打开本地文件时，使用 `ctg_model_file(g, "data", path, &out)`、`g.modelFile("data", path)` 或 `g.model_file("data", path)?`。路径为 UTF-8，C 和 C++ 以零结尾，Rust 使用 `&str`。请使用包含这个新增函数的 Flow v1 动态库。三个文件搜索示例都走这个入口。
- 若已持有字节，仍可传给 `ctg_model_lines`、`modelLines` 或 `model_lines`，对应类型是 `ctg_bytes`、`std::string_view` 和 `&[u8]`。直接链接 `tessel_graph` 的程序可用 `ListModel::fromFile(path)` 或 `ListModel::fromLines(text)`。两种输入使用同一套行解析规则，行内容和顺序相同时可以互相回放。
- 使用 UTF-8，允许开头有一个 BOM。换行可以是 LF 或 CRLF。空行占一个行号，重复行和行首尾空格都会保留。末尾换行结束最后一项。空文件和只含 BOM 的文件均为零行。标签遵循单行输入约束，拒绝无效 UTF-8、制表符、NUL、单独的 CR 等控制字符，并报告出错行号。
- 文件接口要求可定位的普通文件，最多 `INT32_MAX` 字节。调用期间请保持文件不变。运行时同步读两遍，先统计行数并预留空间，再分块解析。短读、长度或行数变化会报错，同长度且同行数的原地改写可能无法发现。I/O 错误返回 `CTG_RUNTIME`，超限或格式错误返回 `CTG_INVALID`。这些错误不会创建节点，可用原键重试。
- 成功后图持有完整行表，文件已经关闭，字节输入也可释放。文件接口省去一份完整的文件缓冲，仍需为所有标签、行索引和跨块长行分配内存。参见[峰值内存测量](scale.md#文件加载峰值内存)。首次筛选或改写关键词可能在图线程扫描全表。
- 行号在同一份文件的各次筛选中保持不变。可用 `set` 或 `set_model` 替换模型，文件改动不会自动同步。跨文件重排或增删行时若需保留业务身份，请改用显式键的 `modelSource`。

Linux 上可运行 `/usr/bin/python3 tests/atspi.py ./build/flow_cpp --search-file "$FONT"`。该测试自行创建十万行的临时文件，通过辅助技术接口在两个同名结果中选择原始第 99999 行，改变查询后再核对退出时和无窗口回放时输出的行号与标签。

## 录制与回放

默认不录制。调用 `record()` 只保存操作类型和逻辑帧序号，不足以回放。只有 `record(true)` 才保存可回放载荷。原 C++ 图用 `g.record(true)` 或 `ui.record(true)`，UI 已有首帧时用后者。ABI 使用 `ctg_record(g,1)`。首次交互前开始，在空闲点调用 `stopRecording()` 或 `ctg_stop`。记录和带值快照可能含私有数据，分享前先检查。

- 在新的同构图上调用 `ui.replay(tape)` 或 `ctg_replay`。录制头包含初始拓扑与可编码的初值。自定义计算函数必须保持一致且为纯函数。记录格式独立于 Flow v1 ABI，字符串按字节长度编码，不依赖本机指针或 RTTI 名称。
- 含初始 `ListModel` 输出的载荷记录使用 `TESSEL/2`。在原图描述之后追加一个长度字段，按检查器的节点顺序拼接每个模型的 16 位小写十六进制校验值。每个值使用 FNV-1a 64，依次输入行数、每行的键、标签字节数和标签原始字节。键使用 32 位无符号整数，两个长度使用 64 位无符号整数，均为小端序。校验在首个操作前发现数据偏差，不能用于鉴别来源或防篡改。
- 没有初始模型输出时沿用 `TESSEL/1`。旧记录仍可回放，但旧格式只能核对初始项数与后续视图，可能漏掉屏外变化。读取新版模型记录需要更新运行时。只记元数据的格式保持不变。
- 两种格式都按字节核对初始图和每个视图的 JSON。运行时在[回放时分块比较](scale.md#回放内存测量)，会检查最后一块和字段总长度。即使 JSON 解析结果相同，改变字段内的空白或转义写法也会导致回放失败。
- 以 tick 为逻辑时钟，保存批次边界、输入、外部数据、异步完成值、焦点、尺寸、后端标记、事务改线及卸载。回放不启动真实任务，不执行 effect，按记录注入结果。实时钟或随机数应作为源输入。回放不重现墙钟等待时间。
- 记录支持 Unit、int、int64、bool、有限 float/double、UTF-8 输入和 C++20 的 [ListModel 更新](scale.md#可更新列表与筛选)。纯内部自定义事件由原节点重新派生。无法从记录构造任意新节点工厂，载荷录制期间添加节点或挂载新模块会拒绝该事务。需在拓扑搭好后开始录制。使用可信记录。格式错误、初始图不匹配或视图校验失败会回滚回放。
- [Painter](../include/tessel/paint.hpp) 从不可变 Snapshot 接收圆角矩形和文本。原生窗口和无窗口 SVG 共用命令生成过程。可多次向不同目标绘制同一快照，不会额外消费事件。SVG 使用查看器字体和裁剪，适合验证结构、数值和几何，字形栅格与原生折行仍由真实窗口测试覆盖。

### 录制文件接口

先停止录制，取得完整的字节，再保存到新路径。这样即使目标已经存在，也能保留内存里的录制，换一个路径重试。以下是新增的 Flow v1 入口，已有的内存接口和录制格式保持兼容。

| 操作 | C23 | C++20 Flow | Rust 2024 |
|---|---|---|---|
| 读取文件 | `ctg_load_recording(g, path, &bytes)` | `g.loadRecording(path)` | `g.load_recording(path)?` |
| 独立打开并复用 | `ctg_open_recording(path, &owner, &bytes)` | `Recording file(path)` | `Recording::open(path)?` |
| 在已建好的图中回放文件 | `ctg_replay(g, bytes.data, bytes.size)` | `g.replayFile(path)` | `g.replay_file(path)?` |
| 停止录制并保存到新文件 | `ctg_stop(g, &bytes)` 成功后调用 `ctg_save_new_recording(path, bytes)` | `g.stopToNewFile(path)` | `g.stop_to_new_file(path)?` |
| 保存到新文件 | `ctg_save_new_recording(path, bytes)` | `Graph::saveNewRecording(path, tape)` | `Graph::save_new_recording(path, &tape)?` |

原生 C++ 程序可包含 [recording.hpp](../include/tessel/recording.hpp)，链接 `Tessel::graph` 后调用 `tessel::loadRecording(path)` 和 `tessel::saveNewRecording(path, tape)`。Flow 接口使用 UTF-8 路径。

只需要保存文件时，使用表中的“停止录制并保存到新文件”。C++ 和 Rust 封装直接把图返回的字节交给保存函数，省去一份[完整录制的副本](scale.md#录制写入峰值内存)。C 调用这两个函数期间应保持字节有效，避免在同一张图上读取其他字节。图可保留这个缓冲区直至下次返回字节或销毁。

保存前录制已经结束。即使目标路径已存在或创建文件失败，也不能再次停止同一次录制。需要更换路径重试时，先用 `g.stop()` 取得独立副本，再用最后一行的方法保存。C 可以保留 `ctg_stop` 返回的字节，在它们仍有效时重试保存。

一次回放时，C 可直接把 `ctg_load_recording` 得到的字节传给 `ctg_replay`，两次调用之间避免用同一张图返回其他字节。C++ Flow 和 Rust 可用表中的文件回放方法。需要可修改的独立副本时，`loadRecording` 和 `load_recording` 仍返回字符串和字节向量。

需要先查看录制头再决定如何建图，或在多张图上回放时，可单独持有录制。下面的 C++20 代码演示在同一份文件上回放两次，每次都创建新的同构图。

```cpp
#include <tessel/flow.hpp>

void check(const char* path) {
    tessel::flow::Recording file(path);
    for (int i = 0; i < 2; ++i) {
        tessel::flow::Graph g;
        auto left = g.panel("left", "计数器 A");
        auto right = g.panel("right", "计数器 B", 10);
        auto reset = g.button("reset", "全部重置");
        g.wire(reset, left.reset);
        g.wire(reset, right.reset);
        g.replayBytes(file.bytes());
    }
}
```

传入 `flow_cpp --record` 生成的双面板录制即可。C 的 `ctg_recording* owner` 需要在最后一次使用后调用一次 `ctg_close_recording(owner)`。C++ 的 `Recording` 只能移动，Rust 的 `Recording` 可通过 `file.as_bytes()` 借出只读切片。两者在对象销毁时自动释放录制。文件只在打开时读取，之后文件的移动或删除不会影响已打开的录制。

回放只在调用期间借用字节，请保持输入有效且内容不变。原生 C++ 的 `Graph::replayBytes` 和 `Column::replayBytes` 也可接收没有结尾零字节的 `std::string_view`。输入结束后仍待传播的文本和列表由图持有。见[回放内存测量](scale.md#回放内存测量)。

- 文件接口只读写字节。读取要求普通文件，长度必须在 1 字节至 64 MiB 之间。超限在分配文件缓冲前被拒绝。读取成功后仍需调用 `replay` 核对格式和初始图。
- 保存时先在目标目录写入临时文件，成功关闭后才创建最终文件名。已有文件、硬链接、符号链接和并发写入者占用的路径都会导致保存失败。Windows 用拒绝覆盖的重命名，Linux 优先用 `RENAME_NOREPLACE`，其余 POSIX 环境需要同目录硬链接支持。
- 空载荷与超限返回 `CTG_INVALID`，读写失败或目标已存在返回 `CTG_RUNTIME`。正常报错时会清理自己的临时文件。进程被强制终止可能留下 `.tessel-*.tmp`，其中可能有用户输入。此接口不保证断电后的持久性。

### 录制超限

可回放记录的**单个字段最多 16 MiB，整份记录最多 64 MiB**，按编码后的字节数计算。一次外部模型替换的所有键和标签合用一个字段。一个视图快照中的所有行也合用一个字段，即便画面只显示省略后的文字。比如 3 MiB 的 `&` 在快照里编码成 18 MiB 的 `\u0026`，仅这一行就会超限。

- 初始图描述或模型校验字段过大时，开始录制立即失败。此时图仍可使用，也可改用元数据录制。
- 录制开始后，输入、模型更新或快照超限时，框架释放已录内容，停止追加载荷。窗口、筛选和选择继续工作。即使后续只剩一行结果，也无法恢复本次记录。
- 仍需在空闲点停止录制。单字段超限报 `recording field too large`，总量超限报 `recording too large`。C++ 图抛出 `std::invalid_argument`，Flow v1 返回 `CTG_INVALID`，均已结束录制。文件搜索示例以非零状态退出，不写残缺的录制文件，也不向标准输出写选行结果。可去掉 `--record` 直接运行。新的录制仍须从尚未交互的图开始。

在 Linux 桌面运行 `/usr/bin/python3 tests/atspi.py ./build/flow_cpp --search-overflow "$FONT"`，可验证首帧超限后仍能用辅助技术筛选十万行数据并选中原表第 99999 行，关闭窗口才收到录制错误。

## 检查与热重连

运行 `python3 tools/inspect_graph.py build/flow_cpp`，服务只监听 127.0.0.1，默认随机端口。启动独立的图进程供调试，不会自动接管其他窗口。检查器维护最近 128 个快照，支持导入单帧或数组形式的 `inspect()` JSON。打开本地快照或导出的 HTML 时只能浏览历史。完整载荷记录用于运行时回放，JSON 用于只读检查。

1. 选择面板的数字定位显示节点，展开模块检查内部依赖。绿线是值，紫色虚线是事件。点击投递顺序或使用箭头逐条查看本帧经过的线。
2. 实时示例额外提供监测值和备用重置按钮。选中输入 `monitor.in`，将来源从 `left/count.value` 换成 `right/count.value`。预检成功后再提交。监测值立即同步，两个计数器保持原状态。
3. 可以将 `right/reset.in` 改接到 `alternate.out`，或切换到 Deferred 并用“推进一批”检查延迟交付。历史浏览期间禁用改线。回到最新帧恢复调试。
4. 对任意原生图可用 `g.inspect()` 导出元数据，`ui.inspect(true)` 包含行和值。程序化调试使用 `g.rewire(revision, wire, sourcePath, policy, preview)`。预检和提交都校验公开性、方向、类型、单写入、图版本和环路。失败保留当前图，成功则返回新线序号。多线事务仍使用 `g.edit` 或 `ui.edit`。
