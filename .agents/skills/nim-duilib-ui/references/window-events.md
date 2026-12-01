# 窗口、事件和最小实作

## 在 basic 中加一个可交互的昵称预览

在 `basic` 的副本中保留 `main.cpp`、工程设置、`BasicForm` 各虚函数声明和 `OnClose`。将窗口的 `basic.xml` 内容和 `basic_form.cpp` 中 `InitWindow()` 方法分别替换成下面两段。使用默认全局样式时，窗口皮肤位于 `bin/resources/themes/default/basic/` 下。[原始窗口类](../../../../examples/basic/basic_form.h) · [原始实现](../../../../examples/basic/basic_form.cpp) · [构建命令](build-resources.md)

```xml
<?xml version="1.0" encoding="UTF-8"?>
<Window size="380,180" caption="0,0,0,32">
  <VBox bkcolor="white" padding="12,0,12,12" childmargin="8">
    <HBox height="32">
      <Label text="昵称预览" valign="center"/>
      <Control width="stretch"/>
      <Button class="btn_wnd_close" name="closebtn" valign="center"/>
    </HBox>
    <HBox height="32" childmargin="8">
      <RichEdit class="simple prompt" name="nickname" width="stretch"
                height="32" prompttext="输入昵称"/>
      <Button class="btn_global_blue_80x30" name="apply"
              width="80" height="30" text="预览"/>
    </HBox>
    <Label name="preview" width="stretch" height="28" text="等待输入"/>
  </VBox>
</Window>
```

```cpp
void BasicForm::InitWindow()
{
    auto input = dynamic_cast<ui::RichEdit*>(FindControl(L"nickname"));
    auto apply = dynamic_cast<ui::Button*>(FindControl(L"apply"));
    auto preview = dynamic_cast<ui::Label*>(FindControl(L"preview"));
    if (!input || !apply || !preview) {
        ASSERT(false);
        return;
    }

    auto showPreview = [input, preview](ui::EventArgs*) {
        const std::wstring value = input->GetText();
        preview->SetText(value.empty() ? L"请先输入昵称" : value);
        return true;
    };
    apply->AttachClick(showPreview);
    input->AttachReturn(showPreview);
}
```

用 Debug 启动，空输入点击“预览”应显示“请先输入昵称”。输入 `Ada` 并点击，标签应显示 `Ada`。将编辑框改成另一个名字并按 Enter，应显示新值。`simple` 样式包含 `wantreturnmsg="true"`。点击标题栏关闭按钮后，`basic` 会退出消息循环。[样式定义](../../../../bin/resources/themes/default/global.xml) · [RichEdit 回车分派](../../../../duilib/Control/RichEdit.cpp) · [主窗口关闭](../../../../examples/basic/basic_form.cpp)

## 绑定位置与资源所有权

- `WindowImplBase::OnCreate` 设定窗口资源路径，用 `WindowBuilder` 构造控件树，挂接阴影和根节点后才调 `InitWindow()`。把依赖皮肤控件的初始化放在这里。`closebtn`、`minbtn`、`maxbtn`、`restorebtn` 是框架查找并绑定的 `Button` 名，按窗口功能选用即可。[窗口构造与标题按钮](../../../../duilib/Utils/WinImplBase.cpp)
- `Window::FindControl` 按窗口名称表查找一个控件。需要窗口级查找的名称应唯一。模板中多行共用的子件名在行自己的 `Box::FindSubControl` 查找。动态新增行先挂接到窗口关联的列表，再绑定需要窗口指针的子件操作。[窗口名称查找](../../../../duilib/Core/Window.cpp) · [容器挂接与查找](../../../../duilib/Core/Box.cpp)
- 默认 `Box` 接管成功 `Add` 的子控件，`Remove` 可能通过窗口延迟销毁，移除后应丢弃缓存指针。`WindowImplBase::OnFinalMessage` 最终 `delete this`，按 `basic` 用 `new` 创建窗口，窗口成员和控件裸指针均只在各自生命周期内使用。`PostQuitMessage` 由示例主窗口发出，普通子窗口的关闭由宿主管理。[容器销毁](../../../../duilib/Core/Box.cpp) · [窗口销毁](../../../../duilib/Utils/WinImplBase.cpp) · [主线程清理](../../../../examples/basic/main.cpp)
- C++ 控件回调类型为 `bool(ui::EventArgs*)`。`true` 允许同一事件源的后续订阅继续执行。需要在容器处理子项点击时用 `AttachBubbledEvent(ui::kEventClick, ...)`，在回调里用 `args->pSender` 识别触发控件。动态替换了示例中捕获的兄弟控件时，需同步重绑或重新查找。[事件源](../../../../duilib/Utils/Delegate.h) · [冒泡示例](../../../../examples/virtualbox/main_form.cpp)
- 需要后台计算时，在线程间传递业务数据，并将 `SetText`、`SetValue` 等界面更新投递到已注册的 UI 线程。可在 UI 线程创建由窗口 `ToWeakCallback` 保护的完成回调，再传给后台任务投递，避免窗口关闭后触碰控件。后台任务只使用它自己持有的数据。[线程与 UI 更新用例](../../../../examples/controls/controls_form.cpp) · [弱回调实现](../../../../base/callback/callback.h)

## 在 XML 中表达简单联动

现有 `Option` 的选中与取消可以直接切换同窗口内命名容器的可见性。`Event` 作为发送控件的子节点，属性依次写 `type`、`receiver`、`applyattribute`。内层属性用 `&quot;` 传给框架的属性列表解析器。涉及业务数据时使用 C++ 回调，便于访问模型和验证输入。[完整用例](../../../../bin/resources/themes/default/virtualbox/main.xml) · [XML 事件绑定](../../../../duilib/Core/WindowBuilder.cpp)

```xml
<Option group="display" name="advanced_mode" text="高级模式">
  <Event type="select" receiver="advanced_panel" applyattribute="visible=&quot;true&quot;"/>
  <Event type="unselect" receiver="advanced_panel" applyattribute="visible=&quot;false&quot;"/>
</Option>
```

在同一窗口给对应容器设置 `name="advanced_panel" visible="false"`，并给另一选择项设置相同 `group` 以切换模式。
