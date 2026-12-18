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

## 文件传输可靠性专项测试

使用 `FileReliabilityTest`，启动两个真实登录会话、独立的聊天与文件 TLS 连接、文件工作线程和隔离服务端进程。测试文件、证书、数据库都位于专用临时目录。仅在上传中断用例中强制结束本轮启动的服务端。

```powershell
cmake --build build/debug --target FileReliabilityTest -j 5
ctest --test-dir build/debug -R '^FileReliabilityTest$' --output-on-failure
ctest --test-dir build/debug -R '^FileReliabilityTest$' --repeat until-fail:3 --output-on-failure
./build/debug/Client/FileReliabilityTest.exe -platform windows -o build/ftwin.txt,txt
```

| 用例 | 验证内容 |
|---|---|
| sizes（6 组数据） | 空文件和 50 MiB + 1 字节在本地拒绝。1 字节、400 KiB 减 1 字节、整片、整片加 1 字节检查分片数量、中文文件名、收发序号和文件摘要 |
| legacyFileAfterMigration | 用缺少 sha256 列的旧表启动服务端，验证原有附件能下载 |
| interruptBothDirections | 第一片实际落盘后分别断开上传、下载的文件连接，聊天会话保持在线，两个方向从序号 1 恢复 |
| changedSource | 断开后把源文件换成等长的不同内容，自动续传停止，手动重新发送从序号 0 开始 |
| corruptedChunks | 在客户端业务和网络层之间分别修改上传、下载数据中的一位，校验失败时不发布文件，重新发起后成功 |
| damagedServerCopy | 上传完成后改写服务端同大小文件，服务端拒绝下发首片，修复内容后可以重新下载 |
| serverCommitFailure | 服务端最终文件路径被目录占用，上传返回失败，重新发送沿用完整分片 |
| restartDuringUpload | 第一片落盘后终止服务端进程，在原端口重启，重新登录并从第二片续传 |
| downloadQueueAndWriteFailure | 目标父目录被文件占用时释放名额，5 个同名不同内容的附件各请求两次，最终只下载 5 次并逐个核对 SHA-256 |
| existingDestination | 已有文件先核对内容，保留冲突文件，验证成功后命中摘要缓存，缓存文件被改写后拒绝误报成功 |
| destinationAppearsDuringDownload | 下载中途目标文件被占用，保留原文件，移走后可重新下载 |
| interruptedTwice | 第二次断开不再自动续传，手动重新下载后摘要一致 |
| maximumFileAndChatLatency | 50 MiB 文件的 128 个分片按序收发，核对大小和 SHA-256，同时测量聊天消息延迟 |

2026-12-17，Windows 11、Qt 6.12、MinGW Debug，原生窗口一次实测 18 个业务用例通过。计入初始化和清理后 Qt Test 显示 20 项，通过用时 20.31 秒。

| 本机 TLS 场景 | 消息数 | P50（毫秒） | P95（毫秒） | 最大值（毫秒） |
|---|---:|---:|---:|---:|
| 空闲 | 50 | 0.475 | 0.763 | 1.184 |
| 上传 50 MiB | 50 | 1.446 | 5.382 | 6.567 |
| 下载 50 MiB | 50 | 0.909 | 4.198 | 5.415 |

每轮 A 给 B 串行发送 50 条带序号文本，计时从调用发送前到接收端 messageReceived 回调。文件传输轮从第一片发出或收到后开始，全部样本须在传输完成回调前到达。两个客户端对象共享测试进程，服务端单独运行。此数据不含气泡绘制和公网延迟，不设置依赖机器速度的毫秒阈值。写入失败通过路径冲突模拟，未填满真实磁盘。分片损坏在应用层模拟，未模拟公网弱网或操作系统掉电。

## 好友与群聊、异常恢复和稳定性

以下命令只构建和运行这五个新目标及其构建依赖。用例数不含 Qt Test 的初始化与清理。

```powershell
cmake --build build/debug --target SocialConsistencyTest DesktopRecoveryTest DatabaseRecoveryTest ConcurrentChatTest DesktopStabilityTest -j 5
ctest --test-dir build/debug -R '^(SocialConsistencyTest|DesktopRecoveryTest|DatabaseRecoveryTest|ConcurrentChatTest|DesktopStabilityTest)$' --output-on-failure
```

