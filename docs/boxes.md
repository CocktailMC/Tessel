# P5.1 命名布局

先创建槽和线，再用 `Column::setBoxes` 指定现有行的位置。布局只读取约束并输出矩形，组没有事件、局部状态、焦点或模块作用域。继续使用默认列时，应用无需做任何修改。

## 两个独立计数器并排

```cpp
#include <tessel/boxes.hpp>
#include <tessel/counter_panel.hpp>
#include <tessel/paint.hpp>
#include <iostream>

int main() {
    using namespace tessel;
    Graph g;
    Column ui(g,{16,8});
    auto a=ui.mount("a",CounterPanel{"甲"});
    auto b=ui.mount("b",CounterPanel{"乙",10});
    auto reset=ui.button("reset","全部重置");
    g.wire(reset.activate,a.ports.reset);
    g.wire(reset.activate,b.ports.reset);

    auto panel=[](std::string key) {
        return Box::column({
            Box::item(key+"/title"),Box::item(key+"/total"),Box::item(key+"/plus")
        });
    };
    ui.setBoxes(Box::column({
        Box::row({panel("a"),panel("b")}).gap(16),
        Box::item("reset")
    }));
    std::cout<<svg(ui.update(540,260));
}
```

在已安装的 SDK 中链接 `Tessel::graph` 即可无窗口生成 SVG。打开原生窗口时，链接 `Tessel::ui`，引入 `<tessel/native.hpp>` 并在图构建完成后调用 `tessel::run`。实现可参考 [Lemon 版本管理预览](../examples/lemon_manager.cpp)。

## 空间如何分配

- `Box::item("key")` 引用完整行键。虚拟列表整体占一个矩形，行高和滚动步长沿用列表原有规则。布局不会请求不可见项的标签。
- 根矩形取视口减去 `ColumnStyle::padding` 的四边留白。组间距默认取 `ColumnStyle::gap`。`.gap(12)` 只改变当前组的子项间距。
- `Box::row` 从左到右排列，默认等分可用宽度。`Box::column` 从上到下排列，默认按自然高度分配。横排的自然高度取子项最大值，纵排取各项之和并计入间距。另一轴填满父组给出的空间。
- `Box::grid(4, {...})` 按行填入四个等宽列。每行取该行最高项的自然高度，末行保留空位。需要调节网格总高度时，将尺寸设在网格自身或外层组上。格子内部可再次嵌套布局。
- `.fixed(96)` 在父组主轴预留 96 像素。`.flex(3, 80, 320)` 先预留 80 像素，再按权重 3 分配余量，上限 320 像素。达到上限的项退出后，剩余项继续分配。`.flex()` 等价于权重 1、下限 0、无上限。根和网格直接子项不能设置主轴尺寸。
- 总空间不足时按排列顺序裁到各自父矩形。只有输出叶子矩形时才对两端坐标取整，不能整除时相邻等分格宽度可能相差 1 像素。零面积项不能接收焦点或点击。
- `ui.bindHeight(key, valueOut)` 继续使用 `ValueOut<float>` 作为自然高度的约束来源。`RowStyle::before` 计入自然高度，放置时从行顶部扣除。显式的固定或弹性主轴尺寸优先。纵排中的弹性项需要父组提供可用高度，放入自然高度组时只为其预留最小值。

## 顺序、作用域和更新

在根作用域添加完行后绑定布局，每个存活行键须恰好出现一次。未知键、重复、遗漏、空组、非有限尺寸、无效权重及超过 64 层的嵌套会被拒绝。`setBoxes` 和 [自定义排列函数](scale.md#布局与绘制扩展) 互相替换，首次更新前可用 `ui.setLayout({})` 恢复默认列。

读取顺序、Tab 顺序和绘制顺序沿用行声明顺序。因此建议按自然阅读顺序声明行。命中、指针捕获、输入框、辅助技术和 SVG 都使用发布后的同一组矩形。回放需重建相同布局。

运行中使用 `ui.edit` 更换布局或增删模块。卸载后会跳过失效项并收起空组。同名模块重挂可复用位置，行 ID、状态和事件仍独立。新增键须在同一事务内重新绑定完整布局。校验失败会连同图修改一起回滚。

视口、布局、拓扑、绑定高度或列表行数变化会触发布局。纯交互通过已有快照和绘制缓存完成。用 `ui.stats().layoutPasses` 可观察布局次数。当前新增接口限 C++20，C23、Rust 2024 和 Flow v1 保持原有入口与默认行为。
