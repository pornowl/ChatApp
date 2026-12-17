# MyChat 桌面聊天测试

## 快速开始

从仓库根目录运行。沿用已配置的 Qt 6 和 MinGW 环境，确保 Qt、编译器运行库、OpenSSL 和 Python 在 PATH 中。开发证书生成依赖 `tools/requirements.txt`。

```powershell
cmake -S . -B build/debug -DBUILD_TESTING=ON
cmake --build build/debug --target ChatClient ChatScenarioTest -j 5
ctest --test-dir build/debug -R '^ChatScenarioTest$' --output-on-failure
python tools/chat_sandbox.py --clients 3
```

最后一条命令用于人工验收。脚本会启动三个真实客户端，窗口可能重叠。分别注册 A、B、C 三个测试账号。测试服务通过 `ChatScenarioHost` 运行项目的 ChatServer，只监听 127.0.0.1 随机端口。每次运行创建一个 `build/debug/sandbox-*` 目录，存放本次的证书、数据库、客户端副本和独立配置。每个客户端的聊天记录和下载目录彼此独立。主题偏好沿用桌面应用的设置。关闭全部客户端后服务自动退出，保留该目录供排查。请勿分享其中的私钥、日志或数据库。

自动化每组使用不同账号。登录和注册经过 LoginWindow，第一组还操作 MainWindow 的输入框和发送按钮。其他动作通过真实客户端的网络、业务组件完成。服务端是独立进程。自动化的临时数据库和证书在正常结束后清理。

## 已执行的自动化场景

| 用例 | 主要断言 |
|---|---|
| desktopConversation | 注册登录、申请并同意好友、中文与表情发送、已读回执、回复、相同请求重发后服务端消息 ID 不变且没有多出气泡 |
| offlineAndGroup | 离线 33 条跨越 32 条分页，逐条核对顺序，群主邀请两人，三方收到相同的群号、发送者和正文 |
| permissionAndReconnect | 非好友拒发并返回对应错误，成为好友后主动中断连接，恢复登录并继续发消息 |
| fileRoundTrip | A 上传 1 MiB + 20 字节文件并发送附件，B 下载到磁盘，跨分片边界逐字节核对 |
| directLatency | 两个已登录好友串行收发，按请求 ID 与正文逐条核对，统计单向延迟 |

## 消息可靠性专项测试

使用独立目标 `MessageReliabilityTest`，只运行本组用例。命令从项目根目录执行，环境要求与快速开始相同。

```powershell
cmake --build build/debug --target MessageReliabilityTest -j 5
ctest --test-dir build/debug -R '^MessageReliabilityTest$' --output-on-failure
# 连续三轮，首次失败时停止
ctest --test-dir build/debug -R '^MessageReliabilityTest$' --repeat until-fail:3 --output-on-failure
# Windows 原生窗口运行，并保存 Qt Test 的逐项结果
./build/debug/Client/MessageReliabilityTest.exe -platform windows -o build/reliability-win.txt,txt
```

2026-12-17 在 Windows 11、Qt 6.12、MinGW Debug 上，离屏和原生窗口分别通过以下 9 组场景。Qt Test 另计初始化和清理，所以汇总显示 11 项通过。单轮约 20 秒。

| 用例 | 故障或负载 | 判定依据 |
|---|---|---|
| lostEchoAndEarlyReceipt | 丢弃第一次私聊回显，接收方立即阅读 | 重试复用请求 ID，双方与服务端各一条，状态到达已读，回执队列清空 |
| retryBudgetAndLateEcho | 暂扣所有回显，等自动重试结束再交给消息服务 | 共发送 3 次，失败标记仅一次，迟到回显能修正为已送达，接收方只记 1 条未读 |
| crashAfterCommit | 消息已提交但双方确认缺失，强制终止服务端，再离线发送一条 | 重建客户端与服务端后复用原请求 ID，已收到的消息不再次触发新消息事件，两端最终各 2 条 |
| desktopSendDuringOutage | 服务端进程退出，在聊天窗口点击发送 3 次，再用同一数据库和端口重启 | 自动恢复登录，接收方顺序正确，发送方只显示 3 个气泡，服务端 3 条均已送达 |
| receiverStorageUnavailable | 关闭接收方本地库，恢复后中断连接并自动重连 | 存储不可用时报告错误且不发已送达，重连补发后入库和未读数均为 1 |
| offlineGroupWithAckGap | 群离线消息 65 条，跨 3 页，丢弃首条确认 | 后 64 条的确认保留，重登补齐首条后游标推进到最后一条，未读数不增加，群聊已读不生成私聊回执 |
| bidirectionalBurst | 两个账号同时各发 100 条带序号的相同正文 | 每个客户端 200 个唯一服务端消息 ID，各方向顺序正确，收到 100 条未读，服务端全部送达 |
| temporaryDatabaseFailure | 用临时 SQLite 触发器拒绝一次写入，恢复后再用原 ID 发送不同内容 | 写失败时没有转发，自动重试后仅保存一次，冲突请求被明确拒绝且不可重试 |
| readProgressAfterRestart | 35 条待同步已读跨页，发送方离线，接收方丢失已读确认后重登 | 接收方未读数保持为 0，双方重新同步后待发已读和待确认回执清空，发送方 35 条均已读 |

