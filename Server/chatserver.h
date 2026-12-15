#ifndef CHATSERVER_H
#define CHATSERVER_H

#include <QString>
#include <QList>
#include <QSslConfiguration>
#include <QSslServer>
#include <QTcpSocket>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QCoreApplication>
#include <QDebug>
#include <QSqlError>
#include <QJsonObject>
#include <QThreadPool>
#include <QTimer>
#include <QAtomicInt>

#include "protocol.h"
#include "ratelimiter.h"

#define PORT 8888

class QThread;
class FileIoWorker;

class ClientInfo
{
public:
    void addBuffer(const QByteArray &data)
    {
        if (data != nullptr) {
            m_buffer.append(data);
        }
    }

    QByteArray& getBuffer()
    {
        return m_buffer;
    }

public:
    qint64 m_user_id = 0;   // 唯一身份（users.user_id），路由消息只认它
    QString m_account;      // 账号：只是展示快照，用户改名后会过期
    QString m_nickname;     // 昵称：同上
    QTcpSocket *m_sc = nullptr;   // 用户socket
    bool m_auth_pending = false;  // 登录/注册的哈希还在线程池里算
    qint64 m_last_activity_ms = 0; // 最近一次收发时间（空闲超时用）

private:
    QByteArray m_buffer;   // 消息缓冲区
};

class ChatServer : public QSslServer
{
    Q_OBJECT

public:
    explicit ChatServer(QObject *parent = nullptr);
    ~ChatServer() override;

    bool isReady() const { return m_tls_ready && isListening(); }

signals:
    // 主线程 -> 文件工作线程
    void requestWriteUploadChunk(const QString &file_id, const QString &path,
                                 const QString &base64, bool last);
    void requestAbortUpload(const QString &file_id);
    void requestReadDownloadChunk(const QString &request_key, const QString &file_id,
                                  const QString &path, qint64 offset, int seq, int total);

private slots:
    void handleNewClient();
    void onUploadFinished(const QString &file_id, bool ok, const QString &err);
    void onDownloadChunkReady(const QString &request_key, const QString &file_id,
                              int seq, int total, bool last,
                              const QString &base64, qint64 next_offset);
    void onDownloadFailed(const QString &request_key, const QString &err);

private:
    void initServer();
    void setupFileWorker();
    void loadLimits();
    bool setupTls();
    void closeConnection(QTcpSocket *sc);
    void housekeeping();

    // 认证限流/队列：allowAuthAttempt 会同时检查 IP 和账号
    bool allowAuthAttempt(QTcpSocket *sc, const QString &account,
                          bool check_account, QString &err);
    QString clientIp(QTcpSocket *sc) const;

    // 处理消息
    void handleMessage(QTcpSocket *sc, const Protocol::MessageData &msg);   // 消息分发
    void handleRegisterMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleLoginMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleTokenLogin(QTcpSocket *sc, const Protocol::LoginRequest &req,
                          const QString &request_id);
    void handleAccountCheckMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleSingleChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleMessageStatusMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

    // 登录/注册的异步收尾
    void sendLoginResponse(QTcpSocket *sc, const QString &request_id,
                           const Protocol::LoginResponse &res);
    void finishLogin(QTcpSocket *sc, const Protocol::LoginResponse &res,
                     const QString &request_id, const QString &account);
    void sendRegisterResponse(QTcpSocket *sc, const QString &request_id,
                              const Protocol::RegisterResponse &res);

    // 好友搜索 / 申请
    void handleFriendSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendRequestMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendDeleteMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendSettingsMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFriendProfileMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleProfileUpdateMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleTypingMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

    // 登录时把待处理的申请补推给用户
    void deliverPendingFriendRequests(QTcpSocket *sc, qint64 user_id);

    // 群聊
    void handleGroupCreateMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupJoinMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupMemberListMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupNicknameSetMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRenameMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupInviteMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupLeaveMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupRemoveMemberMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupTransferOwnerMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleGroupDissolveMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

