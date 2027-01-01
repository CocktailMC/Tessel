# Tessel Fast 与 Fast Lang

Fast 是面向桌面界面的控件与动画库。Fast Lang 用类似 C# 的对象初始化器声明控件、值和事件连线，运行时直接构造 Tessel 图。源码无需 .NET 或脚本宿主。这个版本支持固定设计画布和等比缩放，适合启动台和工具面板。需要内容驱动的行列重排或虚拟滚动时，可继续使用 [C++ Box](boxes.md) 与 [Column](scale.md)。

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
cmake --build build-graph --target tessel-fast fast_test -j2
ctest --test-dir build-graph -R '^fast' --output-on-failure
./build-graph/tessel-fast examples/fast/counter.fast --click advance --inspect
./build-graph/tessel-fast examples/fast/motion.fast --svg --time 400 > build-graph/motion.svg
./build-graph/tessel-fast examples/fast/lemon.fast --set runtime "Java 25" --click cherry --click next --inspect
```

默认模式 `--check` 解析、建图、执行首次布局。`--click` 通过 Column 的事件入口激活可见控件，每次激活后提交一批。`--inspect` 输出包含真实值的图与行快照，应避免提供敏感数据。`--svg` 从首帧起按毫秒采样，默认取动画完成态。`--time` 用于无窗口取样。`--reduce-motion` 跳过过渡并保留最终状态。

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

点击任一最近实例，当前名称、版本、加载器和卡片选中标志联动。可切换导航、静音开关、通知和插画。示例使用本地演示数据。`Launch`、`OpenFolder` 和 `OpenProfile` 交给宿主处理。命令行预览不访问真实账号、目录或启动游戏。其他页面只展示切换和局部交互。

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

控件使用 `类型 名字 = new(x, y, 宽, 高) { 属性 = 值, ... };`。名称唯一，位置相对画布左上角。`Visible = page == 0` 将条件变为高度约束，不可见时退出命中和焦点路由。`Selected = current == 1` 绑定持续选择状态，焦点离开后仍保留。`Text` 也是交互控件的可访问名称，纯图标按钮也需要提供。诊断包含行列，检测无效事件端点、重复属性和线、缺失精灵、负数或越界尺寸，以及可能越界的查表。解析器不执行任意 C# 表达式或文件操作。

| 控件 | 常用属性 |
| --- | --- |
| Text、Badge、Status | Text、Size、Ink、Face、Center、Accent |
| Panel、Rule、Marker、Ruler | Paper、Ink、Radius、Icon |
| Button、Primary、IconButton、Link | Text、Hover、Icon、Ink、Accent、Paper。IconButton 的 Radius 在当前样式中指定描边宽度 |
| Tab、Choice、Switch | Text、Selected、Icon、Hover。开关状态用 `Next(2)` 切换 |
| Card、Avatar、Image | Image、Text。Card 还支持 Detail、Note、Selected |
| Progress | Value 取 0 到 100，Paper、Accent、Radius |

字体样式包括 Normal、Bold、Display、Serif、Mono。显示和衬线字体把标题适配到给定宽度。内置图标有 Play、Folder、Sliders、Bell、Cube、Left、Right、Arrow、Check、Down、Plus、Star、Coffee、Chip、Puzzle、Grid、Settings。

## 时间与交互

`Enter = Rise(450, 100)` 表示等待 100 毫秒，再用 450 毫秒完成进入动画。持续时间为 1 到 60000 毫秒。Hover 使用相同的时间参数。

| 用途 | 预设 |
| --- | --- |
| 进入 | Fade、Rise、Drop、SlideLeft、SlideRight、Zoom、Pop |
| 进入或悬停 | Bounce、Shake、Pulse、Float |
| 悬停 | Lift、Press、Grow、Underline（Tab） |
| 展开 | Wipe（Rule、Panel、Progress） |

布局和命中始终使用稳定的目标矩形。进入时短暂不可见的控件也可以响应输入。悬停中途反向会从当前进度继续。单调时钟驱动视觉变化，重放数据只包含图和输入。要比较动画帧，还需以同样的时间序列对 `sample` 取样。动画结束后，原生循环停止请求动画帧。画面使用等比缩放并居中，不做手机断点重排。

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
    view.update(1440, 900);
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

`tests/fast.cpp` 验证解析、事件顺序、命中、延迟、动画反向、选择、可访问名称和回放。SDK 迁移测试会重新构建外部项目。Linux 下可在有 AT-SPI 的桌面额外执行以下验证。

```sh
python3 tests/atspi.py ./build/tessel-fast examples/fast/lemon.fast --run "$FONT" --reduce-motion
./build/atlas_gpu
```

原生模式缓存文字和图块表面。Vulkan 使用有上限的帧缓冲传输 RGBA 数据，单帧最多 64 MiB。大面积连续动画仍有上传开销。SVG 依赖查看器的字体和外部图片加载策略，主要用于布局与状态验证。发布应用时需要自行核实图集与字体的分发许可。
