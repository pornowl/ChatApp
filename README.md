# MyChat

基于 Qt 6/C++17 的桌面即时通讯项目，包含 Qt Widgets 客户端和无界面服务端。

## 功能

- 注册、登录、会话 token 重连
- 注册与修改个人资料共用账号/昵称约束：非空、最多 32 个字符，账号唯一
- 好友搜索/申请、单聊、离线消息
- 群聊、群成员、群昵称、好友邀请进群/群主审批；群主可转移群主或解散群聊，群成员上限 200 人
- 群成员资料本地缓存（昵称/头像/群昵称，带版本快照）
- 好友/群详情为右侧 368px 无边框浮层，可容纳 4 个成员头像，支持滚动、点击外部关闭
- 搜索栏实时检索本地聊天记录，输入框下方以无边框 ChatItem 浮层展示结果，高度自适应、滚动条自动隐藏；点击结果跳转到对应消息气泡并短暂高亮
- 搜索栏右侧“+”菜单统一提供添加好友/创建群聊
- 添加好友使用无边框窗口，账号精确搜索、资料展示和申请消息
- 聊天页背景与输入框一致，消息区圆角卡片、滚动条自动隐藏
- 创建群聊成功后直接进入群聊，不再弹成功提示
- 通信录为折叠式面板：申请列表（好友申请/入群申请可内联展开并同意/拒绝）、群聊（数量）、我的好友（数量）；好友复用紧凑 BaseProfile，长昵称按宽度显示并在悬停时滚动，其他长文本按宽度显示可放下的前缀、不显示省略号；申请按时间降序，好友/群聊按显示名 ASCII 顺序
- 会话列表按最后一条消息时间降序，收到新消息的会话自动移到最前
- 图片消息发送后本地立即渲染，会话预览显示“[图片]”
- ChatItem 细线分隔、自定义应用图标、导航栏图标化
- 导航页使用 QButtonGroup 互斥，选中项绿色填充图标；切换到通信录时右侧显示空会话占位页，返回消息页恢复当前会话
- 邀请好友进群弹窗支持点击整行选中好友，勾选后点击“邀请”发送邀请
- 群聊不再提供“输入群号加入”，只能通过好友邀请进入
- 群主在成员资料页可把群主转给其他成员；群主排成员列表首位，其余成员按入群时间升序；群成员头像区固定最多显示 3 行并在内部滚动，不会撑长详情页
- 文件上传/下载
- TLS 加密传输、PBKDF2 密码存储、登录/IP 限流
- 异步日志、运行指标、连接背压

## 构建

依赖：

- Qt 6.12（Core/Gui/Widgets/Network/Sql）
- CMake 3.21+、Ninja
- MinGW-w64 或对应平台编译器
- OpenSSL 运行库（Qt 安装包自带）

```powershell
C:\Qt\Tools\CMake_64\bin\cmake.exe --preset mingw64-debug
C:\Qt\Tools\Ninja\ninja.exe -C build\debug
```

运行前把 Qt 的 `bin` 和 MinGW 的 `bin` 加入 `PATH`。

## TLS 证书

服务端只接受 TLS 连接，首次运行前生成开发证书：

```powershell
python -m pip install cryptography
python tools/gen_dev_cert.py
```

默认写到：

```text
%APPDATA%\MyChat\ChatServer\certs\server.crt
%APPDATA%\MyChat\ChatServer\certs\server.key
```

服务端默认从数据目录的 `certs/` 读取证书。客户端同机运行时会自动查找
`../ChatServer/certs/server.crt` 作为 CA；跨机器或自定义目录时设置：

```text
MYCHAT_TLS_CERT=<server.crt>
MYCHAT_TLS_KEY=<server.key>
MYCHAT_TLS_CA=<server.crt>       # 客户端
```

如果服务端使用自定义 `MYCHAT_DATA_DIR`，请把证书放到该目录的 `certs/`，
或者同时设置 `MYCHAT_TLS_CERT` / `MYCHAT_TLS_KEY`；客户端再设置 `MYCHAT_TLS_CA`。

仅本地调试可以设置 `MYCHAT_TLS_INSECURE=1` 跳过证书校验，**不要用于生产**。

## Token 会话

登录成功后服务端返回一个 64 位十六进制 token：

- 服务端只保存 token 的 SHA-256 哈希，每个用户同一时间只有一个有效 token；
- 客户端断线后自动重连，并用 token 重新登录，不需要重新输入密码；
- token 每次使用都会轮换，旧 token 立即失效；
- 默认有效期 7 天，可用 `MYCHAT_TOKEN_TTL_SEC` 调整；
- 客户端 token 只保存在内存中，重启客户端后仍需要密码登录；
- token 轮换后旧 token 立即失效。如果轮换响应在网络中丢失，客户端会提示会话过期，需要重新登录。

token 登录失败（过期/被轮换/服务端数据被清理）时，客户端主窗口顶部会显示
“会话已过期，请重启客户端重新登录”。

## 群成员资料缓存

群消息推送只携带 `group_id + from_id + 消息内容`，昵称和头像由客户端本地缓存补齐：

- 本地库保存 `group_member_profiles` 和 `group_profile_meta(version)`；
- 打开群聊时按 `profile_version` 判断是否向服务端拉取成员快照；
- 成员入群、改群昵称时服务端递增版本并推送最新快照；
- 缓存未命中时先用“用户 #id”/首字默认头像渲染，再异步请求；
- 请求超时不会阻塞渲染，快照迟到时仍会更新缓存和已有气泡；
- 退群成员的资料保留为 `active=0`，历史消息仍能显示原头像。

