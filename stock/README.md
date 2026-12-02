# Stock SDK

Stock SDK 是可单独构建、安装的 C++17 股票行情库。它提供带十进制刻度的行情模型、指标和复权计算、内存及 SQLite 存储、JSONL 回放、Windows WebSocket 行情适配器，以及基于本分支 Duilib 的桌面控件。样例使用合成股票和指数，可离线完成从历史更正到指标、图表和导出的整条链路。

## 构建和运行

在仓库根目录使用 x64 Visual Studio C++ 开发环境、Windows SDK 和 CMake 3.20 或以上版本。下例同时构建 SDK 和桌面示例，并把可交付文件安装到同一目录。

```powershell
cmake -S stock -B tmp/stock-release -A x64 -DSTOCK_BUILD_UI=ON -DSTOCK_BUILD_BENCHMARKS=ON
cmake --build tmp/stock-release --config Release --parallel
ctest --test-dir tmp/stock-release -C Release --output-on-failure
cmake --install tmp/stock-release --config Release --prefix tmp/stock-install
.\tmp\stock-install\bin\stock_desktop.exe
```

桌面示例提供两只合成证券，各有 80 根日线和 92 条分时。选中自选表的一行即可切换证券。右侧的“技术指标”可更换主图叠加和副图指标，输入周期后点“应用参数”或按回车。十字线、指标读数和当前视窗 CSV 取同一行情版本。下面的命令打开随库文件，并载入对应的证券主档和交易日历。加上 `--step` 可逐条推进事件，用 `--db <文件>` 保存到 SQLite。

```powershell
.\tmp\stock-install\bin\stock_desktop.exe --replay stock/fixtures/replay.jsonl --instrument stock/fixtures/instrument.json --calendar stock/fixtures/calendar.json
```

库、桌面宿主及 Duilib 依赖需使用相同架构、工具集和 CRT。本机验证使用 VS 2026 v145、x64 Release、静态 CRT。宿主通过 Win32 消息把后台快照投递到 UI 线程。Windows 无界面构建使用系统 winsqlite3，其他平台的存储目标使用系统 SQLite3。WebSocket 和 Duilib 适配器针对 Windows，回放源独立于网络。

仅使用技术指标时，可单独构建 `cmake -S stock -B tmp/stock-calc -DSTOCK_MODULES=calc`。工程支持 `add_subdirectory(stock)`。从安装包接入时，在消费工程中声明所需组件。

```cmake
find_package(Stock 1 CONFIG REQUIRED COMPONENTS calc)
target_link_libraries(my_analysis PRIVATE Stock::calc)
```

Windows 消费程序使用匹配的静态 CRT。配置时通过 `CMAKE_PREFIX_PATH` 指向安装前缀。使用 `Stock::ui_duilib` 的外部宿主还需设置 `STOCK_DUILIB_ROOT`，指向含本次图表扩展及同配置静态库的 Duilib checkout。[只链接计算库的完整示例](examples/calc_consumer)

## 用一份文件验证更正、重启和导出

以下命令均可在仓库根目录执行。每次调用工具都会重新打开数据库。

```powershell
$cli = '.\tmp\stock-install\bin\stock_cli.exe'
$db = '.\tmp\stock-demo.sqlite'
$fixtures = '.\stock\fixtures'
& $cli instrument $db "$fixtures/instrument.json"
& $cli calendar $db "$fixtures/calendar.json"
& $cli replay $db "$fixtures/replay.jsonl"
& $cli export $db "$fixtures/daily-key.json" 0 2000000000000000 '.\tmp\stock-daily.csv' SMA:2
& $cli factors $db "$fixtures/factors.json"
& $cli derive $db "$fixtures/daily-key.json" 0 2000000000000000 '.\tmp\stock-adjusted.jsonl' forward day demo-factors latest 4 SMA:2
```

日线最终有四根，收盘为 9、10、12、12，SMA(2) 为缺值、9.5、11、12。再次导入同一文件结果保持一致。样例前复权结果为 4.5、5、12、12。指定时间范围导出时，均线使用范围之前的预热历史。JSONL 即使没有结果行也保留来源、覆盖和版本信息。另可使用 `inspect DB KEY.json` 查询快照，或用 `record DB OUTPUT.jsonl` 导出接收顺序的已提交行情日志。证券主档、因子和日历独立于该日志。

