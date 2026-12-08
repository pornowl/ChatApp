# MyChat

基于 Qt 6/C++17 的桌面即时通讯项目，包含 Qt Widgets 客户端和无界面服务端。

## 功能

- 注册、登录、会话 token 重连
- 好友搜索/申请、单聊、离线消息
- 群聊、群成员、群昵称、邀请/申请入群
- 群成员资料本地缓存（昵称/头像/群昵称，带版本快照）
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
- 群聊详情底部“退出群聊”，二次确认；群主退群时自动把群主转给最早加入的剩余成员，最后一人退出则解散群；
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

## 单聊好友资料缓存

好友列表仍从服务端拉取，但收到 `Friend_list_result` 后会写入本地 `user_profiles`：

- `Single_chat` 推送只带 `from_id + 内容`，不再带账号/昵称；
- 单聊历史优先按 `from_id` 查本地好友资料；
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
