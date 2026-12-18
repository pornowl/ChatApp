#pragma once

#include "protocol.h"
#include <array>

class QTcpSocket;

// 只登记客户端可发起的请求。未登记的消息类型直接忽略。
template<class Receiver>
class RequestDispatcher
{
    using Type = Protocol::MessageType;
    using Handler = void (*)(Receiver &, QTcpSocket *, const Protocol::MessageData &);
    struct Route {
        Type type;
        Handler handler;
    };

#define SERVER_ROUTE(type, service, method) \
    {Type::type, [](Receiver &services, QTcpSocket *socket, const Protocol::MessageData &msg) { \
        services.service.method(socket, msg); \
    }}

    static constexpr Route routes[] = {
        SERVER_ROUTE(Register, auth, handleRegisterMsg),
        SERVER_ROUTE(Login, auth, handleLoginMsg),
        SERVER_ROUTE(Account_check, auth, handleAccountCheckMsg),

        SERVER_ROUTE(Friend_list, friends, handleFriendListMsg),
        SERVER_ROUTE(Friend_search, friends, handleFriendSearchMsg),
        SERVER_ROUTE(Friend_request, friends, handleFriendRequestMsg),
        SERVER_ROUTE(Friend_request_reply, friends, handleFriendRequestReplyMsg),
        SERVER_ROUTE(Friend_request_list, friends, handleFriendRequestListMsg),
        SERVER_ROUTE(Friend_delete, friends, handleFriendDeleteMsg),
        SERVER_ROUTE(Friend_settings_update, friends, handleFriendSettingsMsg),
        SERVER_ROUTE(Friend_profile, friends, handleFriendProfileMsg),

        SERVER_ROUTE(Single_chat, messages, handleSingleChatMsg),
        SERVER_ROUTE(Message_status, messages, handleMessageStatusMsg),

        SERVER_ROUTE(Profile_update, profile, handleProfileUpdateMsg),
        SERVER_ROUTE(Typing, profile, handleTypingMsg),

        SERVER_ROUTE(Group_create, groups, handleGroupCreateMsg),
        SERVER_ROUTE(Group_search, groups, handleGroupSearchMsg),
        SERVER_ROUTE(Group_join, groups, handleGroupJoinMsg),
        SERVER_ROUTE(Group_request_list, groups, handleGroupRequestListMsg),
        SERVER_ROUTE(Group_request_reply, groups, handleGroupRequestReplyMsg),
        SERVER_ROUTE(Group_list, groups, handleGroupListMsg),
        SERVER_ROUTE(Group_chat, groups, handleGroupChatMsg),
        SERVER_ROUTE(Group_member_list, groups, handleGroupMemberListMsg),
        SERVER_ROUTE(Group_nickname_set, groups, handleGroupNicknameSetMsg),
        SERVER_ROUTE(Group_rename, groups, handleGroupRenameMsg),
        SERVER_ROUTE(Group_invite, groups, handleGroupInviteMsg),
        SERVER_ROUTE(Group_leave, groups, handleGroupLeaveMsg),
        SERVER_ROUTE(Group_remove_member, groups, handleGroupRemoveMemberMsg),
        SERVER_ROUTE(Group_transfer_owner, groups, handleGroupTransferOwnerMsg),
        SERVER_ROUTE(Group_dissolve, groups, handleGroupDissolveMsg),

        SERVER_ROUTE(File_upload_begin, files, handleFileUploadBeginMsg),
        SERVER_ROUTE(File_upload_chunk, files, handleFileUploadChunkMsg),
        SERVER_ROUTE(File_download, files, handleFileDownloadMsg),
    };
#undef SERVER_ROUTE

    // 编译期构造索引，重复注册会导致常量表达式求值失败。
    static constexpr auto buildTable()
    {
        std::array<Handler, static_cast<std::size_t>(Type::Count)> table{};
        for (const auto &route : routes) {
            auto &slot = table.at(static_cast<std::size_t>(route.type));
            if (slot)
                throw "Duplicate request type";
            slot = route.handler;
        }
        return table;
    }

public:
    static bool dispatch(Receiver &receiver, QTcpSocket *socket, const Protocol::MessageData &msg)
    {
        static constexpr auto handlers = buildTable();
        const auto index = static_cast<std::size_t>(msg.type);
        if (index >= handlers.size() || !handlers[index])
            return false;

        handlers[index](receiver, socket, msg);
        return true;
    }
};
