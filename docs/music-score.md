# 五线谱与简谱控件

运行 `bin\controls64.exe`，在左侧选择「多声部总谱」，或运行 `bin\score_studio64.exe` 单独打开同一套「简线合一」制谱 Demo。默认的「五线总谱」上下排列主旋律、和声、低音。各行的小节线和同拍起音对齐，首行上方显示小节号。直接点击和声行的一个符头，按 ↑ 就能修改该和弦音。切到「简谱总谱」可以在相同的位置继续编辑。在「分谱对照」中，上方五线谱和下方简谱显示同一声部，两处都能编辑。

按 Ctrl+A 全选当前声部的所有谱行，再按 Ctrl+C 复制。剪贴板保留和弦、时值、小节线和换行，可切到另一个声部按 Ctrl+V 粘贴。勾选谱面下方的「只读模式」后，仍可选音、复制和试听。取消勾选后可继续编辑，也可撤销先前的修改。

「合奏试听」通过 Windows MIDI 播放全部声部。总谱上的绿色竖线指向共同拍点，每一行同时高亮正在演奏的音符、和弦或休止符。长谱会横向跟随播放，左侧行名固定。试听中可以切换谱式和声部，编辑音符会停止播放。

要单独练习某一小节，在五线谱或简谱上按住鼠标左键拖选该段，然后在谱面下方的「选区试听」点「当前声部」或「全部声部」。前者只听所选声部，后者按相同起止拍点合奏。跨过起点的长音或和弦会从选区开头响起，跨过终点的音在边界收住。如果短声部要听满整个小节，拖选时包含末尾的小节线。

勾选「循环播放」会反复播放本次试听的范围，也可用于整曲合奏。播放中取消勾选会在本轮末尾结束，点击「停止试听」可立即停止。

在「五线总谱」或「简谱总谱」里，点选要放在下一行的第一个音，按 Enter 或点「换行」。下方会出现新的一组声部，光标跟到新行，主旋律、和声、低音仍按同一拍对齐。可在小节中间换行，也可在声部末尾另起一行。换行可以撤销，保存为 `.nscore` 后再次打开也会保留。

手写的小节线决定小节顺序。每小节按各声部中最长的实际时值推进，提前结束的声部留空至下一小节，全体相同的弱起时值会保留。没有小节线的谱段按 4/4 分小节。

「三和弦」插入一个 C 大三和弦。可添加至 15 个声部，速度范围为每分钟 40–240 个四分音符。

从源码构建时，在 `examples/examples.sln` 中选择 `score_studio` 工程和 `Release | x64`，运行时将可执行文件与 `bin/resources` 放在同一目录。原来的「控件工作室 → 乐谱编辑」保留为单声部控件示例，支持 UTF-8 音符文本的读写和只读预览，也可用 `bin\controls64_d.exe --music-score` 单独打开。

## 在其他窗口使用多声部总谱

链接 `ui_components`、`duilib` 和 `base`，在 `GlobalManager::Startup` 的控件工厂参数中传入 `nim_comp::CreateAdvancedControl`。已有自定义工厂的窗口可以在工厂中调用它。[工厂接入说明](../ui_components/advanced_controls.md)

```xml
<EnsembleScore name="score" notation="staff" height="stretch"/>
```

```cpp
#include "ui_components/advanced_controls.h"

auto* score = static_cast<ui::EnsembleScore*>(FindControl(L"score"));
score->SetVoices({{L"主旋律", L"C4/4 D4/4 |\nE4/2 |"},
                  {L"和声",   L"C4+E4+G4/2 | C4+F4+A4/2 |"},
                  {L"低音",   L"C3/2 | F3/2 |"}});
```

