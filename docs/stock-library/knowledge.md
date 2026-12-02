# 股票行情知识与源码依据

这份笔记供编写独立行情库时查阅。对照对象是本机 FTNN 的行情文档、解决方案中的行情相关源码，以及当前 Duilib 分支。FTNN 已有五组共 65 条知识记录和一份 104 文件的源码索引。下面沿实际数据流归纳，并补查证券主档、交易日、盘口逐笔、本地文件和现有图表控件。这里的结论来自静态阅读。旧工程夹具的观察沿用其文档记录，本轮没有重跑旧客户端或连接行情服务。[FTNN 原始索引](../../../../mycode/FTNN/docs/stock-client/README.md) · [原知识记录](../../../../mycode/FTNN/docs/stock-client/knowledge/README.md) · [独立库架构与实施顺序](README.md)

## 证券、时间和行情字段

| 主题 | FTNN 中可以核对的行为 | 独立库需要保存的语义 |
| --- | --- | --- |
| 证券身份与检索 | 主档同时记录内部证券 ID、代码、市场、品种、币种、每手数、交易时间表和多语名称。查询可按市场与代码定位。自选股另有列表及顺序。[主档表](../../../../mycode/FTNN/DataCenter/DataCenter/Data_NewStockList.cpp#L103) · [代码查询](../../../../mycode/FTNN/Include/NNInterCenter/NNInterDefine_StockInfo.h#L40) · [自选列表](../../../../mycode/FTNN/QTUIAssem/HQWatchListDataBase.cpp#L221) | 稳定证券键、可变的显示代码和供应商 ID 映射分开。搜索和自选排序引用稳定键。价格单位区分货币与指数点，量注明股、手或其他单位。 |
| 证券报价与市场指数 | 恒指行情入口和成份板块使用不同 ID。点位来自行情，成份列表可以翻页，涨跌平家数来自扩展报价。趋势卡按现价减昨收得到涨跌点数。[指数常量](../../../../mycode/FTNN/QTInclude/Define_Params.h#L169) · [成员映射](../../../../mycode/FTNN/QTUIAssem/FGPanelSoloRelatePlateStock.cpp#L90) · [报价面板](../../../../mycode/FTNN/QTUIAssem/NewPageObj/MktTrendPanelFigure.cpp#L190) · [成员分页](../../../../mycode/FTNN/QTCSCmd/QueryPlateListIDsImpl.cpp#L102) | 指数点位作为可订阅行情。指数成员关系、市场宽度统计、自定义指数规则各有对象。成员列表本身不足以重建历史指数。 |
| 时间与交易阶段 | 市场状态与交易日期独立更新。节假日配置可向前、向后找交易日。分时按交易日组织，区分竞价、早午盘、盘前盘后等。分段参考价可取上一段收盘，基本报价另列昨收。[市场交易日](../../../../mycode/FTNN/DataCenter/DataCenter/Data_QTMarketENV.cpp#L167) · [交易日判断](../../../../mycode/FTNN/QTDataCenter/Data_SvrHolidayCfg.cpp#L87) · [分时阶段与参考价](../../../../mycode/FTNN/Include/NNDataCenter/Quote/Kline/DataType/NNData_Quote_TimeShareItem.h#L45) · [交易日昨收](../../../../mycode/FTNN/Include/NNDataCenter/Quote/INNData_Qot_SecQot_Struct.h#L23) · [个股停牌区间](../../../../mycode/FTNN/QTDataCenter/Data_SpdTimeTable.cpp#L34) | 日线按交易日标识。分钟和逐笔同时保留事件时间、交易日及阶段。休市、午休、停牌、盘中尚未到达的时点有不同含义。跨市场对齐使用日历版本与时区。 |
| 报价精度 | 一条报价路径用放大十亿倍的整数存价，在旧界面转换为千分位时截断。K 线绘制适配采用舍入。原价 12.3458 可分别显示为 12.345、12.346。缺失昨收在兼容层还可能变为零。[报价字段](../../../../mycode/FTNN/Include/NNDataCenter/Quote/INNData_Qot_SecQot_Struct.h#L15) · [旧适配](../../../../mycode/FTNN/CtrlCenter/QotSub/QotSubDataMgrOld.cpp#L11) · [图表映射](../../../../mycode/FTNN/QTInclude/Define_Struct_Figure.h#L318) | 原始精度和字段有效性随数值入库。价格、成交额、成交量与比率各用独立单位。展示时才执行指定舍入。上游直接给的涨跌额及涨跌幅可独立有效。本地推导要求现价和昨收都有效，计算涨跌幅还要求昨收非零。 |
| 分时与 K 线 | 两者都有时间、量额及空点。分时另有均价。K 线带昨收、OHLC、PE、换手率。旧图表和插件对成交额、换手率使用的名字、倍率各异。[K 线点](../../../../mycode/FTNN/Include/NNDataCenter/Quote/Kline/DataType/NNData_Quote_KlineItem.h#L11) · [分时点](../../../../mycode/FTNN/Include/NNDataCenter/Quote/Kline/DataType/NNData_Quote_TimeShareItem.h#L11) · [插件字段](../../../../mycode/FTNN/PluginServer/PluginServer/Protocol/ProtoKLData.cpp#L333) | 明确周期量与日内累计量。成交额带币种，换手率在内部按比例存储，例如 0.01234 在百分比视图显示 1.234%。字段缺失可单独表达，真实零成交保留。 |
| 盘口与逐笔 | 买卖档含价格、委托量、量变及委托笔数，经纪队列另行组织。逐笔有独立去重键。成交时间精度为秒，历史和最新可按逐笔键翻取。[盘口字段](../../../../mycode/FTNN/Include/NNDataCenter/Quote/INNData_Qot_SecQot_Struct.h#L354) · [逐笔字段](../../../../mycode/FTNN/Include/NNDataCenter/Quote/INNData_Qot_SecQot_Struct.h#L405) · [逐笔翻取](../../../../mycode/FTNN/CtrlCenter/QotSub/QotSubDataMgr.cpp#L145) | 盘口以买卖侧、深度与版本描述。逐笔按源内成交标识去重，同秒多笔须保留。盘口数量变化、成交量、价格涨跌色和成交方向分别建模。 |

## 复权、技术指标与指数编制

| 问题 | 可以复核的知识 | 设计影响 |
| --- | --- | --- |
| 切换复权会改什么？ | KL_V2 在请求键中指定周期、复权等属性。另一路旧数据中心按除权事件的生效边界选取仿射因子，跨事件的长周期 K 线可由分片复权后合成。以原价 12、乘数 0.5、加数 0.125 为例，结果为 6.125。[请求标识](../../../../mycode/FTNN/Include/NNDataCenter/Quote/Kline/Ndt_Quote_KlineDataIdentifier.h#L45) · [生效边界](../../../../mycode/FTNN/QTDataCenter/Data_StockExRights.cpp#L134) · [分片处理](../../../../mycode/FTNN/QTDataCenter/Data_StockExRights.cpp#L253) | 记录原始或上游已复权、方向、锚点和因子版本。自行复权时保留原始价，按事件切片后聚合周月线。对同一序列重复应用因子会算错。 |
| 分时均价是什么？ | KL_V2 分时点可直接提供均价。旧数据中心对普通证券按累计有效额与量取商，对指数或板块走按价格序列计算的分支，占位点会影响后者的分母。旧路径中历史更正还可能先算均价、后改补点价格。[上游均价](../../../../mycode/FTNN/QTInclude/Define_Struct_Figure.h#L196) · [均价累计](../../../../mycode/FTNN/QTDataCenter/Data_Timeshare.cpp#L390) · [更正顺序](../../../../mycode/FTNN/QTDataCenter/Data_Timeshare.cpp#L519) | 上游均价、成交量加权均价、指数点位的算术均值须注明各自定义。对修订历史先恢复输入，再算受影响的后缀。按时段选择是否纳入盘前盘后。 |
| 分时量比如何对齐？ | 分子是当日至该交易分钟的累计量，分母由服务端提供，表示前五日对应时点累计量的均值。历史不足和半日市如何选样在此处未见服务端定义。[均量字段](../../../../mycode/FTNN/QTCSCmd/QueryMinuteAvgVol.cpp#L112)旧界面对上下限和零分母另作处理。旧请求、推送路径对本分钟成交量的累加并不一致。[量比计算](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/FTMinuteVolRatio.cpp#L649) · [请求累计](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/KL_V2/KL_UI_DataReq_Callbacks.cpp#L356) · [推送累计](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/KL_V2/KL_UI_Delegate.cpp#L1177) | 保留未截断的数值。历史不足或分母为零返回缺值原因。午休、半日市按交易分钟匹配。新端的显示裁剪与统计定义分别配置。 |
| MA、MACD 等怎样取得可比结果？ | 可见源码有指标枚举、输入适配、任务调度及逐线有效位。量可按每手数转换。计算器工程链接静态库，当前 FTNN 目录未定位到默认公式包。因此不能凭指标名确定旧版预热、平滑种子或每点值。[指标枚举](../../../../mycode/FTNN/FTScriptIndex/ScriptIndexDefine.h#L10) · [量的换算](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/IndexCalc/IndexCalDataCache.cpp#L253) · [计算接口](../../../../mycode/FTNN/Include/F3CChart/interface.h#L247) · [工程依赖](../../../../mycode/FTNN/FTScriptIndex/FTScriptIndex.vcxproj#L82) | 每个新指标公布输入单位、缺口策略、预热、参数和公式版本，输出按时间对齐的多条数值与有效位。对递推指标，历史更正可能影响直至最新点。 |
| 能从成份股算出官方点位吗？ | 本次定位到官方指数的订阅、展示和成员查询，未定位到恒指或上证等官方指数的本地编制实现。[行情来源与所缺资料](../../../../mycode/FTNN/docs/stock-client/00-market-data.md) | 官方点位由供应商交付。独立库可实现明确标记的自定义篮子指数。若要求核对某官方指数，需另有对应版本方法、历史成员、权数、调整事件和权威点位。 |

## 接入、缓存、落盘与导出

1. **图表请求有上下文。** 主 K 图正常分段走 KL_V2，旧命令和插件出口另有调用路径。取最新、前翻、按日期定位与实时推送有不同的完成条件。窗口操作标识、业务请求关联和行情序列键各有用途。“已发出”、缓存命中、成功空集、失败和还有更早历史需要分别向调用者报告。[主图分流](../../../../mycode/FTNN/QTUIAssem/RTKLDataBase.cpp#L650) · [业务查询接口](../../../../mycode/FTNN/Include/NNBusinessCenter/Quote/Kline/INNBusiness_Quote_Kline.h#L127) · [增量返回](../../../../mycode/FTNN/CtrlCenter/CtrlCenter/KL_V2/CC_KL_Mgr.cpp#L172)
2. **跨线程后，接收方需要拥有数据。** 旧业务回调切回主线程，按行情用户找到监听者，响应对象随后释放。UI 缓存区分结构变化和数值修订。旧 K 线局部更新曾把全量点集提交到单点范围，写失败仍登记了新版本。新库必须先提交数据，随后发布版本和变更范围。[线程与回调](../../../../mycode/FTNN/CtrlCenter/CtrlCenter/KL_V2/CC_Event_Mgr.cpp#L91) · [局部更新](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/KL_V2/KL_UI_DataReq_Callbacks.cpp#L246) · [长度校验](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/KL_V2/UI_Data_Cache.h#L292)
3. **磁盘上有几类用途不同的数据。** 证券主档及搜索使用 SQLite。旧实时 K 线按证券和周期保存本地文件，读取时验证版本、身份、数据体与记录状态，写入只选取满足边界的历史分段。复权事件另行保存。这些证据支持为主档、行情历史、派生缓存分别设计保留与恢复策略。旧 K 线写盘前已清除待保存标记，新库要验证磁盘失败后的重试。[主档存储](../../../../mycode/FTNN/DataCenter/DataCenter/Data_NewStockList.cpp#L103) · [读取 K 线](../../../../mycode/FTNN/QTDataCenter/Data_KLineReal.cpp#L1876) · [选择保存范围](../../../../mycode/FTNN/QTDataCenter/Data_KLineReal.cpp#L2054) · [写入次序](../../../../mycode/FTNN/QTDataCenter/Data_KLineReal.cpp#L2166) · [复权事件](../../../../mycode/FTNN/QTDataCenter/Data_StockExRights.cpp#L459)
4. **导出取决于数据来源。** 旧板块表导出当前可见行的展示文字。图表可提供当前视口。插件可给 K 线字段。公式导出保存定义。完整历史连同指标的机器导出需要读同一版本的序列，按时间关联，保留缺值、时区、复权和单位。保存结果应区分成功、取消和写入失败。[可见行 CSV](../../../../mycode/FTNN/FTUILib/GridView/GridViewHelper/GridViewHelper.cpp#L39) · [序列字段](../../../../mycode/FTNN/PluginServer/PluginServer/Protocol/ProtoKLData.cpp#L333) · [公式定义](../../../../mycode/FTNN/QTDataCenter/PBFile/ftindexinfo.proto#L50)

## 绘图、交互与 Duilib 对照

| 能力 | 从源码提取的约束 | 在当前 Duilib 上怎么用 |
| --- | --- | --- |
| 主副图联动 | FTNN 给各面板分配图层，指标可依时间和线号读取数值。主图与副图共享时间锚点，每个面板有独立值域。[图层建立](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/FGKLFrameBase.cpp#L1066) · [指标取值](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/IndexCalc/IndexDrawer.cpp#L314) | 现有 StockChart 已画 K 线、分时、量、简单均线、十字线与底部范围导航。公共接口当前提供内置均线样式。接入外部多线数值、独立指标副图和跨控件游标同步，需要补充视图接口。[现有公开接口](../../ui_components/chart/stock_chart.h#L36) |
| 密集视口 | 旧指标绘制路径有采样步长归零和缓存重复生成的风险，影响量级需要实测。[FTNN 指标绘制](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/IndexCalc/IndexDrawer.cpp#L167) | 当前控件已有按物理像素分桶的 OHLC、量合计、分时首尾与极值，以及独立概览缓存。命中、指标计算、导出要回查原始序列。[分桶与更新](../../ui_components/chart/stock_chart_data.cpp#L414) · [绘制说明及现有压测](../../examples/stock_chart/README.md) |
| 尾部更新与历史前插 | 尾点变动、历史结构变化、主题或尺度变化所需刷新范围不同。当前控件批量 SetBars 会重置视口，单点插入则有视口补偿。[批量与增量入口](../../ui_components/chart/stock_chart.cpp#L114) | 首次载入交付快照，同一分钟更正交付覆盖。批量前插恢复时间锚点，按是否跟随最新决定滚动。纵轴不变时尊重既有脏区，越界时全图重映射。十字线使用叠加层。[脏区判定](../../ui_components/chart/stock_chart_scene.cpp#L507) · [叠加层](../../ui_components/chart/stock_chart_scene.cpp#L571) |
| 控件接入与自选列表 | 当前分支在扩展工厂注册 StockChart、DataGrid。FTNN 行情表从可见证券名单更新订阅，并延迟合并刷新。Duilib 虚拟表读取可见单元格，默认排序按字符串比较，数值列要提供自己的顺序。现有示例记录 CPU、Direct2D 共享位图和 GPU 的实际绘制目标。[扩展工厂](../../ui_components/advanced_controls.cpp#L13) · [FTNN 可见订阅](../../../../mycode/FTNN/QTUIAssem/HQPlateItemsGridView.cpp#L963) · [FTNN 推送合并](../../../../mycode/FTNN/QTUIAssem/HQPlateItemsGridView.cpp#L375) · [Duilib 虚拟行](../../ui_components/data_grid/data_grid.h#L95) · [默认排序](../../ui_components/data_grid/data_grid.cpp#L1080) · [原基准记录](../../examples/stock_chart/benchmark_results.csv) | 列表按证券键保存选中项，按原始数值排序，由视图格式化可见行。UI 线程批量接收快照和变更。性能对照记录实际后端、分位数和内存，分开测量绘制耗时与行情入库延迟。 |

## 可以继续接入的数据集

FTNN 还有按大小单分类的资金流和按时间区间查询的财务事件。资金流查询要带来源的分类与统计口径，财务事件按证券、生效或公告时间挂到图上。权证、期权、港股竞价与盘前盘后特有字段同样可按品种扩展，维持基础报价与 K 线的公共模型。[资金流分布及分钟流](../../../../mycode/FTNN/Include/NNProtoCenter/Quote/INNBiz_Qot_Capital.h#L12) · [财务事件](../../../../mycode/FTNN/DataCenter/DataCenter/Data_FinancialPoint.cpp#L81) · [品种扩展报价](../../../../mycode/FTNN/Include/NNDataCenter/Quote/INNData_Qot_SecQot_Struct.h#L117)

## 可重复的核对材料

- FTNN 的[七步回放](../../../../mycode/FTNN/docs/stock-client/examples/kline-replay.json)是有期望输出的合成样例。覆盖同一根 K 线更正、重复消息、前插重叠历史、切证券后旧请求返回。可用作黑盒验收输入。
- 回归集还应覆盖推送和回放得到不同累计量、指标有效区间越过内部缺口。分页回调遗漏“仍有更早页”的标记，使依赖这个标记的视图可能提前结束翻页。[有效区间扫描](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/IndexCalc/IndexCalDataCache.cpp#L431) · [分页回调](../../../../mycode/FTNN/QTUIAssem/FTFigure/FTFigure_HQ/UI/KL_V2/KL_UI_DataReq_Callbacks.cpp#L263) · [原夹具和推导范围](../../../../mycode/FTNN/docs/stock-client/04-rebuild.md)
- 本机两个仓库的位置分别为 `D:\code\mycode\FTNN` 和 `D:\code\gitcode\NIM_Duilib_Framework`。本文链接按这个相对布局定位，迁移这份笔记时可在各仓库按文件名和函数重新定位。回放样例、旧版性能记录及上面引用的夹具均有各自的输入和版本边界。
