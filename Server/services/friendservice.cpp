// 好友列表、申请与设置。
#include "friendservice.h"
#include "messagewriteerror.h"
#include "repositories/friendrepository.h"
#include "repositories/userrepository.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>

void FriendService::deliverPendingFriendRequests(QTcpSocket *sc, qint64 user_id)
{
    int count = 0;
    bool ok = false;
    const auto requests = FriendRepository::pendingRequests(user_id, &ok);
    if (!ok)
        return reportOperationError(m_gateway, sc, {}, QStringLiteral("好友申请读取失败，请稍后刷新"));
    for (const auto &push : requests)
    {
        Protocol::MessageData out;
        out.type = Protocol::MessageType::Friend_request_push;
        out.data = push.toJson();
        m_gateway.sendMessage(sc, out);
        ++count;
    }

    if (count > 0)
        LOG_DEBUG() << "给 user_id=" << user_id << "补推了" << count << "条好友申请";
}

void FriendService::handleFriendListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    Q_UNUSED(msg);
    sendFriendList(sc);
}

void FriendService::sendFriendList(QTcpSocket *sc)
{
    const qint64 user_id = m_gateway.session(sc).m_user_id;
    if (user_id == 0)
    {
        LOG_DEBUG() << "未登录的连接请求好友列表";
        return;
    }

    auto friends = FriendRepository::list(user_id);
    if (!friends)
        return reportOperationError(m_gateway, sc, {}, QStringLiteral("好友列表加载失败，请稍后刷新"));
    Protocol::FriendListResponse friend_list;
    friend_list.friends = std::move(*friends);
    for (auto &info : friend_list.friends)
        info.online = m_gateway.findSocketByUserId(info.id) != nullptr;

    Protocol::MessageData send_data;
    send_data.type = Protocol::MessageType::Friend_list;
    send_data.data = friend_list.toJson();

    m_gateway.sendMessage(sc, send_data);
}

void FriendService::handleFriendSearchMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    SqlScope sql_scope(QStringLiteral("friend.search"));

    const qint64 me = m_gateway.session(sc).m_user_id;
    Protocol::FriendSearchResult result;

    auto req = Protocol::FriendSearchRequest::fromJson(msg.data);
    const QString keyword = req ? req->keyword.trimmed() : QString();

    if (me > 0 && !keyword.isEmpty())
        result.users = FriendRepository::search(me, keyword);

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_search_result;
    out.request_id = msg.request_id;
    out.data = result.toJson();
    m_gateway.sendMessage(sc, out);
}