| 目标 | 场景数 | 核对内容 |
|---|---:|---|
| SocialConsistencyTest | 11 | 离线申请、拒绝重申、互相申请、单向备注与免打扰、拉黑解除、删除恢复、资料与在线状态、成员邀请和群主离线审批、转让时移交申请、群昵称与本地备注、退群、移除后重新加入、详情页关闭、离线解散与历史保留 |
| DesktopRecoveryTest | 3 | 重复注册与登录失败后恢复，发送时注入写入失败并检查提示、草稿和重试，两个联系人发相同内容后重开主窗口并切换会话 |
| DatabaseRecoveryTest | 7 | 切换账号、会话摘要和已读事务回滚、旧版已读进度迁移、损坏文件保留和手动恢复快照、服务端锁竞争、旧库仍有 WAL 时停止重建、已有备份保护 |
| ConcurrentChatTest | 2 | 12 个在线客户端环形私聊、12 人群聊，检查唯一 ID、正文、收件人、每个发送者的顺序、服务端记录和送达进度 |
| DesktopStabilityTest | 1 | 一个主窗口在两个好友间交替收发，打开和关闭资料、图片预览，校验气泡上限、历史内容和待发队列 |

2026-12-18，前三组分别连续通过三轮 CTest，前两组另通过 Windows 原生窗口验证。好友和群聊测试还从只读连接核对服务端 SQLite 数据。好友互相申请后通过任一方向会清理反向待办。收到完整群列表后，客户端清理已经失效的成员身份并关闭对应详情页，保留本地聊天记录。服务端对不兼容的旧库重建前保留已有备份，备份失败时停止。

### 并发突发测试

Windows 11、Qt 6.12、MinGW Debug、本机 TLS，三个独立轮次。每轮集中发送请求，接收端进入消息回调时计时，排除发送方回显的延迟样本。吞吐量按发送请求数除以收到全部预期推送和回显所需的时间计算。表中每列独立取三轮中位数。

| 负载 | 每轮请求数 | 每轮其他用户收到的消息数 | 请求/秒 | P50 ms | P95 ms | P99 ms |
|---|---:|---:|---:|---:|---:|---:|
| 环形私聊 | 600 | 600 | 6542 | 82.25 | 84.81 | 85.40 |
| 12 人群聊 | 240 | 2640 | 3628 | 48.47 | 62.97 | 64.37 |

三轮均通过。群聊 P95 在 60.51 到 95.81 ms 之间波动。12 个 ChatClient 共用一个测试进程，服务端独立运行。数据包含排队时间，未测界面绘制、接收端本地写入或完整回执往返。结果只适合本机突发负载回归，不能推算公网表现或最大在线人数。

### 30 分钟桌面稳定性

CTest 默认执行约 12 秒的短测。Windows 长测从仓库根目录直接运行以下脚本。脚本给测试进程设置 Qt Test 超时，每约 5 秒采样一次私有内存和句柄数，日志与 CSV 保存到构建目录的 Client 下。客户端采样包含三个连接和一个离屏主窗口。

```powershell
./tools/desktop_soak.ps1 -Seconds 1800
```

2026-12-18 连续运行 1,800.113 秒，完成 896 轮双向收发、1,792 条消息、180 次好友详情开关和 90 次图片预览。退出前逐条核对两段历史的正文和方向，待发队列为空。第 210 轮起每 30 轮记录一次的控件数稳定在 3,666，主窗口子对象数稳定在 6,043。

| 采样区间 | 客户端平均私有内存 | 服务端平均私有内存 | 客户端句柄范围 | 服务端句柄范围 |
|---|---:|---:|---:|---:|
| 第 10 至 20 分钟 | 156.49 MiB | 7.75 MiB | 432–433 | 260 |
| 第 20 分钟至结束 | 160.87 MiB | 8.04 MiB | 432–439 | 260 |

最后 10 分钟客户端平均私有内存比前一段高 4.38 MiB，最后 5 分钟句柄数为 438–439。控件数稳定，仍需更长的采样或堆分析才能判断这部分增长是否有泄漏。长测使用本轮数据库备份保护改动前的服务端测试进程，更新后在相同构建目录重跑短测。

## 弹窗生命周期与内存检测

```powershell
cmake --build build/debug --target PopupLifecycleTest -j 5
ctest --test-dir build/debug -R '^PopupLifecycleTest$' --output-on-failure
```

