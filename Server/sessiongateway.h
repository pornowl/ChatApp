#pragma once

#include "messagestream.h"
#include <QDeadlineTimer>
#include <QHash>
#include <QTcpSocket>

struct ClientInfo
{
    MessageStream input;
    // 只有聊天连接进入在线用户表。任一连接关闭时同步解除双向关联。
    QTcpSocket *fileOwner = nullptr;
    QTcpSocket *fileSocket = nullptr;
    QString fileTicketHash;
    QDeadlineTimer fileTicketExpiry;
    bool readScheduled = false;
    qint64 m_user_id = 0;   // 唯一身份（users.user_id），路由消息只认它
    QString m_account;      // 账号：只是展示快照，用户改名后会过期
    QString m_nickname;     // 昵称：同上
    QTcpSocket *m_sc = nullptr;   // 用户socket
    // 本次连接补发的批次边界，持久投递进度只由 ACK 更新。
    qint64 directBatchEnd = 0;
    qint64 groupBatchEnd = 0;
    qint64 receiptBatchEnd = 0;
    bool m_auth_pending = false;  // 登录/注册的哈希还在线程池里算
    qint64 m_last_activity_ms = 0; // 最近一次收发时间（空闲超时用）
};

// 业务服务只依赖会话和发送能力，连接的创建、回收与背压仍由 ChatServer 负责。
class SessionGateway
{
public:
    virtual ~SessionGateway() = default;
    virtual void sendMessage(QTcpSocket *socket, const Protocol::MessageData &message) = 0;
    virtual bool sendFrame(QTcpSocket *socket, const QByteArray &frame, bool touch = true) = 0;

    bool connected(QTcpSocket *socket) const { return m_clients.contains(socket); }
    ClientInfo &session(QTcpSocket *socket)
    {
        auto it = m_clients.find(socket);
        Q_ASSERT(it != m_clients.end());
        return it.value();
    }

    QTcpSocket *findSocketByUserId(qint64 id) const
    {
        auto *socket = m_socket_by_user.value(id);
        return id > 0 && connected(socket) ? socket : nullptr;
    }

    void bindUser(qint64 id, QTcpSocket *socket) { m_socket_by_user.insert(id, socket); }

protected:
    QHash<QTcpSocket*, ClientInfo> m_clients;   // 连接 -> 会话信息
    QHash<qint64, QTcpSocket*> m_socket_by_user; // user_id -> 在线连接（O(1) 反查）

};