专项测试使用临时证书和独立 SQLite 数据库。服务端是独立进程，两次强制退出只针对测试子进程。客户端重启场景销毁并重建连接、消息服务和本地数据库对象，未强制结束桌面进程。回显和确认丢失在客户端消息分发边界模拟，部分重试间隔缩短以加快测试。网络层可能重复投递，通过消息 ID 和请求 ID 验证最终持久化与显示结果。跨机器弱网、操作系统断电和长时间负载仍需另测。

## 人工验收和后续自动化清单

以下保留完整的人工操作流程，部分场景已由上面的自动化用例覆盖。每项记录版本、账号、操作、期望、实际结果、日志时间与复现频率。优先处理崩溃、数据丢失、重复消息和跨账号混淆。

| 优先级 | 操作 | 通过标准 |
|---|---|---|
| P0 | A 注册后重复注册，输入错误密码，再正确登录 | 错误明确，能继续操作，成功只进入一个主窗口 |
| P0 | A 申请添加 B，B 拒绝后再次申请并同意，双方分别发消息 | 申请状态同步，双方好友列表一致，发送方向正确 |
| P0 | A 同时与 B、C 聊天，快速切换会话，B、C 交替发相同正文 | 气泡归属正确，未读数仅在对应会话清除 |
| P0 | B 不打开会话时接收消息，关闭 B 后在同一测试目录重开，阅读后再次重开 | 未读数和已读进度保持，历史无重复 |
| P0 | A 建群并邀请 B、C，B 离线期间发群消息，再登录 | 在线消息与补发顺序正确，每条仅显示一次 |
| P0 | A、B 在线传 49 MiB 文件，同时双向发送带序号的 20 条文本 | 窗口可操作，文本在传输中到达，文件 SHA-256 相符 |
| P0 | 分别在上传和下载中途关闭客户端，重开后选同一文件或相同目标 | 从完整分片继续，校验成功才发布文件，旧内容未被错误覆盖 |
| P0 | 发送时中断测试服务，再用同一数据库和端口恢复服务 | UI 提示连接状态，恢复后消息可追踪，最终只出现一次 |
| P0 | 同一客户端先登录 A，再退出并登录 B | 账号资料、聊天历史、文件与未读数不串号 |
| P1 | 好友备注、免打扰、拉黑、解除、删除，分别重开核对 | 列表、提醒、收发权限与实际设置一致 |
| P1 | 普通成员邀请、群主审批、修改群昵称、移除成员、退出和解散 | 成员列表同步，退出或被移除后不再收到新群消息 |
| P1 | 空白、换行、表情、中文路径、同名不同内容附件、损坏图片 | 不崩溃，空白被拦截，文本与文件对应正确，错误可恢复 |
| P1 | 文件大小取 0、400 KiB 前后各 1 字节、50 MiB 及超限 1 字节 | 合法文件完整，空文件及超限按规则提示，不残留假成功消息 |
| P1 | 修改头像、昵称、签名，重开好友资料、搜索和会话 | 各入口展示一致，头像无硬边，长名称不遮挡按钮 |
| P1 | 浅色和深色下按 100%、125%、150%、200% 缩放，跨屏拖动并打开弹窗 | 可点击、可滚动、圆角透明，关键按钮可见 |
| P2 | 只在可丢弃测试目录模拟写入失败，恢复可写后重试 | UI 明确显示失败，重试后数据一致 |
| P2 | 持续收发 30 分钟，反复切换、开关详情页和预览 | 无崩溃、持续内存增长或残留连接，退出后进程结束 |

重开单个客户端时保留至少另一个窗口，使测试服务继续运行。在启动脚本输出的测试目录中，按下例复用第 2 个客户端的数据。只在该客户端已关闭后执行。手动启动脚本每次分配新端口，同端口服务重启由专项用例 desktopSendDuringOutage 验证。

```powershell
$env:MYCHAT_DATA_DIR = (Resolve-Path ./client-2).Path
$env:MYCHAT_TLS_CA = (Resolve-Path ./certs/server.crt).Path
./ChatClient.exe
```

## 延迟基线

```powershell
./build/debug/Client/ChatScenarioTest.exe directLatency -platform windows -o build/latency.txt,txt
```

Windows 11、Qt 6.12、MinGW Debug、本机回环 TLS、SQLite，两个客户端对象在同一个测试进程内，服务端独立。预热 10 条，测量 100 条，每条是序号加 64 个 ASCII 字符，同时只有一条在途。从发送前计时到接收端 messageReceived 信号进入测试回调，包含服务端持久化和网络传输，不含界面绘制、接收端落库和已读回执。按升序取第 50、95、99 个样本。

2026-12-17 原生窗口一次实测为 P50 0.439 ms、P95 0.661 ms、P99 1.157 ms。仅作为本机回归参照。正式性能对比建议固定硬件和构建配置，Release 下每种负载至少运行 5 轮，记录 CPU、内存、样本数、失败数和各分位数。另测 2 人私聊、3 人群聊、文件并发三种负载，按唯一消息 ID 统计丢失与重复。该基线不能推算最大并发数或公网延迟。

场景设计可参考 [Matrix Complement](https://github.com/matrix-org/complement) 的协议一致性测试和 [Mattermost load-test-ng](https://github.com/mattermost/mattermost-load-test-ng) 的负载模拟。两套工具都需要适配各自的服务接口，MyChat 使用自定义 TLS 帧协议。
