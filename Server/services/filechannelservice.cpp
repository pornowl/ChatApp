#include "filechannelservice.h"
#include "tokens.h"

using Type = Protocol::MessageType;

FileChannelService::Action FileChannelService::route(QTcpSocket *socket, const Protocol::MessageData &msg)
{
    auto &client = m_gateway.session(socket);
    if (client.fileOwner)
    {
        if (!Protocol::isFileRequest(msg.type)
            || m_gateway.findSocketByUserId(client.m_user_id) != client.fileOwner
            || m_gateway.session(client.fileOwner).fileSocket != socket)
            return Action::Disconnect;
        return Action::Dispatch;
    }

    if (msg.type == Type::File_channel_ticket)
    {
        if (msg.request_id.isEmpty() || m_gateway.findSocketByUserId(client.m_user_id) != socket)
        {
            // 重连登录尚未完成时，只拒绝文件连接申请，不打断聊天登录。
            m_gateway.sendMessage(socket, {msg.type, msg.request_id, {{"ok", false}}});
            return Action::Handled;
        }
        const auto ticket = TokenStore::generateToken();
        client.fileTicketHash = TokenStore::hash(ticket);
        client.fileTicketExpiry = QDeadlineTimer(30000);
        m_gateway.sendMessage(socket, {msg.type, msg.request_id,
            {{"uid", client.m_user_id}, {"ticket", ticket}}});
        return Action::Handled;
    }

    if (msg.type == Type::File_channel_bind)
    {
        const auto uid = msg.data.value("uid").toInteger();
        const auto ticket = msg.data.value("ticket").toString();
        auto *owner = m_gateway.findSocketByUserId(uid);
        if (client.m_user_id || client.m_auth_pending || !owner || msg.request_id.isEmpty() || ticket.isEmpty())
            return Action::Disconnect;
        auto &chat = m_gateway.session(owner);
        if (chat.fileTicketExpiry.hasExpired() || chat.fileTicketHash.isEmpty()
            || chat.fileTicketHash != TokenStore::hash(ticket))
            return Action::Disconnect;

        chat.fileTicketHash.clear();
        auto *previous = chat.fileSocket;
        chat.fileSocket = socket;
        client.fileOwner = owner;
        client.m_user_id = uid;
        if (previous)
            previous->abort();
        m_gateway.sendMessage(socket, {msg.type, msg.request_id, {{"ok", true}}});
        return Action::Handled;
    }

    if (Protocol::isFileRequest(msg.type))
    {
        const Protocol::OperationResult result{false, QStringLiteral("文件传输需要独立连接，请升级客户端")};
        m_gateway.sendMessage(socket, {Type::Operation_result, msg.request_id, result.toJson()});
        return Action::Handled;
    }
    // 已绑定的身份不得通过同一条连接切换账号。
    if (client.m_user_id > 0 && msg.type == Type::Login)
        return Action::Disconnect;
    return Action::Dispatch;
}

QTcpSocket *FileChannelService::detach(QTcpSocket *socket)
{
    auto &client = m_gateway.session(socket);
    if (client.fileOwner && m_gateway.connected(client.fileOwner))
    {
        auto &owner = m_gateway.session(client.fileOwner);
        if (owner.fileSocket == socket)
            owner.fileSocket = nullptr;
    }
    client.fileTicketHash.clear();
    return client.fileSocket;
}
