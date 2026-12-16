// 群聊核心：成员关系/群列表/成员详情、群消息、离线群消息。
#include "groupservice.h"
#include "repositories/grouprepository.h"
#include "repositories/groupmessagerepository.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>

// 群详情：群信息 + 成员（群主排第一，其余按入群时间）
bool GroupService::buildGroupMemberList(qint64 group_id, Protocol::GroupMemberListResult &res)
{
    if (!GroupRepository::buildGroupMemberList(group_id, res))
        return false;
    for (auto &member : res.members)
        member.online = m_gateway.findSocketByUserId(member.user_id) != nullptr;
    return true;
}

void GroupService::sendGroupMemberList(QTcpSocket *sc, qint64 group_id)
{
    const qint64 me = m_gateway.session(sc).m_user_id;
    Protocol::GroupMemberListResult res;

    if (me <= 0 || !GroupRepository::isGroupMember(group_id, me))
    {
        res.group_id = group_id;
        res.ok = false;
        res.err = QStringLiteral("你不在这个群里");
    }
    else if (!buildGroupMemberList(group_id, res))
    {
        res.group_id = group_id;
        res.ok = false;
        res.err = QStringLiteral("服务端读取成员失败");
    }
    else
    {
        res.ok = true;
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_member_list_result;
    out.data = res.toJson();
    m_gateway.sendMessage(sc, out);
}

// 群成员有变化（有人进群 / 改了群内昵称）时，给所有在线成员广播最新详情。
// 详情只查一次、只序列化一次，避免 O(成员数) 次数据库查询。
void GroupService::pushGroupMemberList(qint64 group_id)
{
    Protocol::GroupMemberListResult res;
    if (!buildGroupMemberList(group_id, res))
        return;

    res.ok = true;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_member_list_result;
    out.data = res.toJson();

    const QByteArray frame = Protocol::pack(out);
    for (const Protocol::GroupMemberInfo &m : res.members)
    {
        if (QTcpSocket *sc = m_gateway.findSocketByUserId(m.user_id))
            m_gateway.sendFrame(sc, frame);
    }
}

void GroupService::sendGroupListResult(QTcpSocket *sc, const Protocol::GroupListResponse &list)
{
    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_list_result;
    out.data = list.toJson();
    m_gateway.sendMessage(sc, out);
}

// 成员数 / 群名变了：给所有在线成员推一份最新群列表（会话标题、群列表都靠它）。
// 所有成员的群列表只批量查一次，再按用户分别发送。
void GroupService::pushGroupListToMembers(qint64 group_id)
{
    const QList<qint64> ids = GroupRepository::groupMemberIds(group_id);
    if (ids.isEmpty())
        return;

    const QHash<qint64, Protocol::GroupListResponse> lists = GroupRepository::buildGroupLists(ids);
    for (qint64 id : ids)
    {
        if (QTcpSocket *sc = m_gateway.findSocketByUserId(id))
            sendGroupListResult(sc, lists.value(id));
    }
}

// 群名改了：广播给所有在线成员（详情页标题跟着变）
void GroupService::pushGroupRename(qint64 group_id, const QString &name, const QString &avatar)
{
    Protocol::GroupRenameResult res;
    res.ok = true;
    res.group_id = group_id;
    res.name = name;
    res.avatar = avatar;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_rename_result;
    out.data = res.toJson();

    const QByteArray frame = Protocol::pack(out);
    for (qint64 id : GroupRepository::groupMemberIds(group_id))
    {
        if (QTcpSocket *sc = m_gateway.findSocketByUserId(id))
            m_gateway.sendFrame(sc, frame);
    }
}

void GroupService::sendGroupList(QTcpSocket *sc)
{
    const qint64 me = m_gateway.session(sc).m_user_id;
    if (me <= 0)
        return;

    const QHash<qint64, Protocol::GroupListResponse> lists = GroupRepository::buildGroupLists({me});
    sendGroupListResult(sc, lists.value(me));
}

void GroupService::handleGroupChatMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    SqlScope sql_scope(QStringLiteral("group.chat"));

    auto req = Protocol::GroupChatRequest::fromJson(msg.data);
    const ClientInfo &me = m_gateway.session(sc);
    if (!req || me.m_user_id <= 0)
        return;

    if (!GroupRepository::isGroupMember(req->group_id, me.m_user_id))
    {
        LOG_DEBUG() << "非群成员发群消息:" << me.m_user_id << "group" << req->group_id;
        return;
    }

    Protocol::GroupChatPush push;
    push.group_id      = req->group_id;
    push.from_id       = me.m_user_id;
    push.text          = req->text;
    push.kind          = req->kind;
    push.file_name     = req->file_name;
    push.file_size     = req->file_size;
    push.ts            = QDateTime::currentMSecsSinceEpoch();
    push.request_id    = msg.request_id;

    qint64 msg_id = 0;
    const QString memo_key = msg.request_id.isEmpty()
                                 ? QString()
                                 : QStringLiteral("%1|%2").arg(me.m_user_id).arg(msg.request_id);

    // 超时重试复用 request_id：不重复落库，只复用原消息再推送一次
    if (!memo_key.isEmpty())
    {
        const auto memo = m_group_request_memos.constFind(memo_key);
        if (memo != m_group_request_memos.constEnd())
        {
            msg_id = memo->msg_id;
            push.ts = memo->ts;
        }
    }

    // 先找出在线成员（反查表 O(1)），离线成员的游标不动
    QList<qint64> online_ids;
    QList<QTcpSocket *> recipients;

    const auto members = GroupRepository::groupMemberIds(req->group_id);
    if (members.isEmpty())
        return;
    for (qint64 member_id : members)
    {
        if (auto *member_sc = m_gateway.findSocketByUserId(member_id))
        {
            online_ids.append(member_id);
            recipients.append(member_sc);
        }
    }

    if (msg_id <= 0)
    {
        msg_id = GroupMessageRepository::save(req->group_id, me.m_user_id, req->text,
                                              req->kind, push.ts, online_ids);
        if (msg_id <= 0)
            return;

        if (!memo_key.isEmpty())
            m_group_request_memos.insert(memo_key, RequestMemo{msg_id, push.ts,
                                                                QDateTime::currentMSecsSinceEpoch()});
    }

    push.msg_id = msg_id;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Group_chat;
    out.data = push.toJson();

    const QByteArray frame = Protocol::pack(out);
    if (frame.isEmpty())
        return;

    // 同一份序列化结果发给所有在线成员
    for (QTcpSocket *member_sc : recipients)
        m_gateway.sendFrame(member_sc, frame);
}

