# Cocktail Tessel

原生桌面 GUI 框架，当前为 0.1 开发原型。C++20 核心通过 C ABI 向 C23 和 Rust 2024 提供同一套窗口、绘制与交互功能。C++ 原生计数器已接入持久数据流图，可用鼠标或键盘操作。

[安装与独立项目接入](docs/install.md)介绍如何用 `cmake --install` 安装搜索应用、CMake 包和 Rust 绑定。只试用文件搜索时可以选择无窗口构建，无需 SDL、Vulkan 或字体。

## Tessel Fast

在 Linux 触屏设备上，可用 [移动模式](docs/fast.md#移动模式)预览启动台。设置 `TESSEL_MOBILE=1` 后，图窗口请求最大化和高像素密度，列表可用单指上下滑动。

P5.6 提供 Lemon 使用的[数据源、虚拟列表和异步加载接口](docs/fast.md#动态数据源与虚拟列表)。用[文本列表](examples/fast/list.fast)体验视口滚动、键盘选择和刷新，或将新版 Lemon 的[只读实例清单](docs/lemon.md#从新版后端导出)传给启动台。没有绑定清单时沿用演示数据。

[Fast Lang 入门与控件手册](docs/fast.md)介绍如何用类 C# 语法声明 UI，并用显式的线连接交互事件。试试[最小示例](examples/fast/counter.fast)、[动效库](examples/fast/motion.fast)与 [Lemon 启动台](examples/fast/lemon.fast)。新手可从[响应式实例选择器](examples/fast/adaptive.fast)试用断点、明暗主题、中文搜索和网格补位。[导航与通知示例](examples/fast/navigation.fast)展示如何用菜单打开模态框、确认操作、恢复焦点和发送通知。启动台的本地图集通过命令行指定，仓库不包含设计原图。

```sh
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF
cmake --build build-graph --target tessel-fast -j2
./build-graph/tessel-fast examples/fast/lemon.fast --click cherry --inspect
./build-graph/tessel-fast examples/fast/list.fast --lines files CMakeLists.txt --query query project --key Down --key Enter --svg > build-graph/list.svg
./build-graph/tessel-fast examples/fast/lemon.fast --size 420 810 --theme Dark --click library --query search forge --svg > build-graph/phone.svg
./build-graph/tessel-fast examples/fast/navigation.fast --click more --key Enter --svg > build-graph/dialog.svg
./build-graph/tessel-fast examples/fast/motion.fast --svg --time 600 > build-graph/motion.svg
```

用 `tessel-fast` [录制并离线回放](docs/fast.md#无窗口录制与回放)一次跨横竖屏的搜索、选择和通知操作。回放时只需匹配的界面和录制文件，可以断开数据源。

## P5.1 布局与 Lemon 版本管理预览

[命名布局](docs/boxes.md)支持横排、纵排、网格、嵌套和弹性尺寸。C++20 可以按行键指定矩形，默认列布局与原有接口继续可用。

[Lemon 接入示例](docs/lemon.md)可在左栏搜索已安装实例，在右栏切换存档、Mods、资源包和光影。默认使用内置数据，也可导入 Lemon 导出的只读目录清单。在 GUI 构建目录运行 `./build/lemon_manager "$FONT"`，无窗口构建可用 `./build-graph/lemon_manager --svg > build-graph/manager.svg`。

## 架构

| 层 | 实现 |
| --- | --- |
| 图模式 | [C++20 窗口入口](include/tessel/native.hpp) 使用[列布局与输入路由](include/tessel/column.hpp)，从已提交的图快照绘制 |
| 大图与长列表 | [P4 规模化指南](docs/scale.md)介绍增量调度、列表虚拟化、[跨页键盘导航](docs/scale.md#跨页键盘导航)、[可更新列表与筛选](docs/scale.md#可更新列表与筛选)、绘制命令缓存和 C++20 布局与绘制扩展 |
| 文本输入 | [单行输入框](docs/text-input.md)支持中文预编辑、[复制、剪切与粘贴](docs/text-input.md#剪贴板与长文本)和提交事件。[Flow 三语言示例](docs/flow-v1.md#跨语言文本输入)可独立录制和回放。Linux 可用 [IBus 拼音集成测试](docs/text-input.md#ibus-拼音实测)验证真实选词 |
| 即时模式 | [C23](include/tessel/tessel.h)、[C++20/23](include/tessel/tessel.hpp) 与 [Rust 2024](rust/src/lib.rs)，使用同步的即时模式绘制回调 |
| 语言边界 | [C ABI](include/tessel/tessel.h)，窗口和字体资源由库持有，回调结束后不可保存帧指针 |
| 文字排版 | [独立排版器](src/layout.cpp) 接收字形度量函数，输出每行的码点、横坐标及行宽，可脱离窗口测试 |
| 绘制与输入 | [运行时](src/runtime.cpp) 负责矩形、文字裁剪、字形缓存、按钮捕获及事件驱动重绘 |
| 平台 | SDL3 创建原生窗口和 Vulkan 表面并分发事件。Linux 使用 X11 或 Wayland 加 Vulkan，Windows 默认 Direct3D 11，也可选 Vulkan |

[独立 Vulkan 后端](src/vulkan.cpp) 直接调用 Vulkan API，Windows 的 Direct3D 11 路径仍由 SDL3 渲染器实现。创建指定后端失败时返回错误，不自动切换到软件绘制。SDL3_ttf 提供单字形度量、字偶间距和栅格化，Tessel 决定字形位置、分行和对齐。

在 [百万行列表](examples/virtual_list.cpp) 中，事件槽传递滚动与激活操作，值槽控制首个可见索引。完成 GUI 构建后运行 `./build/virtual_list "$FONT"`。无窗口构建可运行 `./build-graph/scale_test`，检查局部重连、可见行生成、命令复用和模块资源回收。

运行 `./build/search_list "$FONT"` 可以搜索十万条示例记录。也可传入自己的 UTF-8 文件，每行一个条目。输入关键词后按 ↓ 进入结果，Ctrl+C 复制焦点行全文，回车选中原始行号。结果中的长路径会保留首尾。

按 Ctrl+F 可从任意结果返回搜索框并全选查询。只想改几个字时，用鼠标拖选后直接输入。查询太长时，拖到输入框左侧或右侧稍作停留即可滚动扩选。按 Ctrl+Z [撤销](docs/text-input.md#撤销和重做)最近一次编辑，按 Ctrl+Shift+Z 重做。详见[搜索应用运行指南](docs/text-input.md#搜索应用)。

没有桌面时，可用 `./build-graph/search_list --verify --record check.tape` 保存内置测试操作，再用 `./build-graph/search_list --replay check.tape > check.svg` 查看最终画面。所有录制命令都使用新文件名，已有录制不会被覆盖。

使用动态库时，[C++20、C23 和 Rust 2024 搜索示例](docs/flow-v1.md#跨语言搜索与模型替换)通过 Flow v1 连接输入框、可替换的数据源、筛选和[搜索面板](docs/flow-v1.md#搜索面板的槽接口)。运行 `./build/flow_cpp --search "$FONT"` 或 `./build/flow_c23 --search "$FONT"`，输入 `42` 后可用方向键、翻页键和回车选择结果。面板显示匹配数量、原表行号与选中的文本。再次筛选隐藏该行时，面板会保留选择并提示它已不在结果中。

也可[从文件选取一行](docs/flow-v1.md#从文件选取一行)，关闭窗口后输出原始行号与文本。无窗口构建可直接运行 `./build-graph/flow_cpp --search-pick CMakeLists.txt tessel_graph 2`，选取第二条匹配行。

在上述文件选行命令末尾加 `--record pick.tape`，再运行 `./build-graph/flow_c23 --search-replay pick.tape CMakeLists.txt`，可[跨语言复核选行](docs/flow-v1.md#录制文件搜索)。录制路径须为新文件。原生窗口录下的操作也能在无窗口环境回放。

## Vulkan 后端

- [绘制接口](src/renderer.hpp) 将窗口运行时和 GPU 资源分开。Vulkan 路径自行管理实例、物理设备选择、图形队列、交换链、命令缓冲区、管线和同步对象。
- 构建时使用 `glslc` 将[顶点和片元着色器](src/shaders) 编译为 SPIR-V 并嵌入动态库。运行时无需读取着色器文件。
- GPU 字形图集采用 R8 UNORM 纹理数组，每页 1024 × 1024，启动时只分配一页。窗口缩放保留图集。每个实例携带页号和页内坐标。
- GPU 按页执行 LRU 淘汰。首批预先保护命中页，后续批次按绘制顺序保护已引用的页。需要更多空间时，首批先整理一次碎片，再按需扩容。替换图集时等待设备空闲，释放旧图集后再分配新图集，旧页坐标失效，当前批次从 CPU 字形缓存重新上传。
- CPU 每个字号最多缓存 1024 个字形纹理，主字体和备用字体共享这一额度。命中时移到最近使用端，超过上限时只移除最久未使用的字形。正在绘制的字形由当前帧持有。每个字号另有 128 个字形度量缓存位置，测量长文本不会淘汰绘制用的纹理。
- 最多两帧在途。每个帧槽独立持有命令缓冲区、描述符集、实例和上传缓冲区、获取信号量及围栏。每张交换链图像独立持有呈现信号量。共享图集的更新在同一图形队列中使用屏障保护。窗口大小变化时等待设备空闲并重建交换链。
- 每个非空批次使用一次实例化绘制，按提交次序混合。片元着色器根据圆角矩形的有符号距离和屏幕空间导数计算边缘覆盖率。按钮默认使用 9 个逻辑像素的圆角，命中区域仍为外接矩形。
- 需要 Vulkan 1.3 动态渲染、同时支持图形与呈现的队列族，以及 BGRA8 或 RGBA8 UNORM 表面。像素测试还要求交换链支持传输源用途。

### 图集预算与大文本

环境变量 `TESSEL_ATLAS_BUDGET_MIB` 设置单个 Vulkan 渲染器的图集显存上限，取值为 1 至 256 的整数，默认 16。启动前设置，例如在 Linux 下运行 `TESSEL_ATLAS_BUDGET_MIB=4 ./build/counter "$FONT"`。预算按驱动返回的 Vulkan 内存需求计算，包含图像对齐开销。交换链、帧缓冲区、上传缓冲区和 CPU 缓存另计。

- 扩容目标为当前页数的两倍，受设备限制和预算约束。超过预算时尝试更小的页数。设备内存不足时尝试恢复原容量，若连最低容量都无法分配则返回错误。单个字形必须能放入一页。
- 每批最多 32,768 个实例，同时受设备存储缓冲区上限和图集容量限制。首批清屏，后续批次加载之前的颜色结果并按原顺序混合，末批完成后才呈现。批次间等待围栏后复用同一套上传和实例缓冲区，大帧可能增加等待时间。
- `ct_text` 使用按行排版接口 `layoutLines`，到达文本框或窗口底部时停止。原有 `layout` 仍返回整个段落。CPU 端仍保留当前帧的可见绘制指令。

### 圆角矩形

参数顺序为矩形、RGB 颜色、逻辑像素半径。无效或负半径按零处理，最大值为短边的一半。原有矩形接口继续绘制直角。

| 语言 | 示例 |
| --- | --- |
| C23 | `ct_fill_rounded(frame, (ct_rect){20, 20, 180, 48}, 0x11665f, 12);` |
| C++20/23 | `f.fill_rounded({20, 20, 180, 48}, 0x11665f, 12);` |
| Rust 2024 | `f.fill_rounded(Rect(20., 20., 180., 48.), 0x11665f, 12.);` |

## Linux 快速开始

准备 CMake 3.20+、C++20 编译器、SDL3 和 SDL3_ttf 3.2+ 开发包、Vulkan 1.3 驱动、Vulkan 开发库（含 Vulkan-Hpp）、glslc 和一款含中文字形的字体。SDL3 需要启用对应窗口驱动和 Vulkan 窗口支持。Fedora 的开发包名为 `SDL3-devel` 和 `SDL3_ttf-devel`。使用 Rust 示例还需 Rust 1.85+。

```sh
cmake -S . -B build -DCMAKE_CXX_STANDARD=20
cmake --build build -j
ctest --test-dir build --output-on-failure
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
./build/counter "$FONT"
```

可将标准改为 23 并使用独立构建目录。在双协议桌面上，分别指定窗口驱动即可测试。每次运行会创建一个短时窗口，回读文字和圆角像素，检查重复帧的字形上传计数及新增字形上传，模拟一次按钮点击，再调整窗口大小并检查新区域的像素。

```sh
# 已安装 Khronos 验证层时可先启用同步检查
# export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_VALIDATE_SYNC=1
# 合成字形测试覆盖扩容、LRU、1 MiB 预算及跨批次像素检查，无需字体文件
SDL_VIDEO_DRIVER=x11 ./build/atlas_gpu
SDL_VIDEO_DRIVER=wayland ./build/atlas_gpu
# 图模式验证鼠标、键盘、曝光、缩放和像素输出
SDL_VIDEO_DRIVER=x11 ./build/native_test "$FONT"
SDL_VIDEO_DRIVER=wayland ./build/native_test "$FONT"
# 旧接口回归
SDL_VIDEO_DRIVER=x11 ./build/smoke "$FONT"
SDL_VIDEO_DRIVER=wayland ./build/smoke "$FONT"
```

要让 CTest 一并验证桌面输入、动画唤醒、Lemon 触控和横竖屏重排，可设置 `-DTESSEL_WINDOW_TEST_FONT="$FONT"`。默认不打开窗口。已有桌面和 Linux Xvfb 的运行命令见 [Fast 窗口测试](docs/fast.md#窗口测试)。

### C23

CMake 检测到支持 C23 的 C 编译器时默认构建 [C23 计数器](examples/counter.c)。可通过 `-DTESSEL_BUILD_C23=ON` 显式启用。应用只需包含 `<tessel/tessel.h>` 并链接 tessel 动态库，核心仍由 C++20 编译。使用 `ct_run` 的最后一个参数传递应用状态，文本对齐可选 `CT_ALIGN_LEFT`、`CT_ALIGN_CENTER` 或 `CT_ALIGN_RIGHT`。

```sh
./build/counter_c23 "$FONT"
SDL_VIDEO_DRIVER=x11 ./build/c23_test "$FONT"
SDL_VIDEO_DRIVER=wayland ./build/c23_test "$FONT"
```

不传字体时，`c23_test` 只测试无窗口的参数错误路径，适合在 CTest 中运行。传入字体后会额外验证按钮回调。

### Rust 2024

源码树中的 Rust 绑定默认链接仓库根目录下 build 中的动态库。[安装后的 Rust 绑定](docs/install.md#rust-2024)按安装目录定位动态库。两者均可通过环境变量 `TESSEL_LIB_DIR` 指定其他库目录的绝对路径。

```sh
cargo test --manifest-path rust/Cargo.toml
cargo run --manifest-path rust/Cargo.toml --example counter -- "$FONT"
```

## Windows

安装 Vulkan SDK（含 Vulkan-Hpp 和 glslc），在 Visual Studio 开发者 PowerShell 中使用相同架构的 SDL3、SDL3_ttf 开发包。将其 CMake 安装前缀加入 `CMAKE_PREFIX_PATH`，并确保运行时 DLL 可由 PATH 找到。

```powershell
cmake -S . -B build -DCMAKE_CXX_STANDARD=23
cmake --build build --config Release
ctest --test-dir build -C Release
$env:TESSEL_RENDERER = "direct3d11"
.\build\Release\counter.exe "$env:WINDIR\Fonts\msyh.ttc"
```

可将渲染器改为 `vulkan`。使用 Rust MSVC 工具链时，将 `TESSEL_LIB_DIR` 设为含 tessel.lib 的 Release 目录，并将该目录加入 PATH。当前仅用 MinGW 检查了 Windows 运行时代码的语法，独立 Vulkan 后端尚未在 Windows 上构建和运行。

## 编程约定与范围

- 参考 [C23 示例](examples/counter.c)、[C++ 示例](examples/counter.cpp) 和 [Rust 示例](rust/examples/counter.rs)。主线程一次运行一个窗口。即时模式应用在回调外持有状态，窗口曝光、大小变化和鼠标事件会触发绘制。
- 坐标原点在左上角，矩形参数依次为 x、y、宽、高，颜色为 `0xRRGGBB`。即时模式按钮需要稳定、唯一且非零的 ID，在同一按钮内按下并释放时返回一次成功。
- 文字支持 UTF-8 解码、无效序列替换、CRLF、制表符展开、基础中文逐字折行、ASCII 单词折行、超长词拆分和左中右对齐。主字体缺字时可用 `TESSEL_FALLBACK_FONTS` 指定[备用字体](docs/text-input.md#备用字体)。当前仅支持从左到右的基础排版，尚未实现字素簇断行、复杂文字塑形、双向排版和中文标点禁则。
- 图模式支持键盘焦点、语义快照、Linux AT-SPI 和 Windows UI Automation 适配器。C++20 的[单行输入框](docs/text-input.md)支持中文输入法组合与选区。多窗口仍待开发。

## P0 无窗口数据流图（C++20）

[设计提案](docs/slot-wire-gui.md) 的第一阶段已作为独立静态库 `tessel_graph` 提供。包含 [tessel/graph.hpp](include/tessel/graph.hpp) 并链接该目标即可。原即时模式窗口接口继续可用。只构建图核心、[计数器示例](examples/graph_counter.cpp) 和[单元测试](tests/graph.cpp) 时无需 SDL、Vulkan、字体或显示器。

```sh
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF
cmake --build build-graph -j
ctest --test-dir build-graph --output-on-failure
./build-graph/graph_counter
```

示例依次输出 0 和 2。两次 Unit 事件分别递增计数，显示值只更新一次。

- 用 `source` 和 `events` 创建外部值源和事件源。用 `map`、`combine` 派生值，`merge` 合流事件，`fold` 或 `counter` 归约事件。载荷须可复制，值还须支持相等比较。跨帧数据建议使用拥有所有权的类型，例如 `std::string`。
- `wire(out, in, policy)` 在编译期约束槽方向、种类与类型。擦除类型的句柄可用 `wireDynamic` 做运行时检查。每个输入必须接一根线。用 `delay` 或 `delayEvent` 打断反馈环，普通 Deferred 线仍参与环路检查。
- `validate()` 校验、同步初值并冻结结构，之后只能通过事务修改。第一次 `set`、`emit` 或 `tick` 也会自动校验。单线程调用，外部输入排队到 `tick()` 处理。Immediate 在处理下一个输入前传播，默认 Batched 合并值并保序处理事件，Deferred 下一帧交付。`changes` 将本帧最终值变化转为下一帧事件。
- `read` 读取已提交值，`trace()` 查看最近成功帧的投递，`pending()` 指示有无待处理消息。持续反馈可能一直处于待处理状态。计算和归约应保持纯函数语义，禁止重入。若计算抛异常，图保留旧快照和原队列，可重试或用 `discardInputs()` 清除外部输入。图无法回滚用户函数中的外部副作用。

## P1 图模式原生窗口（C++20）

链接 CMake 目标 `tessel_ui`，包含 `<tessel/native.hpp>`。完整示例见 [counter.cpp](examples/counter.cpp)。`Graph` 的生命周期须覆盖 `Column`，在首次运行前完成接线。

```cpp
tessel::Graph g;
tessel::Column ui(g);
auto count = g.counter("count");
auto total = ui.number("total");
auto plus = ui.button("plus", "加一");
g.wire(plus.activate, count.inc);
g.wire(count.value, total.value);
tessel::run("Counter", 360, 200, fontPath, ui);
```

- **布局**　按前端行声明顺序纵排，支持边距、行间距、行前间隔和固定行高。用 `ui.bindHeight(key, source)` 接入浮点高度值槽。宽度随窗口变化，超出视口的行裁剪，完全不可见的按钮跳过命中和焦点遍历。文本沿用现有排版器，在行内折行、裁剪。
- **路由**　按最近发布的快照命中圆角按钮。左键按下捕获，在原按钮内释放激活，拖出释放、Esc 或失焦取消。Tab 和 Shift+Tab 循环移动焦点，Enter 或空格激活，忽略按键重复。系统级鼠标捕获取决于 SDL 平台支持。
- **数据流**　每个按钮的路由事件经 Immediate 线进入识别节点，激活后输出 Unit 事件。原生循环每批最多取 256 个 SDL 事件，处理图的待办工作后再绘制。曝光可直接重用未变化的快照。绘制只读取快照，使用已有的矩形、文字和 GPU 绘制接口。
- **语义与测试**　`ui.snapshot().rows` 给出按阅读顺序排列的键、角色、名称、显示值、范围、焦点和可调用状态。`ui.invoke(key)` 与鼠标、键盘共用激活出口。快照引用由列持有，需保留历史版本时请复制。无窗口测试可依次调用 `update`、`route`、`update`，见 [column.cpp](tests/column.cpp)。窗口测试见 [native.cpp](tests/native.cpp)。

## P2 模块、事务与辅助技术

[双面板示例](examples/panels.cpp) 使用同一份 [CounterPanel 定义](examples/counter_panel.hpp) 构建两份子图。A 从 0 开始，B 从 10 开始。各自的加一按钮只改变本面板。共同重置恢复各自的初值。原来的单面板 `counter` 和即时模式接口保留。

```sh
cmake --build build -j
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
./build/panels "$FONT"
```

```cpp
tessel::Graph g;
tessel::Column ui(g,{24,10});
auto a = ui.mount("left", CounterPanel{"计数器 A"});
auto b = ui.mount("right", CounterPanel{"计数器 B",10});
auto reset = ui.button("reset","全部重置");
auto leftWire = g.wire(reset.activate,a.ports.reset);
g.wire(reset.activate,b.ports.reset);
```

### 模块边界

- 逻辑模块用 `g.mount(key, factory)`，工厂接收 `Graph&`。包含前端行的模块用 `ui.mount(key, factory)`，工厂接收 `Graph&` 和 `Column&`。每次调用产生独立的状态和作用域。实例键不含斜线，子图节点按路径命名，例如 `left/count`。
- 工厂返回一个自定义端口结构，用 `g.expose(port)` 将内部端点公开给直接外层。边界共享同一槽，不增加传递次数。嵌套模块逐层导出。私有端点、已卸载的句柄及其他图的句柄都不能在外层接线。
- `instance.scope` 标识一次挂载，`instance.ports` 提供业务接口。相同路径重新挂载会分配新身份。作用域控制资源寿命，列布局仍按声明顺序排布。

### 运行中修改图

纯逻辑使用 `g.edit`。涉及前端行增删时使用 `ui.edit`，它同时保存图和行的事务前状态。以下代码可在图已校验之后执行，`other` 是已有的另一个按钮。

```cpp
std::size_t newWire;
ui.edit([&] {
    g.disconnect(leftWire);
    newWire = g.wire(other.activate, a.ports.reset);
});
leftWire = newWire;
ui.edit([&] { g.unmount(a.scope); });
```

运行时在单写线程复制结构、检查所有必需输入与环路，初始化新值线及受影响的派生值后提交。失败抛出异常并保留原图、原队列和作用域。事务中的外部变量赋值和 I/O 无法回滚，应用应在成功返回后才替换长期保存的句柄。旧事件只能流过创建时已存在且仍有效的线。卸载递归回收内部槽、线和行，外部必需输入若因此悬空，需要在同一笔事务内重接。

窗口运行期间，可将事件线接到 `g.effect<Unit>("swap", ...)` 返回的事件输入，在批次成功提交后执行事务或启动任务。效果按投递顺序运行，写入留到下一批。效果中的异常不会撤回已提交的业务状态。禁止递归调用 `tick`。见 [窗口热重连测试](tests/native.cpp)。

### 异步任务与焦点域

```cpp
// completed 是建图期间创建的 g.events<int>("completed")，连接到结果归约器。
auto cancellation = g.async(a.scope, completed, [](std::stop_token stop) {
    if (stop.stop_requested()) return 0;
    return 42;
});
cancellation.request_stop();   // 可选，成功卸载作用域时也会请求停止
```

任务使用 C++20 `std::jthread`，只应捕获自有数据，不能从工作线程访问图或窗口。目标是根作用域或所属模块导出的事件源。图线程在 tick 收取结果，取消或过期的结果被丢弃，未取消的工作异常在收取时重新抛出。取消是协作式的，计算循环应检查停止令牌，阻塞操作应有退出机制。卸载不等待工作线程，图析构时等待剩余线程退出。

`ui.pushFocus(a.scope)` 将键盘遍历、指针目标和辅助操作限制在该域及其后代。用 `ui.popFocus()` 恢复进入前的焦点。卸载捕获目标会释放捕获，焦点目标消失时移至可用按钮。平台操作按语义 ID 路由，旧 ID 无法操作同名新实例。

### 平台验证

- Linux 检测到 libsystemd 时默认启用 [AT-SPI](src/access.cpp)。可用 `-DTESSEL_ATSPI=OFF` 禁用。没有可用的辅助技术总线时，原生 GUI 仍可运行。桥接提供名称、角色、按钮操作、焦点及状态变化。数字的可读名称包含当前值。输入框通过 [Text 和 EditableText](docs/text-input.md#辅助技术读写) 提供已确认的文本、选区和编辑操作。范围使用窗口逻辑坐标，尚未提供跨屏全局定位。
- [Windows UI Automation](src/access_win.cpp) 通过窗口提供程序公开快照、按钮 Invoke 和输入框 Value 操作。UI 线程按 ID 复核目标。MinGW 已交叉编译并链接 [UIA 测试](tests/uia.cpp)，尚未在 Windows 桌面验证。
- [无窗口测试](tests/modules.cpp) 纳入 CTest。真实桌面测试需要已登录的图形会话、中文字体以及安装了 PyGObject 和 Atspi typelib 的 Python。集成测试只操作自己启动的示例进程。

```sh
ctest --test-dir build --output-on-failure
SDL_VIDEO_DRIVER=x11 /usr/bin/python3 tests/atspi.py ./build/panels "$FONT"
SDL_VIDEO_DRIVER=x11 /usr/bin/python3 tests/atspi.py ./build/search_list "$FONT"
SDL_VIDEO_DRIVER=wayland /usr/bin/python3 tests/atspi.py ./build/panels "$FONT"
```

## P3 跨语言图运行时与调试工具

原有的 `ct_*` 即时模式接口仍在 `tessel`。稳定的 `ctg_*` 图接口独立发布在 `tessel_flow`。三种语言共用同一个图运行时，示例默认打开双 Counter，传入 `--list "$FONT"` 可打开[百万行虚拟列表](docs/flow-v1.md#跨语言虚拟列表)，传入 `--text "$FONT"` 可观察[字符数、插入事件和回车提交](docs/flow-v1.md#跨语言文本输入)。详见 [ABI、录制与检查器说明](docs/flow-v1.md)。

| 入口 | 封装 | 双 Counter 与列表 |
|---|---|---|
| C++20 | [flow.hpp](include/tessel/flow.hpp)，RAII，强类型槽 | [flow_cpp](examples/flow.cpp) |
| C23 | [graph.h](include/tessel/graph.h)，带类型的槽句柄和错误码 | [flow_c23](examples/flow.c) |
| Rust 2024 | [graph.rs](rust/src/graph.rs)，独占所有权和 Result | [flow](rust/examples/flow.rs) |

在已配置的 GUI 构建目录中，可以分别运行以下示例。

```sh
cmake --build build -j2
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
./build/flow_cpp "$FONT"
./build/flow_c23 "$FONT"
cargo run --manifest-path rust/Cargo.toml --example flow -- "$FONT"
```

只测试图、回放和 SVG 时可使用独立构建，不需要桌面会话、SDL 或 Vulkan。

```sh
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF -DTESSEL_BUILD_C23=ON
cmake --build build-graph -j2
ctest --test-dir build-graph --output-on-failure
TESSEL_LIB_DIR="$PWD/build-graph" cargo test --manifest-path rust/Cargo.toml --no-default-features
python3 tools/inspect_graph.py build-graph/flow_cpp
```

最后一条命令在本机启动检查器，打开终端打印的回环地址即可。默认载入双面板示例和五次操作。可点击界面按钮、展开模块、查看投递、预检和提交热重连。用 Ctrl+C 退出。只读分享可用以下命令生成单个 HTML 文件。

```sh
python3 tools/inspect_graph.py build-graph/flow_cpp --export build-graph/inspector.html
```

## 许可证

Tessel 的图运行时、原生 GUI、Tessel Fast、Fast Lang、语言封装、工具和示例采用 [Apache License 2.0](LICENSE)（`Apache-2.0`）。署名见 [NOTICE](NOTICE)。SDK 和 Rust 包均附带[许可与署名文件](docs/install.md#许可与署名文件)。

SDL3、SDL3_ttf 等第三方依赖和应用自行提供的字体、图片各自遵循其原有许可。
