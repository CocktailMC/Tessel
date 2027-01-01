# 安装与独立项目接入

用 CMake 3.20 及以上版本和 C++20 编译器即可构建无窗口版。安装目录可以整体移动。CMake 项目通过 `find_package(CocktailTessel 0.1 CONFIG REQUIRED)` 接入，Rust 2024 项目可直接引用安装目录中的 crate。下面的命令在 Linux 下从仓库根目录开始执行。

## 无窗口版

以下命令把 SDK 装在本地构建目录，指定库目录为 `lib`，不需要系统安装权限。

```sh
SDK="$PWD/build-sdk/prefix"
cmake -S . -B build-sdk -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DTESSEL_BUILD_GUI=OFF -DCMAKE_INSTALL_LIBDIR=lib
cmake --build build-sdk -j2
cmake --install build-sdk --prefix "$SDK"
printf '铅笔\n蓝色钢笔\n橡皮\n蓝色钢笔\n' > build-sdk/items.txt
"$SDK/bin/tessel/flow_cpp" --search-pick build-sdk/items.txt 蓝 2
"$SDK/bin/tessel/search_list" --verify
"$SDK/bin/tessel/tessel-fast" "$SDK/share/CocktailTessel/fast/list.fast" \
  --lines files build-sdk/items.txt --query query 蓝 --key Down --key Enter --svg > build-sdk/selected.svg
```