## 按需链接

| CMake 目标 | 稳定入口 | 典型调用 |
| --- | --- | --- |
| `Stock::core` | `stock/core.hpp` | `Decimal::parse` 保留原始数值精度，`Catalog` 解析生效区间内的证券别名，`Calendar` 根据 UTC 时间找交易时段。 |
| `Stock::calc` | `stock/calc.hpp` | `evaluate` 计算 SMA、EMA、MACD、VOL、RSI、KDJ 和 BOLL。另有量比、均价、周期聚合、复权和 `BasketIndex` 自编指数。[公式、单位与边界](docs/calculations.md) |
| `Stock::store` | `stock/store.hpp` | `Store::memory` 或 `Store::sqlite` 建仓。`commit` 批量入账，`range` 或 `snapshot` 读指定提交版本。可保存主档、日历、别名、自选列表和公司行动。 |
| `Stock::feed` | `stock/feed.hpp` | `ReplayFeed` 按录入顺序分发。`WebSocketFeed` 支持历史与实时订阅、恢复和缺口报告。接其他供应商时实现 `Feed` 接口。[协议与线程](docs/transport.md) |
| `Stock::runtime` | `stock/runtime.hpp`、`stock/market.hpp` | `Runtime::watch` 共享订阅、合并显示通知，`frame` 返回行情与同版指标，`frames` 固定多证券时点。`derive_market_frame` 从已存原始数据、日历与因子生成派生帧。[派生行情](docs/market.md) |
| `Stock::ui_duilib` | `stock/ui_duilib.hpp` | `CreateControl` 接入宿主工厂，`MarketChart`、`QuoteGrid`、`DepthGrid`、`TradesGrid` 分别显示主副图、自选、盘口和逐笔。`ChartInbox` 按证券键、代次及版本交付最新帧。[控件接入与交互](docs/duilib.md) · [桌面宿主](examples/desktop.cpp) |

## 数据约定

- 行情源、证券、数据类别、周期、时段、复权口径和锚点共同标识序列。时间为 UTC 微秒，时间范围左闭右开。交易日另存为 YYYYMMDD。日线随交易日更正，逐笔按源内成交键去重。
- 报价补丁的字段缺席表示保留旧值，显式空值表示撤回，数值零照常保存。整根 K 线按业务键覆盖。盘口缺序后需要新基线，无法补回的逐笔区间以缺口交付。
- 数据、接收日志、覆盖和恢复水位同事务提交，SQLite 使用 WAL 和 FULL 同步。仓库支持按提交版回读和显式剪裁历史。对已剪裁版本的读取会报告版本不可用。
- 供应商指数作为证券订阅。自编篮子指数单独输入成份份额、价格和调样信息。日历、公司行动和生产行情由使用方的数据源提供。随附日历与因子仅覆盖合成样例。

## 验收入口

Windows x64 Release 共 11 项测试通过，覆盖接入、计算、仓储、回放、端到端 CLI、指标配置和桌面交互。网络测试使用 Python 3 标准库启动回环 WebSocket 服务。按每批 250 笔写入 10,000 笔合成逐笔，本机一次测得内存仓库约 7.1 万笔/秒、SQLite WAL + FULL 约 2.3 万笔/秒，对应事务耗时 P95 为 3.95 ms 和 19.99 ms。图表测量另载以下文档。[测试目录](tests) · [推送至绘制及外部指标实测](docs/duilib.md) · [同机百万根图表基准](docs/render-benchmark.md)

```powershell
.\tmp\stock-release\Release\stock_store_benchmark.exe 10000 250
.\tmp\stock-install\bin\stock_desktop.exe --benchmark
```

协议 JSON 的私有编解码依赖为 nlohmann/json 3.11.3，许可证随包安装。新 SDK 的市场模型、事件格式和计算规则均可脱离 FTNN 工程使用。[依赖许可](third_party/nlohmann/LICENSE.MIT)
