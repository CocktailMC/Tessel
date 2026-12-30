# P4 大图与长列表

P4 在 C++20 接口上增加可见行生成、布局和绘制扩展。原有 `ct_*` 与 Flow v1 的 `ctg_*` 入口、结构和错误码保持不变。C23、Rust 2024 和 C++20 也可通过 [Flow v1 的列表扩展](flow-v1.md#跨语言虚拟列表)使用固定行高的列表、滚动与选择。自定义标签函数、布局、绘制与统计仍使用原生 C++20 接口。使用 C++ 头文件的程序应与静态库一起重新编译。

## 运行示例

[百万行列表](../examples/virtual_list.cpp)使用现有原生窗口。按 [README](../README.md) 准备桌面依赖后，从仓库根目录运行以下命令。

```sh
cmake -S . -B build
cmake --build build --target virtual_list -j2
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
./build/virtual_list "$FONT"
```

在列表内滚动，点击任意可见行或用 Tab 和回车激活。顶部的已选序号从 1 开始，初始 0 表示尚未选择。滚动后已选序号保持不变。

## 列表和槽

```cpp
using Index = std::int64_t;
tessel::Graph graph;
tessel::Column ui(graph, {0, 0});
auto list = ui.virtualList("rows", 1'000'000, [](Index i) {
    return "Row " + std::to_string(i);
}, {24});
auto offset = graph.fold<Index>("offset", Index{0}, [](Index first, Index delta) {
    return std::clamp<Index>(first + delta, 0, 999'999);
});
graph.wire(list.scroll, offset.in);
graph.wire(offset.value, list.first);
ui.update(800, 480);
```

| 端口 | 类型 | 含义 |
|---|---|---|
| `first` | `ValueIn<int64_t>` | 请求的首个可见索引，必须连线。显示时夹到有效索引范围，末尾允许留白 |
| `scroll` | `EventOut<int64_t>` | 滚轮和键盘请求的有符号滚动行数，正数向后。业务节点通过 fold 持有滚动位置 |
| `activate` | `EventOut<int64_t>` | 指针、键盘或辅助技术激活的绝对索引，从 0 开始 |

示例的行高为 24，行距为 0，高 480 的视口只产生 20 条行快照。第五个参数 `maxRows` 可限制列表占用的行数，默认 0 表示使用可用空间。列表可以和普通行、其他列表共享一列。空列表没有可操作项。

`virtualList` 使用固定行高和稳定索引，标签函数只为新进入视口的行求值。索引对应的数据在该实例的生命周期内应保持稳定。需要筛选、重排或替换数据时可使用下方的 `keyedList`。可变行高、像素级滚动和离屏辅助技术遍历暂未实现。

每个列表保留一段唯一 ID，行键形如 `rows/42`。输入使用上一帧的命中结果。仍在视口中的项按 ID 保留焦点或捕获，移出时取消捕获并清除焦点，释放动作不会误投给复用同一位置的新行。Tab、Invoke、AT-SPI 和 UI Automation 使用当前快照中的可见项。载荷录制会记录滚动行数，回放须使用相同的列表、标签函数和布局规则。

## 跨页键盘导航

两个列表接口都支持键盘导航。先按 Tab 聚焦可见项，或在搜索框按 ↓ 进入紧随其后的列表。移动焦点不会触发业务选择，按 Enter 或空格才会投递 `activate`。

| 按键 | C++20 `InputKind` | 行为 |
|---|---|---|
| ↑ / ↓ | `ArrowUp` / `ArrowDown` | 按当前显示顺序移动一项，支持长按。位于整个结果集的第一项时，↑ 可返回相邻的输入框 |
| Page Up / Page Down | `PageUp` / `PageDown` | 按视口内完整行数翻页，至少一行，受 `maxRows` 限制 |
| Home / End | `ListHome` / `ListEnd` | 聚焦结果集首项或末项，末页尽量填满 |

跨出可见范围时，输入路由通过现有 `scroll` 事件槽请求滚动。业务节点响应后将新位置接回 `first`。框架按稳定键核对新快照，目标只有在可见且可用时才会获得焦点。未连接滚动处理节点或目标已被筛掉时，不会激活替换到原位置的项。Tab 和 Shift+Tab 仍按可见项顺序遍历。

同批次跨页并按回车时，如果目标尚未显示，激活请求等到目标可见后才进入下一批。手动驱动图时应继续处理 `ui.pending()`，原生窗口会自动推进。使用 Deferred 滚动事件或首行值连线时，导航会等待相应投递。焦点域切换、失焦和拓扑修改会取消尚未确认的请求。原始的程序化 `invoke` 始终只接受当前可见项。

`RowSnapshot::position` 提供从 0 开始的显示索引和当前结果总数。它与业务键分开。AT-SPI 通过 `posinset` 和 `setsize` 提供从 1 开始的位置和总数，Windows UI Automation 使用 PositionInSet 和 SizeOfSet，超出平台整数范围的属性留空。只有可见项拥有辅助对象，翻页进入的焦点项会发出焦点变化通知。

运行 `ctest --test-dir build-graph -R navigation --output-on-failure` 可验证连续翻页、可见范围裁剪、两条线的九种传播策略组合、筛选与确认同批输入、焦点域卸载和回放。

## 可更新列表与筛选

C++20 的 `Column::keyedList` 把数据集也作为值槽。每项有一个列表内唯一的 32 位无符号键。下面的示例将查询词改为“蓝”，筛选后第一项的键仍然是 42。

```cpp
#include <tessel/model_position.hpp>

int main() {
    using namespace tessel;
    Graph g;
    Column ui(g);
    ListModel colors({{8, "红色"}, {42, "浅蓝"}, {2, "深蓝"}});
    auto data = g.source("data", colors);
    auto query = g.source("query", std::string{});
    auto hits = g.combine<ListModel, std::string, ListModel>("filter", ListMatcher{});
    auto list = ui.keyedList("colors");
    auto pos = g.mount("offset", ModelPosition{}).ports;
    g.wire(data, hits.left);
    g.wire(query, hits.right);
    g.wire(hits.out, list.items);
    g.wire(hits.out, pos.items);
    g.wire(list.scroll, pos.scroll);
    g.wire(pos.first, list.first);
    ui.update(320, 240);
    g.set(query, std::string("蓝"));
    return ui.update(320, 240).rows.front().key == "colors/42" ? 0 : 1;
}
```

- 修改数据时用 `g.set(data, ListModel({{2, "深蓝"}, {42, "天蓝"}}))` 提交新版本。重复键会在构造模型时被拒绝。同一键始终代表同一业务项，允许改名和换序。业务项改变时须分配新键。
- `first` 是筛选结果中的显示位置。`scroll` 传递相对行数，`activate` 提交稳定键，载荷均为 `int64_t`。[ModelPosition](../include/tessel/model_position.hpp) 同时提供首行和匹配总数。结果的键、顺序或文字变化时，首行归零。过滤掉的行发生变化且筛选结果相同时，保留首行。
- 指针捕获与焦点跟随仍然可见的键。按下后若该项移动，原位置上的新项不会接收这次释放。项目移出视口时清除捕获与焦点。相邻列表可以有相同的键。
- 模型持有全部文字，复制模型只共享只读存储。`filter` 按顺序对每一行调用一次谓词。全部命中时直接复用输入，部分命中时只保存匹配项在原始存储中的位置，零命中时返回独立空模型。重绘只检查可见行。已知总数且标签能按需生成时，`virtualList` 可以省下完整数据集的存储。
- 检查器只显示模型项数。[载荷录制与回放](flow-v1.md#录制与回放)在开始时扫描初始模型，按序校验键和标签。多个槽共享同一模型时只扫描一次，各筛选切片独立计算。常规帧、检查器和元数据录制无需计算此校验值。回放时应提供相同的初始模型。外部提交的新模型及标签会写入记录，单次编码上限为 16 MiB。[录制超限](flow-v1.md#录制超限)时模型更新仍会生效，停止录制时报告失败。大数据集适合固定初始模型，录制查询词并在回放时重新计算筛选结果。

运行 `ctest --test-dir build-graph -R 'keyed_list|list_search|flow_models' --output-on-failure` 可验证十万项筛选、改名、焦点、回滚、模块卸载和回放。原生 `native_test` 还会在按住鼠标时筛选中文标签，然后测试松手和回车。通过动态库使用时，见 [Flow 三语言搜索示例](flow-v1.md#跨语言搜索与模型替换)。

### 选择定位

`model.indexOf(key)` 返回当前快照中从 0 开始的显示索引，键不存在时返回空的 `std::optional`。键 0 和显示索引 0 都是有效值。已知原表索引时可以传给 `hits.indexOf(key, sourceIndex)`。运行时先核对该位置的键，即使原表已换序，过期的提示也不会指向错误的行。

[搜索面板](flow-v1.md#搜索面板的槽接口)只在原表或选择键变化时重新查找行号和原文。查询变化时，用原表索引检查该项是否仍在结果中。对于 `fromLines` 生成的行号键，可直接定位原始行。共享原表的筛选切片按序保存偏移量，已知原表位置时可二分查找。任意业务键找不到有效提示时需要线性查找，以节省常驻索引占用的内存。

### 连续输入与资源回收

`ListModel::matching(query)` 适合单次查询。连续输入可像上例那样把 `ListMatcher{}` 传给 `combine`，每个筛选节点使用一个实例。Flow 的 `ctg_model_filter` 和原生 `search_list` 已采用该实现。查询区分大小写，按 UTF-8 子串匹配。

对同一份不可变输入，追加字符只会缩小结果集。以“行号 #1”到“行号 #1000000”为例，按顺序输入时的工作量如下。

| 查询 | 需要检查的行数 | 匹配行数 |
|---|---:|---:|
| `4` | 1,000,000 | 468,559 |
| `42` | 468,559 | 49,401 |
| `421` | 49,401 | 3,999 |
| 清空 | 0 | 1,000,000 |

- 当新查询以前一次查询为前缀，且上次结果索引仍然存活时，只检查上次匹配的行。已知没有匹配的前缀可以直接返回空结果。首次查询、缩短、改写、换数据源或索引已释放时可能需要重新扫描全部输入行。不同筛选切片即使来自同一份原始数据也会单独判断。
- 匹配器只保存一个查询及弱引用。它不延长源模型和结果索引的寿命。非空结果与原始模型共享存储，保存历史结果会保留整份原始数据。`size()` 是结果行数，`retainedRows()` 是背后共享的总行数，多个切片的总行数不能直接相加。
- 直接调用 `matcher(model, query)` 时，保留返回值直到下次调用即可复用索引。图会持有已提交的输出。`matcher.examined()` 返回该实例最近一次调用检查的行数。匹配器包含可变的查询记录，请在图的单写线程使用。

### 无窗口搜索基准

使用 Release 构建运行[搜索基准](../tools/search_bench.cpp)。该目标需要开启 `BUILD_TESTING`，默认构建不会编译它。

```sh
cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release -DTESSEL_BUILD_GUI=OFF -DBUILD_TESTING=ON
cmake --build build-bench --target search_bench -j2
./build-bench/search_bench
./build-bench/search_bench --panel
```

程序分别加载十万行和百万行，记录解析及创建模型源的耗时。每轮按固定顺序替换输入框文字，覆盖全匹配、逐步缩小、无结果和清空。预热两轮后，每个查询采样 30 次，输出中位数和第 95 百分位耗时，单位为微秒。计时包含编辑事件、图传播、筛选和视图快照更新。文件读取、原生字形排版及 GPU 绘制不在计时范围内。基准检查每步结果，耗时仅用于同机比较。

默认模式使用基础虚拟列表。`--panel` 改用搜索面板，预先选中靠近表尾的行。每轮从 `42` 变为 `421` 时，该行会被筛掉，清空查询后又出现。程序在计时结束后核对面板保留的行号、文本和筛选提示。

### 文件加载峰值内存

文件搜索使用 `ListModel::fromFile`。它先计数，再按 64 KiB 分块填充预留的行表。这样可以省掉原始文件副本和行表扩容时的临时副本，代价是多读一遍。文件应在两次扫描期间保持不变。虚拟化只限制可见行的布局和绘制开销，完整模型仍驻留内存。

下面的 Linux 测量覆盖进程启动、文件加载、筛选、选中末行和退出。在同一台机器上用 Release 版 `flow_cpp` 各运行三次，取峰值常驻内存中位数。基线为 `977844b` 的整文件读取。不同系统、分配器和行长度会影响结果。

| 数据 | 行数 | 文件字节 | 整文件读取 KiB | 分块读取 KiB |
|---|---:|---:|---:|---:|
| 短行 | 100,000 | 1,488,900 | 9,716 | 8,736 |
| 中英文路径 | 100,000 | 9,588,819 | 28,732 | 19,668 |
| 短行 | 1,000,000 | 15,888,900 | 58,992 | 43,948 |
| 中英文路径 | 1,000,000 | 96,888,819 | 247,388 | 153,300 |

可在上面的构建目录中复测。需要 Python 3 和 GNU time。每次应输出最后一行的行号和 `唯一目标-target`。

```sh
cmake --build build-bench --target flow_cpp -j2
python3 - <<'PY'
import subprocess, tempfile
from pathlib import Path
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "lines.txt"
    for count in (100000, 1000000):
        for prefix in ("行号 #", "资料目录 / Tessel 帮助与常用工具 / 文件检索与行选择 / Resource index #"):
            with path.open("w", encoding="utf-8", newline="\r\n") as out:
                for i in range(1, count):
                    print(prefix + str(i), file=out)
                print("唯一目标-target", file=out)
            for _ in range(3):
                subprocess.run(["/usr/bin/time", "-f", "%M KiB", "./build-bench/flow_cpp",
                                "--search-pick", path, "唯一目标"], check=True)
PY
```

### 回放内存测量

用 [replay_bench.py](../tools/replay_bench.py) 录制文件搜索，再分别启动三个程序回放。需要 Linux、Python 3 和 GNU time。只测试一种语言时可只传一个程序路径。

```sh
cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release -DTESSEL_BUILD_GUI=OFF -DTESSEL_BUILD_C23=ON
cmake --build build-bench --target flow_cpp flow_c23 -j2
TESSEL_LIB_DIR="$PWD/build-bench" cargo build --offline --manifest-path rust/Cargo.toml \
    --target-dir build-bench/cargo --no-default-features --example flow
python3 tools/replay_bench.py ./build-bench/flow_cpp ./build-bench/flow_c23 \
    ./build-bench/cargo/debug/examples/flow
```

三组数据都要求选中第二条匹配行并输出 `蓝色二`。小录制用于观察启动开销。第二组在小录制末尾追加 56 MiB 空白，单独观察输入缓冲的开销。第三组让包含 240 万个 `&` 的标签出现在四个视图中，产生 57,611,661 字节的实际录制。长标签参与每帧校验，输出的选中行仍很短。

下表是同机三次回放的峰值常驻内存中位数，单位为 KiB。每格依次列出 `1bbd544`、借用录制字节后的 `e921d0e` 和分块校验后的结果。动态库和 C、C++ 客户端使用 Release，Rust 使用上面命令生成的调试客户端。

| 输入 | C++20 | C23 | Rust 2024 |
|---|---:|---:|---:|
| 小录制 | 5,252 → 5,284 → 5,280 | 5,188 → 5,164 → 5,232 | 5,752 → 5,672 → 5,604 |
| 追加空白 | 234,416 → 62,304 → 62,332 | 176,964 → 62,256 → 62,256 | 234,872 → 62,788 → 62,712 |
| 四个大视图 | 283,984 → 115,212 → 73,056 | 227,748 → 115,268 → 72,988 | 284,460 → 115,656 → 73,404 |

分块校验使四个大视图的回放峰值再降约 37%，对小录制和追加空白的影响很小。回放解析器借用原始字节，按长度切出字段。运行时沿用录制时的 JSON 序列化逻辑，把初始图和各帧视图的输出放进 4 KiB 缓冲区，逐块与原字段比较。长标签直接转义到缓冲区，省去了整份转义文本和整帧 JSON 的临时副本。

录制文件仍会整体读入内存，峰值还包括模型、可见行和回滚所需的状态。需要在回放结束后保存的槽值、待处理输入和列表标签仍由图持有。多次回放可[复用一份独立录制](flow-v1.md#录制文件接口)，每次仍要准备一张新的同构图。

### 录制写入峰值内存

给同一脚本传入 `--record`，分别测量三个客户端从启动到保存文件并退出的开销。脚本核对每次选中的行，并在计时结束后逐字节比较录制文件与第一个客户端生成的样本。

```sh
python3 tools/replay_bench.py --record ./build-bench/flow_cpp ./build-bench/flow_c23 \
    ./build-bench/cargo/debug/examples/flow
```

同机三次峰值常驻内存中位数，单位为 KiB。左侧为 `1e9c598`，右侧为直接写入录制缓冲区后的结果。

| 输入 | C++20 | C23 | Rust 2024 |
|---|---:|---:|---:|
| 小录制 | 5,340 → 5,324 | 5,352 → 5,268 | 5,756 → 5,700 |
| 四个大视图 | 169,828 → 82,408 | 127,480 → 82,444 | 170,200 → 82,856 |

大视图下，C++ 和 Rust 的峰值各降低约 51%，C 降低约 35%。图把命令和转义后的视图直接追加到录制缓冲区，写完字段再插入实际字节数。输入编码失败时只撤回当前命令。[超过录制限制](flow-v1.md#录制超限)时会释放整份记录。C++ 和 Rust 的文件搜索程序还沿用 C 的借用方式，把停止录制得到的字节直接交给文件保存函数。

长字段插入长度时仍会移动数据。录制结束前整份记录保存在内存里，扩容时新旧缓冲区可能同时存在。64 MiB 限制针对最终的录制字节数，不能据此估算进程内存上限。

### 结果变化与滚动时序

`Graph::resetFold<C, E, T>` 使用值输入 `reset` 的初值建立状态。该值变化时，初始化函数根据新值重建状态。事件输入 `in` 每收到一个事件，都用归约函数更新状态，输出到值槽 `value`。该节点遵守组合环路检查。初始化和归约应保持纯函数语义。

例如当前首行是 80，本批又滚动 5 行并收到新结果。默认 Batched 先处理滚动事件，再计算本批的最终结果。结果改变时，位置在本次提交中重置为 0，下一次绘制直接显示新列表的开头。如果结果相同，位置保留为 85，越界时会截到末项。Immediate 和 Deferred 按各自的实际投递时机触发重置或滚动。

## 增量计划

首次校验生成拓扑序。局部重连时，若节点集合不变，且每条新组合依赖都沿原拓扑序向前，则复用原顺序。调度器检查断开的输入，从新增连线的源节点开始，按拓扑顺序只传播实际变化的值。菱形依赖汇合后只计算一次。未更改的延迟投递保留。

增加或卸载节点、出现逆序依赖时，调度器重新进行完整校验和环路检测。失败和预览均保留当前图。事务仍复制图状态以支持回滚，因此局部重连的总成本也受图规模影响。

## 布局与绘制扩展

- 在根作用域首次更新前通过 `ui.setLayout` 注册排列函数。它接收窗口宽高和 `std::span<ct_rect>`，每个普通行或列表占一个矩形。默认列先根据高度约束测量，函数可调整位置与尺寸。坐标和尺寸必须非负且有限，最终结果裁到窗口。不要保留 span。
- `ui.setPaint(key, fn)` 为指定行或列表设置绘制函数。它读取行快照并通过 `Painter` 生成圆角矩形与文字命令。命中、焦点与辅助语义仍基于行的边界和角色。自绘按钮应画出焦点和按下状态。自绘命令的坐标使用窗口逻辑像素。
- 用 `p.singleLine(box, row.text, row.pixels, row.color)` 显示路径等单行内容。文字放不下时，中间显示省略号，连省略号也放不下时留空。原生绘制使用字体度量，SVG 使用估算字宽，两端保留的字数可能不同。按 Unicode 标量截取，组合字符可能被拆开。普通 `text` 命令保留原有行为。
- 默认列表、搜索结果和选中提示使用单行命令。命令直接引用快照中的行文字，测量长行只需检查两端。完整快照、辅助名称和带载荷的录制仍与原文长度有关。自定义 C++ 绘制后端可沿用 `Painter::singleLine` 的默认实现，也可覆盖它。升级后请重新编译继承 `Painter` 的 C++ 代码。Flow v1 的 C 接口未变。
- 标签、布局与绘制扩展必须是纯函数。在生成快照时写入同一张图会被拒绝。交互沿事件槽进入图，绘制阶段只回放命令。
- 视口、约束或拓扑变化会重新布局。行标识、几何、文本、样式与交互状态不变时可复用上一帧命令。快照持有只读命令，不持有用户函数。窗口和 SVG 共用这些命令。这里缓存的是 CPU 绘制命令，原生后端仍呈现完整帧。

## 验收与复测

```sh
cmake -S . -B build-graph -DCMAKE_BUILD_TYPE=Release -DTESSEL_BUILD_GUI=OFF -DTESSEL_BUILD_C23=ON
cmake --build build-graph -j2
ctest --test-dir build-graph --output-on-failure
./build-graph/scale_test
```

[规模测试](../tests/scale.cpp)用工作量和资源数量做断言，同时打印本机耗时。不要把墙钟时间用作跨机器的通过条件。

| 场景 | 验收条件 |
|---|---|
| 1,000 条无关计算路径与一个菱形依赖 | 切换两个输入后沿用原计划，访问 4 个节点，执行 3 次计算，无关路径未执行 |
| 100 万项，800 × 480 视口 | 20 条可见行，移动一行只求一个新标签。跨页移动、捕获、焦点、回放结果正确 |
| 64 个 Counter 面板，单面板连续激活 100 次 | 每次执行 1 个格式化节点，192 行中复用 191 行的绘制命令 |
| 模块反复挂载与卸载 200 次 | 存活节点、槽、线、非根作用域和队列长度回到初始值 |

`Graph::stats()` 返回存活资源数量、累计完整建序次数、最近一次校验或编辑访问的节点数、最近一次提交执行的纯计算次数。存活数量不包含预留的可复用空间。`Column::stats()` 返回累计布局次数，以及最近一次发布快照时新建的绘制列表数、复用数和新生成的列表标签数。曝光直接复用快照，统计值保持不变。