`notation="jianpu"` 使用简谱。运行中用 `SetNumbered(true)` 切换，当前声部和选区会保留。在 `EnsembleScore`、`StaffEditor` 或 `JianpuEditor` 上设置 `readonly="true"` 可启用只读，运行中调用 `SetReadOnly(true/false)` 切换。宿主仍可装载乐谱。控件自行处理回车换行、同声部跨行拖选、边缘滚动、剪贴板快捷键和撤销重做。工具栏可在点击时通过 `GetActiveEditor()` 取得当前编辑器，调用 `ShiftOctave` 等命令；工具栏的换行和撤销重做分别调用总谱的 `InsertLineBreak()`、`Undo()`、`Redo()`。

`AttachValueChange` 通知宿主读取 `GetVoices()`，`AttachVoiceSelected` 通知宿主读取 `GetActiveVoice()`。`SetVoices({})` 可清空总谱，传入无效音符时返回 `false` 并保留原谱。

控件内置 Windows MIDI 试听。用 `Play(Audition::Whole, bpm)` 播放全曲，`SelectedPart` 和 `SelectedEnsemble` 分别播放当前声部或全部声部的选区。播放线随音乐跨行，`SetLoop(true)` 开启循环，`Stop()` 停止。已有播放器的宿主也可从 `GetFullScore()` 获取时序，自行调用 `SetPlaybackTick` 更新谱面。[控件接口](../ui_components/ensemble_score/ensemble_score.h) · [Demo](../examples/score_studio/studio_window.cpp)

## 放进 XML 皮肤

四个标签都是 duilib 内建控件，可直接放入窗口、列表项或表格单元格的模板。

```xml
<VBox>
  <StaffEditor name="melody" score="A3/4 A3/8 A3/4"/>
  <JianpuEditor name="numbered_editor" score="A3/4 A3/8 A3/4"/>
  <StaffView name="staff_preview" width="208" height="38" score="A3/4 A3/8 A3/4"/>
  <JianpuView name="numbered_preview" width="208" height="38" score="A3/4 A3/8 A3/4"/>
</VBox>
```

这三个音在高音谱表中都位于下加二线，中间的八分音符有一条符尾。在简谱中，它们都是下方带八度点的 6，中间的 6 带一条减时线。

默认高度为 `auto`，旋律按可用宽度换行。用等宽的五线谱和简谱做对照时，对应音符和小节线共用横坐标。长谱可放进带纵向滚动条的容器。列表里的短片段可指定固定高度以缩小谱面。皮肤可通过 `inkcolor`、`staffcolor`、`selectioncolor` 和 `font` 定制墨色、谱线、选中底色和简谱字体。

## 音符格式

同行的符号以空格或制表符分隔。每个控件显示一个声部，单个位置可以包含同响的多个音。五线谱使用高音谱号，简谱以 C4（中央 C）为中音 1。

| 输入 | 谱面含义 |
| --- | --- |
| `A3/4`、`A3/8` | 小字组 A 的四分音符、八分音符 |
| `C#4/2.`、`Bb3/16` | 附点二分升 C、十六分降 B |
| `R/4`、`R/8.` | 四分休止符、附点八分休止符 |
| `C4` | 省略时值时按四分音符处理 |
| `C4+E4+G4/2.` | C、E、G 同时起音，持续一个附点二分音符 |
| `\|` | 手动小节线，同时重置五线谱的小节内临时升降号 |
| 换行符或 `//` | 提前结束当前谱行，不占拍。XML 属性可写 `score="A3/4 // C4/4"` |

支持 C0–B8、全音符到三十二分音符、单附点。XML 属性 `meter="4/4"` 可在首行显示拍号，小节线由录谱者放置。手动分行在调整窗口宽度、切换谱式、保存和重新打开时保留，自动折行随宽度重新排版。遇到非法符号时，整次载入失败并保留原谱。

## 谱面编辑

