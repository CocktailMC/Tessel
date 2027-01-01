# Tessel Fast 与 Fast Lang

Fast 是面向桌面界面的控件与动画库。Fast Lang 用类似 C# 的对象初始化器声明控件、值和事件连线，运行时直接构造 Tessel 图。源码无需 .NET 或脚本宿主。同一份界面可按窗口断点重排，切换主题、筛选列表和更新进度。需要内容驱动的嵌套布局或虚拟滚动时，可继续使用 [C++ Box](boxes.md) 与 [Column](scale.md)。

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
cmake --build build-graph --target tessel-fast fast_test fast_navigation_test -j2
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

点击任一最近实例，当前名称、版本、加载器和卡片选中标志联动。可切换导航、静音开关、通知和插画。示例使用本地演示数据。`Launch`、`OpenFolder` 和 `OpenProfile` 交给宿主处理。命令行预览不访问真实账号、目录或启动游戏。实例库支持搜索和选择，回车发出 `Search`。资源中心演示可折叠的任务状态，不会发起下载。设置页可切换明暗主题。

原生图集可指定颜色键，例如 `sprite logo = new("sheet", 81, 26, 72, 72, #f7f7f5, 12);`。容差为每通道 0 到 64。加载时只对裁剪区域中与边缘连通的相近颜色设置透明度，保留封闭的同色区域。SVG 直接引用原图，不会应用原生色键。需要多后端一致的透明边缘时，使用自带透明通道的素材。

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

每个 `layout` 依次指定最大窗口宽度（含边界）、设计宽度、设计高度。按实际窗口宽度选最小匹配上限，声明顺序不影响结果。可选的第四个参数 `Portrait` 只匹配宽度不大于高度的窗口，同上限时优先。没有匹配项时使用原始画布。示例 Lemon 在宽度 1023 及以下选用 Phone 或 Compact，其他正常桌面尺寸使用 Desktop。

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
| `inbox.Dismiss()` | 收起当前提示，保留历史和未读状态 |
| `inbox.ReadAll()`、`inbox.Clear()` | 将历史标为已读，或清空历史与提示队列 |

Lemon 用 `Visible = inbox.Showing && quiet == 0` 控制静音。静音期间提示的时钟继续运行，历史仍能从铃铛查看。新消息与关闭、到期事件都通过图排队。过期事件带有对应消息的序号，延迟送达时不会关闭别的提示。

原生窗口自动安排下一次唤醒。无窗口宿主先提交输入，再调用 `scene.advanceTime(elapsedMs)`。它使用单调毫秒时钟，返回下次到期还需等待的毫秒数。返回 -1 表示没有定时任务，返回 0 表示已排入到期事件，调用 `column().update` 后重新安排计时。单独调用 `sample` 只做视觉采样。录制文件保存到期事件，回放时无需实时时钟。

```sh
./build-graph/tessel-fast examples/fast/navigation.fast --click more --key Enter --svg > build-graph/modal.svg
./build-graph/tessel-fast examples/fast/lemon.fast --size 420 810 --click identity --key Enter --key Tab --key Enter --advance 3200 --click notices --svg > build-graph/inbox.svg
./build-graph/tessel-fast examples/fast/lemon.fast --go Library --query search forge --go Resources --key Back --inspect
./build-graph/tessel-fast examples/fast/lemon.fast --size 850 570 --notify "资源已就绪" --tap 650 30 --inspect
```

`--tap X Y` 依次发送按下和释放。`--key` 可用 Esc、Tab、ShiftTab、Enter、Space、Up、Down、Home、End、Back、Forward。`--advance` 仅在无窗口模式推进通知时钟，`--time` 选择动画采样时刻。C++20 宿主可用 `navigate`、`back`、`forward` 和 `notify` 排入事件，用 `page()`、`activeLayer()`、`notifications()` 读取提交后的结果。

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

`tests/fast_navigation.cpp` 覆盖导航、模态隔离、通知计时和跨断点回放。`tests/fast.cpp` 验证解析、事件顺序、命中、延迟、动画反向、选择、可访问名称和回放。SDK 迁移测试会重新构建外部项目。Linux 下可在有 AT-SPI 的桌面额外执行以下验证。

```sh
python3 tests/atspi.py ./build/tessel-fast examples/fast/lemon.fast --run "$FONT" --reduce-motion
./build/atlas_gpu
```

原生模式缓存文字和图块表面。Vulkan 只在同一个帧槽的栅栏完成后复用 RGBA 数据。共享图块按尺寸从大到小排列，地址、存活对象或缓冲区发生变化时重新上传。临时表面仍立即复制，单帧 RGBA 上限 64 MiB。大面积连续变化的内容仍有传输成本。

```sh
cmake --build build-graph --target fast_bench
./build-graph/fast_bench examples/fast/lemon.fast
```

基准在 1440 × 900 窗口尺寸预热后，测量七组各 2000 次稳定画面的 CPU 采样，报告每组平均耗时的中位数。对照时使用相同的输入文件和 Release 编译选项。它不包含窗口、文字栅格化和 GPU 呈现。`atlas_gpu` 单独统计 12 帧 128 × 96 固定图块写入 Vulkan 场景缓冲的字节数，并回读像素，覆盖双帧槽、分批绘制、混合表面和资源失效。

SVG 依赖查看器的字体和外部图片加载策略，主要用于布局与状态验证。发布应用时需要自行核实图集与字体的分发许可。
