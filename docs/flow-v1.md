# Tessel Flow v1

## ABI 与所有权

C++ 直接使用模板节点、自定义模块、异步和效果时继续链接 `tessel_graph` 或 `tessel_ui`。跨动态库的应用链接 `tessel_flow`，只依赖 [graph.h](../include/tessel/graph.h) 的 C 布局。C++20 [flow.hpp](../include/tessel/flow.hpp) 和 Rust [graph.rs](../rust/src/graph.rs) 是同一 ABI 的封装。库的 Linux SONAME 为 `libtessel_flow.so.1`，只导出 `TESSEL_FLOW_1` 的 `ctg_*` 符号。CMake 目标可直接用于子项目。

- 传入 `CTG_ABI_V1` 创建，版本不匹配时得到 `CTG_VERSION` 和空指针。v1 固定已有函数签名、字段顺序、标识和错误码，未来不兼容布局需新版本。值槽传递有符号 64 位整数。按钮用 Unit 事件槽，列表用独立的 64 位整数事件槽，三者不能混接。其余 C++ 自定义类型不跨 ABI。异步任务、任意函数节点及自定义模块工厂仍通过原 C++ API 使用。
- C 调用方在单个线程拥有图，窗口在主线程运行。图拥有节点、行、作用域和槽。仅对成功创建的图调用一次 `ctg_destroy`，销毁后不可再传入该指针。C++ 由 RAII 释放，Rust 由 Drop 释放且图不跨线程。槽句柄可按值复制，跨图、错误种类、方向和失效代次在使用时重新检查。线序号只在所属图中有意义。
- 键、标题、字体路径是以零结尾的 UTF-8。库复制输入，回放记录通过指针和长度传入。返回的 `ctg_bytes` 由图持有，有效期到下一次返回字节的调用或销毁为止。需要长期保存时按 size 复制。Rust 和 C++ 封装已复制。不要跨库释放内存。
- 状态码 0 代表成功。失败后立即读取当前线程的 `ctg_error()`，下一次状态调用会覆盖它。所有 C++ 异常在 ABI 边界转换为错误码。关闭 GUI 构建时 `ctg_run` 仍可链接并返回 `CTG_UNAVAILABLE`。
- 语言共有的节点包括整数值源、Unit 事件源、计数器、整数加法、延时值、事件合流、数字显示、按钮以及独立的 CounterPanel 模块。支持三种传播策略、作用域卸载、焦点域、原始输入、语义操作、帧推进、快照、SVG、录制和改线。C++ 模板图和 ABI 图各自拥有独立实例，不要混用句柄。

## 双面板验收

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

## 录制与回放

默认不录制。调用 `record()` 只保存操作类型和逻辑帧序号，不足以回放。只有 `record(true)` 才保存可回放载荷。原 C++ 图用 `g.record(true)` 或 `ui.record(true)`，UI 已有首帧时用后者。ABI 使用 `ctg_record(g,1)`。首次交互前开始，在空闲点调用 `stopRecording()` 或 `ctg_stop`。记录和带值快照可能含私有数据，分享前先检查。

- 在新的同构图上调用 `ui.replay(tape)` 或 `ctg_replay`。录制头包含初始拓扑与可编码的初值。自定义计算函数必须保持一致且为纯函数。记录采用独立的 TESSEL/1 格式，字符串按字节长度编码，不依赖本机指针或 RTTI 名称。
- 以 tick 为逻辑时钟，保存批次边界、输入、外部数据、异步完成值、焦点、尺寸、后端标记、事务改线及卸载。回放不启动真实任务，不执行 effect，按记录注入结果。实时钟或随机数应作为源输入。回放不重现墙钟等待时间。
- 记录支持 Unit、int、int64、bool、有限 float/double、UTF-8 输入和 C++20 的 [ListModel 更新](scale.md#可更新列表与筛选)。纯内部自定义事件由原节点重新派生。无法从记录构造任意新节点工厂，载荷录制期间添加节点或挂载新模块会拒绝该事务。需在拓扑搭好后开始录制。总回放输入上限 64 MiB，单字段上限 16 MiB。使用可信记录。格式错误、初始图不匹配或视图校验失败会回滚回放。
- [Painter](../include/tessel/paint.hpp) 从不可变 Snapshot 接收圆角矩形和文本。原生窗口和无窗口 SVG 共用命令生成过程。可多次向不同目标绘制同一快照，不会额外消费事件。SVG 使用查看器字体和裁剪，适合验证结构、数值和几何，字形栅格与原生折行仍由真实窗口测试覆盖。

## 检查与热重连

运行 `python3 tools/inspect_graph.py build/flow_cpp`，服务只监听 127.0.0.1，默认随机端口。启动独立的图进程供调试，不会自动接管其他窗口。检查器维护最近 128 个快照，支持导入单帧或数组形式的 `inspect()` JSON。打开本地快照或导出的 HTML 时只能浏览历史。完整载荷记录用于运行时回放，JSON 用于只读检查。

1. 选择面板的数字定位显示节点，展开模块检查内部依赖。绿线是值，紫色虚线是事件。点击投递顺序或使用箭头逐条查看本帧经过的线。
2. 实时示例额外提供监测值和备用重置按钮。选中输入 `monitor.in`，将来源从 `left/count.value` 换成 `right/count.value`。预检成功后再提交。监测值立即同步，两个计数器保持原状态。
3. 可以将 `right/reset.in` 改接到 `alternate.out`，或切换到 Deferred 并用“推进一批”检查延迟交付。历史浏览期间禁用改线。回到最新帧恢复调试。
4. 对任意原生图可用 `g.inspect()` 导出元数据，`ui.inspect(true)` 包含行和值。程序化调试使用 `g.rewire(revision, wire, sourcePath, policy, preview)`。预检和提交都校验公开性、方向、类型、单写入、图版本和环路。失败保留当前图，成功则返回新线序号。多线事务仍使用 `g.edit` 或 `ui.edit`。