void FriendService::handleFriendRequestMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendRequestMsg::fromJson(msg.data);
    Protocol::OperationResult res;
    const ClientInfo &me = m_gateway.session(sc);

    QString target_account;
    QString target_nickname;

    if (!req || me.m_user_id <= 0)
    {
        res.ok = false;
        res.message = QStringLiteral("请求格式非法");
    }
    else if (req->to_id == me.m_user_id)
    {
        res.ok = false;
        res.message = QStringLiteral("不能添加自己为好友");
    }
    else
    {
        const auto target = UserRepository::profile(req->to_id);
        if (!target)
        {
            res.ok = false;
            res.message = QStringLiteral("账号不存在");
        }
        else
        {
            target_account = target->account;
            target_nickname = target->nickname;
            const bool already_friend = FriendRepository::areFriends(me.m_user_id, req->to_id);
            const bool pending = FriendRepository::hasPendingRequest(me.m_user_id, req->to_id);

            if (already_friend)
            {
                res.ok = false;
                res.message = QStringLiteral("你们已经是好友了");
            }
            else if (pending)
            {
                res.ok = false;
                res.message = QStringLiteral("已经发过申请，等待对方处理");
            }
            else
            {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (!FriendRepository::createRequest(me.m_user_id, req->to_id, now, req->message))
                {
                    res.ok = false;
                    res.message = QStringLiteral("服务端保存申请失败");
                }
                else
                {
                    res.ok = true;
                    res.message = QStringLiteral("好友申请已发送");

                    // 对方在线就立刻推给他
                    if (QTcpSocket *target = m_gateway.findSocketByUserId(req->to_id))
                    {
                        Protocol::FriendRequestPush push;
                        push.from_id = me.m_user_id;
                        push.from_account = me.m_account;
                        push.from_nickname = me.m_nickname;
                        push.message = req->message;
                        push.ts = now;

                        Protocol::MessageData out;
                        out.type = Protocol::MessageType::Friend_request_push;
                        out.data = push.toJson();
                        m_gateway.sendMessage(target, out);
                    }
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Operation_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

// 拉取待处理的好友申请（打开“好友申请”页时用；登录时另外会主动补推一次）
void FriendService::handleFriendRequestListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    const qint64 me = m_gateway.session(sc).m_user_id;
    if (me <= 0)
        return;

    Protocol::FriendRequestList list;
    bool ok = false;
    list.requests = FriendRepository::pendingRequests(me, &ok);
    if (!ok)
        return reportOperationError(m_gateway, sc, msg.request_id, QStringLiteral("好友申请读取失败，请稍后刷新"));

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_request_list_result;
    out.request_id = msg.request_id;
    out.data = list.toJson();
    m_gateway.sendMessage(sc, out);
}

void FriendService::handleFriendRequestReplyMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto reply = Protocol::FriendRequestReply::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);
    if (!reply || me.m_user_id <= 0)
        return;

    // 只处理仍处于待处理状态的申请
    if (!FriendRepository::reply(reply->from_id, me.m_user_id, reply->accept))
    {
        reportOperationError(m_gateway, sc, msg.request_id, QStringLiteral("好友申请未处理，请刷新后重试"));
        if (m_gateway.connected(sc))
            handleFriendRequestListMsg(sc, msg);
        return;
    }

    if (reply->accept)
    {
        // 两边都刷新好友列表
        sendFriendList(sc);
        if (QTcpSocket *peer = m_gateway.findSocketByUserId(reply->from_id))
            sendFriendList(peer);
    }

    // 给申请者一个结果提示
    if (QTcpSocket *peer = m_gateway.findSocketByUserId(reply->from_id))
    {
        Protocol::OperationResult res;
        res.ok = reply->accept;
        res.message = reply->accept
                          ? QStringLiteral("%1 同意了好友申请").arg(me.m_nickname)
                          : QStringLiteral("%1 拒绝了好友申请").arg(me.m_nickname);

        Protocol::MessageData out;
        out.type = Protocol::MessageType::Operation_result;
        out.data = res.toJson();
        m_gateway.sendMessage(peer, out);
    }
}

void FriendService::handleFriendDeleteMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendDeleteRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::FriendDeleteResult res;
    res.to_id = req ? req->to_id : 0;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else if (req->to_id <= 0 || req->to_id == me.m_user_id)
    {
        res.err = QStringLiteral("好友不存在");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("friend.delete"));

        if (!FriendRepository::areFriends(me.m_user_id, req->to_id))
        {
            res.err = QStringLiteral("你们还不是好友");
        }
        else
        {
            if (FriendRepository::remove(me.m_user_id, req->to_id))
                res.ok = true;
            else
                res.err = QStringLiteral("删除好友失败，请稍后重试");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_delete_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void FriendService::handleFriendProfileMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendProfileRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::FriendProfileResult res;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else
    {
        res.uid = req->uid;
        SqlScope sql_scope(QStringLiteral("friend.profile"));

        if (auto profile = FriendRepository::profile(me.m_user_id, req->uid))
        {
            res.ok = true;
            res.profile = *profile;
            res.profile.online = (m_gateway.findSocketByUserId(res.profile.id) != nullptr);
        }
        else
        {
            res.err = QStringLiteral("好友资料不存在");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_profile_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

void FriendService::handleFriendSettingsMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FriendSettingsRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::FriendSettingsResult res;
    res.uid = req ? req->uid : 0;

    if (!req)
    {
        res.err = QStringLiteral("请求格式错误");
    }
    else if (me.m_user_id <= 0)
    {
        res.err = QStringLiteral("未登录");
    }
    else if (req->remark.size() > 32)
    {
        res.err = QStringLiteral("备注最多 32 个字符");
    }
    else
    {
        if (FriendRepository::updateSettings(me.m_user_id, *req))
        {
            res.ok = true;
            res.remark = req->remark;
            res.muted = req->muted;
            res.blocked = req->blocked;
        }
        else
        {
            res.err = QStringLiteral("好友不存在");
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Friend_settings_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}
