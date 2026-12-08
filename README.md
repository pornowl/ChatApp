# MyChat

基于 Qt 6/C++17 的桌面即时通讯项目，包含 Qt Widgets 客户端和无界面服务端。

## 功能

- 注册、登录、会话 token 重连
- 好友搜索/申请、单聊、离线消息
- 群聊、群成员、群昵称、邀请/申请入群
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
