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
cmake --build build-graph --target tessel-fast -j2
./build-graph/tessel-fast examples/fast/lemon.fast --catalog catalog "$out/catalog.txt" \
  --go Library --query search 雪原 --key Down --key Enter --svg > "$out/selected.svg"
```

### P5.6 启动台接入

原生预览可使用同一份临时清单。[Fast 文档](fast.md#原生预览)说明如何另行传入插画图集和字体。下面的命令只读取指定文件。

```sh
FONT="$(fc-match -f '%{file}' 'WenQuanYi Micro Hei:lang=zh-cn')"
./build/tessel-fast examples/fast/lemon.fast --size 850 570 --run "$FONT" \
  --go Library --catalog catalog "$out/catalog.txt"
```

启动台的实例库和原有双栏管理示例共享清单解析器。Fast 展示名称和可选标签。分类详情仍可用 lemon_manager 核对。用 Ctrl+F 搜索，↓ 进入结果，End 到末项，回车返回启动台。重新导出到相同路径后，点击“刷新清单”异步重读。旧数据在加载期间可用，失败和取消保留上次结果。缺少文件或无效输入会显示重试提示。关闭窗口会取消未完成的任务。清单里没有目录授权，按钮仅向宿主发出 Launch 等事件。

命令行适配器按完全相同的 UTF-8 实例名称分配会话内的整数键。同一数据源连续加载多份 `--catalog` 导出时共用名称映射，插入、重排和标签变化不改变已有键，改名视为删除再添加。切换到 `--lines` 或退出程序会结束这次映射。正式宿主可直接向 `scene.setItems` 或 `scene.loadAsync` 传递自己的稳定业务键，按 [Fast 数据接口](fast.md#动态数据源与虚拟列表)读取 `instances.Key` 或连接 `activated("instances")`。游戏根目录、账号和进程操作由宿主管理。不要把实际清单、带载荷的回放或检查器输出提交到仓库。

实例库的 `activated("instances")` 表示选中实例并返回启动台。本地启动请求从 `scene.selectionClick("playLocal")` 获取，载荷是通过校验的实例键。若异步刷新在同批次移除了该实例，启动台回到“选择实例”，不会发出 `Launch` 或新增成功通知。宿主可在提交图之前连接键事件，实际执行前还需在自己的实例库中确认目标可用。未绑定清单时，原有演示按钮继续发送 `Launch`。

启动台的“请求已发”只对应当前目标。切换演示实例、首次绑定清单、改选或移除本地实例后，状态恢复为“准备就绪”。同键更新标签、重排清单或重新选择当前实例时，状态保持不变。具体连线见 [Fast Lang 的状态重置](fast.md#目标变化时重置状态)。

通知中心保存发出请求时的实例名称。依次对“高山生存”和“樱庭物语”点击“启动游戏”，等两条提示消失后打开铃铛，最新一条应为“启动请求已发出 · 樱庭物语”。本地清单还会包含当时的可选标签。刷新或移除实例不会更改旧消息。预览只发送请求，实际启动结果由宿主确认。长名称和读屏行为见[通知管理与时间](fast.md#通知管理与时间)。

要复现横竖屏切换时的选择和焦点，可按[无窗口录制与回放](fast.md#无窗口录制与回放)使用临时清单。将示例中的 `--query search 雪` 换成 `--key Find --compose xue --type 雪` 可验证[搜索快捷键与中文预编辑](fast.md#用键盘验证搜索)。回放时刷新按钮沿用录制中的结果，无需清单路径或后端进程。录制保留所有加载的实例名称与显示标签，请勿上传真实清单的录制文件。

### 接入验收

| 检查 | 通过条件 |
| --- | --- |
| 未绑定清单 | 静态卡片、主题、菜单和既有 Launch 连线继续工作 |
| 有效空清单 | 提示“清单为空，添加实例后请刷新”，保留刷新入口，旧演示卡片退出命中与焦点顺序 |
| 搜索无结果 | 清单有实例时提示更换关键词。更改查询或刷新为匹配项后提示消失。正在加载、失败和取消时只显示对应状态 |
| 筛选、重排与删除 | 筛选和重排保留选中键，删除后不再提供该实例的启动入口 |
| 重载与失败 | 只有最近请求能发布结果。失败或取消保留上一个快照，允许再次刷新 |
| 请求通知 | 同一帧连续点两次关闭，或手动关闭恰逢计时结束，都只收起原提示。下一条请求仍会显示，铃铛中的记录不变 |
| 大列表 | 同一窗口中图规模和可见行数不随数据量增长，滚动一行只生成一个新标签 |
| 辅助技术 | 只暴露视口内的行，选中状态与焦点独立，弹层阻挡背景操作 |
| [移动模式](fast.md#移动模式) | 滑动时不确认实例。清单或筛选结果换新后，旧手势不会滚动新结果。打开再关闭用户菜单后，需要抬手重新滑动 |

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
| 数据 | 新版 Rust 后端导出与只读清单，旧版 Python 导出和模拟摘要 | 正式接入时由 Lemon 核心提供持久标识和详情查询。保留原 Python 调用路径做差异测试 |
| 图 | 查询值槽驱动筛选，独立滚动和选择，异步替换、取消和丢弃过期结果 | 用后端持久键延续跨会话和改名后的实例身份 |
| 界面 | 双栏、网格、输入、虚拟列表、选中状态、空态、响应式断点和读屏 | 接入正式详情和任务数据 |
| 安装 | 示例能在外部项目链接安装后的 `Tessel::graph` | 在 Lemon 中为新入口提供可切换的构建选项，验证正常启动、失败回退和旧配置兼容 |

[实现](../examples/lemon_manager.cpp) 中，布局按键引用行，所有点击都进入事件槽。清单里的实例序号和内容行号只在当前不可变清单内有效。搜索不改变这些键。重启、新清单插入记录、重命名后的身份延续仍需 Lemon 的持久标识。示例一次加载所有名称，不适合直接作为大目录的实时刷新机制。

后续先完成只读查询与实时刷新，再接下载任务、Java 选择、设置、账号与启动。涉及重命名和删除的命令应在后端检查目标，界面等待确认结果再更新模型。账号凭证保留在后端，不进入图检查器、录制文件或日志。现阶段没有接入这些写操作，也不会替换默认 QML 界面。
