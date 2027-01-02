# Tessel Fast 与 Fast Lang

Fast 是面向桌面界面的控件与动画库。Fast Lang 用类似 C# 的对象初始化器声明控件、值和事件连线，运行时直接构造 Tessel 图。源码无需 .NET 或脚本宿主。同一份界面可按窗口断点重排，切换主题、筛选列表和更新进度。需要内容驱动的嵌套布局或自定义行绘制时，可继续使用 [C++ Box](boxes.md) 与 [Column](scale.md)。

## 从一个文件开始

```csharp
using Tessel.Fast;

view Pick(480, 240) {
    int current = 0;
    string[] names = ["高山生存", "樱庭物语", "机械工坊"];
    event Launch;

    Choice profile = new(40, 20, 400, 70) {
        Text = names[current], Icon = Cube, Size = 28
    };
    Primary play = new(40, 110, 400, 88) {
        Text = "启动游戏", Enter = Rise(420, 80), Hover = Lift(160)
    };

    wire profile.Click => current.Next(3);
    wire play.Click => Launch;
}
```

点击实例选择器，事件沿显式的线进入整数状态，查表得到新的按钮文字及无障碍名称。启动按钮只向宿主发出一个事件。使用者可以用 [最小示例](../examples/fast/counter.fast) 验证工具，无需游戏、显卡或窗口。

```sh
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF
cmake --build build-graph --target tessel-fast fast_test fast_navigation_test fast_data_test -j2
ctest --test-dir build-graph -R '^fast' --output-on-failure
./build-graph/tessel-fast examples/fast/counter.fast --click advance --inspect
./build-graph/tessel-fast examples/fast/motion.fast --svg --time 400 > build-graph/motion.svg
./build-graph/tessel-fast examples/fast/lemon.fast --set runtime "Java 25" --click cherry --click next --inspect
```

默认模式 `--check` 解析、建图、执行首次布局。`--click` 通过 Column 的事件入口激活可见控件，每次激活后提交一批。`--inspect` 输出包含真实值的图与行快照，应避免提供敏感数据。`--svg` 从首帧起按毫秒采样，默认取动画完成态。`--time` 用于无窗口取样。`--reduce-motion` 跳过过渡并保留最终状态。

## 无窗口录制与回放

用临时清单在竖窗搜索“雪”，按 ↓ 聚焦，切到横窗后按回车选中。回到竖窗，等启动提示到期后打开通知中心。移走清单后，新进程仍能还原同一份 SVG。

```sh
out="$(mktemp -d)"
fast=./build-graph/tessel-fast
view=examples/fast/lemon.fast
printf 'lemon-instances-v1\ninstance 林地\ninstance 雪原\n' > "$out/sample.txt"
"$fast" "$view" --size 420 810 --theme Dark --catalog catalog "$out/sample.txt" \
  --go Library --click refresh --query search 雪 --key Down --resize 1337 543 --key Enter \
  --click playLocal --resize 420 810 --advance 3300 --click notices \
  --record "$out/launch.tape" --svg > "$out/before.svg"
mv "$out/sample.txt" "$out/aside.txt"
"$fast" "$view" --replay "$out/launch.tape" --svg > "$out/after.svg"
cmp "$out/before.svg" "$out/after.svg"
"$fast" "$view" --replay "$out/launch.tape" --inspect > "$out/view.json"
```

`cmp` 应静默通过。检查 `view.json` 的 `rows`，`chosen` 显示“雪原”，`msg0` 显示“启动请求已发出 · 雪原”，焦点在 `closeInbox` 上。预览不会启动游戏。

