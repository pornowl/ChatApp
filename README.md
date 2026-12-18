# MyChat

基于*C++17 和 Qt 6** 开发的桌面即时通讯聊天程序。

[快速运行](#快速运行) · [架构与源码](#架构与源码) · [消息与文件传输](docs/reliability.md) · [测试记录](TESTING.md)

![浅色主题下的骑行群聊，包含会话列表、未读角标和 PDF 附件](docs/screenshots/group-chat.png)

<details>
<summary>查看深色主题私聊和按群 ID 申请入群的界面</summary>

![深色主题下的双人聊天](docs/screenshots/direct-chat.png)

![选择群聊、输入群 ID、填写留言并发送入群申请](docs/screenshots/join-group.png)

</details>

以上截图来自本机联调环境，账号、聊天内容和附件均为演示数据。

## 功能

| 场景 | 支持的操作 |
| --- | --- |
| 账号与好友 | 注册登录、编辑头像和签名、按账号查找好友、处理申请、设置好友备注 |
| 私聊 | 发送文本、表情、图片和文件，查看在线状态、正在输入提示及已发送、已送达、已读状态 |
| 群聊 | 创建最多 200 人的群、邀请好友、按群 ID 申请加入、群主审批、修改群昵称、转让群主和解散群聊 |
| 会话管理 | 保存未读数和阅读进度，重连后补收离线消息，搜索本地记录并跳转到对应气泡 |
| 桌面交互 | 浅色和深色主题、无边框窗口、拖拽或粘贴图片、附件下载与断点续传 |


## 快速运行

### 在一台电脑上启动三个客户端

下面的 PowerShell 命令从仓库根目录执行。示例使用 Windows、Qt 6.12.0、MinGW 13.1 和 Ninja，安装路径与 [CMakePresets.json](CMakePresets.json) 一致。

- 构建需要 CMake 3.21+、C++17 编译器和 Qt 6.4+ 的 Core、Gui、Widgets、Network、Sql 模块。开启测试还需要 Qt Test。
- 运行需要 Qt 的 SQLite 驱动 `QSQLITE` 和可用的 TLS 后端。示例环境使用 OpenSSL 3，请确保相应的运行库可被程序找到。
- 联调脚本和开发证书生成工具使用 Python 3。建议使用独立的 Python 虚拟环境。

```powershell
$env:Path = "C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.12.0\mingw_64\bin;$env:Path"
python -m pip install -r tools/requirements.txt
cmake --preset mingw64-debug -DBUILD_TESTING=ON
cmake --build --preset mingw64-debug --target ChatClient ChatServer ChatScenarioHost -j 5
python tools/chat_sandbox.py --clients 3
```

[联调脚本](tools/chat_sandbox.py) 会生成临时证书，在本机随机端口启动 `ChatScenarioHost`，并为每个客户端分配独立的数据目录。无需另开服务端。关闭所有客户端后，服务端自动退出。`build/debug/sandbox-*/` 会保留数据库和私钥，方便排查问题。

**建议体验流程**

1. 在三个窗口分别注册并登录 A、B、C 三个不同的账号。
2. A 点击「+」→「添加好友|群聊」，按账号查找 B。B 在「通信录」中通过申请，双方发送私聊消息。
3. A 与 B 创建群聊，C 在同一查找窗口选择「群聊」，输入群 ID 并留言。A 审批后，三人即可在群内聊天。
4. 发送一个较大的文件，在传输过程中继续发送文字。让 B 离线后再发几条消息，重新登录 B 查看补发结果。

如果 Qt 安装路径不同，可在 Qt Creator 中打开根目录的 [CMakeLists.txt](CMakeLists.txt)，选择对应套件，启用 `BUILD_TESTING` 并构建上述三个目标。构建目录变化时，给脚本传入 `--build <构建目录>`。预设使用的 MinGW 和 Qt 的 `bin` 目录应优先于其他工具链，CMake 不会自动复制运行库。

### 单独启动服务端和客户端

使用上一步的构建结果。首次运行时执行 `python tools/gen_dev_cert.py` 生成本机开发证书。随后在两个已配置好运行库路径的终端里分别执行以下命令。

```powershell
# 终端 1
.\build\debug\Server\ChatServer.exe

# 终端 2
.\build\debug\Client\ChatClient.exe
```

独立服务端默认监听所有 IPv4 接口的 `8888` 端口。客户端默认连接 `127.0.0.1:8888`，可直接读取本机服务端的开发证书。只想在本机演示时，优先使用上面的回环联调脚本。

| 配置或数据 | 默认位置与用途 |
| --- | --- |
| 客户端连接配置 | `ChatClient.exe` 同目录的 `config.ini`，首次运行时生成。修改 `[server]` 下的 `ip` 和 `port`。源码中的 `Client/config.ini` 不会随构建自动复制 |
| 客户端数据 | `%APPDATA%\MyChat\ChatClient\accounts\<uid>\`，每个账号有独立的 `account.db` 和 `account.json` |
| 服务端数据 | `%APPDATA%\MyChat\ChatServer\`，包含 `chatserver.db`、`files/`、`logs/` 和 `certs/` |
| 自定义路径 | 用 `MYCHAT_DATA_DIR` 按进程覆盖数据目录。服务端证书与私钥用 `MYCHAT_TLS_CERT`、`MYCHAT_TLS_KEY` 指定，客户端信任证书用 `MYCHAT_TLS_CA` 指定 |

## 架构与源码

客户端按 MVP 划分界面和交互逻辑，服务端按请求分发、业务服务和数据访问分层。双方用 [Common/protocol.h](Common/protocol.h) 定义消息类型和字段，通过带大端长度前缀的 JSON 帧通信。

```mermaid
flowchart TB
    subgraph Client[ChatClient 桌面客户端]
        UI[Qt Widgets 窗口与控制器] <--> P[Presenter]
        P <--> S[消息与文件服务]
        S <--> L[(LocalStore / SQLite)]
        S <--> N[ChatClient / FileChannel]
    end
    N <-->|聊天 TLS 连接| G
    N <-->|文件 TLS 连接| G
    subgraph Server[ChatServer 服务端]
        G[连接与会话管理] <--> D[RequestDispatcher]
        D --> B[认证 / 好友 / 群组 / 消息 / 文件服务]
        B --> R[Repository] --> DB[(SQLite)]
        B --> W[FileIoWorker] --> F[附件目录]
    end
```

| 源码入口 | 主要职责 |
| --- | --- |
| [Client/ui](Client/ui) · [Client/factories](Client/factories) | `MainWindow` 组装会话、详情和附件控制器，`MessageRenderer` 与 `MessageWidgetFactory` 负责时间线和气泡 |
| [Client/presenters](Client/presenters) | 协调登录、联系人、群聊、搜索与聊天，用 Qt 信号和槽更新界面 |
| [Client/services](Client/services) · [Client/net](Client/net) | 管理消息状态、重试和文件任务，维护两条 TLS 连接 |
| [Client/store](Client/store) | `LocalStore` 提供统一访问入口，按账号保存消息、会话和资料缓存 |
| [Server/chatserver.cpp](Server/chatserver.cpp) · [请求分发](Server/requestdispatcher.h) | 处理连接、拆帧、鉴权和限流，把请求交给对应服务 |
| [Server/services](Server/services) · [Server/repositories](Server/repositories) | 业务服务检查权限和状态，数据访问层执行查询与事务 |
| [Common](Common) · [tools](tools) | 两端共享协议、账号和群规则、文件分片工具。Python 脚本负责证书生成和多实例联调 |

日常运行只需 `ChatClient` 和 `ChatServer` 两个程序。Qt Creator 项目树里的 `ChatStorage`、`ServerStorage` 等是可复用的静态库，`ClientUi` 是对象库。应用和测试复用编译结果。`BUILD_TESTING` 默认关闭，已有构建目录会沿用 CMake 缓存中的值。

### 一条消息如何从发送走到已读

1. **发送前先落库。** [MessageService](Client/services/messageservice.cpp) 保存待发送消息。未收到回显时，[重试管理器](Client/services/messageretrymanager.cpp) 每隔 5 秒使用原 `request_id` 重发，每轮含首次发送最多 3 次。
2. **服务端识别重复请求。** 私聊和群聊分别对 `(from_id, request_id)` 建立唯一索引。即使写库成功后回显丢失，重试仍能取回原消息 ID。相同请求 ID 携带不同内容会被拒绝。
3. **接收端保存成功后确认。** 重复投递按消息类型和服务端 ID 去重，避免重复气泡和未读计数。断线期间未确认的消息在登录后分批补发。
4. **区分送达与阅读。** 私聊在窗口激活且会话显示最新消息时推进已读状态。群聊按成员记录投递进度，乱序确认会等待缺口补齐，阅读状态保存在本机。

### 文件和聊天为什么能同时进行

[文件通道](Client/net/filechannel.cpp) 使用一次性票据，在同一端口建立独立的 TLS 连接。上传或下载积压时，文件通道单独控制读写速度。客户端把磁盘读写、摘要计算和图片处理交给[后台线程](Client/services/filetransferworker.cpp)。两个通道仍共享机器带宽和 CPU。

单个文件最大 **50 MiB**，每片 **400 KiB**。磁盘文件按完整分片续传，下载通过 SHA-256 校验后再改为正式文件名。重启后重新选择同一文件或再次点击下载即可利用已有分片。剪贴板图片和内存预览不保留断点。

### 会话安全

服务端使用 PBKDF2 保存密码派生值，限制登录频率。客户端在内存中保留重连令牌，服务端只保存令牌摘要。令牌默认 7 天过期，每次重连登录成功后轮换，重启客户端需重新输入密码。TLS 保护客户端与服务端之间的传输，服务端可以读取消息内容。

## 测试与性能

[测试记录](TESTING.md) 包括消息重投、断点续传、好友与群聊一致性、异常恢复、桌面稳定性和弹窗生命周期。以下为已有的本机测量结果，环境与统计方法见各项记录。

| 场景 | 结果 |
| --- | --- |
| [12 人群聊突发测试](TESTING.md#并发突发测试) | 12 个客户端对象在同一进程内连接独立服务端。发送 240 条群消息，其余成员合计接收 2,640 条 |
| [200 条短文本气泡](TESTING.md#聊天气泡内存测试) | 控件数从 3,400 降至 1,000，进程私有内存增量中位数从 67.9 MiB 降至 29.4 MiB，下降 56.7% |

这些结果反映本机回环网络和指定界面场景的表现，公网延迟和多机并发容量仍需单独测量。

开启测试后，可按目标构建和运行。下面仅选择快捷查找和待处理入群申请两项。

```powershell
cmake --build build/debug --target QuickSearchTest PendingGroupRequestTest -j 5
ctest --test-dir build/debug -R '^(QuickSearchTest|PendingGroupRequestTest)$' --output-on-failure
```
