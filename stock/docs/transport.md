# 行情源与格式 v1

调用方用 `history` 获取一个范围及游标页，用 `subscribe` 取得可移动的订阅句柄。若多个视图使用同一 `Runtime` 观察同一序列，runtime 共享上游订阅。最后一个句柄释放时退订。历史请求区分成功、空集、不支持、无权限、超时、断线和缺口。重复游标会结束本次请求并登记缺口。

## 录制与回放

一个 JSONL 行是一条规范化事件。字段 `v` 当前为 1，`key` 包含 source、instrument、dataset、period、session、adjustment、anchor。事件类型包括 snapshot、history、upsert、quote_patch、trades、book_snapshot、book_delta、gap。每种数据类别有对应的负载。时间、源序号、修订号、价格和量额以字符串编码，保存 64 位整数和十进制小数的完整精度。可选的 `id` 标识源事件，同 ID 的重试应保持负载一致。[实际可导入样例](../fixtures/replay.jsonl)

回放按文件行顺序投递。时间字段可乱序，同日更正和同秒多笔成交都能表达。历史页的 `next_cursor` 表示请求窗口中还有记录，历史起点需要数据源提供依据。`coverage` 的 data、empty、gap 是半开区间，history_start 是来源的历史边界。区间未被覆盖时，调用方可继续请求。

## WebSocket 适配器

适配器通过 WinHTTP 连接 `ws://` 或 `wss://`，文本消息均为 v1 JSON。宿主有一个 I/O 所有者线程，负责创建连接、调用 history、subscribe、pump 和 reconnect。`pump()` 读取一条推送并在该线程调用事件接收器，正常关闭时返回 false。归档可将事件交给 `Runtime::ingest`。界面通过 `Runtime::watch` 的计算线程回调转投 UI。窗口销毁前先释放观察句柄。

| 请求 | 对端交付 |
| --- | --- |
| capabilities | 带同一请求 id 的能力响应，包含数据类别、市场、周期、时段、复权、分页上限及消息序号、修订、实时能力。 |
| history | key、begin、end、limit、cursor 对应一页 events。status 表示终态，next_cursor 代表后续页，at_start 表示来源能确认历史边界。 |
| subscribe / unsubscribe | 切换持续推送的序列。推送为含 v、op=event、event 的消息。重连时订阅可带 after_sequence。 |
| recover | 按序列及可用水位补取快照或缺失事件。带序号的逐笔必须连续，盘口增量需要能衔接的快照。恢复失败会产生 gap。 |

history 与 recover 使用独立请求连接，推送连接在订阅生命周期内保留。recover 支持分页。只有最后一页到达且跨页序号连续，接收器才得到补回的事件；重复游标、断连或断号会报告缺口。I/O 线程按应用生命周期处理断连，重新建立传输可调用 `reconnect()`，随后继续 `pump()`。显示通知可以合并，事件提交仍按到达顺序。真实行情适配器可按自己的认证、限流、字段和恢复能力实现 `Feed`。

本地验证服务只绑定回环地址。手动启动命令如下，自动验收会选择空闲端口。[验证端](../tests/server.py) · [客户端会话样例](../tests/network_test.cpp)

```powershell
py -3 stock/tests/server.py --port 8765
```