| 参数 | 行为 |
| --- | --- |
| `--size W H`、`--set FIELD TEXT` | 设置首次布局的尺寸和初值，放在命令行末尾也在所有操作之前生效 |
| `--resize W H` | 按操作顺序重新布局，可多次使用。宽高范围为 1 到 16384，后续 `--tap` 和滚动使用新坐标 |
| `--record PATH` | 从第一批输入前开始录制，包含初值、操作、异步返回的列表和每次发布的视图。成功后只写新文件。[编码后的单个字段最多 16 MiB，整份记录最多 64 MiB](flow-v1.md#录制超限)，一次列表更新的所有键和标签合用一个字段 |
| `--replay PATH` | 从相同的初始图回放并校验各次视图。跳过外部加载，使用记录中的尺寸和输入。不可另传 `--size`、`--set` 或任何操作，包括 `--catalog`、`--lines`、`--wait` 和 `--advance` |

`--record` 和 `--replay` 只能选一个，均支持 `--check`、`--inspect`、`--svg`。录制、回放和 `--resize` 仅用于无窗口模式。`--advance` 触发的到期事件会进入录制。回放后可以用 `--time`、`--reduce-motion` 重新采样最终画面，图集路径由 `--asset` 另行提供。要逐字节比较 SVG，请保持这些选项一致。

**录制含有明文输入、输入法预编辑和列表内容，包括当前屏幕以外的行。** 请只使用可信的本地样本，把文件留在私有目录中。命令行与 `Column::record(true)` 共用格式，回放需要完整的最终视图和匹配的 SDK 与界面。校验范围包括初始图、模型和行快照，颜色、插画等绘制差异请另行比较 SVG。命令行回归测试可用 `ctest --test-dir build-graph -R '^fast_(replay|keys)$' --output-on-failure` 单独运行。

## 原生预览

准备好 [桌面依赖](../README.md#linux-快速开始)，在源码根目录执行。无窗口和原生构建请使用不同目录。

```sh
cmake -S . -B build -DTESSEL_BUILD_GUI=ON
cmake --build build --target tessel-fast -j2
FONT="$(fc-match -f '%{file}' 'WenQuanYi Micro Hei:lang=zh-cn')"
./build/tessel-fast examples/fast/motion.fast --run "$FONT"
```

[动效示例](../examples/fast/motion.fast)可以收起再播放。试试悬停、移开、中途反向以及 Tab 和回车。启动台使用原生指针捕获、键盘焦点和可访问性桥。使用支持 PNG 的 SDL 3.4 或更新版本，可把本地 2160 × 1350 的设计图作为图集传入。

```sh
SHEET=/path/to/Cocktail-Lemon.png
./build/tessel-fast examples/fast/lemon.fast --run "$FONT" --size 1440 900 \
  --asset sheet "$SHEET" \
  --display "$(fc-match -f '%{file}' 'Liberation Sans:style=Bold')" \
  --serif "$(fc-match -f '%{file}' 'Liberation Serif:style=Italic')" \
  --mono "$(fc-match -f '%{file}' 'Liberation Mono')"
```

[Lemon 启动台](../examples/fast/lemon.fast) 从图集中按矩形读取标志、头像、三张缩略图和主插画。第二、三幅画面取自同一幅图的不同区域。文字、导航、状态、选择高亮和图标由控件绘制。图集和字体都不随仓库分发。没有提供图集时，图片显示占位色块。原生模式读取宿主明确绑定的本地 PNG 或 BMP，SVG 中 `--asset` 的值作为可见的外部图片 URL 输出，传入适合分享的相对路径。

点击任一最近实例，当前名称、版本、加载器和卡片选中标志联动。可切换导航、静音开关、通知和插画。示例使用本地演示数据。`Launch`、`OpenFolder` 和 `OpenProfile` 交给宿主处理。命令行预览不访问真实账号、目录或启动游戏。实例库支持搜索和选择，回车发出 `Search`。资源中心演示可折叠的任务状态，不会发起下载。设置页可切换明暗主题。

原生图集可指定颜色键，例如 `sprite logo = new("sheet", 81, 26, 72, 72, #f7f7f5, 12);`。容差为每通道 0 到 64。加载时只对裁剪区域中与边缘连通的相近颜色设置透明度，保留封闭的同色区域。SVG 直接引用原图，不会应用原生色键。需要多后端一致的透明边缘时，使用自带透明通道的素材。

### 移动模式

在带 Wayland 和 Vulkan 的 Linux 触屏设备上，给当前进程设置 `TESSEL_MOBILE=1`。图窗口请求最大化和高像素密度，桌面模式和原有 `ct_run` 绘制循环保持原行为。在设备的图形会话中运行以下命令。

```sh
cmake -S . -B build -DTESSEL_BUILD_GUI=ON -DBUILD_TESTING=ON
cmake --build build --target tessel-fast mobile_test -j2
FONT="$(fc-match -f '%{file}' 'sans:lang=zh-cn')"
TESSEL_MOBILE=1 ./build/tessel-fast examples/fast/lemon.fast --run "$FONT" --size 850 570
TESSEL_MOBILE=1 ./build/mobile_test examples/fast/lemon.fast "$FONT"
```

单指点按沿用指针按下和释放的事件路由。手指在列表行上垂直移动超过 8 个逻辑像素后，框架取消本次点击，按完整行高加行距累计滚动距离。滑出行边界、反向滑动或原行滚出视口时，仍滚动按下时的列表。抬手不确认实例。

一次滑动只对按下时的列表和结果集有效。刷新替换数据、筛选改变结果、弹窗阻挡列表或列表被移除时，剩余滑动失效。即使手指没动就关闭了弹窗，也要抬手再滑。框架用弱引用核对结果集，旧手势不会延长清单的生命周期。普通点按仍按稳定键校验。

第二根手指和 SDL 合成的重复鼠标事件不会再次触发操作。窗口失焦、尺寸或显示缩放变化会取消手势。输入框沿用原有光标与拖选机制。当前支持单指操作，尚无惯性滚动或双指缩放。

布局、命中和编辑器光标使用逻辑坐标。Vulkan 按窗口实际像素数创建交换链，Fast 根据像素密度缓存标签位图，放大系数最多 3，字号最多 512 像素。编辑器继续使用原生字形路径。窗口管理器决定实际可用尺寸。

`mobile_test` 使用临时实例，在真实窗口中注入 SDL 触控事件，检查跨帧滑动、筛选与刷新、弹窗打断、点按去重及录制回放。它会自动退出。手工验收可按[清单预览](lemon.md#p56-启动台接入)传入测试清单，在横竖屏之间切换，确认滑动时页面保持在实例库，点按一项后才返回启动台。

### 窗口测试

本机 GUI 构建可以给 CTest 指定中文字体。默认不注册这组测试。已有图形会话时，在仓库根目录运行以下命令。测试会短暂打开窗口，运行期间请保持焦点。

```sh
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
cmake -S . -B build -DTESSEL_BUILD_GUI=ON -DBUILD_TESTING=ON -DTESSEL_WINDOW_TEST_FONT="$FONT"
cmake --build build --target native_test mobile_test window_motion_test -j2
ctest --test-dir build -L '^window$' --no-tests=error --output-on-failure
```

| 用例 | 验证内容 |
| --- | --- |
| `window_native` | 桌面模式中触摸和鼠标事件同时到达只计数一次，覆盖键盘、输入法组合文字、指针捕获、列表与热重连 |
| `window_motion` | 在原生绘制器中收起并重播 MotionLab，验证延迟入场、通知到期和空闲后的唤醒 |
| `window_mobile` | 在窗口管理器给定的尺寸下运行 Lemon，使用 Fast 原生绘制器和减弱动效模式，回放后比对页面、选择键、首行、通知与 SVG |
| `window_reflow` | 从 420 × 810 竖窗切到 1337 × 543 横窗再切回。回读两种布局的实例库标签像素，检查按住时改变尺寸、失焦后抬手、选择保留和连续点按关闭提示 |

CTest 为每个进程单独设置 `TESSEL_MOBILE`。同一次并行测试中，窗口组依次使用显示器，每项超时 90 秒。强制全屏的窗口管理器可能拒绝调整尺寸，此时可以用 `-R '^window_mobile$'` 单独测试触控。尺寸切换和 SDL 事件注入无法验证传感器旋转及实体触屏。

Linux 没有桌面会话时，用以下命令代替上面的 `ctest` 命令。需要 `xvfb-run`、`xauth`、`dbus-run-session` 和支持 X11 的 Vulkan 驱动，可使用 Mesa lavapipe。

```sh
SDL_VIDEO_DRIVER=x11 xvfb-run -a -s "-noreset -screen 0 1600x1024x24" dbus-run-session -- \
  ctest --test-dir build -L '^window$' --no-tests=error --output-on-failure
```

字体路径保存在构建目录中。用 `cmake -S . -B build -DTESSEL_WINDOW_TEST_FONT=` 关闭注册，或用 `ctest --test-dir build -LE '^window$'` 临时排除窗口组。

## 响应式布局

从[八个控件的实例选择器](../examples/fast/adaptive.fast)开始。把窗口宽度从 720 改为 360，横排的选项会变成一列。输入“樱”，剩下的选项会移到第一个位置。调整窗口只重排已有行，事件槽、输入法、选中状态和可见控件的焦点沿用同一张图。

```csharp
layout Narrow(639, 360, 420) {
    title = new(20, 16, 152, 48, 25, Left);
    dark = new(217, 24, 123, 30, 16, Right);
    query = new(20, 82, 320, 48, Stretch);
    grid(20, 150, 320, 48, 1, 12, 18) { alpine, petal, bench };
    none = new(20, 150, 320, 48, 18, Stretch);
    current = new(20, 340, 320, 48, 20, Stretch);
};
layout Wide(16384, 720, 320, Inherit) {
    grid(28, 164, 664, 52, 3, 20, Center) { alpine, petal, bench };
};
```

每个 `layout` 依次指定最大窗口宽度（含边界）、设计宽度、设计高度。框架按宽度上限从小到大选第一个匹配的布局，声明顺序不影响结果。可选的第四个参数 `Portrait` 只匹配宽度不大于高度的窗口，同上限时优先。没有匹配项时使用原始画布。

横屏手机的窗口可能很宽，但可用高度有限。Lemon 使用 `layout Compact(1023, 850, 570, OrHeight(620))`，宽度不超过 1023 或高度不超过 620 就匹配。这样 1337 × 543 的横屏使用 Compact，617 × 1337 的竖屏仍优先匹配 Phone，1440 × 900 的桌面使用 Desktop。高度上限使用 1 至 16384 的整数逻辑像素。

- 布局块写在控件声明之后。常规块收起未列出的行。要局部覆盖原始布局，指定 `Inherit` 并沿用原始设计尺寸。
- 单项为 `new(x, y, 宽, 高[, 字号][, 锚点])`。网格额外需要列数和行列间距，高度为每行高度。网格只排列当前可见的行，按书写顺序补位。Tab 与绘制顺序仍由控件声明顺序决定。
- 在布局的设计尺寸内等比缩放。剩余横向空间可分给 `Stretch`，也可将行锚定到 `Left`、`Right` 或 `Center`。网格默认拉伸，单项默认居中，垂直方向整体居中。
- `if (ready.Visible) { ... }` 读取布局前已提交的可见条件。例如 Lemon 在竖屏只在启动台安放最近游玩区。此条件不读取最终几何或其他布局块，不能嵌套。
- 编译时拒绝重复断点、未知控件、重复安放、越界和间距挤空单元格。允许不同页面共用坐标。用户仍需检查同一页的交互区域，极小窗口会按比例缩小。大列表适合使用虚拟列表。

## 主题、筛选和进度

```csharp
theme Light { Background = #f7f7f5, Accent = #ffe41c };
theme Dark {
    Background = #17181b, Ink = #f7f7f2, Surface = #292a30, Muted = #b9bdc4,
    Accent = #ffe435, OnAccent = #141416, Border = #565960, Focus = #82bafe, Success = #64dba9
};
percent download = 40;
Switch mode = new(20, 20, 240, 36) { Text = "深色外观", Selected = Theme == Dark };
Progress bar = new(20, 92, 240, 12) { Value = download, Paper = Theme.Border, Change = Smooth(420) };
Text label = new(20, 124, 240, 42) { Text = download, Ink = Theme.Muted };
wire mode.Click => Theme.Next();
```

主题声明放在控件与连线之前。第一套是初始主题，未指定的角色使用内置浅色基准。九个颜色角色分别覆盖背景、正文、表面、次级文字、强调、强调色上的文字、边框、焦点和成功状态。`Ink`、`Paper`、`Accent` 可以引用主题或固定颜色。未声明主题的旧文件继续使用 `Background`。主题控件可接 `Theme.Set(Dark)`、`Theme.Next()` 或 `Theme.Previous()`，宿主也能发送 `setTheme`。两端按事件入队顺序生效。单纯换色无需布局，若 `Visible` 条件随主题变化则会重新布局。

`SearchBox` 暴露已提交的查询值和 `Submit` 事件。输入法预编辑只影响绘制，提交后触发筛选。`Filter = search` 对固定的标题和卡片详情做子串匹配，ASCII 英文字母忽略大小写。`EmptyFor = search` 检查带这个筛选器的行是否均未命中，和页面条件一起使用。布局收起行不会反过来改变查询结果。按 Ctrl+F（macOS 用 Cmd+F）定位唯一可见搜索框，已有焦点的搜索框优先。多框歧义、捕获和输入法组合期间不抢焦点。字号在搜索框声明上指定，按固定逻辑像素排版，以便绘制、指针选择和输入法候选位置一致。

`percent` 保存 0 到 100 的整数。使用 `Value = download` 驱动进度，`Text = download` 自动格式化百分比，`Visible = page == 2 && download != 100` 可以在完成时收起加载动画。用宿主的 `setProgress` 写入，更新和动画计时分离。

```sh
./build-graph/tessel-fast examples/fast/adaptive.fast --size 360 420 --click dark --query query 樱 --svg > build-graph/filter.svg
./build-graph/tessel-fast examples/fast/lemon.fast --size 420 810 --theme Dark --click library --query search forge --click pickWorkshop --svg > build-graph/phone.svg
./build-graph/tessel-fast examples/fast/lemon.fast --size 850 570 --click store --progress download 100 --svg > build-graph/complete.svg
```

`--theme`、`--progress`、`--query` 和 `--click` 按命令行顺序逐个提交。`--query` 替换可见搜索框的内容，空字符串清空。启动前的 `--set` 用于字符串源。原生窗口或 SVG 看到的是这些操作提交之后的首帧。

### 用键盘验证搜索

`--key Find` 与原生 Ctrl+F（macOS 用 Cmd+F）共用 `Column::focusSearch()`。它在当前焦点域中找到搜索框并全选已有内容。`--type TEXT` 将非空的单行文本插入光标处或替换选区。没有可用目标时命令会报错，例如弹窗遮住搜索框，或同时显示多个搜索框且没有一个获得焦点。已知目标键时仍可用 `--query ID TEXT` 直接替换。

下面的例子先输入“高山”，从末尾反向选中这两个字，切换到窄窗后提交“樱”。候选卡只剩“樱庭物语”。底部的当前实例仍是“高山生存”，点击候选卡后才会改变。

```sh
./build-graph/tessel-fast examples/fast/adaptive.fast --size 720 320 \
  --key Find --type 高山 --key ShiftHome --compose ying --resize 360 420 \
  --type 樱 --svg > build-graph/search-keys.svg
```

去掉最后一行的 `--type 樱` 并改用 `--inspect`，可看到查询框的 `text` 仍为“高山”，`preedit` 为 `ying`，`anchor` 为 2，`caret` 为 0。无窗口命令 `--compose TEXT` 模拟输入法预编辑，期间不会改变筛选结果。可用 `--compose ""` 或 `--key Esc` 取消。每条命令单独提交，原生窗口还可在同一批中接收多个按键。

| `--key` 参数 | 有焦点的搜索框中的行为 |
| --- | --- |
| `Home`、`End` | 光标移到开头、末尾。按 `Down` 进入列表后，这两个键转为首项、末项导航。菜单沿用首末项导航 |
| `Left`、`Right`、`SegmentLeft`、`SegmentRight` | 按 Unicode 标量或文本片段移动。给这四个键和 Home、End 加上 `Shift` 前缀可扩展选区，例如 `ShiftLeft` |
| `SelectAll`、`Backspace`、`Delete`、`Undo`、`Redo` | 全选、向前删除、向后删除、撤销、重做。清空可用 `--key SelectAll --key Backspace` |

文本、选区和预编辑通过现有编辑器处理，录制保存解析后的焦点与编辑操作。输入空格用 `--type " "`，`--key Space` 继续用于激活按钮或确认列表项。

## 动态数据源与虚拟列表

一个数据源可以驱动多个列表，每个列表有自己的筛选、滚动和选择。Fast Lang 声明数据入口，宿主决定允许读取的内容。下面的界面可以直接传给 C++ 的 Scene 构造函数。

```csharp
using Tessel.Fast;
view Picker(480, 360) {
    source files;
    event Pick;
    SearchBox query = new(16, 12, 300, 44) { Text = "查找" };
    ListView matches = new(16, 68, 448, 224) {
        Items = files, Search = query, RowHeight = 56
    };
    Text selected = new(16, 305, 448, 40) {
        Text = matches.Selected, Visible = matches.HasSelection
    };
    Button retry = new(330, 12, 134, 44) { Text = "重载", Visible = files.Idle };
    Button stop = new(330, 12, 134, 44) { Text = "取消", Visible = files.Loading };
    wire retry.Click => files.Reload();
    wire stop.Click => files.Cancel();
    wire matches.Activate => Pick;
}
```

### C++20 数据接口

```cpp
#include <tessel/fast.hpp>
#include <chrono>
#include <thread>

void preview(std::string_view source, std::filesystem::path path) {
    tessel::fast::Scene scene(source);
    auto& graph = scene.graph();
    auto& ui = scene.column();
    auto seen = graph.counter("picked");
    graph.wire(scene.event("Pick"), seen.inc);
    auto key = scene.state("matches.Key");
    auto model = scene.items("files");

    scene.setItems("files", tessel::ListModel({{1, "森林"}, {2, "雪原"}}));
    ui.update(480, 360);
    ui.invoke("matches/2");
    ui.update(480, 360);
    if (graph.read(key) != 2 || graph.read(model).size() != 2)
        throw std::logic_error("selection mismatch");
    scene.loadAsync("files", [path](std::stop_token stop) {
        return tessel::ListModel::fromFile(path, stop);
    });
    ui.update(480, 360);
    // 原生窗口可直接进入 tessel::fast::run。无窗口测试等待结果时按批提交。
    while (graph.runningTasks() || graph.pending()) {
        if (graph.pending()) ui.update(480, 360);
        else std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
```

宿主先完成建图和连线，再调用写入方法。Scene、Column 和 Graph 由同一个线程操作。加载器按值捕获所需资源，定期检查停止令牌，不访问界面对象。两次加载可能短暂并发。退出 Scene 会请求停止并等待任务退出，无法中断的外部 I/O 可能延迟退出。原生窗口在有未完成任务时定期检查结果，空闲时停止轮询。

| 成员 | 约定 |
| --- | --- |
| `setItems(id, model)` | 先验证完整快照，成功后排队替换并取消此前的请求。无效输入抛异常，已提交数据不变 |
| `loadAsync(id, loader)` | 保存并立即启动加载器。成功返回空模型也是一次有效替换 |
| `reload(id)`、`cancelLoad(id)` | 使用最近的加载器重试，或请求取消当前任务。缺少加载器的重试进入 Failed。取消已完成的请求不回退数据 |
| `items("files")` | 未筛选的 `ValueOut<ListModel>`。同一快照的复制共享不可变存储 |
| `activated("matches")` | 携带稳定键的 `EventOut<int64_t>`。每次有效确认都会发出，包括再次确认同一行 |
| `state("matches.Key")` | 持续选中键，未选为 -1。0 和 `UINT32_MAX` 均为合法的行键 |
| `state("files.Count")`、`state("matches.Count")` | 完整数量与匹配数量，各自也有同名的 text 输出 |
| `text("matches.Selected")` | 当前选择的完整标签。是否存在选择由 HasSelection 判断 |

每次向同名源提交新请求，先前任务的结果和失败事件都会失效，包括已完成但尚未被图收集的结果。工作线程抛出的异常通过 `Graph::async` 的独立失败事件路由，不把路径和异常原文暴露给界面。原三参数重载保留向调用线程抛出异常的行为。声明式 Reload 和 Cancel 通过显式事件线到达提交后的 effect，后续一批体现状态。录制包含已提交的输入和可选模型载荷，回放跳过外部加载操作。真实清单和带载荷的录制都可能包含私有名称。

### Fast Lang 约定

先声明数据源，再通过 Items 绑定 ListView。在控件引用列表成员前声明该列表。Search 可选，要求同一层的 SearchBox。查询按 UTF-8 子串匹配，区分大小写，使用带容量限制的 ListMatcher 索引缓存。静态控件仍使用原有的 Filter 和 EmptyFor。将搜索框放在列表前面，按 ↓ 进入结果，用方向键、PageUp、PageDown、Home、End 移动焦点，回车确认，Ctrl+F 返回搜索框。

| 用途 | 可用表达式 |
| --- | --- |
| 源状态 | `files.Unbound`、`files.Loading`、`files.Ready`、`files.Failed`、`files.Cancelled` 互斥。Bound 表示离开初始态，Idle 表示当前没有加载 |
| 列表状态 | `matches.Empty`、`matches.HasItems`、`matches.HasSelection`、`matches.NoSelection` 可用于 Visible 或 Selected |
| 数量比较 | `files.Count == 0` 检查完整数据源，`matches.Count != 0` 检查筛选结果。Visible 和 Selected 支持用 `==`、`!=` 与 0 到 4294967296 的整数字面量比较 |
| 文本 | `files.Count`、`matches.Count`、`matches.Selected` 可绑定 Text |
| 事件 | `matches.Activate` 可连接语义事件、页面、对话框或其他动作。Fast Lang 动作只消费触发信号，C++ 通过 activated 读取键 |
| 加载 | `files.Reload()` 和 `files.Cancel()` 只可用于线的目标 |

数量条件复用现有的整数值槽。尚未加载时数量为零，重试期间还可能保留旧数据。要提示用户“清单为空”，应同时检查加载是否成功。Lemon 使用两条互斥的显示条件。

```csharp
Text emptyCatalog = new(20, 230, 356, 42) {
    Text = "清单为空，添加实例后请刷新", Visible = catalog.Ready && catalog.Count == 0
};
Text noMatches = new(20, 230, 356, 42) {
    Text = "没有匹配的实例，请更换关键词",
    Visible = catalog.Ready && catalog.Count != 0 && instances.Empty
};
```

刷新失败、取消和筛选保留完整数据和选择。成功替换后按稳定键重新解析选中项，标签变化自动更新，删除即清空，不会因同键再次出现而恢复。匹配结果变化时回到首行。可见行键形如 `matches/42`，随业务键移动。每个键在同一快照内唯一。标签须为单行 UTF-8，每项最多 4096 字节，空标签的行显示为长划线。

**刷新和确认同批到达时，先更新数据，再按键确认。** Fast 用 Immediate 线接收数据源快照，用 Batched 线提交列表确认。键盘、指针和辅助技术都从已显示的行获取键。若该键在本批最后一份完整数据中已消失，Fast 丢弃这次确认，保留其他仍有效的选择。C++ 的 `activated` 和 Fast Lang 的 `Activate` 共用同一检查，不会误触发页面跳转。保留原键的重排或改名仍可确认，标签取自新数据。

**业务键可以不连续。** 每个 Fast 列表最多暂存最近 8 次确认的键和底层行号，首次点击就能利用已显示行的位置。列表只通过事件槽发送键。图在当前数据源中核对该位置的键，若宿主传入了筛选后的 `ListModel`，还会二分检查该行是否仍属于这个子集。提示命中时，定位开销对完整源为 O(1)，对子集为 O(log n)。重排或同批大量确认使提示失效时，按键查找最坏为 O(n)。提示不会保留旧快照，也不写入录制文件。

声明了 `source` 的视图在同一批次的事件阶段按输入顺序处理有效确认、按钮动作、页面导航、主题和通知。宿主调用 `column().invoke` 得到 `true` 表示当前快照接受了请求。依赖确认结果的操作应连接 `activated` 或 `Activate`。

**让按钮只操作用户看到的选中项。** 对于打开文件、启动实例等操作，在具有 `Click` 的控件上使用 `RequiresSelection`，引用已声明的 `ListView`。例如 Lemon 的启动按钮可以这样写。

```csharp
Primary playLocal = new(84, 773, 516, 114) {
    Text = "启动游戏", Visible = page == Home, RequiresSelection = instances
};
wire playLocal.Click => Launch;
wire playLocal.Click => inbox.Post("启动请求已发出 · " + instances.Selected);
```

没有选择时，按钮隐藏并退出焦点和命中顺序。其他 `Visible` 条件仍须满足。点击时，前端发送已显示的业务键，图在处理本批刷新和排在点击之前的列表操作后核对选中键。如果目标已失效或选中了另一行，所有从该按钮发出的 `Click` 连线都不会触发。指针按下后选中键改变，按钮会解除捕获。同键改名、重排和搜索隐藏选中行仍允许操作。仅设置 `Visible = instances.HasSelection` 可以控制显示，无法校验尚未提交的刷新。

在 C++ 宿主中，用 `scene.selectionClick("playLocal")` 获取 `EventOut<std::int64_t>`。如果同一批次中点击后又选了另一行，事件载荷依然是点击时通过校验的键。该接口只适用于声明了 `RequiresSelection` 的按钮。普通 `scene.event("Launch")` 仍提供 `Unit` 信号。对同一操作只订阅一种入口，避免重复执行。

**搜索后立即导航时，先定位，再确认。** 在一帧内输入“雪”、连按两次 ↓ 再按回车，会确认新结果中的第二项。只有一项时停在首项。翻页使用本次布局的可见行数，窗口同时切换断点也遵循这一规则。没有匹配项时焦点留在搜索框，不会进入旁边的无关列表。

首次按 ↓ 时如果查询尚未提交，框架还没有拿到目标键。此时若完整数据源也发生变化，Fast 只移动焦点，等用户看到新结果后重新确认。单纯改变查询或窗口大小不会取消确认。无窗口宿主在跨页操作后可用 `while (scene.column().pending()) scene.column().update(width, height);` 处理待提交的滚动和确认。后台加载的等待方式见上面的加载示例。

回放会校验初始图。加入列表确认检查后，旧版动态列表录制与新图不匹配。为按钮添加 `RequiresSelection`、为整数状态接入 `Reset` 或让通知引用实例名称也会改变该视图的图结构，包括本版 Lemon 启动台。请用录制时的 SDK 和界面文件回放旧记录，升级后重新录制。

`ListView` 和绑定 `Text = matches.Selected` 的控件在文字放不下时保留首尾，中间显示省略号。窄到无法容纳一个省略号时，只画行背景。搜索、`scene.text("matches.Selected")`、焦点行复制和读屏仍使用完整名称。原生预览按字形宽度估算可用空间，SVG 使用估算字宽，省略位置可能不同。原生后端会在分配位图前复核实际排版尺寸，超出单张位图预算时继续缩短显示文本。

ListView 占一个布局矩形，RowHeight 默认 44，范围 16 到 512，使用与 Column 相同的固定像素行距。布局按可容纳的整行数分配可见区域，极窄视口至少保留一行并裁切。最后一页向上补齐。绘制、命中、焦点和辅助技术共享可见快照，右侧滚动标记只指示位置。列表不创建逐项图节点。所有数据仍驻留内存，读取、校验、完整模型比较和首次筛选可能遍历全部记录。模型替换及筛选在图线程提交，加载器负责后台读取和准备数据。远程分页与可变高度行不在这版接口内。

### 在命令行验证

[可运行示例](../examples/fast/list.fast)覆盖空态、忙碌、取消和错误。Fast Lang 不能打开文件。只有宿主明确传入的路径会被加载。普通文本用原始行号作键，重新排序时如需按业务身份保持选择，使用自定义加载器。命令行的 --catalog 接受 [Lemon 清单](lemon.md#从新版后端导出)。

同一次运行中，对同一数据源再次传入 `--catalog` 会按实例名核对不同导出文件中的业务键。切换 `--catalog` 与 `--lines`，或用 `--lines` 改读另一个路径时，工具先清空旧列表及选择，避免把相同编号的另一行当成原目标。重新加载同一路径的文本文件仍按行号保留选择。

```sh
./build-graph/tessel-fast examples/fast/list.fast --size 560 600 \
  --lines files CMakeLists.txt --query query project --key Down --key Enter --svg > build-graph/list.svg
./build-graph/tessel-fast examples/fast/list.fast --lines files CMakeLists.txt \
  --scroll matches 100 --inspect
```

无窗口模式在每个动作后等候后台任务，首次文件加载失败返回非零退出码。原生模式异步启动，若后续命令依赖数据，可在加载参数后显式传入 --wait。--scroll 使用带符号的行数，--click 仅接受当前可见、可交互的行键。

## 页面导航、菜单与对话框

[独立示例](../examples/fast/navigation.fast)只用一个文件演示保存草稿的流程。在 [Lemon](../examples/fast/lemon.fast) 中点击头像可打开用户菜单，选择“切换本地用户”后，应用会要求确认。铃铛打开通知中心。示例的用户切换只更新会话内的本地演示数据。

```csharp
view Demo(480, 300) {
    navigator page = [Home, Settings];
    notifications inbox(4, 3200);
    event Saved;
    Button more = new(330, 20, 130, 46) { Text = "操作", Paper = #ffe41c };
    Link back = new(20, 20, 100, 46) { Text = "后退", Visible = page.CanBack };
    Text title = new(20, 86, 300, 50) { Text = "设置", Visible = page == Settings };
    Toast feedback = new(20, 218, 440, 54) { Text = inbox.Message, Visible = inbox.Showing };

    menu actions("操作", more, 206, 126) {
        MenuItem save = new(12, 12, 182, 46) { Text = "保存草稿", Size = 17 };
        MenuItem prefs = new(12, 68, 182, 46) { Text = "设置", Size = 17 };
    };
    dialog confirm("确认保存", 316, 156) {
        Text prompt = new(20, 16, 276, 54) { Text = "保存当前草稿？" };
        Button cancel = new(20, 86, 128, 48) { Text = "取消", Size = 16 };
        Button ok = new(164, 86, 132, 48) { Text = "确认", Size = 16, Paper = #ffe41c };
    };

    wire more.Click => actions.Open();
    wire save.Click => confirm.Open();
    wire prefs.Click => page.Go(Settings);
    wire back.Click => page.Back();
    wire cancel.Click => confirm.Close();
    wire ok.Click => confirm.CloseAll();
    wire ok.Click => Saved;
    wire ok.Click => inbox.Post("已保存");
}
```

一个视图最多声明一个 `navigator`。第一页是初始页，路由名在视图中唯一。页面值槽保存从 0 开始的索引，因此 `titles[page]`、`page == Settings` 和原有数字比较均可使用。页面切换保留图、搜索词、选中项和主题。

| 操作 | 行为 |
| --- | --- |
| `page.Go(Settings)` | 进入新页面，清除前进分支，重复进入当前页不会增加历史 |
| `page.Replace(Settings)` | 替换当前历史项 |
| `page.Reset(Home)` | 只保留指定页面 |
| `page.Back()`、`page.Forward()` | 在最多 64 项的历史中移动，越界时保持原页 |
| `page.CanBack`、`page.CanForward` | 绑定历史按钮的 Visible 或 Selected |
| `actions.Open()`、`confirm.Open()` | 打开弹层。菜单由指定锚点的 Click 打开，模态框可从菜单或页面打开 |
| `confirm.Close()`、`confirm.CloseAll()` | 关闭当前层，或从当前层关闭整组弹层。只有本层控件能发起关闭 |

`menu` 和 `dialog` 的首个参数是辅助技术名称。子项坐标相对于弹层左上角，在同一个视图里仍用全局唯一的控件名和普通槽连线。菜单跟随锚点，空间不足时向上展开或贴近窗口边缘。锚点在新断点消失时菜单居中。模态框居中显示，有独立遮罩。弹层使用逻辑像素，空间不足时整体缩小，不参与页面网格。弹层里至少放一个可聚焦控件，建议始终保留取消操作。

**焦点与点击规则**

- 进入弹层时，按声明顺序聚焦第一个可用控件。Tab 和 Shift+Tab 只在最上层循环。菜单支持上下键、Home、End、回车和空格。
- 点击菜单外部会收起菜单，本次点击不会传给背景。模态框忽略外部点击。窗口失焦收起顶层菜单，保留模态框。
- Esc 先取消指针捕获或输入法组合，再次按下才关闭顶层。关闭后聚焦打开它的控件，控件已隐藏时退回首个可用项。切页时优先选择绑定目标页的 Tab。
- 编辑框外可用 Alt+左、Alt+右。后退优先关闭顶层，弹层存在时忽略前进。页面内容中的显式导航会关闭弹层。
- 一个触发槽最多发起一次页面或弹层切换，仍可同时连到业务事件和值更新。提交新快照前不接受旧页面的再次激活。连续自动化操作之间调用 `column().update`。
- 菜单、模态框和页面通过图中的历史值槽驱动。焦点、命中、键盘和辅助技术共享同一份行快照。几何分组只用于定位和限制输入范围。

## 通知管理与时间

`notifications inbox(4, 3200);` 声明一个通知中心，保存最近 4 条消息，每条提示停留 3200 毫秒。每个视图最多一个中心，容量为 1 到 32，停留时间为 0 到 60000 毫秒。0 表示手动关闭。提示按先入先出显示，历史按最新优先排列，容量满时淘汰最早消息。

| 表达式 | 用途 |
| --- | --- |
| `inbox.Post("已保存")` | 将非空、单行、最多 1024 字节的 UTF-8 文本加入历史和提示队列 |
| `inbox.Message`、`inbox.Showing` | 当前提示文字和可见条件 |
| `inbox.Item(0)`、`inbox.Has(0)` | 最新记录及其存在条件。索引须小于声明的容量 |
| `inbox.Empty`、`inbox.HasUnread`、`inbox.Unread` | 空状态、是否有未读消息和未读数文本 |
| `inbox.Dismiss()` | 收起触发控件时界面显示的那条提示，保留历史和未读状态 |
| `inbox.ReadAll()`、`inbox.Clear()` | 将历史标为已读，或清空历史与提示队列 |

**在通知里保留当时的目标。** `Post` 可以直接引用选中行或字符串表，也可以在引用前加一段固定文字。下列每条线都生成一条独立消息。

```csharp
wire instances.Activate => inbox.Post(instances.Selected);
wire playLocal.Click => inbox.Post("启动请求已发出 · " + instances.Selected);
wire launch.Click => inbox.Post("启动请求已发出 · " + names[profile]);
```

- `instances.Selected` 只接受同一列表的 `Activate` 或声明了 `RequiresSelection = instances` 的按钮的 `Click`。框架按通过校验的键取名。同批刷新改了标签时使用新名称，目标失效时整条消息取消。之后切换实例、改名或删除都不会改写历史。
- `names[profile]` 使用本批输入前界面显示的索引。即使同一次点击也会翻页或切换状态，消息仍记录原先的目标。建图时会检查所有可能的索引。
- 动态消息的固定前缀最多 1013 字节。空标签显示为 `—`。总长超过 1024 字节时，框架保留前缀，在 UTF-8 字符边界缩短标签中段并插入 `…`。固定消息和宿主的 `scene.notify` 仍会拒绝超过 1024 字节的输入。

窄窗口绘制 `inbox.Message` 和 `inbox.Item(i)` 时会根据可用宽度再次省略中间文字。读屏、文本槽和 `scene.notifications()` 能读取入队时保存的整条消息。只在用户可查看的历史中引用适合展示的名称。

Lemon 用 `Visible = inbox.Showing && quiet == 0` 控制静音。静音期间提示的时钟继续运行，历史仍能从铃铛查看。新消息与关闭、到期事件都通过图排队。

**一次只关闭用户看到的那条提示。** 假设 A、B、C 依次排队，界面正在显示 A。同一批里两次触发 `Dismiss()`，或者手动关闭与 A 到期同时发生，下一条都显示 B。要继续关闭 B，需先提交并显示新快照。尚无提示时发出的关闭请求不会消耗同批新消息。指针按下后如果提示已经换新，控件会解除捕获，抬手不会关闭新提示。

关闭和到期按消息序号匹配，文字相同的提示仍可区分。绑定了 `Dismiss()` 的视图会新增一个值槽来传递快照中的序号，包括 Lemon 启动台。升级前的录制请配套原 SDK 和视图使用，升级后重新录制。没有这条连线的视图沿用原来的通知图。

原生窗口自动安排下一次唤醒。无窗口宿主先提交输入，再调用 `scene.advanceTime(elapsedMs)`。它使用单调毫秒时钟，返回下次到期还需等待的毫秒数。返回 -1 表示没有定时任务，返回 0 表示已排入到期事件，调用 `column().update` 后重新安排计时。单独调用 `sample` 只做视觉采样。录制文件保存到期事件，回放时无需实时时钟。

```sh
./build-graph/tessel-fast examples/fast/navigation.fast --click more --key Enter --svg > build-graph/modal.svg
./build-graph/tessel-fast examples/fast/lemon.fast --size 420 810 --click identity --key Enter --key Tab --key Enter --advance 3200 --click notices --svg > build-graph/inbox.svg
./build-graph/tessel-fast examples/fast/lemon.fast --go Library --query search forge --go Resources --key Back --inspect
./build-graph/tessel-fast examples/fast/lemon.fast --size 850 570 --notify "资源已就绪" --tap 650 30 --inspect
./build-graph/tessel-fast examples/fast/lemon.fast --size 850 570 --click launch --click cherry --click launch --advance 6500 --click notices --inspect
```

`--tap X Y` 依次发送按下和释放。`--key` 可用 Esc、Tab、ShiftTab、Enter、Space、Up、Down、Home、End、PageUp、PageDown、Back、Forward 和[搜索与编辑键](#用键盘验证搜索)。`--advance` 仅在无窗口模式推进通知时钟，`--time` 选择动画采样时刻。C++20 宿主可用 `navigate`、`back`、`forward` 和 `notify` 排入事件，用 `page()`、`activeLayer()`、`notifications()` 读取提交后的结果。

## 声明与校验

每个文件有一个 `view 名称(宽, 高) { ... }`。声明按照源码顺序定义绘制顺序和焦点顺序，使用 `//` 写行注释。标识符使用 ASCII 字母、数字和下划线，首字符不能是数字。字符串为单行 UTF-8，允许转义引号与反斜线。文件上限 1 MiB，单个字符串最多 1024 字节。坐标和尺寸为整数，画布每边为 1 至 16384。

| 写法 | 用途 |
| --- | --- |
| `color ink = #151515;` | 命名颜色，使用六位 RGB |
| `Background = #f7f7f5;` | 设置背景及后续控件的默认底色 |
| `int index = 0;` | 用来选择页面、实例、开关状态的非负整数 |
| `string vm = "Java 21";` | 可由宿主更新的字符串源，绑定至 `Text` 属性 |
| `string[] a = ["A", "B"];` | 字符串表，使用 `a[index]` 查值 |
| `sprite icon = new("sheet", x, y, w, h);` | 逻辑图集名与像素源区域，图片属性使用 `Image = "icon"` 或表查值 |
| `event Launch;` | 对外暴露 `EventOut<Unit>` |
| `wire button.Click => index.Set(1);` | 设置一个值。`Next(n)` 与 `Previous(n)` 按 n 循环 |
| `wire button.Click => Launch;` | 发布语义事件，一次点击可连到多个不同目标 |
| `wire list.Key => requested.Reset;` | 选中键变化时将整数状态恢复到声明的初值 |

### 目标变化时重置状态

Lemon 用一个值槽保存当前目标的启动请求状态。演示实例编号、是否已绑定清单、本地选中键共同确定目标。按钮上的 `RequiresSelection` 在点击时校验目标，`Reset` 则处理请求发出后目标发生变化的情况。

```csharp
// profile、catalog、instances 和 playLocal 已经声明
int requested = 0;
wire (profile, catalog.Bound, instances.Key) => requested.Reset;
wire playLocal.Click => requested.Set(1);
```

`Reset` 是值输入，无需调用括号。单个值可直接连线，多个值用括号组合。每个 `int` 只接受一条重置线，最多组合 8 个互不重复的输入。输入可用已声明的整数、主题索引 `Theme`、百分比、数据源的 `Bound` 或列表的 `Key`。事件、字符串和循环依赖会在建图前被拒绝。

重置使用图的 `resetFold` 和 Batched 值线。框架在一批动作执行完后比较整组值。只要最终值与上一批不同，就恢复声明的初值，即使这一批也执行了 `Set` 或 `Next`。同一批中切走又切回原目标，重置线不会触发。换页、重新选择同一项、按原键更新名称或重排都不会清除 Lemon 的请求状态。切换目标时，通知中心仍保留已发送的历史消息。

### 控件属性

控件使用 `类型 名字 = new(x, y, 宽, 高) { 属性 = 值, ... };`。名称唯一，位置相对画布左上角。`Visible = page == 0` 将条件变为高度约束，不可见时退出命中和焦点路由。`Selected = current == 1` 绑定持续选择状态，焦点离开后仍保留。`Text` 也是交互控件的可访问名称，纯图标按钮也需要提供。诊断包含行列，检测无效事件端点、重复属性和线、缺失精灵、负数或越界尺寸，以及可能越界的查表。解析器不执行任意 C# 表达式或文件操作。

| 控件 | 常用属性 |
| --- | --- |
| Text、Badge、Status | Text、Size、Ink、Face、Center、Accent |
| Panel、Rule、Marker、Ruler | Paper、Ink、Radius、Icon |
| Button、Primary、IconButton、Link | Text、Hover、Icon、Ink、Accent、Paper。IconButton 的 Radius 在当前样式中指定描边宽度 |
| Tab、Choice、Switch | Text、Selected、Icon、Hover。开关状态用 `Next(2)` 切换 |
| Card、Avatar、Image | Image、Text。Card 还支持 Detail、Note、Selected |
| ListView | Items、Search、RowHeight、Size、Face、Paper、Ink、Accent、Radius 和 Activate 事件 |
| SearchBox | 固定 Text 标签、Size、Paper、Ink、Submit 事件 |
| MenuItem、Chip、Disclosure | 菜单项、选项和折叠开关。使用 Selected 绑定状态，通过 Click 连线切换 |
| Toast | 提示条。通过 Visible 显示或隐藏，Enter 控制入场 |
| Spinner、Skeleton | 可见时循环载入动画，支持 Paper 和 Accent |
| Progress | Value 接受 0 到 100 或 percent 字段，支持 Change、Paper、Accent、Radius |

字体样式包括 Normal、Bold、Display、Serif、Mono。显示和衬线字体把标题适配到给定宽度。内置图标有 Play、Folder、Sliders、Bell、Cube、Left、Right、Arrow、Check、Down、Plus、Star、Coffee、Chip、Puzzle、Grid、Settings。

## 时间与交互

`Enter = Rise(450, 100)` 表示等待 100 毫秒，再用 450 毫秒完成进入动画。持续时间为 1 到 60000 毫秒。Hover 使用相同的时间参数。

| 用途 | 预设 |
| --- | --- |
| 进入 | Fade、Rise、Drop、SlideLeft、SlideRight、Zoom、Pop、Spring、ZoomOut、Glide |
| 进入或悬停 | Bounce、Shake、Pulse、Float |
| 悬停 | Lift、Press、Grow、Underline（Tab） |
| 展开 | Wipe（Rule、Panel、Progress） |
| 内容切换 | Change 支持 Crossfade（Image）和 Smooth（Progress） |

布局和命中始终使用稳定的目标矩形。进入时短暂不可见的控件也可以响应输入。悬停中途反向会从当前进度继续。单调时钟驱动视觉变化，重放数据只包含图和输入。要比较动画帧，还需以同样的时间序列对 `sample` 取样。动画结束后，原生循环停止请求动画帧。进度过渡中途改变目标时，从当前显示值重新插值。换图保留上一张与当前图片，下一次换图会替换上一对。加载指示器在可见期间每 1200 毫秒循环，收起或启用减少动态效果后停止请求动画帧。

### 动画何时需要下一帧

原生窗口在只有延迟动效时等到最早的变化再绘制。等待期间，输入、图更新和通知到期仍可提前唤醒窗口。例如，某个控件声明了 `Enter = Rise(450, 100)`，在第 40 毫秒采样，若没有其他动效，窗口还可以等待 60 毫秒。启用减弱动效会直接完成当前入场。重新启用动画后，已显示的控件保持可见，收起再展开时可以重新播放。

自定义宿主在每次 `scene.sample(nowMs)` 或 `sampleMeasured` 后读取 `scene.nextFrameDelay()`。返回值相对于刚才传入的采样时刻。处理输入或更新图后请重新采样。

| 返回值 | `Picture.animating` | 宿主安排 |
| --- | --- | --- |
| `-1` | `false` | 动画空闲，首次采样前也返回此值 |
| `0` | `true` | 有持续变化，等下一次显示刷新 |
| 正整数 | `true` | 仅有延迟中的变化，按返回的毫秒数设置唤醒时间 |

通知单独使用 [`advanceTime`](#通知管理与时间)。两个接口都给出正等待时间时取较小值。`advanceTime` 返回 0 表示已有事件排队，应先提交下一批图更新。只检查 `Picture.animating` 的旧宿主仍会覆盖整个动画时段。

## C++20 宿主

安装后，命令行工具位于 `bin/tessel`，示例位于 `share/CocktailTessel/fast`。无窗口项目使用 `find_package(CocktailTessel CONFIG REQUIRED COMPONENTS fast)` 并链接 `Tessel::fast`。需要原生窗口时同时请求 `ui`，链接 `Tessel::ui`，并包含 `<tessel/fast_native.hpp>`。

```cpp
#include <tessel/fast.hpp>

void preview(std::string_view source) {
    tessel::fast::Scene scene(source); // examples/fast/lemon.fast
    auto& graph = scene.graph();
    auto& view = scene.column();
    auto launches = graph.counter("requests");
    graph.wire(scene.event("Launch"), launches.inc);
    graph.set(scene.text("runtime"), std::string("Java 25"));
    scene.setTheme("Dark");
    scene.setProgress("download", 75);
    view.update(1440, 900);
    auto activeLayout = scene.layout();
    auto palette = scene.theme();
    view.invoke("launch");
    view.update(1440, 900);
    auto index = graph.read(scene.state("profile"));
    auto count = graph.read(launches.value);
    auto picture = scene.sample(0, true);
    auto markup = tessel::fast::svg(picture);
}
```

在第一次 set 或 update 前完成宿主连线。Fast 拥有 Column 的行和布局。宿主可添加逻辑节点，使用 `scene.graph()` 的槽更新输入，使用 `scene.column()` 的路由、录制与回放。原生入口为 `tessel::fast::run(scene, width, height, options)`。Fast 目前提供 CLI 和 C++20 API。现有 Flow v1 和 C ABI 保持原有入口。

## 验收与限制

P5.6 在 `tests/fast_data.cpp` 中固定了双列表滚动、稳定键重排、取消与晚到结果、异步录制回放和六种 Lemon 窗口尺寸的行为。`tests/fast_catalog.py` 覆盖命令行只读清单、错误输入和五万行文件。安装测试通过外部项目验证 `Tessel::fast`。

`tests/fast_navigation.cpp` 覆盖导航、模态隔离、通知计时和跨断点回放。`tests/fast.cpp` 验证解析、事件顺序、命中、延迟、动画反向、选择、可访问名称和回放。SDK 迁移测试会重新构建外部项目。Linux 下可在有 AT-SPI 的桌面额外执行以下验证。

```sh
python3 tests/atspi.py ./build/tessel-fast examples/fast/lemon.fast --run "$FONT" --reduce-motion
python3 tests/atspi.py ./build/tessel-fast examples/fast/lemon.fast --run "$FONT" --reduce-motion --test-catalog
./build/atlas_gpu
```

原生模式缓存文字和图块表面。Vulkan 只在同一个帧槽的栅栏完成后复用 RGBA 数据。共享图块按尺寸从大到小排列，地址、存活对象或缓冲区发生变化时重新上传。临时表面仍立即复制，单帧 RGBA 上限 64 MiB。大面积连续变化的内容仍有传输成本。

```sh
cmake --build build-graph --target fast_bench
./build-graph/fast_bench examples/fast/lemon.fast
./build-graph/fast_bench examples/fast/lemon.fast --catalog 1000000
./build-graph/fast_bench examples/fast/lemon.fast --sparse 1000000
```

可选的 `--catalog N` 先加载 1000 至 1000000 个合成实例，连续执行 2000 次单行滚动，报告可见行数、图节点数，以及路由、更新和采样的中位耗时与 P95。每步断言只生成一个新标签且没有再次布局。

`--sparse N` 使用相同数量范围的非连续键，交替确认实例库最后两行，共 101 次。每次校验返回启动台后的业务键、名称和图节点数，报告首次、中位和 P95 耗时。计时只覆盖 `invoke` 和 `update`，包括返回启动台的页面切换。构造清单、重新进入实例库和绘制均在计时区间外。

稳定画面基准在 1440 × 900 窗口尺寸预热后，测量七组各 2000 次稳定画面的 CPU 采样，报告每组平均耗时的中位数。对照时使用相同的输入文件和 Release 编译选项。它不包含窗口、文字栅格化和 GPU 呈现。`atlas_gpu` 单独统计 12 帧 128 × 96 固定图块写入 Vulkan 场景缓冲的字节数，并回读像素，覆盖双帧槽、分批绘制、混合表面和资源失效。

SVG 依赖查看器的字体和外部图片加载策略，主要用于布局与状态验证。发布应用时需要自行核实图集与字体的分发许可。
