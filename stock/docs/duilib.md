# 股票桌面控件

桌面宿主链接 `Stock::ui_duilib`，在窗口工厂中调用 `stock::dui::CreateControl`。工厂识别 `MarketChart`、`QuoteGrid`、`DepthGrid` 和 `TradesGrid`，遇到其他标签返回空指针，宿主可继续调用原有工厂。示例自行管理窗口、语言和皮肤。外部 CMake 工程可用 `find_package(Stock CONFIG REQUIRED COMPONENTS ui_duilib)` 载入安装包，同时设置 `STOCK_DUILIB_ROOT` 指向同工具集、架构及 CRT 配置的框架。已用 VS 18 v145、x64 Release、Windows SDK 10.0.26100.0 从单独的消费工程完成构建与执行。[公开接口](../include/stock/ui_duilib.hpp) · [桌面皮肤](../resources/themes/stock/market/desktop.xml)

## 选择指标和读取数值

打开桌面示例，右侧“技术指标”默认选中 SMA(5) 和成交量。主图可以选择 SMA、EMA、BOLL 或关闭叠加。副图可在 VOL、MACD、RSI 和 KDJ 中选一项。选择后立即重算并绘制。切换证券或图种会保留当前组合。

例如主图点 **BOLL**，副图点 **MACD**。在副图参数框输入 `5, 13, 4`，点“应用参数”或按回车，DIF、DEA 和 MACD 柱随即更新。每个指标在本窗口内单独记忆上次生效的参数。如果快线周期大于等于慢线周期，面板会提示错误，继续展示上一次有效计算。

“指标读数”按图线颜色显示各条线的名称和值。鼠标移入图表时，读数跟随十字线指向的时间，移出后恢复最新值。历史不足或该点缺失时显示 `—`。下方标签可切换自选行情、盘口和逐笔成交。选中自选表的证券会联动图表。[指标公式](calculations.md)

![日 K 叠加布林带与 MACD 副图](indicator-workspace.png)

## 在示例中查看一次更正

在仓库根目录执行以下命令。文件中的六个事件含初始日线、同一修订的重复投递、重叠历史、报价和分时。打开后有四根日线，收盘依次为 9、10、12、12。“切换图种”显示三条分时和当日两段交易时间。报价表显示源报价 12.3458。加 `--step` 从第一条事件开始，每按一次“下一事件”就提交一条。可通过 `--db 路径` 使用 SQLite，默认使用内存库。[回放事件](../fixtures/replay.jsonl) · [随库日历](../fixtures/calendar.json)

```powershell
.\tmp\stock-release\Release\stock_desktop.exe --replay stock/fixtures/replay.jsonl --instrument stock/fixtures/instrument.json --calendar stock/fixtures/calendar.json
```

“导出视窗”将当前行情版本、已选指标参数和可见时间范围写入 CSV。“导出行情表”保存自选标签当时可见的行、列和格式化文字。两种操作均先写同目录临时文件，写入成功后再替换所选目标。Shift 与左右方向键移动十字线，普通方向键平移视窗。底部选区两端调整时间跨度，滚轮以鼠标位置为缩放中心。[宿主与导出](../examples/desktop.cpp)

## 行情进入 UI 的约定

- 切换证券、周期或复权方式时，调用 `BeginView(key, generation)`。计算线程可把完整行情和同一输入版的指标输出组装成 `ChartFrame`，交给 `ChartInbox::Sink()`。唤醒函数向宿主窗口投递消息，UI 线程收到后执行 `Take()` 和 `Present()`。一个视图最多保留一个待绘制快照，较老版本和其他代次会被丢弃。窗口关闭时释放 runtime 订阅和 inbox。示例展示了工作线程、Win32 消息和窗口销毁的接线。[桌面宿主](../examples/desktop.cpp) · [快照接收](../ui/chart.cpp)
- 行情记录保留原始微秒时间与定点值。图表接收按整秒严格递增的 bar，成交量按 `volume_digits` 换算为无符号整数，无法无损换算时拒绝该批数据。缺量不画量柱，十字线明细显示缺值；量为零时显示零。逐笔表显示微秒。同一条指标输出的 `values` 与输入 bar 数组逐点对齐。`secondary` 将线放入独立纵轴副图，`histogram` 选择从零线起绘的柱形。新 UI 从带复权身份的序列读取已计算的价格。[投影规则](../ui/chart.cpp) · [指标图层](../../ui_components/chart/stock_chart_indicator.cpp)
- 停牌、占位及显式缺口中的 bar 保留在原始记录中，价格绘图跳过这些记录。跨缺口和不同分时时段重新起线，主副图共用时间锚点。前插历史后按时间恢复视窗和游标。同一序列的尾点更正、追加可复用现有图表数据。当前接收接口传入完整快照，检查未变前缀仍需扫描数组，外部指标更换时重建指标索引。[图表适配](../ui/chart.cpp) · [主图绘制](../../ui_components/chart/stock_chart_scene.cpp)
- 行情表按证券标识恢复选择，按十进制原值排序。宿主可订阅 `SetVisibleListener` 的新增、移除集合，根据可见证券调整上游订阅。释放该监听前可调用 `SetVisibleListener({})` 将剩余可见项退订。盘口视图接收重建好的双边档位，逐笔视图接收按时间排序且已去重的快照。[表格接线](../ui/grids.cpp)

## 初版桌面基准

2026 年 12 月 2 日，在同一台 Windows 桌面使用 v145 x64 Release 独立启动三个进程，记录了引入可选指标面板之前的窗口基准。每次执行 `stock_desktop.exe --benchmark`。以下时间均为毫秒。[基准与检查代码](../tests/ui_checks.hpp)

| 轮次 | 后台提交至 GDI 提交完成 P50 / P95 / 最大 | 百万根加外部线平移 P50 / P95 | 平移造成的概览重建 | 进程峰值工作集 MiB |
| --- | --- | --- | ---: | ---: |
| 1 | 6.49 / 7.51 / 8.53 | 4.08 / 6.01 | 0 | 128.90 |
| 2 | 6.45 / 6.95 / 7.98 | 3.91 / 4.39 | 0 | 128.78 |
| 3 | 6.53 / 6.94 / 9.51 | 3.98 / 4.39 | 0 | 129.10 |

第一组使用内存仓库、24 根日线、SMA、EMA 和 MACD。生产线程从调用 `Runtime::ingest` 前开始计时，经过提交、指标任务、窗口消息、图表与关联表格刷新和 `GdiFlush`，并校验实际绘制版本与收盘值。每轮预热 20 笔，记录随后 100 笔。测量止于 GDI 提交完成，显示器刷新和垂直同步在此边界之后。

第二组使用 CPU 后端。图表含 100 万根 OHLCV 和一条每根均有值的外部指标线，视口跨度为 50 万根，测试窗口为 1200 × 700。预热 24 帧后，测量 144 帧交替左右平移。峰值工作集包含此前的多后端检查、整窗和完整图表数据。这一组度量的是已装载数据的交互。原生 StockChart 的四种手势、三种后端和普通/分层窗口另有同机对照。[原生图表对照](render-benchmark.md)
