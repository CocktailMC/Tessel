# Tessel 与 Lemon 许可评估

**新版 Lemon 采用 Apache-2.0，旧版保留原授权。Tessel 的 Apache-2.0 方案继续独立评审。** 新版以独立根提交重写，应用通过外部 SDK 使用框架。本文是工程评估，实际授权以各版本的许可证、版权声明和权利人授权为准。

## 仓库证据

| 对象 | 核对结果 | 处理建议 |
| --- | --- | --- |
| Tessel | [主线 f424114](https://github.com/CocktailMC/Tessel/tree/f424114ee4ce181c263d7bb5bf3d63e1128b5731) 尚无根许可证。[独立草案 c1f76cb](https://github.com/CocktailMC/Tessel/tree/c1f76cb2b48d1f123479d1dc9d4c161d91119945) 包含 LICENSE、NOTICE、Cargo 元数据和安装规则 | 保留 Apache-2.0 方案。正式对外分发前核对贡献授权，让源码、SDK 和 Rust 包的声明一致 |
| 新版 Lemon | [独立根提交](https://github.com/CocktailMC/Lemon/commit/2312c01a3bd0633faed09216078f2ed1666b47dd) 提供 Apache-2.0 正文、NOTICE 和贡献规则。[首个实现](https://github.com/CocktailMC/Lemon/tree/be1cc8a2015d423034ef6229a838a7cacce6a4df) 中的 Cargo 清单、源文件、安装规则使用同一授权 | 以 `rewrite/apache-2.0` 为基线。独立编写新代码、构建脚本和测试。外部 SDK 与字体另行核实 |
| 旧版 Lemon | [LICENSE](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/LICENSE) 是 GPLv3 正文。[中文界面](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/languages/zh_cn.json#L110) 和 [英文界面](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/languages/en_us.json#L110) 写的是 GNU GPL。[Rust 清单](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/spectrum-core/Cargo.toml) 没有指定 SPDX 标识 | 保留原授权和历史署名。旧版如继续发布，先核实历史授权的版本范围 |
| 旧版随附资源 | [Vue 文件头](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/web/vendor/vue.global.prod.js#L1-L5) 标注 MIT，字体目录含 [Lora](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/fonts/Lora/OFL.txt) 和 [Playfair Display](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/fonts/Playfair_Display/OFL.txt) 的 OFL 文本。[打包规则](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/Makefile) 包含 web、assets 等资源 | 按实际发出的文件逐项核对。保留对应声明、许可正文与署名。另核对图标、背景图、字体文件、Qt 组件及原生依赖的来源 |

## 历史与来源

新版与旧版 `main`、`rebuild`、`rebuild-new` 没有共同祖先。旧版三个分支原样保留。新版的[历史测试](https://github.com/CocktailMC/Lemon/blob/be1cc8a2015d423034ef6229a838a7cacce6a4df/tests/history.py) 检查唯一根提交。该测试识别不了手工复制、移植和外部素材，需要单独审查来源。

旧分支名不能证明重写范围。例如旧 [rebuild-new 的 manager.py](https://github.com/CocktailMC/Lemon/blob/dd33bfbe4bff8b51a9967c8c7025cb4942e32e8b/spectrum_core/manager.py) 与 [main 中的文件](https://github.com/CocktailMC/Lemon/blob/c43392cbb0100acd7011305a0d92e1cf8a1a8af3/python/spectrum_core/py_fallback/manager.py) 内容相同。新版不以这两个实现为代码基础。

## 许可边界

框架需要让不同许可证的应用接入。Apache-2.0 允许复用、修改和再分发，并对贡献者授予的专利权及其终止情形有明确条款。对这个跨语言 SDK，明确的专利条款值得承担随包保留声明的工作量。[Apache-2.0 第 2 至 4 条](https://www.apache.org/licenses/LICENSE-2.0)

Apache 软件基金会说明 Apache-2.0 的代码可以进入 GPLv3 项目。反向把受 GPL 约束的实现纳入框架衍生作品后，不能仅靠 Apache-2.0 声明对外分发。审查时要看实际组合方式，跨进程、动态链接或 FFI 本身不能替代许可判断。[ASF 兼容性说明](https://www.apache.org/licenses/GPL-compatibility.html)

旧版 Lemon 的现有材料不足以确定所有历史代码明确指定了 `GPL-3.0-only` 或 `GPL-3.0-or-later`。许可证末尾的示范文字不能单独证明项目选择了后者。先查原作者声明、上游版本及各文件授权。不要缩减已有权利，也不要擅自扩大授权。若要改为其他协议，应先核实是否拥有相应权利。[GPLv3 第 14 条及 SPDX 说明](https://spdx.org/licenses/GPL-3.0-only.html) · [另一种版本声明](https://spdx.org/licenses/GPL-3.0-or-later.html)

## 重构及发包检查

1. 通用布局、输入、快照、虚拟列表与测试继续在 Tessel 开发。示例使用自行编写的界面和样本数据。Lemon 的 QML、Python 与 Rust 业务源码、图像和字体不随框架示例复制。框架中的 Python 导出脚本仅用于旧版兼容验证。新版 Rust 后端独立生成清单，无需旧版模块。
2. Tessel 草案获批后，采用该授权的发布包附带 Apache 许可正文与适用的 NOTICE 署名。修改 Apache 来源文件时标明修改，保留适用的原始通知。SDK 验收应同时检查无窗口、原生、安装迁移和 Rust 使用者。[Apache-2.0 第 4 条](https://www.apache.org/licenses/LICENSE-2.0)
3. 旧版如继续按 GPLv3 发布，保留该版本及其依赖的适用声明。提供与二进制对应的源代码和构建、安装脚本，标明修改和日期。采用网络下载时可在下载处提供等价、无额外费用的对应源代码获取方式。独立聚合与组合程序须分别判断。[GPLv3 第 1、5、6 条](https://spdx.org/licenses/GPL-3.0-only.html)
4. 发布前根据构建产物生成依赖与资源清单，记录版本、来源、许可、署名和分发方式。对继续随包提供的 Qt 组件核实具体许可选择及相应义务。[Qt 的开源许可说明](https://www.qt.io/development/open-source-lgpl-obligations) 本次没有审计实际发行二进制、全部依赖或历次贡献的权属。
