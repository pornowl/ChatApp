#ifndef LOCALSTORE_H
#define LOCALSTORE_H

#include <QString>
#include <QList>
#include <QtGlobal>

#include "protocol.h"

class QSqlDatabase;

// 本地的一条消息
struct LocalMessage
{
    qint64  local_id = 0;
    qint64  server_id = 0;      // 0 = 自己发的、还没拿到服务端 id
    bool    is_self = false;
    QString body;
    qint64  ts = 0;
    QString request_id;         // 自己发的消息：用来认领服务端回执
    int     state = 0;          // 0=发送中 1=已发送 2=已送达 3=已读
    QString sender_name;        // 群消息里显示"谁发的"
    qint64  sender_id = 0;      // 群消息发送者 user_id
    QString sender_avatar;      // 群消息发送者头像
    int     kind = 0;           // 0=文本 1=图片（body 是 base64） 2=文件
    QString file_id;            // 文件消息对应的服务端文件 id
    bool    file_downloaded = false;
    QString file_path;          // 下载到 Download 目录后的完整路径
};

// 本地聊天记录搜索结果（一条命中的消息）
struct LocalSearchResult
{
    qint64  local_id = 0;
    int     peer_type = 0;      // 0 = 好友，1 = 群聊
    qint64  peer_id = 0;
    QString body;
    qint64  ts = 0;
    int     kind = 0;
    QString peer_name;          // conversations 里记录的会话名，仅作兜底
};

// 本地的一条会话（用于启动时重建 listChats）
struct LocalSystemMessage
{
    qint64  id = 0;
    QString kind;          // friend_request / group_request / invite / notice
    qint64  from_id = 0;
    QString title;
    QString body;
    qint64  ts = 0;
    bool    read = false;
};

struct LocalConversation
{
    int     peer_type = 0;      // 0 = 好友（和 MainWindow::ContactType 对应）
    qint64  peer_id = 0;
    QString peer_name;
    QString last_text;
    qint64  last_time = 0;
};

// 客户端本地消息库：每个用户一个文件 chat_<user_id>.db。
// 客户端启动/登录后先从这里重建会话列表和聊天记录，再等服务器的离线补发。
class LocalStore
{
public:
    LocalStore() = default;
    ~LocalStore();

    bool open(qint64 uid);
    void close();
    bool isOpen() const { return m_open; }

    // 客户端数据目录下的 Download 文件夹；下载文件统一保存在这里。
    // 文件名带 file_id 前缀，避免同名文件互相覆盖，也方便重新登录时校验。
    static QString downloadDirectory();
    static QString downloadFilePath(const QString &file_id, const QString &file_name);

    // 账号目录下的 account.json：个人资料快照
    bool saveAccountInfo(qint64 uid, const QString &account, const QString &nickname,
                         const QString &avatar, const QString &signature = QString());

    // 存一条消息；server_id > 0 时按 server_id 去重（离线补发重发不会重复入库）
    bool saveMessage(int peer_type, qint64 peer_id, bool is_self,
                     const QString &body, qint64 ts, qint64 server_id = 0,
                     const QString &sender_name = QString(), int kind = 0,
                     int state = 0, qint64 sender_id = 0,
                     const QString &sender_avatar = QString());

    // 存一条"自己发出去"的消息（state 默认 0=发送中；没连上服务器时直接传 -1=失败）
    bool saveOutgoing(int peer_type, qint64 peer_id, const QString &body,
                      qint64 ts, const QString &request_id, int state = 0, int kind = 0);

    // 服务端回执到了：补上 server_id，状态变"已发送"
    bool markSent(const QString &request_id, qint64 server_id, qint64 ts);

    // 文件下载状态写入本地消息缓存
    bool markFileDownloaded(const QString &file_id, const QString &file_path);
    bool clearFileDownloaded(const QString &file_id);

    // 超时没回执：标成发送失败（-1）
    bool markFailed(const QString &request_id);

    // 好友资料本地缓存：好友列表仍从服务端拉取，这里只负责消息渲染
    bool upsertUserProfiles(const QList<Protocol::FriendInfo> &friends);
    bool userProfile(qint64 uid, Protocol::FriendInfo &out) const;
    bool updateFriendSettings(qint64 uid, const QString &remark, bool muted, bool blocked);

    // 系统消息中心
    bool addSystemMessage(const QString &kind, qint64 from_id, const QString &title,
                          const QString &body, qint64 ts);
    QList<LocalSystemMessage> systemMessages(int limit = 100) const;
    bool markSystemRead(qint64 id);
    bool markAllSystemRead();
    int unreadSystemMessageCount() const;

    // 群列表资料：登录后从服务端拉取，供 chatitem/群标题本地渲染
    bool upsertGroups(const QList<Protocol::GroupInfo> &groups);
    bool groupInfo(qint64 group_id, Protocol::GroupInfo &out) const;
    bool updateGroupInfo(qint64 group_id, const QString &name, qint64 owner_id,
                         int member_count, int profile_version, const QString &avatar);
    QString groupRemark(qint64 group_id) const;
    bool setGroupRemark(qint64 group_id, const QString &remark);

    // 群成员资料本地缓存：整群快照按 version 覆盖，退群成员保留 active=0 供历史消息渲染
    bool replaceGroupProfiles(qint64 group_id, int version,
                              const QList<Protocol::GroupMemberInfo> &members);
    bool groupMemberProfile(qint64 group_id, qint64 user_id,
                            Protocol::GroupMemberInfo &out) const;
    int groupProfileVersion(qint64 group_id) const;

    // 更新状态（2=已送达 3=已读），只往前推进；单聊/群聊 msg_id 会撞号，必须带 peer_type
    bool setState(int peer_type, qint64 server_id, int state);

    // 本地是否已经有这条服务端消息（群里离线补发重复到达时用来跳过）
    bool hasServerMessage(int peer_type, qint64 server_id) const;

    // 删除一个会话的本地消息和会话行（服务端不动）
    bool deleteConversation(int peer_type, qint64 peer_id);

    // 取某个会话最近的 limit 条消息，按时间升序返回（保证重进会话能看到刚发的消息）
    QList<LocalMessage> messages(int peer_type, qint64 peer_id, int limit = 200) const;

    // 按消息内容搜索全部本地聊天记录，按时间倒序返回；keyword 为空时返回空列表
    QList<LocalSearchResult> searchMessages(const QString &keyword, int limit = 100) const;

    // 取包含 focus_local_id 的一段本地历史（前后各一半，共约 limit 条），按时间升序；
    // 用于搜索结果跳转到最新窗口之外的老消息
    QList<LocalMessage> messagesAround(int peer_type, qint64 peer_id,
                                       qint64 focus_local_id, int limit = 200) const;

    // 按最后消息时间降序取全部会话
    QList<LocalConversation> conversations() const;

    // 更新/创建会话行（收到好友列表、收到消息时调用）
    bool upsertConversation(int peer_type, qint64 peer_id, const QString &name);

private:
    bool initSchema();
    QString filePath(qint64 uid) const;

    // 当前库的表结构和代码对不上（对不上就备份重建，不做 ALTER）
    bool schemaIsOutdated(QSqlDatabase &db) const;

private:
    bool m_open = false;
    QString m_connectionName;
};

#endif // LOCALSTORE_H