## 发送重试与失败状态

- 单聊/群聊发送后 5 秒没有回执会自动重试，最多发送 3 次；
- 重试复用同一个 `request_id`，服务端按“发送者 + request_id”做幂等，不会重复入库；
- 3 次仍失败后停止重试，气泡显示“发送失败”，本地消息状态记为失败；
- 非好友单聊额外显示“消息发送失败，你还不是对方好友”。

## 好友/群聊详情

- 单聊右上角“···”进入好友详情：头像、昵称、账号；
- 好友详情底部“删除好友”，二次确认；只删除好友关系，不删除本地聊天记录；
- 群聊详情底部普通成员显示“退出群聊”，群主显示“解散群聊”，均需二次确认；群主不能直接退出，必须先转移群主或解散群聊；
- 删除好友后服务端不主动通知对方，对方下次拉取好友列表时才会消失；
- 非好友单聊会被服务端拒绝，发送方气泡显示“消息发送失败，你还不是对方好友”。

## 登录后的本地资料

登录成功后客户端依次请求：

```text
Friend_list
Group_list
  -> 每个群的 Group_member_list
```

本地保存：

- `user_profiles`：好友账号/昵称/头像；
- `group_info`：群名/群主/成员数/资料版本；
- `group_member_profiles`：群成员账号/昵称/群昵称/头像。

会话项（ChatItem）和消息气泡优先使用这些本地资料渲染，网络只负责补充和更新缓存。

## P0 产品功能

- 个人资料：昵称、个性签名、头像选择，修改后同步好友和群成员缓存；
- 在线状态：好友列表显示在线/离线，登录/登出实时推送；
- 正在输入：单聊/群聊输入时提示，1.8 秒无输入自动结束；
- 好友设置：备注、免打扰、黑名单；黑名单双向拒绝单聊；
- 体验：高 DPI、Ctrl+Enter 发送、Esc 返回、拖拽图片发送、统一列表样式；
- 主窗口/登录窗口无边框自定义标题栏：拖动、最小化、最大化/还原、关闭、右下角缩放；
- 浅色/深色主题切换，标题栏按钮切换并持久化；
- Windows 11 使用 DWM 圆角，Windows 10+ 尝试 DWM 边框阴影。

## 单聊好友资料缓存

好友列表仍从服务端拉取，但收到 `Friend_list_result` 后会写入本地 `user_profiles`：

- `Single_chat` 推送只带 `from_id + 内容`，不再带账号/昵称；
- 单聊历史优先按 `from_id` 查本地好友资料；
- 单聊消息或历史打开时缓存未命中，会主动请求 `Friend_profile`；
- `Friend_profile_result` 返回后写入本地并刷新当前单聊气泡；
- 好友资料更新（下次好友列表拉取）后会刷新当前会话已有气泡；
- 本地缓存只用于显示，单聊/群聊权限始终由服务端数据库判断；
- 服务端会校验单聊双方好友关系，非好友消息直接拒绝。

## 本地账号目录

本地数据按 `uid` 放在：

```text
<AppData>/MyChat/ChatClient/accounts/<uid>/
  account.db       # 好友/群/资料/会话/消息
  account.json     # 个人账号资料快照
```

`uid` 当前就是 `users.user_id`。账号改名只更新 `account.json` 和服务端资料，
目录名不变。测试前直接删除整个 `accounts` 目录即可从零开始。

## 运行

```powershell
build\debug\Server\ChatServer.exe
build\debug\Client\ChatClient.exe
```

服务端数据目录默认是 `%APPDATA%\MyChat\ChatServer`，可用 `MYCHAT_DATA_DIR` 覆盖。

### Windows 运行库冲突

如果启动时报：

```text
无法定位程序输入点 __emutls_v/_ZSt11__once_call
```

说明运行时加载了**另一个 MinGW** 的 `libstdc++-6.dll`。本项目用 Qt 自带的
`C:\Qt\Tools\mingw1310_64` 编译，CMake 已自动把匹配的
`libstdc++-6.dll`、`libgcc_s_seh-1.dll`、`libwinpthread-1.dll` 复制到 exe 旁边。

如果仍然报错，请在 Qt Creator 中检查：

- **Projects → Build & Run → Run → Environment**，把
  `C:\Qt\6.12.0\mingw_64\bin` 和 `C:\Qt\Tools\mingw1310_64\bin` 放到
  `D:\mingw64\bin` 之前；
- 或者从用户 PATH 中移除不需要的 `D:\mingw64\bin`，重启 Qt Creator；
- 确认 Kit 的编译器是 Qt 6.12.0 的 MinGW 13.1，而不是另一个 GCC。

修改 PATH 后需要重新打开 Qt Creator（运行环境在启动时读取）。

项目目前**不做旧数据库迁移**。如果使用旧库，请先删除：

```powershell
Remove-Item "$env:APPDATA\MyChat\ChatServer\chatserver.db*" -Force
```

## 开发说明

- 证书和私钥不提交到仓库（`.gitignore` 已忽略 `certs/`、`*.key`）；
- 开发证书是自签名的，仅用于本地；
- `tools/gen_dev_cert.py` 依赖 Python `cryptography`。