void GroupService::handleGroupMemberListMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::GroupMemberListRequest::fromJson(msg.data);
    if (!req)
        return;

    sendGroupMemberList(sc, req->group_id);
}

void GroupService::deliverOfflineGroupMessages(QTcpSocket *sc, qint64 user_id)
{
    // 各个群独立记录离线补发进度
    const auto list = GroupMessageRepository::cursors(user_id);

    int total = 0;

    for (const auto &g : list)
    {
        qint64 last = g.last_msg_id;

        // 分批取，避免一次把几万条都读进内存
        for (int guard = 0; guard < 1000; ++guard)
        {
            const auto batch = GroupMessageRepository::after(g.group_id, last);
            if (batch.isEmpty())
                break;
            for (const auto &push : batch)
            {
                Protocol::MessageData out;
                out.type = Protocol::MessageType::Group_chat;
                out.data = push.toJson();
                m_gateway.sendMessage(sc, out);

                ++total;
            }

            const auto max_id = batch.last().msg_id;

            // 这一批都发出去了才推进游标：中途断线最多重发一批，客户端按 (peer_type, server_id) 去重
            if (!GroupMessageRepository::advance(g.group_id, user_id, max_id))
                break;

            last = max_id;
        }
    }

    if (total > 0)
        LOG_DEBUG() << "给 user_id=" << user_id << "补发了" << total << "条群消息";
}
