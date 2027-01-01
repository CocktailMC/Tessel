# 单行文本输入与输入法组合

C++20 的 `Column::textField` 提供可聚焦的单行输入框。把 `value` 接到筛选节点，输入法候选词只出现在当前视图，确认后才更新结果。下面的程序可直接链接 `tessel_graph`，无需窗口或字体。通过动态库调用时，见 [Flow v1 的 C++20、C23 与 Rust 2024 文本输入](flow-v1.md#跨语言文本输入)。

```cpp
#include <tessel/column.hpp>

int main() {
    using namespace tessel;
    Graph g;
    Column ui(g);
    auto query = ui.textField("query", "搜索颜色");
    ListModel colors({{8, "红色"}, {42, "浅蓝"}, {2, "深蓝"}});
    auto filter = g.map<std::string, ListModel>("filter", [colors](const std::string& text) {
        return colors.filter([&](const ListItem& item) {
            return item.label.find(text) != std::string::npos;
        });
    });
    auto results = ui.keyedList("results");
    ui.bindSearch(query.value, results.activate);
    g.wire(query.value, filter.in);
    g.wire(filter.out, results.items);
    g.wire(g.source<std::int64_t>("first", 0), results.first);

    ui.update(320, 240);
    ui.route({InputKind::Tab});
    ui.editText({EditKind::Compose, "lan", 2, 1});
    ui.update(320, 240);
    if (!g.read(query.value).empty() || g.read(filter.out).size() != 3) return 1;
    ui.editText({EditKind::Insert, "蓝"});
    ui.update(320, 240);
    return g.read(filter.out).size() == 2 ? 0 : 1;
}
```

## 搜索应用

[search_list](../examples/search_list.cpp) 默认生成十万条中文条目。启动后搜索框自动获取焦点。输入 `42` 可看到 3970 条结果。按 ↓ 进入结果，再按 End 和回车可选中原始行 99942。按 Ctrl+F 可以直接返回搜索框并全选查询。也可先按 Home，再按 ↑ 返回，保留光标位置。输入法组合期间，方向键留给输入法，Home 和 End 在输入框内移动光标。更多按键见[跨页键盘导航](scale.md#跨页键盘导航)。

也可以用滚轮和鼠标选择。搜索区分大小写，按 UTF-8 子串匹配。结果集变化时滚动位置回到顶部。已选行号保持不变，即使筛选后该行已不可见。同一批次内输入文字并按 ↓ 时，焦点会等待新结果，空结果会保留输入焦点。

同批次继续按 ↑、↓、PageUp、PageDown、Home 或 End，框架会在新结果和布局就绪后依次计算目标。输入 `42` 后紧接着按 ↓、End、回车，也能选中最后一个匹配项。跨页时滚动仍经过列表的事件槽，目标行出现在可见快照后才发出确认。Esc、重新编辑、切换焦点或失焦会取消未处理的导航和确认。回放根据原始输入、布局和列表数据重新定位，框架不会把内部滚动和确认重复录成用户输入。

完成 [GUI 构建](../README.md#linux-快速开始)后，在仓库根目录运行以下命令。第二个例子用当前仓库的文件清单作为真实数据源。

```sh
cmake --build build --target search_list -j2
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
./build/search_list "$FONT"
git -c core.quotepath=false ls-files > build/files.txt
./build/search_list "$FONT" build/files.txt
```

自定义文件遵循 [Flow 的 UTF-8 文件规则](flow-v1.md#文件格式和内存)。每行一个条目，行号从 1 开始，保留空行和重复标签，忽略开头的一个 BOM。请使用没有制表符和控制字符的单行文本，支持 LF 和 CRLF。程序分块加载文件，按匹配位置共享原始数据，只为可见项生成绘制命令。查询在 UI 线程执行。追加字符时可只检查上次匹配的行，退格、撤销和重做可[复用近期查询的索引](scale.md#连续输入与资源回收)。清空查询会释放缓存，之后重新输入或撤销清空可能需要扫描全表。

用 `--record` 录制真实操作，请指定新路径。正常关闭窗口并完成录制后才会保存。如果另一个程序在此期间占用了路径，命令会报错并保留已有文件。输入、候选文本、可见行和选择都可能出现在录制中。回放时保留相同的行内容和顺序，省略数据文件则使用内置示例。新版记录会校验整个初始列表，屏外行的变化也可能导致回放失败。`search_list` 与 [Flow 三语言文件搜索](flow-v1.md#录制文件搜索)使用不同的图，回放时请使用对应的程序。

```sh
session="$(mktemp -d)"
./build/search_list --record "$session/search.tape" "$FONT" build/files.txt
./build/search_list --replay "$session/search.tape" build/files.txt > "$session/search.svg"
```

没有桌面时也能导出测试录制。下面的命令使用内置十万行数据，验证中文预编辑、筛选、翻页、选择和回放。输出的 SVG 应只显示一条匹配 `#99999` 的结果。回放文件[最多 64 MiB](flow-v1.md#录制文件接口)。

```sh
session="$(mktemp -d)"
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF
cmake --build build-graph --target search_list -j2
./build-graph/search_list --verify --record "$session/check.tape"
./build-graph/search_list --replay "$session/check.tape" > "$session/check.svg"
```

旧版 `search_list` 会把文件开头的 BOM 计入首行文本。若旧录制所用的文件带 BOM，在副本开头再加一个 BOM 后用副本回放，例如 `(printf '\357\273\277' && cat original.txt) > build/legacy-copy.txt`。若旧文件最后以单独的 CR 结尾，请在副本中删掉这个 CR。Flow 三语言录制和新建的录制无需转换。

## 备用字体

如果搜索结果中的“🍵”显示为问号，可在启动应用前用 `TESSEL_FALLBACK_FONTS` 指定包含该字符的单色字体。图窗口、即时模式和三种语言的原生示例都使用这项设置。主字体仍由窗口参数指定。

下面的 Linux 示例使用 Noto Sans、中文字体和单色 Noto Emoji。先确认三款字体均已安装，且 `EMOJI` 指向非空的字体文件路径。也可直接填写本机的字体路径。

```sh
cmake --build build --target flow_cpp -j2
LATIN="$(fc-match -f '%{file}' 'Noto Sans:charset=0041')"
CJK="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
EMOJI="$(fc-list -f '%{file}\n' ':family=Noto Emoji:charset=1f375:color=false' | head -n 1)"
printf '%s\n' '中国地图/资料目录/说明🍵.md' '项目计划.txt' > build/font-example.txt
TESSEL_FALLBACK_FONTS="$CJK:$EMOJI" ./build/flow_cpp --search "$LATIN" build/font-example.txt
```

- Linux 用冒号分隔多个文件路径，Windows 用分号。空项和重复路径会跳过。不设置时只使用主字体。备用字体按字号和路径顺序在需要时打开。打不开的备用文件会产生 SDL 警告并跳过，主字体打不开时窗口启动失败。
- 每个 Unicode 标量优先使用主字体，缺字时按配置顺序尝试备用字体，最后使用问号。主字体决定基线和行距。只在相邻字符使用同一字体时计算字偶间距。折行、省略、鼠标定位、选区和输入法光标共用这套度量规则。
- 原生渲染使用单色字形。建议使用轮廓字体，部分仅含彩色图层的字体无法提供可用字形。多码点表情仍按标量处理。复制、辅助技术、录制和回放保留原文。SVG 导出仍用估算字宽和查看器字体。

启用字体回归测试需要 GUI 构建和 SDL3_ttf，运行时无需显示器或 GPU。测试使用缺少“你”和“🍵”的拉丁字体、支持“你”但缺少“🍵”的中文字体，以及支持“🍵”的单色字体。CMake 的测试参数在所有平台均用分号分隔。

```sh
cmake -S . -B build -DTESSEL_TEST_FONTS="$LATIN;$CJK;$EMOJI"
cmake --build build --target font_fallback_test -j2
ctest --test-dir build -R font_fallback --output-on-failure
cmake -S . -B build -DTESSEL_TEST_FONTS=
```

## 端口和时序

| 端口 | 类型 | 何时产生输出 |
|---|---|---|
| `value` | `ValueOut<std::string>` | 本批次结束时的完整 UTF-8 文本。相同值不重复通知 |
| `inserted` | `EventOut<std::string>` | 每次收到非空的已确认输入，载荷为插入的片段。连续两次相同输入仍是两次事件 |
| `submit` | `EventOut<Unit>` | 聚焦时按下非重复的回车键，预编辑期间抑制提交 |

输入经内部事件槽进入归约节点，最终值通过默认的 Batched 线传播。回车和文本输入可能处在同一批次，依赖最终文本的副作用应在 `effect` 里读取已提交的值。预编辑由输入路由器暂存，和指针捕获一样归当前视图管理。输入框可以获取焦点，不能通过按钮的 `invoke` 操作触发。

## 路由与绘制

- 先发布初始快照，再用 Tab、指针或 `ui.focus(id)` 聚焦。原生窗口在输入框获取焦点时开启 SDL 文本输入，使用当前字体的实际字形宽度计算单行可见范围、点击位置和候选窗锚点。离开输入框或切换焦点域会取消预编辑。
- 图窗口默认在初始化 SDL 前声明 `SDL_IME_IMPLEMENTED_UI=composition`，让 SDL 把预编辑文本交给输入框绘制。候选列表仍由系统输入法显示。框架尊重已有的 SDL 提示或环境变量，原有 `ct_*` 即时绘制窗口也保留自己的设置。需要让系统同时绘制预编辑时，可运行 `SDL_IME_IMPLEMENTED_UI=none ./build/search_list "$FONT"`。此时平台可能仅发送最终提交，录制也只包含实际收到的事件。
- `ui.editText` 发送到当前焦点。没有聚焦输入框时返回 false。Insert 替换选区，Backspace 和 DeleteForward 向前或向后删除。Left、Right、Home、End 和 Place 支持扩选。SelectAll 对应 Ctrl+A 或 Command+A。Place 用 `start` 指定光标位置。
- Compose 的 `text` 保存预编辑内容，`start` 和 `length` 指定其中的选择范围。起点为 -1 时放在末尾，范围会裁到有效位置。空预编辑、Escape、失焦和卸载均不提交候选词。普通空格由 SDL 文本输入事件插入。无窗口可用 Insert 发送空格。
- `RowSnapshot::text` 只含已确认的内容。只读的 `editor` 包含选区锚点、光标和预编辑状态。自绘可读取这些字段。SVG 用估算字宽，原生窗口复用现有字体度量和文字排版器。
- 元数据录制和 `inspect(false)` 隐去输入内容。显式载荷录制会保存输入、预编辑和选择位置。回放只需要同构图，不需要再次启动输入法。分享带值的快照或录制前请检查私有信息。

## 长查询预览

在搜索框里粘贴一条长路径，按 ↓ 浏览结果。失焦后，输入框用一个省略号折叠中段，方便同时核对目录和文件名。两端各需容纳至少两个 Unicode 标量，空间不足时只显示开头。聚焦编辑和输入法组合期间始终显示连续的文字。

单击预览中的文字，光标会落在原文对应位置。单击折叠标记的左半边会落在隐藏内容之前，右半边会落在隐藏内容之后。原文自带的省略号仍按普通文字处理。折叠只影响绘制，筛选、剪贴板、辅助技术和带值的快照都使用原文。

## 鼠标拖选

在原生输入框里按住左键，向左或向右拖动即可选中文字。按住 Shift 再单击或拖动会保留原来的选区锚点。松手时即使指针已经移到某个结果上，焦点仍在输入框，结果不会被选中。可以直接复制或输入新文字替换选区。仅改变选区不会触发筛选。

查询比输入框宽时，按住左键拖到输入框左侧或右侧的内边距，停留约 180 毫秒即可向该侧滚动。指针保持不动也能继续扩选。拖回文字区域或滚到行首、行尾就会停止。要一次选到行首或行尾，可松开鼠标后按 Shift+Home 或 Shift+End。

命中测试、文字绘制和输入法候选窗共用可见范围。拖选期间只有边缘滚动会移动这个范围，滚动间隔至少 45 毫秒。慢帧不会一次补发多次移动。跨窗口边界的捕获取决于 SDL 平台支持。Esc 会结束拖选并保留已有选区。失焦、重新布局、切换焦点域或进入输入法组合也会结束拖选。

原生适配器把像素位置换算成 Unicode 标量偏移，通过已有的 Place 编辑事件更新选区。录制保存每次实际到达的位置，回放无需原字体或等待滚动计时。无窗口的 `ui.route` 只负责指针命中、焦点和按钮捕获。自定义后端可在聚焦后显式发送下面两次编辑，选中 `A中🍵Z` 中的 `中🍵`。

```cpp
ui.editText({EditKind::Place, {}, 1});
ui.editText({EditKind::Place, {}, 3, 0, true});
```

## 按段移动和扩选

在输入框里粘贴 `文档/a🍵.md`。从末尾按两次 **Ctrl+←**，再按 **Ctrl+Shift+→**，即可选中 `a🍵`。输入“报告”会得到 `文档/报告.md`。macOS 上用 Option 代替这组快捷键中的 Ctrl。按住方向键可连续移动。

向左时先跳过左侧紧邻的分隔符，再走到上一段开头。向右时先跳过右侧紧邻的分隔符，再走到下一段末尾。光标在段内时会先走到当前段的对应边界。已有选区时，不按 Shift 会先收起选区，停在对应一端。按住 Shift 会保留原锚点，移动光标并选中经过的内容，包括跨过的分隔符。

分隔符包括空格、全角空格等 Unicode 空白、`/ \ . _ - :` 及其全角形式，以及中文逗号、句号和顿号。连续的中文、字母、数字、组合标记和表情可以在同一段内。此规则用于路径和查询编辑，不做中文分词。单独按 ← 或 → 仍按 Unicode 标量移动。输入法组合期间不移动已确认文本的光标，AltGr 组合也不会触发按段移动。

在 C++20 中，输入框获得焦点后可在同一批次内依次发出下面的编辑。

```cpp
ui.editText({EditKind::Insert, "文档/a🍵.md"});
ui.editText({EditKind::SegmentLeft});
ui.editText({EditKind::SegmentLeft});
ui.editText({EditKind::SegmentRight, {}, -1, 0, true});
ui.editText({EditKind::Insert, "报告"});
```

框架会先计算本批次中已有输入的结果，再把目标标量位置作为 Place 事件投递给编辑器。只移动选区不会增加撤销步骤或触发筛选。预览不会提前提交图。若调试时断开或改写编辑器内部的即时输入线，使选区无法确定，命令返回 `false`。录制和回放沿用已有 Place 格式。

## 搜索快捷键

在构建列时调用 `ui.bindSearch(query.value, results.activate)`。两个输出槽分别标识输入框和列表，仍需把 `query.value` 接到筛选节点。列表激活、滚动和已选值沿用各自的线。每个列表只能绑定一个有效输入框，多个列表可以共享同一个查询。跨模块绑定时需要公开这两个槽。

- 在绑定的列表或输入框上按 Ctrl+F，焦点回到对应输入框并全选已确认的文本。没有焦点时，当前焦点域内只能有一个明确的查询目标。其他按钮、未绑定的输入框和列表不会丢失焦点。组合输入和指针捕获期间忽略此快捷键。
- 程序可调用 `ui.focusSearch()`。成功时返回 `true`，选区通过编辑事件槽更新。可以立即接着调用 `ui.editText({EditKind::Insert,"茶"})`，同一批次内先前的文字也会被替换。单独聚焦不会改变查询或已选行，会取消尚未完成的列表导航和等待中的确认。
- 卸载输入框后，旧绑定失效。可在 `ui.edit` 中绑定新的输入框。录制保存实际的焦点目标和全选编辑，回放时无需重发平台按键。

## 撤销和重做

粘贴覆盖了查询时，在输入框按 **Ctrl+Z** 恢复之前的内容和选区。按 **Ctrl+Shift+Z** 或 **Ctrl+Y** 重做。macOS 使用 **Command+Z** 和 **Command+Shift+Z**。例如，用 Ctrl+F 全选“中国”，粘贴一条长路径，再撤销，会重新选中“中国”。按键重复和 AltGr 组合不会触发撤销。输入法预编辑期间，这些操作留给输入法。

每个输入框独立保存历史。一次改变内容的编辑事件对应一步，包括输入法确认、剪切、粘贴、删除和辅助技术替换。平台把连续按键拆成多次输入时，需要按多次撤销。只移动光标、改变选区、取消预编辑或用相同内容替换不会增加历史。撤销后再改写内容，会清除可重做的部分。切换焦点保留历史，卸载输入框会释放历史。

无窗口应用可以调用 `ui.editText({EditKind::Undo})` 和 `ui.editText({EditKind::Redo})`。它们沿当前焦点的编辑事件槽按顺序执行。返回值表示是否接收命令，历史为空时接收后保持原状。同批次的复制可以读到恢复的选区。提交时只有最终文本变化才会沿 `value` 触发筛选。撤销和重做不会再次发出 `inserted` 或 `submit` 事件，也不会访问剪贴板。

每个输入框最多保留 128 步，所有步骤中被替换和新插入的 UTF-8 片段合计最多 2 MiB。超过上限时先丢弃最早的步骤。单次改动自身超过上限时，仍会应用改动并清空该输入框的历史。已删除的文字可能暂时保留在内存中。录制只追加撤销或重做指令，回放需要支持这些指令的运行时。

## 剪贴板与长文本

按 ↓ 把焦点移到列表，Ctrl+C 即可复制焦点行的完整内容。即使屏幕上显示为 `文档/项目/…/使用说明.md`，复制时也会保留中间的目录。复制不触发选中事件，回车才会更新已选行。Ctrl+X 和 Ctrl+V 在列表中无效。

在 Flow 搜索面板中选中长路径后，按 Ctrl+F 改写查询。如果已选行被筛掉，提示会优先保留「已选第 999942 行（不在结果中）」这样的状态，右侧尽量显示文件名。窄窗口会用「不在结果中」或「已隐藏」表示选择仍然有效。重新匹配后，提示可以缩为 `#999942` 或「已选」。读屏软件仍能读出完整行号、状态和路径。

搜索框下方的 `500000/1000000` 表示一百万行中有五十万行匹配。宽度不足时仅显示匹配数。看到单独的省略号时，拉宽窗口即可查看完整数字。

要用结果中的完整路径再次搜索，依次按 Ctrl+C、Ctrl+F、Ctrl+V，即可复制焦点行、全选原查询并粘贴完整路径。此时可以继续用拼音输入，也可以按 ↓ 和回车选中匹配的原始行。

macOS 使用 Command 代替 Ctrl。查找、全选、复制、剪切和粘贴都只响应对应平台的快捷键。额外按下 Shift 或 Alt、用 AltGr 输入字符，或长按产生重复按键时，不会误触这些操作。大写锁定不影响这些快捷键。

复制使用当前显示的结果和稳定键。模型换序或改名后，等新快照发布再复制即可得到新内容。跨页导航尚未到达目标、列表已失焦、原行为空或内容不符合单行 UTF-8 要求时，剪贴板保持原样。空行的占位提示也不会写入剪贴板。

焦点在输入框时，Ctrl+C 复制选区，Ctrl+X 剪切，Ctrl+V 粘贴。先按 Ctrl+A 再按退格键可以快速清空查询。按住 Shift 再用左右方向键即可扩选，向左选取中文和表情也按 Unicode 标量识别。预编辑期间不访问剪贴板。

- 复制只写入所选文字。剪切先写入，成功后通过编辑事件删除选区。空选区和写入失败都保留原文。
- 粘贴只接受非空的单行 UTF-8。含换行、制表符、其他控制字符或非法编码时整次拒绝，保留原选区。替换后的文本上限为 1 MiB，按 UTF-8 字节数计算。这个上限只用于粘贴。成功时 `inserted` 发出一次完整片段，`value` 在批次提交后更新。
- 输入框绘制从光标向前寻找可见起点，只为可见文字保存点击位置。筛选、复制和剪切都使用完整选区，包括屏幕外的内容。

C++20 自定义窗口可实现 `TextClipboard`，在自己的输入路由中调用 `ui.clipboard(ClipboardAction::Paste, backend)`。后端的 `readText()` 和 `writeText(const std::string&)` 是同步操作，失败时分别返回空串和 false。后端执行期间不要再次调用当前图或视图。无窗口示例见[内存剪贴板测试](../tests/clipboard.cpp)。

同批次内先全选再剪切时，框架按事件顺序计算当前选区，不提前提交图或触发筛选。只有剪切产生的删除和粘贴产生的插入会进入编辑事件槽。剪贴板的写入立即生效，丢弃图输入无法撤回已写入的内容。带载荷的录制会包含粘贴的文字，回放只重建编辑结果，不读写系统剪贴板。

## 辅助技术读写

输入框的可读名称始终是创建时传入的标签。读屏程序从独立的文本接口读取已确认的内容。预编辑字符串只参与绘制，候选词改变不会发出文本变化通知。辅助编辑先按行 ID 检查当前焦点域和可见性，成功后聚焦输入框，再通过相同的编辑事件槽修改选区或内容。目标已卸载、被遮蔽到零面积、处于焦点域外或正在预编辑时，写入会被拒绝。

| 平台接口 | 支持的操作 | 限制 |
|---|---|---|
| Linux AT-SPI Text | 读取字符数、文本区间、单个字符、光标和单个选区，移动光标，添加、修改和删除选区 | 使用从零开始的 Unicode 标量偏移，结束位置不含在区间内。`GetText(0, -1)` 读取全文。`GetStringAtOffset` 用空白划分词，用常见句末标点划分句子，不做中文分词 |
| Linux AT-SPI EditableText | 替换全文、按位置插入、删除指定区间 | 不支持剪贴板操作。每次发布快照时，按新旧文本的差异报告删除和插入，单独通知光标和选区变化 |
| Windows UI Automation Value | 读取、替换全文，通知值变化 | COM 调用读取不可变快照。写入成功表示请求已入队，UI 线程重新检查目标后才更新值。尚未提供 TextPattern 选区与范围操作 |

AT-SPI 比较相邻快照中已确认的文本，先保留最长相同前缀，再从剩余内容中保留最长相同后缀。把 `茶🍵杯` 改成 `茶🌵杯` 时，在标量偏移 1 先报告删除 `🍵`，再报告插入 `🌵`。把 `茶茶杯` 改成 `茶茶茶杯` 时，在偏移 2 报告插入一个“茶”。重复提交相同内容不会产生文本变化通知。光标移动和选区变化仍会分别通知。

例如，搜索 `浅蓝` 有 25000 条匹配。在偏移 1 插入一个 `🍵` 后，文本为 `浅🍵蓝`，匹配数为零。删除区间 `[1, 2)` 后恢复原来的匹配。下面的 Linux 测试会在独立的搜索窗口里执行这组操作，同时检查文本事件、焦点和结果选择。需要可用的 AT-SPI 桌面会话、PyGObject、Atspi typelib 和中文字体。

```sh
session="$(mktemp -d)"
/usr/bin/python3 tests/atspi.py ./build/search_list --record "$session/accessible.tape" "$FONT"
./build-graph/search_list --replay "$session/accessible.tape" > "$session/accessible.svg"
```

也可运行 `/usr/bin/python3 tests/atspi.py ./build/search_list --search-file "$FONT"` 验证自定义文件的第 99999 行选择与回放。把选项换成 `--search-overflow` 可验证录制超限后仍能操作窗口，换成 `--search-collision` 可验证另一进程占用保存路径时已有内容保持不变。三个选项也适用于 Flow 示例。

Windows 的 `uia_value` 测试创建隐藏窗口，直接调用提供程序，检查跨线程写入、焦点域限制和窗口销毁后的旧引用。可在 Windows GUI 构建目录中运行 `ctest --test-dir build -C Release -R uia_value --output-on-failure`。该测试还需在 Windows 桌面执行验证。

## 范围与验证

当前偏移量按 Unicode 标量计数。组合字符和由多个码点构成的表情可能分步删除。仅支持单行、从左到右的文本，拒绝无效 UTF-8、换行和控制字符。不提供密码框。Flow v1 保持原有接口。

```sh
cmake --build build-graph -j2
ctest --test-dir build-graph -R 'text_input|clipboard|access_text' --output-on-failure
cmake --build build --target native_test -j2
./build/native_test "$FONT"
```

原生测试向独立窗口发送 SDL 编辑和提交事件，检查候选区域、取消组合、焦点切换与提交结果。它还会在同一批事件里从列表返回输入框，验证 AltGr+A 输入 `ą` 后原查询仍在，普通全选后输入新文字则替换原查询。真实输入法另有下面的可选测试。

## 长文本编辑基准

输入框保留已校验的 Unicode 标量总数。纯 ASCII 文本可以直接用标量偏移定位字节。混合文本从更近的一端查找，每次按 8 字节统计标量起点，再处理剩余部分。选择、替换、输入法组合和读屏读取区间时共用这套定位逻辑。无需为每个字符保存索引，外部输入仍需校验。

以下命令构建[无窗口基准](../tools/text_bench.cpp)。常规构建默认跳过该目标。

```sh
cmake -S . -B build-graph -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DTESSEL_BUILD_GUI=OFF
cmake --build build-graph --target text_bench
./build-graph/text_bench
```

基准使用约 1 MiB 的输入，分别重复 `a` 和 `日志🍵`。位置按标量计，从第一个字符之后、中点和末尾开始测试。`edit` 退格一次再插回原字符，每步都运行图并更新视图。`copy` 把光标左边的一个字符复制到内存剪贴板，计时包含读取当前选区，选区建立在计时之前。两项均预热两次，采样 30 次。测试不含列表筛选、系统剪贴板或 GPU 绘制。

在 Linux x86-64、GCC 16.2 和 Release 下，将同一份基准分别链接到 `8554a54` 和优化后的图运行时，交替运行五轮。下表是各轮 p50 的中位数，单位为微秒。

| 输入和位置 | 编辑（原版） | 编辑（本版） | 复制（原版） | 复制（本版） |
| --- | ---: | ---: | ---: | ---: |
| ASCII 首字符后 | 2337 | 2308 | 38 | 38 |
| ASCII 中点 | 2004 | 1163 | 437 | 38 |
| ASCII 末尾 | 2780 | 1185 | 833 | 39 |
| 中文与表情首字符后 | 1206 | 1221 | 38 | 39 |
| 中文与表情中点 | 2323 | 1650 | 622 | 273 |
| 中文与表情末尾 | 3517 | 1130 | 1194 | 38 |

收益主要集中在中段和末尾。开头附近的变化很小。混合文本中点的定位仍需线性扫描，编辑时移动后续字节、预览待提交事件和更新快照也会产生开销。

### 读屏文本变化基准

运行 `./build-graph/text_bench --changes`，将约 1 MiB 文本开头、中点或末尾的“表”替换为“示”。计时包含计算变化区间、提取删除与插入片段并校验结果。两个已确认的文本快照在计时前构造。无需桌面会话，耗时不含 D-Bus 通信和读屏程序处理。

运行时按块查找相同字节，再把边界收回到完整的 Unicode 标量。前缀、变化区间和后缀只需统计其中较短的两段，就能根据已知总数推算第三段的标量数。生成事件时复用字节边界。即使替换一个字，比较相同内容的工作量仍随文本长度增长。

下表沿用上述环境和五轮采样方法，比较 `989dc9e` 与本版。每格为各轮 p50 的中位数，单位为微秒。

| 重复内容 | 替换位置 | 原版 | 本版 |
| --- | --- | ---: | ---: |
| `a` | 开头 | 6699 | 45 |
| `a` | 中点 | 4633 | 300 |
| `a` | 末尾 | 1591 | 43 |
| `日志🍵` | 开头 | 3409 | 42 |
| `日志🍵` | 中点 | 3787 | 280 |
| `日志🍵` | 末尾 | 3152 | 42 |

## IBus 拼音实测

Linux X11 下，[拼音集成测试](../tests/ibus_pinyin.py)在独立的 Xvfb、D-Bus 会话和临时用户目录中启动 IBus，启用 XIM 和智能拼音，关闭云输入。测试只在虚拟屏幕上按键和点击，不读取个人词库。需要可在 Xvfb 上运行的 Vulkan 驱动（可用 Mesa lavapipe）、中文字体、`xvfb-run`、`xauth`、libXtst、`dbus-run-session`、`gsettings`、IBus 的面板与配置服务、`ibus-libpinyin`、PyGObject，以及 IBus 1.0、Gtk 3.0 和 Gdk 3.0 typelib。

在 Linux GUI 构建中指定测试字体即可启用。默认构建和无窗口测试无需安装输入法。CTest 会测试 C++20，以及当前构建已启用的 C23 和 Rust 回放示例。

```sh
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
cmake -S . -B build -DTESSEL_IBUS_TEST_FONT="$FONT"
cmake --build build -j2
ctest --test-dir build -R ibus_pinyin --output-on-failure
cmake -S . -B build -DTESSEL_IBUS_TEST_FONT=
```

测试用十万行中文数据。输入 `zhongguo` 时搜索框显示预编辑，列表仍有十万行。按空格仅提交一次“中国”，结果收窄到原表第 99942 和 100000 行。继续输入后用退格修改预编辑，分别用 Escape 和失焦取消组合，已确认的查询保持不变。

测试从“中国”末尾向左拖选，在第一条结果上松开鼠标，确认输入框仍有焦点、选区方向正确且没有选中结果。接着复制全文、清空并粘贴，再向左选中“国”字、剪切并粘回。随后将焦点移到第二条结果，检查剪切和粘贴不会改变查询。独立 GTK 客户端逐次核对虚拟屏幕剪贴板中的“中国”、“国”和完整长路径。

从最后一个结果按 Ctrl+F，测试核对焦点和全选范围，再用复制的长路径替换查询，核对只剩原表第 100000 行。按 Ctrl+Z 恢复“中国”的全选范围和两条结果，再按 Ctrl+Y 恢复路径和唯一结果。再次输入 `ni` 并按 Escape 取消预编辑，确认路径、光标和筛选结果保持不变。接着从路径末尾拖到左侧边缘并停留，检查选区随滚动扩展，复制的文字与松手时的选区一致。

按 ↓ 和回车选中该行后，单击长路径预览的右端，检查光标落在原文末尾。按两次 Ctrl+← 再按 Ctrl+Shift+→，验证剪贴板收到文件名中的“说明🍵”，扩展名保持未选中。再按 ↓ 回到结果，确认选中的行保持不变。每份原生录制都会交给所有参与的程序校验快照和完整输出。

也可独立指定录制端和无窗口回放端。下面的命令使用已构建的 GUI 和无窗口示例。

```sh
/usr/bin/python3 tests/ibus_pinyin.py "$FONT" ./build/flow_cpp \
    --replay ./build-graph/flow_cpp ./build-graph/flow_c23
```

此测试依赖智能拼音新词库将“中国”列为首选，允许中间预测词和绘制帧数变化。它检查输入事件、快照和选中行。候选窗的具体位置、Wayland 和 Windows 输入法仍需在相应桌面上验证。
