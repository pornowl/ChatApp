#pragma once

#include "localdatabase.h"
#include "localmodels.h"
#include <optional>

class MessageRepository
{
public:
    explicit MessageRepository(const LocalDatabase &database) : m_database(database) {}
    bool isOpen() const { return m_database.isOpen(); }

    // 业务层直接传递消息模型。只有等待回执的本地发送记录保存 request_id。
    bool saveLoopback(qint64 peer, const LocalMessage &message);
    bool save(int peer_type, qint64 peer_id, const LocalMessage &message);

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

    struct Outgoing {
        int type;
        qint64 peer;
        LocalMessage message;
    };
    struct Unread {
        int type;
        qint64 peer;
        int count;
    };
    QList<Outgoing> pendingOutgoing(bool *ok = nullptr) const;
    QList<qint64> pendingReads(bool *ok = nullptr) const;
    std::optional<int> unreadCount(int type, qint64 peer) const;
    // 成功时返回本次真正转为已读、需要通知服务端的私聊消息 ID。
    std::optional<QList<qint64>> markConversationRead(int type, qint64 peer);
    QList<Unread> unreadCounts(bool *ok = nullptr) const;
    QList<qint64> unreadIds(int type, qint64 peer, bool *ok = nullptr) const;
    bool hasRequest(const QString &request, bool *ok = nullptr) const;
    bool confirmRead(qint64 id);
    std::optional<int> storedState(int type, qint64 id, bool self, bool *ok = nullptr) const;

    // 文件下载状态写入本地消息缓存
    bool markFileDownloaded(const QString &file_id, const QString &file_path);

    bool clearFileDownloaded(const QString &file_id);

    // 超时没回执：标成发送失败（-1）
    bool markFailed(const QString &request_id);

    // 更新状态（2=已送达 3=已读），只往前推进；单聊/群聊 msg_id 会撞号，必须带 peer_type
    bool setState(int peer_type, qint64 server_id, int state);

    // 本地是否已经有这条服务端消息（群里离线补发重复到达时用来跳过）
    bool hasServerMessage(int peer_type, qint64 server_id) const;

    // 取某个会话最近的 limit 条消息，按时间升序返回（保证重进会话能看到刚发的消息）
    QList<LocalMessage> messages(int peer_type, qint64 peer_id, int limit = 200, bool *ok = nullptr) const;

    // 按消息内容搜索全部本地聊天记录，按时间倒序返回；keyword 为空时返回空列表
    QList<LocalSearchResult> searchMessages(const QString &keyword, int limit = 100) const;

    // 取包含 focus_local_id 的一段本地历史（前后各一半，共约 limit 条），按时间升序；
    // 用于搜索结果跳转到最新窗口之外的老消息
    QList<LocalMessage> messagesAround(int peer_type, qint64 peer_id,
                                       qint64 focus_local_id, int limit = 200, bool *ok = nullptr) const;

private:
    bool insertMessage(int type, qint64 peer, const LocalMessage &message);
    const LocalDatabase &m_database;
};
