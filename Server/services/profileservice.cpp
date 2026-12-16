// 个人资料、在线状态、正在输入
#include "profileservice.h"
#include "repositories/userrepository.h"
#include "repositories/friendrepository.h"
#include "repositories/grouprepository.h"
#include "groupservice.h"
#include "logger.h"
#include "accountrules.h"

#include <QDateTime>

void ProfileService::broadcastPresence(qint64 user_id, bool online)
{
    if (user_id <= 0)
        return;

    Protocol::PresenceUpdate event;
    event.uid = user_id;
    event.online = online;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Presence_update;
    out.data = event.toJson();

    const QByteArray frame = Protocol::pack(out);
    if (frame.isEmpty())
        return;

    for (qint64 peer : UserRepository::relatedUserIds(user_id))
    {
        if (QTcpSocket *sc = m_gateway.findSocketByUserId(peer))
            m_gateway.sendFrame(sc, frame, false);
    }
}

void ProfileService::broadcastProfileUpdated(qint64 user_id)
{
    const auto profile = UserRepository::profile(user_id);
    if (!profile)
        return;

    Protocol::ProfileUpdated event;
    event.uid = user_id;
    event.account = profile->account;
    event.nickname = profile->nickname;
    event.avatar = profile->avatar;
    event.signature = profile->signature;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Profile_updated;
    out.data = event.toJson();

    const QByteArray frame = Protocol::pack(out);
    if (!frame.isEmpty())
    {
        for (qint64 peer : UserRepository::relatedUserIds(user_id))
        {
            if (QTcpSocket *sc = m_gateway.findSocketByUserId(peer))
                m_gateway.sendFrame(sc, frame, false);
        }
    }

    // 所有所在群的成员资料版本递增并广播最新快照
    const auto group_ids = GroupRepository::groupsForUser(user_id);

    for (qint64 group_id : group_ids)
    {
        GroupRepository::bumpGroupProfileVersion(group_id);
        m_groups.pushGroupMemberList(group_id);
        m_groups.pushGroupListToMembers(group_id);
    }
}

void ProfileService::handleProfileUpdateMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::ProfileUpdateRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);

    Protocol::ProfileUpdateResult res;
    res.uid = me.m_user_id;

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
        const AccountRules::CheckResult nickname_check =
            AccountRules::checkNickname(req->nickname);
        if (!nickname_check.ok)
        {
            res.err = nickname_check.error;
        }
        else if (req->signature.size() > 100)
        {
            res.err = QStringLiteral("签名最多 100 个字符");
        }
        else if (req->avatar.size() > 512 * 1024)
        {
            res.err = QStringLiteral("头像数据过大");
        }
        else
        {
            const QString requested_account = req->account.trimmed();
            const QString new_account = requested_account.isEmpty()
                                            ? me.m_account
                                            : requested_account;
            const AccountRules::CheckResult account_check =
                AccountRules::checkAccount(new_account);
            bool account_ok = account_check.ok;
            if (!account_ok)
            {
                res.err = account_check.error;
            }
            else if (new_account != me.m_account)
            {
                if (UserRepository::accountTaken(new_account, me.m_user_id))
                {
                    res.err = QStringLiteral("账号已被占用");
                    account_ok = false;
                }
            }

            if (account_ok)
            {
                if (UserRepository::updateProfile(me.m_user_id, {account_check.value,
                        nickname_check.value, req->avatar, req->signature}))
                {
                    m_gateway.session(sc).m_account = account_check.value;
                    m_gateway.session(sc).m_nickname = nickname_check.value;
                    res.ok = true;
                    res.account = account_check.value;
                    res.nickname = nickname_check.value;
                    res.signature = req->signature;
                    res.avatar = req->avatar;
                }
                else
                {
                    res.err = QStringLiteral("资料保存失败");
                }
            }
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Profile_update_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);

    if (res.ok)
        broadcastProfileUpdated(me.m_user_id);
}

void ProfileService::handleTypingMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::TypingEvent::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);
    if (!req || me.m_user_id <= 0)
        return;

    if (req->peer_type == 0)
    {
        if (FriendRepository::blocked(me.m_user_id, req->peer_id).value_or(true))
            return;

        if (QTcpSocket *target = m_gateway.findSocketByUserId(req->peer_id))
        {
            Protocol::TypingEvent event;
            event.from_id = me.m_user_id;
            event.peer_type = 0;
            event.peer_id = me.m_user_id;
            event.typing = req->typing;
            Protocol::MessageData out;
            out.type = Protocol::MessageType::Typing;
            out.data = event.toJson();
            m_gateway.sendMessage(target, out);
        }
        return;
    }

    if (req->peer_type == 1 && GroupRepository::isGroupMember(req->peer_id, me.m_user_id))
    {
        Protocol::TypingEvent event;
        event.from_id = me.m_user_id;
        event.peer_type = 1;
        event.peer_id = req->peer_id;
        event.typing = req->typing;
        Protocol::MessageData out;
        out.type = Protocol::MessageType::Typing;
        out.data = event.toJson();
        const QByteArray frame = Protocol::pack(out);
        if (frame.isEmpty())
            return;

        for (qint64 member_id : GroupRepository::groupMemberIds(req->peer_id))
        {
            if (member_id == me.m_user_id)
                continue;
            if (QTcpSocket *member = m_gateway.findSocketByUserId(member_id))
                m_gateway.sendFrame(member, frame, false);
        }
    }
}
