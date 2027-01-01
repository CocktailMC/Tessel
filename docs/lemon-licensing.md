# Tessel 与 Lemon 许可评估

**建议 Tessel 采用 Apache-2.0，Lemon 保留 GNU GPL 第 3 版的分发路线。** 先让通用框架作为依赖进入启动器。Lemon 的业务实现与专用适配留在应用侧。本文是工程评估，实际授权以各版本的许可证、版权声明和权利人授权为准。

## 仓库证据

| 对象 | 核对结果 | 处理建议 |
| --- | --- | --- |
| Tessel | [主线 f424114](https://github.com/CocktailMC/Tessel/tree/f424114ee4ce181c263d7bb5bf3d63e1128b5731) 尚无根许可证。[独立草案 6fa9ccb](https://github.com/CocktailMC/Tessel/commit/6fa9ccb8b3b66b1edc952e19809c8cf68de60710) 包含 LICENSE、NOTICE、README 和 Cargo 元数据 | 保留 Apache-2.0 方案。正式对外分发前核对贡献授权，让源码、SDK 和 Rust 包的声明一致 |
| Lemon | [LICENSE](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/LICENSE) 是 GPLv3 正文。[中文界面](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/languages/zh_cn.json#L110) 和 [英文界面](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/languages/en_us.json#L110) 写的是 GNU GPL。[Rust 清单](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/spectrum-core/Cargo.toml) 没有指定 SPDX 标识 | 保留原授权和历史署名。按 GPLv3 准备发布，先核实历史授权的版本范围，再补统一的包元数据 |
| 随附资源 | [Vue 文件头](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/web/vendor/vue.global.prod.js#L1-L5) 标注 MIT，字体目录含 [Lora](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/fonts/Lora/OFL.txt) 和 [Playfair Display](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/fonts/Playfair_Display/OFL.txt) 的 OFL 文本。[打包规则](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/Makefile) 包含 web、assets 等资源 | 按实际发出的文件逐项核对。保留对应声明、许可正文与署名。另核对图标、背景图、字体文件、Qt 组件及原生依赖的来源 |

## 为什么分开

框架需要让不同许可证的应用接入。Apache-2.0 允许复用、修改和再分发，并对贡献者授予的专利权及其终止情形有明确条款。对这个跨语言 SDK，明确的专利条款值得承担随包保留声明的工作量。[Apache-2.0 第 2 至 4 条](https://www.apache.org/licenses/LICENSE-2.0)

Apache 软件基金会说明 Apache-2.0 的代码可以进入 GPLv3 项目。反向把受 GPL 约束的实现纳入框架衍生作品后，不能仅靠 Apache-2.0 声明对外分发。审查时要看实际组合方式，跨进程、动态链接或 FFI 本身不能替代许可判断。[ASF 兼容性说明](https://www.apache.org/licenses/GPL-compatibility.html)

Lemon 本次核对的材料不足以确定所有历史代码明确指定了 `GPL-3.0-only` 或 `GPL-3.0-or-later`。许可证末尾的示范文字不能单独证明项目选择了后者。先查原作者声明、上游版本及各文件授权。不要缩减已有权利，也不要擅自扩大授权。若要改为其他协议，应先核实是否拥有相应权利。[GPLv3 第 14 条及 SPDX 说明](https://spdx.org/licenses/GPL-3.0-only.html) · [另一种版本声明](https://spdx.org/licenses/GPL-3.0-or-later.html)

## 重构及发包检查

1. 通用布局、输入、快照、虚拟列表与测试继续在 Tessel 开发。示例使用自行编写的界面和样本数据。Lemon 的 QML、Python 与 Rust 业务源码、图像和字体不随框架示例复制。现有 Python 导出脚本运行时会导入 Lemon 的管理模块。正式适配器宜放入 Lemon，避免把依赖该模块的运行环境作为通用 SDK 分发。
2. Tessel 发布包附带 Apache 许可正文与适用的 NOTICE 署名。修改 Apache 来源文件时标明修改，保留适用的原始通知。SDK 验收应同时检查无窗口、原生、安装迁移和 Rust 使用者。[Apache-2.0 第 4 条](https://www.apache.org/licenses/LICENSE-2.0)
3. 若新启动器与 Tessel 组成一个受 GPLv3 约束的作品，按 GPLv3 分发整体并保留 Tessel 的 Apache 声明。提供与二进制对应的源代码和构建、安装脚本，标明修改和日期。采用网络下载时可在下载处提供等价、无额外费用的对应源代码获取方式。独立聚合与组合程序须分别判断。[GPLv3 第 1、5、6 条](https://spdx.org/licenses/GPL-3.0-only.html)
4. 发布前根据构建产物生成依赖与资源清单，记录版本、来源、许可、署名和分发方式。对继续随包提供的 Qt 组件核实具体许可选择及相应义务。[Qt 的开源许可说明](https://www.qt.io/development/open-source-lgpl-obligations) 本次没有审计实际发行二进制、全部依赖或历次贡献的权属。
