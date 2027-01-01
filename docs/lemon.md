# 用 Tessel 验证 Lemon 版本管理页

[新版 Lemon](https://github.com/CocktailMC/Lemon/tree/be1cc8a2015d423034ef6229a838a7cacce6a4df) 已在独立历史上使用 Rust 2024 和 Tessel C++20 SDK 实现只读实例浏览。新版无需旧版源码或 Python 模块。本文说明框架侧的预览与互操作验证。

框架示例的首个接入点是 [旧版 Lemon 的版本管理页](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/qml/pages/ManagerPage.qml)。这个示例可以在没有 Qt 和游戏安装的机器上运行，界面只读。默认的海岛生存、建筑工坊等实例是示例数据。外部清单可由现有 Lemon 后端生成。现有启动器入口、账号、存档和版本目录都不需要改动。

## 快速验证

```sh
cmake -S . -B build-graph -DTESSEL_BUILD_GUI=OFF
cmake --build build-graph --target lemon_manager boxes_test -j2
ctest --test-dir build-graph -R '^(boxes|lemon_manager)$' --output-on-failure
./build-graph/lemon_manager --svg > build-graph/manager.svg
./build-graph/lemon_manager --inspect
```

已按 [README](../README.md) 配好 GUI 依赖后，在 Linux 桌面运行以下命令。

```sh
cmake --build build --target lemon_manager -j2
FONT="$(fc-match -f '%{file}' 'WenQuanYi Micro Hei:lang=zh-cn')"
./build/lemon_manager "$FONT"
```

在搜索框输入“建筑”，按 ↓ 和回车，点选 Mods。应看到 `building-tools.jar`。点击条目可在底部确认完整名称。在列表中按 Ctrl+C 复制焦点行，Ctrl+F 回到搜索框。输入框只筛选左侧实例，右侧保留上一次确认的实例。切换到光影时应看到 0 项，上一页内容和选择应清空。

## 从新版后端导出

将 `LEMON` 指向新版检出目录。使用含 `versions` 子目录的可信样本即可验证新后端和框架预览之间的清单格式。

```sh
LEMON=/path/to/Lemon
out="$(mktemp -d)"
mkdir -p "$out/game/versions/雪原/mods"
touch "$out/game/versions/雪原/mods/example.jar"
cargo run --manifest-path "$LEMON/Cargo.toml" --locked --offline -- "$out/game" --catalog > "$out/catalog.txt"
./build-graph/lemon_manager --inspect "$out/catalog.txt" 雪原 mods
```

## 从旧版后端导出

需要一份可信的旧版 Lemon 源码。下面的命令仅使用 Python 回退模块，可将路径改为实际检出位置和游戏目录。输出文件须为新文件。清单含有用户的实例名、存档名与文件名，请将其保留在本地。`--inspect` 会输出当前图和可见文本。

```sh
LEMON=/path/to/Lemon
MC=/path/to/.minecraft
out="$(mktemp -d)"
PYTHONPATH="$LEMON/python" SPECTRUM_USE_RUST=0 python3 -B examples/lemon_snapshot.py "$MC" "$out/catalog.txt"
./build/lemon_manager "$FONT" "$out/catalog.txt"
./build-graph/lemon_manager --inspect "$out/catalog.txt" '实例名称' mods
```

`--inspect` 的实例参数要求名称完全匹配。它经过输入框、列表滚动和回车事件来选取实例，并可再激活一个分类。输出包含可见结果，视口以外的内容不会全部展开。另可在临时数据上对比已有后端和测试数据的输出。

```sh
python3 -B tests/lemon_manager.py ./build-graph/lemon_manager "$LEMON/python"
```

[导出工具](../examples/lemon_snapshot.py) 调用 [spectrum_core.manager](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/python/spectrum_core/manager.py)。若已有可用的 PyO3 扩展，可去掉 `SPECTRUM_USE_RUST=0`。带摘要的接口返回含 `name`、`label` 等字段的 JSON 字符串，回退实现只提供实例名。两者都按名称排序并忽略 `versions` 下的普通文件。每个实例读取四类条目的名称。导出不读取账号、令牌或启动参数。清单只反映导出时的数据，实际目录变化后需重新导出。

格式为 UTF-8 单行记录。首行是版本标识，此后每条记录按第一个空格分割，保留值中的空格。实例名不得重复，标签可省略。一个实例可以没有内容。字段值不可为空或含控制字符。

```text
lemon-instances-v1
instance 建筑工坊
label 1.21.1  ·  NeoForge
saves 林间车站
mods building-tools.jar
resourcepacks 石材与木纹.zip
shaderpacks 晴空.zip
```

## 全栈迁移边界

代码归属和打包方案见[两个项目的许可评估](lemon-licensing.md)。

以下分工根据 [旧版 Lemon c43392c](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/main.py#L1615-L1656) 确定。旧版程序创建 `MainWindow`，通过 [AppBridge](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/app/bridge.py#L148-L169) 向 QML 暴露操作。管理页还需要 [四类详情](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/app/bridge.py#L520-L540)。Rust 的 [InstanceManager](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/spectrum-core/src/manager.rs#L191-L226) 已能枚举这些内容。[现有 C 接口](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/spectrum-core/src/ffi.rs#L349-L362) 的 `spectrum_list_instances` 只返回名称，无法单独提供管理页所需的全部字段。

| 层 | 本次已验证 | 正式接入时的变化 |
| --- | --- | --- |
| 数据 | 新版 Rust 后端导出与只读清单，旧版 Python 导出和模拟摘要 | 在 Lemon 核心侧提供只读实例摘要、详情查询、错误和取消。保留原 Python 调用路径做差异测试 |
| 图 | 查询值槽驱动筛选，实例和分类激活事件更新选择，两个列表各自维护滚动位置 | 按目录与实例身份保持稳定键。异步结果带请求代次，丢弃切换后的过期返回 |
| 界面 | 双栏、四列网格、单行输入、虚拟列表、读屏和无窗口快照 | 先补选中状态、窄窗重排和空态，再复用到下载、设置与启动页 |
| 安装 | 示例能在外部项目链接安装后的 `Tessel::graph` | 在 Lemon 中为新入口提供可切换的构建选项，验证正常启动、失败回退和旧配置兼容 |

[实现](../examples/lemon_manager.cpp) 中，布局按键引用行，所有点击都进入事件槽。清单里的实例序号和内容行号只在当前不可变清单内有效。搜索不改变这些键。重启、新清单插入记录、重命名后的身份延续仍需 Lemon 的持久标识。示例一次加载所有名称，不适合直接作为大目录的实时刷新机制。

后续先完成只读查询与实时刷新，再接下载任务、Java 选择、设置、账号与启动。涉及重命名和删除的命令应在后端检查目标，界面等待确认结果再更新模型。账号凭证保留在后端，不进入图检查器、录制文件或日志。现阶段没有接入这些写操作，也不会替换默认 QML 界面。