| 操作 | 结果 |
| --- | --- |
| 单击音符 / 小节线 | 选中该符号 |
| 单击和弦中的符头或数字 | 选中和弦里的这个音，可单独修改音高或升降号 |
| 按住鼠标左键，从首音拖到末音 | 在五线总谱、简谱总谱或分谱中，可向前或向后跨行连续选音。总谱始终选中起拖的声部；拖到谱面边缘并停住可自动滚动 |
| Ctrl+C / Ctrl+X | 将选区复制或剪切到系统剪贴板，保留完整和弦、时值、附点、休止符，以及选区内的小节线和手动换行 |
| Ctrl+V | 单击目标音后粘贴到它前面，按 End 则追加到声部末尾。目标处已有框选时替换整段。五线谱和简谱之间可直接粘贴 |
| Ctrl+Z / Ctrl+Y 或 Ctrl+Shift+Z | 撤销 / 重做。Demo 按整份乐谱的编辑顺序恢复声部和选区，切换谱式或声部不占一步 |
| 升八度 / 降八度，或 Shift 加 ↑ / ↓ | 整段移高或移低一个八度，和弦内所有音一起移动。可连续操作。遇到超出 C0–B8 的音时整段保留原音高 |
| Enter | 在所选符号前换行，在末尾时新开一行。可连续按 Enter 留空行，在新行首按 Backspace 合并两行 |
| Ctrl 加 1–7 | 在所选音的八度中添加或移除该音级，和弦保留至少一个音 |
| 双击五线谱 | 在已有音符处按线间位置修改音高，在行尾空白处插入 |
| A–G / 1–7 / 0 | 替换所选音符的音名或改为休止符，保留时值并前进；在末尾续写 |
| ← / →，Home / End | 移动一个符号、跳到开头或末尾 |
| ↑ / ↓ | 将当前音或和弦中点选的音升降一个音级 |
| `[` / `]`，`.` | 时值减半 / 加倍，切换附点 |
| `+` / `-` / `=` | 升号 / 降号 / 还原 |
| Delete / Backspace | 两者均可删除框选的整段。单击选音时，Delete 删除当前符号，Backspace 删除前一个符号 |
| Insert | 在当前位置插入 C4 四分音符 |
| 输入小节线字符 | 在当前位置插入小节线 |

例如，把主旋律的一小节复制到低音声部末尾：在主旋律中拖选音符及末尾小节线，按 Ctrl+C，点低音声部，按 End，再按 Ctrl+V。此时按 Ctrl+Z 会撤销这次粘贴。撤销历史保存在当前窗口，最多保留最近 64 步，成功打开另一份乐谱后重新开始记录。

## 在 C++ 中同步

```cpp
auto editor = static_cast<ui::StaffEditor*>(FindControl(L"melody"));
auto preview = static_cast<ui::JianpuView*>(FindControl(L"numbered_preview"));
preview->SetScore(editor->GetScore());
editor->AttachValueChange([editor, preview](ui::EventArgs*) {
    preview->SetScore(editor->GetScore());
    return true;
});
```

`SetScore` 返回解析是否成功，默认静默更新。显式传入 `true` 时，有实际变化才发出 `kEventValueChange`。`GetScore()` 用 LF 返回手动换行，包括首尾和连续空行。

宿主可用 `InsertSymbol`、`InsertLineBreak`、`ToggleChordTone`（0–6 对应音级 1–7）、`MovePitch`、`ChangeDuration`、`ToggleDot`、`SetAccidental`、`DeleteSelection` 连接工具栏。显示控件只接受数据更新。`GetPlaybackNotes()` 按时间返回符号位置、时值和同响的全部 MIDI 音高 `midiKeys`。每四分音符 96 ticks，休止符的音高列表为空。已有调用可继续读 `midiKey` 取得首音，休止符为 -1。换行与小节线不会产生播放事件。

多声部宿主可通过 `GetSymbolMetrics()` 取得每个符号的时值和图形占宽，用 `SetHorizontalLayout()` 指定各声部共用的小节线和音符位置。绘制与鼠标命中都使用这份布局。`SetPlaybackPosition()` 标出本声部当前的音符，`SetPlayheadX()` 绘制所有声部共用的播放线。[排版和合奏时序实现](../ui_components/ensemble_score/ensemble.cpp)