第一个程序输出原文件行号 4 和 `蓝色钢笔`。第二个程序验证十万行筛选、键盘选择和回放。第三个程序使用安装包中的 Fast Lang 列表示例与同一份输入，结果写入 `selected.svg`。外部项目可用 `find_package(CocktailTessel CONFIG REQUIRED COMPONENTS fast)` 加载 `Tessel::fast`，详见 [Fast 数据源接口](fast.md#动态数据源与虚拟列表)。

配置时检测到支持 C23 的编译器还会安装 `flow_c23`，其文件选择参数与 `flow_cpp` 一致。无窗口版的 `ctg_run` 返回 `CTG_UNAVAILABLE`，图运行时、录制、回放、快照和 SVG 仍可用。

## 原生窗口版

先准备 [Linux 桌面依赖](../README.md#linux-快速开始)。使用单独的前缀，防止混用不同配置下的同名动态库。安装包不包含第三方运行库、GPU 驱动或字体。

```sh
GUI="$PWD/build-sdk-gui/prefix"
cmake -S . -B build-sdk-gui -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DTESSEL_BUILD_GUI=ON -DCMAKE_INSTALL_LIBDIR=lib
cmake --build build-sdk-gui -j2
cmake --install build-sdk-gui --prefix "$GUI"
FONT="$(fc-match -f '%{file}' 'sans-serif:lang=zh-cn:charset=4e2d')"
git -c core.quotepath=false ls-files > build-sdk-gui/files.txt
"$GUI/bin/tessel/flow_cpp" --search "$FONT" build-sdk-gui/files.txt
```

输入 `flow`，按 ↓ 进入结果，按回车选择。关闭窗口后标准输出保留最后选中的行号和文本。省略文件可搜索十万行内置示例。若要录制自有文件上的操作，请运行 [search_list](text-input.md#搜索应用)。

## 许可与署名文件

安装后在 `share/CocktailTessel/` 查看 `LICENSE` 和 `NOTICE`。如果设置了 `CMAKE_INSTALL_DATADIR`，用该目录替换 `share`。无窗口版和原生版都安装这两份文件。安装好的 `CocktailTessel/rust/` 目录也包含相同副本，方便单独交付绑定。

从源码树运行 `cargo package --manifest-path rust/Cargo.toml` 也会包含 [LICENSE](../rust/LICENSE) 和 [NOTICE](../rust/NOTICE)。维护者更新仓库根目录的许可或署名时，请同步更新 `rust/` 下的副本。`installed_sdk` 测试会比对文件内容并在 Cargo 可用时检查打包清单。第三方库、字体和图像的授权需按实际交付的内容单独核对。

## CMake 组件

| 组件 | 导入目标 | 用途 | 构建要求 |
|---|---|---|---|
| `flow` | `Tessel::flow` | Flow v1 动态库，供 C23、C++20 封装及其他语言调用 | 两种构建均提供 |
| `graph` | `Tessel::graph` | C++20 静态图核心、自定义节点、列布局与无窗口绘制 | 两种构建均提供 |
| `gui` | `Tessel::gui` | 原有 `ct_*` 窗口、即时绘制与排版动态库 | 原生窗口版 |
| `ui` | `Tessel::ui` | C++20 原生图窗口桥，传递链接图核心和 GUI 库 | 原生窗口版，需要 SDL3 链接库，启用 AT-SPI 时还需 libsystemd |

只依赖 Flow 时指定 `COMPONENTS flow`，无需在应用中查找原生静态桥的依赖。需要 C++ 原生窗口时指定 `COMPONENTS ui`。缺少必需组件会在配置阶段报错。使用 C++ 静态库时保持编译器、标准库 ABI 和调试选项一致。源码子项目原有的 `tessel_flow`、`tessel_graph`、`tessel` 和 `tessel_ui` 目标仍可使用。

在一个新目录中创建以下两个文件。示例使用上方的 `SDK` 绝对路径。

```cmake
# CMakeLists.txt
cmake_minimum_required(VERSION 3.20)
project(Pick LANGUAGES CXX)
find_package(CocktailTessel 0.1 CONFIG REQUIRED COMPONENTS flow)
add_executable(pick main.cpp)
target_link_libraries(pick PRIVATE Tessel::flow)
```

```cpp
// main.cpp
#include <tessel/flow.hpp>
#include <iostream>

int main() {
    tessel::flow::Graph g;
    auto data = g.modelLines("data", "铅笔\n蓝色钢笔\n橡皮");
    auto query = g.textField("query", "查找", "蓝");
    auto filter = g.modelFilter("filter");
    g.wire(data, filter.items);
    g.wire(query.value, filter.query);
    g.update(320, 240);
    auto row = g.modelItem(filter.out, 0);
    std::cout << row.key << ' ' << row.label << '\n';
}
```

```sh
cmake -S . -B out -DCMAKE_PREFIX_PATH="$SDK"
cmake --build out
./out/pick
```

程序应输出 `2 蓝色钢笔`。仅使用 C23 时，在新目录下把 [flow.c](../examples/flow.c) 作为源文件，使用下面的配置即可。此项目只启用 C 编译器。

```cmake
cmake_minimum_required(VERSION 3.20)
project(PickC LANGUAGES C)
find_package(CocktailTessel 0.1 CONFIG REQUIRED COMPONENTS flow)
add_executable(pick flow.c)
set_target_properties(pick PROPERTIES C_STANDARD 23 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
target_link_libraries(pick PRIVATE Tessel::flow)
```

## Rust 2024

Rust 1.85 及以上版本可以从安装目录离线构建示例。使用独立的 `--target-dir` 可避免写入只读的安装目录。无窗口版要关闭默认的 `native` 特性。

```sh
cargo run --offline --locked --manifest-path "$SDK/share/CocktailTessel/rust/Cargo.toml" \
  --target-dir "$PWD/build-sdk/cargo" --no-default-features --example flow -- \
  --search-pick "$SDK/../items.txt" 蓝 2
```

独立应用可在 `Cargo.toml` 中使用路径依赖。以下示例假定应用目录与 `prefix` 同级。使用原生窗口版并需要即时绘制接口时，移除 `default-features = false`。

```toml
[dependencies]
cocktail-tessel = { path = "../prefix/share/CocktailTessel/rust", default-features = false }
```

安装后的 `build.rs` 读取同目录下的 `tessel-libdir.txt` 定位链接库。环境变量 `TESSEL_LIB_DIR` 的优先级最高。在仓库内直接构建绑定时，没有设置该变量就使用仓库下的 `build`。

## 迁移与验证

- 一起移动 `bin`、`include`、`lib` 和 `share`，保留动态库的符号链接。安装时各目录应使用相对路径。部分系统默认使用 `lib64`，上述命令统一指定了 `lib`。自定义目录布局下可以直接传入 `-DCocktailTessel_DIR="$SDK/lib/cmake/CocktailTessel"`，按实际库目录调整。
- Linux 下安装的搜索程序和 Flow 使用相对于自身的运行时库路径。独立应用的动态库搜索路径由应用负责。非系统目录中的 Rust 依赖可用 `LD_LIBRARY_PATH="$SDK/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" cargo run` 运行。移动安装目录后，在新构建目录重新配置下游项目。
- Windows 上使用 [Windows 构建依赖](../README.md#windows)，多配置生成器的构建和安装命令均需指定 `--config Release`。链接时使用 `lib` 目录中的导入库，运行时把前缀下的 `bin` 和第三方 DLL 所在目录加入 `PATH`。
- 本机构建开启 `BUILD_TESTING` 且有 Python 3 时，完整构建后可运行 `ctest --test-dir build -R installed_sdk --output-on-failure`。测试会把安装目录移动到含空格的新路径，编译独立 C++ 项目并验证文件选行。有 C23 或 Cargo 时还会分别验证纯 C 项目和独立 Rust 项目。
