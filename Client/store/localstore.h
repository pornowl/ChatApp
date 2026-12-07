#ifndef LOCALSTORE_H
#define LOCALSTORE_H

#include <QString>
#include <QList>
#include <QtGlobal>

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
    int     kind = 0;           // 0=文本 1=图片（body 是 base64）
};

// 本地的一条会话（用于启动时重建 listChats）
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

    bool open(qint64 user_id);
    void close();
    bool isOpen() const { return m_open; }

    // 存一条消息；server_id > 0 时按 server_id 去重（离线补发重发不会重复入库）
    bool saveMessage(int peer_type, qint64 peer_id, bool is_self,
                     const QString &body, qint64 ts, qint64 server_id = 0,
                     const QString &sender_name = QString(), int kind = 0);

    // 存一条"自己发出去"的消息（state 默认 0=发送中；没连上服务器时直接传 -1=失败）
    bool saveOutgoing(int peer_type, qint64 peer_id, const QString &body,
                      qint64 ts, const QString &request_id, int state = 0, int kind = 0);

    // 服务端回执到了：补上 server_id，状态变"已发送"
    bool markSent(const QString &request_id, qint64 server_id, qint64 ts);

    // 超时没回执：标成发送失败（-1）
    bool markFailed(const QString &request_id);

    // 更新状态（2=已送达 3=已读），只往前推进
    bool setState(qint64 server_id, int state);

    // 本地是否已经有这条服务端消息（群里离线补发重复到达时用来跳过）
    bool hasServerMessage(int peer_type, qint64 server_id) const;

    // 删除一个会话的本地消息和会话行（服务端不动）
    bool deleteConversation(int peer_type, qint64 peer_id);

    // 按时间升序取某个会话的消息
    QList<LocalMessage> messages(int peer_type, qint64 peer_id, int limit = 200) const;

    // 按最后消息时间降序取全部会话
    QList<LocalConversation> conversations() const;

    // 更新/创建会话行（收到好友列表、收到消息时调用）
    bool upsertConversation(int peer_type, qint64 peer_id, const QString &name);

private:
    bool initSchema();
    QString filePath(qint64 user_id) const;

    // 当前库的表结构和代码对不上（对不上就备份重建，不做 ALTER）
    bool schemaIsOutdated(QSqlDatabase &db) const;

private:
    bool m_open = false;
    QString m_connectionName;
};

#endif // LOCALSTORE_H
