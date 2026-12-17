#ifndef MESSAGESTORE_H
#define MESSAGESTORE_H

#include "repositories/messageinsert.h"
#include "protocol.h"
#include <QString>
#include <QList>
#include <QtGlobal>

// 一条已落库的消息（含发送者当前的账号/昵称，供补发时展示）
struct StoredMessage
{
    qint64  msg_id = 0;
    qint64  from_id = 0;
    qint64  to_id = 0;
    QString body;
    int     kind = 0;            // 0=文本 1=图片（body 是 base64）
    qint64  created_at = 0;      // 服务端时间（毫秒）
    QString from_account;        // JOIN users 拿到的当前值
    QString from_nickname;
    QString file_name;
    qint64  file_size = 0;
};

// 消息表：服务端唯一的消息落库入口。
// 所有方法都用默认数据库连接（chatserver 在 initServer 里 addDatabase("QSQLITE")）。
class MessageStore
{
public:
    // 建表和索引；返回 false 表示初始化失败
    static bool init();

    static MessageSaveResult saveOnce(const MessageWrite &message);

    // 存一条消息，返回服务端分配的 msg_id；失败返回 0
    static qint64 save(qint64 from_id, qint64 to_id, const QString &body, qint64 created_at,
                       int kind = 0);

    // 取某个用户所有未投递消息（按 msg_id 升序）
    static QList<StoredMessage> undelivered(qint64 to_id, int limit = -1, qint64 after = 0, bool *ok = nullptr);

    static bool acknowledge(qint64 recipient, qint64 id, int state, int *effective = nullptr);
    static QList<Protocol::MessageStatus> receipts(qint64 sender, int limit, qint64 after = 0, bool *ok = nullptr);
    static bool confirmReceipt(qint64 sender, qint64 id, int state);

    // 标记已投递（登录补发 / 在线转发完成后调用）
    static bool markDelivered(const QList<qint64> &msg_ids);
    static bool markDelivered(qint64 msg_id);

    // 更新消息状态：1=已发送 2=已送达 3=已读
    static bool markState(qint64 msg_id, int state);
    static qint64 senderId(qint64 messageId);
};

#endif // MESSAGESTORE_H