测试使用真实 MainWindow 和独立临时数据，默认执行 5,500 次开关或切换。每次处理延迟删除事件后检查 QPointer，并在主窗口销毁后确认从属窗口已释放。

| 场景 | 默认次数 | 生命周期断言 |
|---|---:|---|
| 表情、个人资料、快捷添加 | 每类 1,000 | 第一次创建后复用。快捷添加在主题切换后保留实例并更新样式 |
| 好友与群聊详情 | 1,000 | 交替切换时复用详情窗口 |
| 添加好友、创建群聊、图片预览 | 每类 500 | 关闭后或模态调用返回后原对象已析构 |

Windows x64 下从 [Heob 发行页](https://github.com/ssbssa/heob/releases/tag/4.2) 下载 4.2，解压到 `build/tools`，也可用 `-Heob` 指定已有的 heob64.exe。确保 Qt 和 MinGW 的 bin 目录在 PATH 中。Qt Creator 也可以在「分析 → Heob」选择该程序。

```powershell
./tools/popup_memory.ps1
./tools/popup_memory.ps1 -QuickAddOnly -Rounds 10
./tools/popup_memory.ps1 -QuickAddOnly -Rounds 10000
./tools/popup_memory.ps1 -QuickAddOnly -Rounds 10000 -Platform offscreen
```

脚本用 `-p0 -l2` 检查泄漏类型，关闭页保护。每次在构建目录生成独立的 `popup-*` 目录，包含 tests.txt、heap.log 和 heap.xml。测试通过表示生命周期断言成立。检查内存时还要看 heap.log 的 lost、jointly lost、indirectly lost 及分配栈，reachable 单列。不要把进程私有内存直接当作泄漏量。

### 2026-12-18 实测

快捷添加菜单在连续打开 1,000 次时从创建 1,000 个实例降为 1 个。改动前旧对象会在下次打开时延迟销毁。改动后首次打开才创建，后续复用按钮、布局和信号连接。

Windows 11、Qt 6.12、MinGW Debug、Heob 4.2。下表是每个进程退出时三类 lost 分配的合计，各为一次采样。真实客户端由 Windows UI 自动化驱动，使用临时账号和独立的本机 TLS 测试服务。

| 进程或平台 | 开关次数 | 丢失分配合计 |
|---|---:|---:|
| ChatClient 优化前 | 30 | 15,136 B |
| ChatClient 优化后 | 30 | 11,376 B |
| ChatClient 优化后 | 100 | 14,352 B |
| 快捷添加单项，minimal | 10 / 10,000 | 9,456 / 9,456 B |
| 快捷添加单项，offscreen | 10 / 10,000 | 11,312 / 256,672 B |
| 独立 Qt 弹窗对照，offscreen | 10 / 10,000 | 19,888 / 258,592 B |

offscreen 下增长最大的分配栈经过 qoffscreen.dll 和 QBackingStore::flush。独立对照只含 QWidget、Qt::Popup 和一个按钮，也复现了增长。使用 minimal 比较同一项操作时未观察到相同增长。全部七项在 minimal 下运行时仍有约 47 KiB 的丢失分配，其中有 Qt 图标绘制相关栈。原生客户端报告中也有 Qt、平台插件和运行库分配。当前没有定位到持续累积的项目弹窗对象，仍不能断言整个客户端零泄漏。

### 快捷菜单复用后的 30 分钟复测

本轮在 DesktopStabilityTest 中额外每 5 轮开关一次快捷添加菜单，并通过 QPointer 验证同一实例仍然可见。连续运行 1,800.952 秒，完成 897 轮收发、1,794 条消息、180 次快捷菜单开关、180 次详情页开关和 90 次图片预览。聊天历史逐条一致，待发队列为空。第 210 轮起的 23 个定期采样点均为 3,669 个控件和 6,047 个主窗口子对象。

| 客户端测试进程 | 第 10 至 20 分钟平均私有内存 | 第 20 分钟至结束平均私有内存 | 两段均值之差 | 后 20 分钟句柄范围 |
|---|---:|---:|---:|---:|
| 首次长测 | 156.49 MiB | 160.87 MiB | +4.38 MiB | 432–439 |
| 增加快捷菜单操作的复测 | 161.26 MiB | 161.99 MiB | +0.73 MiB | 445–446 |

两轮操作和运行时环境有差异，仅用来观察变化趋势。复测的后半段内存波动较小，平均占用略高，不能据此推算菜单优化节省了多少内存。

## 聊天气泡内存测试

```powershell
cmake --build build/debug --target BubbleMemoryTest -j 5
ctest --test-dir build/debug -R '^BubbleMemoryTest$' --output-on-failure
# 测内存时每个场景启动独立进程，避免前一组的分配器和缓存影响下一组。
$env:QT_QPA_FONTDIR = "$env:SystemRoot/Fonts"
foreach ($kind in 'text','image','file') {
    foreach ($i in 1,2,3) {
        ./build/debug/Client/tests/BubbleMemoryTest.exe "timeline:$kind" -platform offscreen -o "build/bubble-$kind-$i.txt,txt"
    }
}
```

2026-12-18，Windows 11、Qt 6.12、MinGW Debug。使用 720 × 560 的滚动区、MessageTimeline 和真实气泡工厂，两位发送者交替发消息。以显示空列表后的进程私有内存为基准，累计添加至 1、50、200 条后采样。下表为三轮独立进程的中位数，含首次字体加载、绘制、布局和缓存开销。非 Windows 环境的 deltaKiB 输出为 -1，仍执行控件断言。

| 负载 | 50 条优化前 → 后 | 200 条优化前 → 后 | 200 条降幅 | 200 条 QWidget 数量变化 |
|---|---:|---:|---:|---:|
| 带序号的中英文和表情短文本 | 24.2 → 14.5 MiB | 67.9 → 29.4 MiB | 56.7% | 3,400 → 1,000 |
| 64 × 64 PNG，Base64 正文 | 27.8 → 5.9 MiB | 106.1 → 21.0 MiB | 80.2% | 3,400 → 1,000 |
| PDF 文件卡片 | 15.6 → 8.9 MiB | 60.6 → 32.5 MiB | 46.3% | 3,400 → 2,000 |

正文按类型创建，短文本使用可选择的纯文本标签，长文本、多行文本和缩窄后需要折行的文本使用只读编辑器。相同头像按内容、尺寸、设备缩放和缺省字样复用 Qt 的位图缓存。图片保留原图供预览，小图按显示尺寸绘制。大图的解码内存和长文本编辑器开销需单独测量。

8 个场景连续通过三轮 CTest，另通过 Windows 原生窗口验证。覆盖三种消息列表、文本选择与窗口缩放、长文本和损坏图片回退、文件卡片替换为预览、重复清空混合历史、头像共享及更新。复制到剪贴板仅在离屏环境验证，混合列表连续装载和清空 5 次，每次 200 条，清空后消息容器没有残留子控件。

## 快捷查找与入群申请

```powershell
cmake --build build/debug --target QuickSearchTest -j 5
ctest --test-dir build/debug -R '^QuickSearchTest$' --output-on-failure
```

测试使用独立本机服务和临时账号。检查快捷菜单入口、主窗口与登录窗口保留最小化按钮、四种通用弹窗只提供关闭按钮。覆盖好友与群聊切换、旧响应隔离、非法和不存在的群 ID、好友申请、群资料与主题切换、重复申请拦截、群主拒绝后重申、审批通过后发群消息，以及群主离线期间的申请在重登后仍可审批。

### 群主转让和解散时的待审批申请

```powershell
cmake --build build/debug --target PendingGroupRequestTest -j 5
ctest --test-dir build/debug -R '^PendingGroupRequestTest$' --output-on-failure
```

申请人通过快捷查找窗口按群 ID 申请入群。测试使用群主和接任者的 GroupPresenter、独立本机服务及只读 SQLite 连接，核对待办列表、成员和申请记录。

| 场景 | 预期行为 |
|---|---|
| 新群主在线 | 待办移交并保留原留言和时间。旧群主的过期审批无效，新群主可同意申请 |
| 新群主离线 | 接任者登录后收到原申请，拒绝后申请人可以重新提交 |
| 转让后解散 | 旧群主解散失败且待办保留，新群主解散后待办清空，申请窗口提示失效 |
| 两人待审批时解散 | 删除该群的申请并保留其他群的待办。过期审批不能恢复成员，在线申请人收到失效通知，离线申请人重登后查不到原群 |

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