    void sendGroupList(QTcpSocket *sc);
    void sendGroupListResult(QTcpSocket *sc, const Protocol::GroupListResponse &list);
    bool buildGroupMemberList(qint64 group_id, Protocol::GroupMemberListResult &res);
    QHash<qint64, Protocol::GroupListResponse> buildGroupLists(const QList<qint64> &user_ids);
    QList<qint64> groupMemberIds(qint64 group_id) const;
    void sendGroupMemberList(QTcpSocket *sc, qint64 group_id);
    void bumpGroupProfileVersion(qint64 group_id);
    void pushGroupMemberList(qint64 group_id);
    void pushGroupListToMembers(qint64 group_id);
    void pushGroupRename(qint64 group_id, const QString &name, const QString &avatar);
    void broadcastPresence(qint64 user_id, bool online);
    void broadcastProfileUpdated(qint64 user_id);
    QList<qint64> relatedUserIds(qint64 user_id) const;
    void deliverPendingGroupRequests(QTcpSocket *sc, qint64 user_id);
    void deliverOfflineGroupMessages(QTcpSocket *sc, qint64 user_id);
    void sendGroupRequestList(QTcpSocket *sc, qint64 user_id,
                              const QString &request_id = QString());
    bool isGroupMember(qint64 group_id, qint64 user_id) const;
    int groupMemberCount(qint64 group_id) const;
    qint64 groupOwnerId(qint64 group_id) const;
    QString groupNickname(qint64 group_id, qint64 user_id) const;

    // 文件服务
    void handleFileUploadBeginMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFileUploadChunkMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFileDownloadMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void cleanupFileSessionsForSocket(QTcpSocket *sc);
    void pumpDownload(const QString &request_key);
    QString filesDir() const;

    // 给某个连接推一份最新的好友列表
    void sendFriendList(QTcpSocket *sc);

    // 发送消息
    void sendMessage(QTcpSocket *sc, const Protocol::MessageData &msg);
    bool sendFrame(QTcpSocket *sc, const QByteArray &frame, bool touch_activity = true);

    // 登录成功后补发该用户的离线消息
    void deliverOfflineMessages(QTcpSocket *sc, qint64 user_id);

    // 按 user_id 查找在线连接（账号可变，id 不变）
    QTcpSocket *findSocketByUserId(qint64 user_id) const;

private:
    QHash<QTcpSocket*, ClientInfo> m_clients;   // 连接 -> 会话信息
    QHash<qint64, QTcpSocket*> m_socket_by_user; // user_id -> 在线连接（O(1) 反查）

    // 客户端重试幂等：同一个发送者 + request_id 只落库一次
    struct RequestMemo
    {
        qint64 msg_id = 0;
        qint64 ts = 0;
        qint64 created_ms = 0;
    };
    QHash<QString, RequestMemo> m_single_request_memos;
    QHash<QString, RequestMemo> m_group_request_memos;

    // 文件会话（主线程持有）
    struct UploadSession
    {
        qint64 user_id = 0;
        QTcpSocket *socket = nullptr;
        QString file_id;
        QString path;
        bool last_received = false;
    };

    struct DownloadSession
    {
        qint64 user_id = 0;
        QTcpSocket *socket = nullptr;
        QString request_id;
        QString file_id;
        QString path;
        qint64 offset = 0;
        int seq = 0;
        int total = 0;
        bool in_flight = false;
    };

    QHash<QString, UploadSession> m_uploads;     // file_id -> 上传会话
    QHash<QString, DownloadSession> m_downloads; // request_key -> 下载会话

    QThreadPool m_auth_pool;          // PBKDF2 线程池
    QThread *m_file_thread = nullptr;
    FileIoWorker *m_file_worker = nullptr;

    QString m_data_dir;      // %APPDATA%\MyChat\ChatServer（文件存在它的 files/ 下）
    QString m_db_path;

    // TLS
    bool m_tls_ready = false;
    QSslConfiguration m_ssl_config;
    QString m_tls_cert_path;
    QString m_tls_key_path;

    // 认证限流 / 队列
    RateLimiter m_rate_limiter;
    QAtomicInt m_auth_queue;
    int m_auth_queue_max = 64;
    int m_auth_account_limit = 5;
    int m_auth_ip_limit = 60;
    int m_auth_window_sec = 60;

    // 连接限制 / 空闲超时 / 发送背压
    QHash<QString, int> m_connections_by_ip;
    QTimer m_housekeeping_timer;
    int m_max_connections = 1000;
    int m_max_connections_per_ip = 50;
    int m_idle_timeout_sec = 600;
    qint64 m_max_write_buffer = 4LL * 1024 * 1024;
};

#endif // CHATSERVER_H
