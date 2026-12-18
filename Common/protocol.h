#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <QString>
#include <QJsonObject>
#include <QJsonDocument>
#include <QtEndian>
#include <optional>
#include <QList>
#include <QJsonArray>
#include <iterator>   // std::size
#include <cstddef>    // std::size_t


namespace Field {
inline constexpr const char* ACCOUNT   = "account";
inline constexpr const char* EXISTS    = "exists";   // 账号是否已经注册
inline constexpr const char* PASSWORD  = "password";  // 客户端 SHA-256 后的密码，网络上不传明文
inline constexpr const char* TOKEN     = "token";     // 登录成功后签发的会话令牌；只存哈希
inline constexpr const char* NICKNAME  = "nickname";
inline constexpr const char* RES    = "res";
inline constexpr const char* ERR    = "err";
inline constexpr const char* TEXT   = "text";
inline constexpr const char* KIND   = "kind";      // 消息种类：0=文本 1=图片（text 里是 base64） 2=文件（text 是 file_id）

// 文件服务
inline constexpr const char* FILE_ID   = "file_id";
inline constexpr const char* FILE_NAME = "file_name";
inline constexpr const char* FILE_SIZE = "file_size";
inline constexpr const char* SEQ       = "seq";     // 分片序号，从 0 开始
inline constexpr const char* LAST      = "last";    // 最后一片
inline constexpr const char* DATA      = "data";    // 分片内容（base64）
inline constexpr const char* TOTAL     = "total";   // 总片数
inline constexpr const char* FRIENDLIST = "friend_list";

// 身份相关：uid 是客户端可见的唯一身份（当前等于 users.user_id），
// account / nickname 只是"展示用的当前快照"。
// 账号可以被修改，旧账号还会被释放给别人注册，所以线上寻址一律用 id。
inline constexpr const char* ID      = "id";        // 好友列表里的 users.user_id
inline constexpr const char* UID     = "uid";        // 客户端可见的用户唯一标识（当前就是 users.user_id）
inline constexpr const char* FROM_ID = "from_id";   // 消息发送者 id
inline constexpr const char* TO_ID   = "to_id";     // 消息接收者 id
inline constexpr const char* MSG_ID  = "msg_id";    // 服务端分配的消息 id
inline constexpr const char* TS      = "ts";        // 服务端时间（毫秒）
inline constexpr const char* OFFLINE = "offline";   // 是否为补发的离线消息
inline constexpr const char* STATE   = "state";     // 消息状态：1=已发送 2=已送达 3=已读
inline constexpr const char* REQUEST_ID = "request_id";  // 客户端发的请求 id，用于关联回执

// 好友相关
inline constexpr const char* KEYWORD   = "keyword";     // 搜索关键字（账号或昵称）
inline constexpr const char* USERS     = "users";       // 搜索结果数组
inline constexpr const char* IS_FRIEND = "is_friend";   // 是否已经是好友
inline constexpr const char* REQUESTED = "requested";   // 是否已发过申请
inline constexpr const char* ACCEPT    = "accept";      // 是否同意好友申请
inline constexpr const char* MESSAGE   = "message";     // 申请附言 / 操作结果文本
inline constexpr const char* AVATAR    = "avatar";      // 头像文件名（客户端 qrc 里的资源，如 "03.png"）
inline constexpr const char* PROFILE_VERSION = "profile_version"; // 群成员资料快照版本
inline constexpr const char* SIGNATURE = "signature";  // 个性签名
inline constexpr const char* ONLINE    = "online";     // 是否在线
inline constexpr const char* REMARK    = "remark";     // 好友备注
inline constexpr const char* MUTED     = "muted";      // 免打扰
inline constexpr const char* BLOCKED   = "blocked";    // 是否拉黑
inline constexpr const char* TYPING    = "typing";     // 正在输入
inline constexpr const char* PEER_TYPE = "peer_type";  // 0=好友 1=群
inline constexpr const char* PEER_ID   = "peer_id";    // 会话 id（好友 uid 或群 id）
inline constexpr const char* PROFILE   = "profile";    // 用户资料对象

// 群聊相关
inline constexpr const char* GROUP_ID     = "group_id";
inline constexpr const char* GROUP_DISSOLVED = "group_dissolved";
inline constexpr const char* GROUP_NAME   = "group_name";
inline constexpr const char* MEMBER_COUNT = "member_count";
inline constexpr const char* JOINED       = "joined";      // 我是否已在群里
inline constexpr const char* GROUPS       = "groups";      // 群列表数组
inline constexpr const char* FOUND        = "found";       // 群是否存在

// 群详情
inline constexpr const char* MEMBERS        = "members";        // 群成员数组
inline constexpr const char* GROUP_NICKNAME = "group_nickname"; // 群内昵称（每个群各自一份）
inline constexpr const char* OWNER_ID       = "owner_id";       // 群主 user_id
inline constexpr const char* IS_OWNER       = "is_owner";       // 这个成员是不是群主
inline constexpr const char* JOINED_AT      = "joined_at";      // 入群时间（毫秒）
inline constexpr const char* ADDED          = "added";          // 邀请时是否直接入群（群主邀请）
}

namespace Protocol
{
using MsgHeaderType = quint32;    // 消息头类型
constexpr quint32 MAX_MESSAGE_SIZE = 1024 * 1024;

enum class MessageType : quint32
{
    Register = 0,
    Login,
    Account_check,          // 客户端 -> 服务端：注册前查账号是否已被占用
    Account_check_result,   // 服务端 -> 客户端：账号是否存在
    Logout,
    Single_chat,
    Group_chat,
    Change_icon,
    Friend_list,
    Message_status,     // 消息状态回执（已送达 / 已读）
    Friend_search,          // 客户端 -> 服务端：按账号/昵称搜索
    Friend_search_result,   // 服务端 -> 客户端：搜索结果
    Friend_request,         // 客户端 -> 服务端：发送好友申请
    Friend_request_push,    // 服务端 -> 客户端：收到别人的好友申请
    Friend_request_reply,   // 客户端 -> 服务端：同意/拒绝好友申请
    Friend_request_list,        // 客户端 -> 服务端：拉取待处理申请
    Friend_request_list_result, // 服务端 -> 客户端：待处理申请列表
    Friend_delete,              // 客户端 -> 服务端：删除好友
    Friend_delete_result,       // 服务端 -> 客户端：删除好友结果
    Friend_settings_update,     // 客户端 -> 服务端：备注/免打扰/黑名单
    Friend_settings_result,     // 服务端 -> 客户端：设置结果
    Friend_profile,             // 客户端 -> 服务端：按 uid 拉取好友资料
    Friend_profile_result,      // 服务端 -> 客户端：好友资料
    Profile_update,             // 客户端 -> 服务端：修改昵称/签名/头像
    Profile_update_result,      // 服务端 -> 客户端：修改结果
    Profile_updated,            // 服务端 -> 客户端：用户资料已更新
    Presence_update,            // 服务端 -> 客户端：在线状态
    Typing,                     // 双向：正在输入
    Operation_result,       // 服务端 -> 客户端：通用操作结果（res/err）
    Group_create,           // 客户端 -> 服务端：建群（只给群名）
    Group_create_result,    // 服务端 -> 客户端：群号
    Group_search,           // 客户端 -> 服务端：按群号查群
    Group_search_result,    // 服务端 -> 客户端：群信息
    Group_join,             // 客户端 -> 服务端：申请入群
    Group_request_push,     // 服务端 -> 群主：有人申请入群
    Group_request_reply,    // 群主 -> 服务端：同意/拒绝入群
    Group_request_list,     // 群主 -> 服务端：拉取待处理入群申请
    Group_request_list_result,
    Group_list,             // 客户端 -> 服务端：我加入的群
    Group_list_result,
    Group_member_list,          // 客户端 -> 服务端：群详情页要成员列表
    Group_member_list_result,   // 服务端 -> 客户端：群信息 + 成员列表（也用于成员/昵称变更后的广播）
    Group_nickname_set,         // 客户端 -> 服务端：改"我在本群的昵称"
    Group_nickname_result,      // 服务端 -> 客户端：改群内昵称的结果
    Group_rename,               // 客户端 -> 服务端：改群名
    Group_rename_result,        // 服务端 -> 客户端：改群名结果（成功后广播给全体成员）
    Group_invite,               // 客户端 -> 服务端：邀请好友进群（群主直接入群，其他人等群主审批）
    Group_invite_result,        // 服务端 -> 客户端：邀请结果
    Group_leave,                // 客户端 -> 服务端：退出群聊
    Group_leave_result,         // 服务端 -> 客户端：退群结果
    Group_remove_member,        // 群主 -> 服务端：移出群成员
    Group_remove_member_result, // 服务端 -> 客户端：移出成员结果
    Group_transfer_owner,       // 群主 -> 服务端：转移群主
    Group_transfer_owner_result,// 服务端 -> 客户端：转移群主结果
    Group_dissolve,             // 群主 -> 服务端：解散群聊
    Group_dissolve_result,      // 服务端 -> 客户端：解散结果（成功时广播给所有成员）
    File_upload_begin,      // 客户端 -> 服务端：开始传文件（名字 + 大小）
    File_upload_begin_result,
    File_upload_chunk,      // 客户端 -> 服务端：一个分片
    File_upload_result,     // 服务端 -> 客户端：全部到齐，落盘成功
    File_download,          // 客户端 -> 服务端：要一个文件
    File_download_chunk,    // 服务端 -> 客户端：分片下发
    File_channel_ticket,    // 已登录的聊天连接申请一次性凭证
    File_channel_bind,      // 独立 TLS 连接绑定文件通道
    /*   ...   */

    Count,              // 哨兵：新增类型必须加在 Count 之前，并同步 kMessageTypes
    Unknown = Count     // 解析不出类型时使用，不代表任何合法消息
};

inline bool isFileRequest(MessageType type)
{
    return type == MessageType::File_upload_begin || type == MessageType::File_upload_chunk
        || type == MessageType::File_download;
}

// 消息类型 <-> 线上字符串 的唯一来源。
// 新增 MessageType 时只需在这张表里加一行；漏加会被下面的 static_assert 在编译期拦下。
struct MessageTypeEntry
{
    MessageType type;
    const char *name;
};

inline constexpr MessageTypeEntry kMessageTypes[] = {
    {MessageType::Register,    "register"},
    {MessageType::Login,       "login"},
    {MessageType::Account_check,        "account_check"},
    {MessageType::Account_check_result, "account_check_result"},
    {MessageType::Logout,      "logout"},
    {MessageType::Single_chat, "single_chat"},
    {MessageType::Group_chat,  "group_chat"},
    {MessageType::Change_icon, "change_icon"},
    {MessageType::Friend_list, "friend_list"},
    {MessageType::Message_status, "message_status"},
    {MessageType::Friend_search, "friend_search"},
    {MessageType::Friend_search_result, "friend_search_result"},
    {MessageType::Friend_request, "friend_request"},
    {MessageType::Friend_request_push, "friend_request_push"},
    {MessageType::Friend_request_reply, "friend_request_reply"},
    {MessageType::Friend_request_list, "friend_request_list"},
    {MessageType::Friend_request_list_result, "friend_request_list_result"},
    {MessageType::Friend_delete, "friend_delete"},
    {MessageType::Friend_delete_result, "friend_delete_result"},
    {MessageType::Friend_settings_update, "friend_settings_update"},
    {MessageType::Friend_settings_result, "friend_settings_result"},
    {MessageType::Friend_profile, "friend_profile"},
    {MessageType::Friend_profile_result, "friend_profile_result"},
    {MessageType::Profile_update, "profile_update"},
    {MessageType::Profile_update_result, "profile_update_result"},
    {MessageType::Profile_updated, "profile_updated"},
    {MessageType::Presence_update, "presence_update"},
    {MessageType::Typing, "typing"},
    {MessageType::Operation_result, "operation_result"},
    {MessageType::Group_create, "group_create"},
    {MessageType::Group_create_result, "group_create_result"},
    {MessageType::Group_search, "group_search"},
    {MessageType::Group_search_result, "group_search_result"},
    {MessageType::Group_join, "group_join"},
    {MessageType::Group_request_push, "group_request_push"},
    {MessageType::Group_request_reply, "group_request_reply"},
    {MessageType::Group_request_list, "group_request_list"},
    {MessageType::Group_request_list_result, "group_request_list_result"},
    {MessageType::Group_list, "group_list"},
    {MessageType::Group_list_result, "group_list_result"},
    {MessageType::Group_member_list, "group_member_list"},
    {MessageType::Group_member_list_result, "group_member_list_result"},
    {MessageType::Group_nickname_set, "group_nickname_set"},
    {MessageType::Group_nickname_result, "group_nickname_result"},
    {MessageType::Group_rename, "group_rename"},
    {MessageType::Group_rename_result, "group_rename_result"},
    {MessageType::Group_invite, "group_invite"},
    {MessageType::Group_invite_result, "group_invite_result"},
    {MessageType::Group_leave, "group_leave"},
    {MessageType::Group_leave_result, "group_leave_result"},
    {MessageType::Group_remove_member, "group_remove_member"},
    {MessageType::Group_remove_member_result, "group_remove_member_result"},
    {MessageType::Group_transfer_owner, "group_transfer_owner"},
    {MessageType::Group_transfer_owner_result, "group_transfer_owner_result"},
    {MessageType::Group_dissolve, "group_dissolve"},
    {MessageType::Group_dissolve_result, "group_dissolve_result"},
    {MessageType::File_upload_begin, "file_upload_begin"},
    {MessageType::File_upload_begin_result, "file_upload_begin_result"},
    {MessageType::File_upload_chunk, "file_upload_chunk"},
    {MessageType::File_upload_result, "file_upload_result"},
    {MessageType::File_download, "file_download"},
    {MessageType::File_download_chunk, "file_download_chunk"},
    {MessageType::File_channel_ticket, "file_channel_ticket"},
    {MessageType::File_channel_bind, "file_channel_bind"},
};

static_assert(std::size(kMessageTypes) == static_cast<std::size_t>(MessageType::Count),
              "新增 MessageType 时必须在 kMessageTypes 中登记线上字符串");

struct RegisterRequest
{
    QString account;
    QString password;      // 已经过 PasswordHash::clientHash()，不是明文
    QString nickname;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::ACCOUNT] = account;
        obj[Field::PASSWORD] = password;
        obj[Field::NICKNAME] = nickname;
        return obj;
    }

    static std::optional<RegisterRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::ACCOUNT) || !obj[Field::ACCOUNT].isString())
            return std::nullopt;
        if (!obj.contains(Field::PASSWORD) || !obj[Field::PASSWORD].isString())
            return std::nullopt;
        if (!obj.contains(Field::NICKNAME) || !obj[Field::NICKNAME].isString())
            return std::nullopt;

        return RegisterRequest{obj[Field::ACCOUNT].toString(),
                               obj[Field::PASSWORD].toString(), obj[Field::NICKNAME].toString()};
    }
};

struct RegisterResponse
{
    bool ok = false;
    QString err;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        return obj;
    }

    static std::optional<RegisterResponse> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        if (!obj.contains(Field::ERR) || !obj[Field::ERR].isString())
            return std::nullopt;
        return RegisterResponse{obj[Field::RES].toBool(), obj[Field::ERR].toString()};
    }
};

struct LoginRequest
{
    QString account;
    QString password;   // password 是客户端 SHA-256 结果，不是明文
    QString token;      // 有 token 时可省略 password（断线重连）

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::ACCOUNT] = account;
        if (!password.isEmpty())
            obj[Field::PASSWORD] = password;
        if (!token.isEmpty())
            obj[Field::TOKEN] = token;
        return obj;
    }

    static std::optional<LoginRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::ACCOUNT) || !obj[Field::ACCOUNT].isString())
            return std::nullopt;

        const QString password = obj.contains(Field::PASSWORD) && obj[Field::PASSWORD].isString()
                                     ? obj[Field::PASSWORD].toString()
                                     : QString();
        const QString token = obj.contains(Field::TOKEN) && obj[Field::TOKEN].isString()
                                  ? obj[Field::TOKEN].toString()
                                  : QString();

        if (password.isEmpty() && token.isEmpty())
            return std::nullopt;

        return LoginRequest{obj[Field::ACCOUNT].toString(), password, token};
    }
};

struct LoginResponse
{
    bool ok = false;
    QString err;
    qint64 uid = 0;          // 当前用户的唯一标识（内部就是 users.user_id）
    QString nickname;
    QString avatar;          // 头像文件名，如 "03.png"
    QString signature;       // 个性签名
    QString token;           // 会话令牌；客户端断线重连时使用

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::NICKNAME] = nickname;
        obj[Field::AVATAR] = avatar;
        obj[Field::SIGNATURE] = signature;
        if (!token.isEmpty())
            obj[Field::TOKEN] = token;
        return obj;
    }

    static std::optional<LoginResponse> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        if (!obj.contains(Field::ERR) || !obj[Field::ERR].isString())
            return std::nullopt;
        if (!obj.contains(Field::UID) || !obj[Field::UID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::NICKNAME) || !obj[Field::NICKNAME].isString())
            return std::nullopt;

        return LoginResponse{obj[Field::RES].toBool(),
                                obj[Field::ERR].toString(),
                                static_cast<qint64>(obj[Field::UID].toDouble()),
                                obj[Field::NICKNAME].toString(),
                                obj[Field::AVATAR].toString(),
                                obj[Field::SIGNATURE].toString(),
                                obj.contains(Field::TOKEN) && obj[Field::TOKEN].isString()
                                    ? obj[Field::TOKEN].toString()
                                    : QString()};
    }

};

// 注册前查重：账号是否已经被占用。客户端在账号输入框失焦时问一次，
// 这样不用等提交注册才告诉用户“账号已存在”。
struct AccountCheckRequest
{
    QString account;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::ACCOUNT] = account;
        return obj;
    }

    static std::optional<AccountCheckRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::ACCOUNT) || !obj[Field::ACCOUNT].isString())
            return std::nullopt;
        return AccountCheckRequest{obj[Field::ACCOUNT].toString()};
    }
};

struct AccountCheckResult
{
    bool    ok = false;          // 查询本身是否成功（数据库故障时为 false）
    QString err;
    QString account;             // 原样带回：客户端用它丢弃过期响应
    bool    exists = false;      // 账号是否已存在

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::ACCOUNT] = account;
        obj[Field::EXISTS] = exists;
        return obj;
    }

    static std::optional<AccountCheckResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        if (!obj.contains(Field::ACCOUNT) || !obj[Field::ACCOUNT].isString())
            return std::nullopt;

        return AccountCheckResult{obj[Field::RES].toBool(),
                                  obj[Field::ERR].toString(),
                                  obj[Field::ACCOUNT].toString(),
                                  obj[Field::EXISTS].toBool()};
    }
};

// 客户端 -> 服务端：只带"发给谁"，发送者身份由服务端从连接上取，客户端说了不算
struct SingleChatRequest
{
    qint64 to_id = 0;
    QString text;               // kind=0 是文本；kind=1 是图片 base64；kind=2 是 file_id
    int kind = 0;               // 0=文本 1=图片 2=文件
    QString file_name;          // kind=2：文件名
    qint64  file_size = 0;      // kind=2：文件大小

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::TO_ID] = static_cast<double>(to_id);
        obj[Field::TEXT] = text;
        obj[Field::KIND] = kind;
        obj[Field::FILE_NAME] = file_name;
        obj[Field::FILE_SIZE] = static_cast<double>(file_size);
        return obj;
    }

    static std::optional<SingleChatRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TEXT) || !obj[Field::TEXT].isString())
            return std::nullopt;

        return SingleChatRequest{static_cast<qint64>(obj[Field::TO_ID].toDouble()),
                                 obj[Field::TEXT].toString(),
                                 obj[Field::KIND].toInt(),
                                 obj[Field::FILE_NAME].toString(),
                                 static_cast<qint64>(obj[Field::FILE_SIZE].toDouble())};
    }
};

// 服务端 -> 客户端：转发 / 离线补发。带的是 id，账号和昵称只是"当时的展示值"
struct SingleChatPush
{
    qint64 msg_id = 0;          // 服务端分配（还没落库时为 0）
    qint64 from_id = 0;
    qint64 to_id = 0;
    QString text;
    int kind = 0;               // 0=文本 1=图片（text 是 base64） 2=文件（text 是 file_id）
    QString file_name;          // kind=2：文件名
    qint64  file_size = 0;      // kind=2：文件大小
    qint64 ts = 0;              // 服务端时间（毫秒）
    bool offline = false;
    QString request_id;         // 原样带回客户端的 request_id：自己发的消息靠它认领

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::MSG_ID] = static_cast<double>(msg_id);
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        obj[Field::TEXT] = text;
        obj[Field::KIND] = kind;
        obj[Field::FILE_NAME] = file_name;
        obj[Field::FILE_SIZE] = static_cast<double>(file_size);
        obj[Field::TS] = static_cast<double>(ts);
        obj[Field::OFFLINE] = offline;
        obj[Field::REQUEST_ID] = request_id;
        return obj;
    }

    static std::optional<SingleChatPush> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FROM_ID) || !obj[Field::FROM_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TEXT) || !obj[Field::TEXT].isString())
            return std::nullopt;

        SingleChatPush push;
        push.msg_id = static_cast<qint64>(obj[Field::MSG_ID].toDouble());
        push.from_id = static_cast<qint64>(obj[Field::FROM_ID].toDouble());
        push.to_id = static_cast<qint64>(obj[Field::TO_ID].toDouble());
        push.text = obj[Field::TEXT].toString();
        push.kind = obj[Field::KIND].toInt();
        push.file_name = obj[Field::FILE_NAME].toString();
        push.file_size = static_cast<qint64>(obj[Field::FILE_SIZE].toDouble());
        push.ts = static_cast<qint64>(obj[Field::TS].toDouble());
        push.offline = obj[Field::OFFLINE].toBool();
        push.request_id = obj[Field::REQUEST_ID].toString();
        return push;
    }
};

// 消息状态回执：客户端 -> 服务端（送达/已读），服务端再转给原发送者
enum class MessageState : int
{
    Sent      = 1,   // 服务端已落库（发送者本地据此从"发送中"变"已发送"）
    Delivered = 2,   // 对方客户端已收下
    Read      = 3,   // 对方已经看到
};

struct MessageStatus
{
    qint64 msg_id = 0;
    int state = 0;
    qint64 group_id = 0;        // 0 为私聊，群 ACK 只表示本地已保存
    bool confirm = false;       // 确认对方的状态通知，不能再次回送
    bool sync = false;          // 服务端要求原发送者确认已同步


    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::MSG_ID] = static_cast<double>(msg_id);
        obj[Field::STATE] = state;
        if (group_id > 0) obj[Field::GROUP_ID] = group_id;
        if (confirm) obj["confirm"] = true;
        if (sync) obj["sync"] = true;
        return obj;
    }

    static std::optional<MessageStatus> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::MSG_ID) || !obj[Field::MSG_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::STATE) || !obj[Field::STATE].isDouble())
            return std::nullopt;

        MessageStatus status;
        status.msg_id = obj[Field::MSG_ID].toInteger();
        status.state = obj[Field::STATE].toInt();
        status.group_id = obj.value(Field::GROUP_ID).toInteger();
        status.confirm = obj.value("confirm").toBool();
        status.sync = obj.value("sync").toBool();
        if (status.msg_id <= 0 || (status.state != int(MessageState::Delivered)
                                   && status.state != int(MessageState::Read))
            || (obj.contains(Field::GROUP_ID) && status.group_id <= 0))
            return std::nullopt;
        return status;
    }
};

struct FriendInfo
{
    qint64 id = 0;              // users.user_id：唯一身份，改名不变
    QString account;
    QString nickname;
    QString avatar;
    QString signature;
    bool    online = false;
    QString remark;             // 我给对方设置的备注
    bool    muted = false;      // 免打扰
    bool    blocked = false;    // 是否拉黑

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::ID] = static_cast<double>(id);
        obj[Field::ACCOUNT] = account;
        obj[Field::NICKNAME] = nickname;
        obj[Field::AVATAR] = avatar;
        obj[Field::SIGNATURE] = signature;
        obj[Field::ONLINE] = online;
        obj[Field::REMARK] = remark;
        obj[Field::MUTED] = muted;
        obj[Field::BLOCKED] = blocked;
        return obj;
    }

    static std::optional<FriendInfo> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::ID) || !obj[Field::ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::ACCOUNT) || !obj[Field::ACCOUNT].isString())
            return std::nullopt;
        if (!obj.contains(Field::NICKNAME) || !obj[Field::NICKNAME].isString())
            return std::nullopt;

        FriendInfo f;
        f.id = static_cast<qint64>(obj[Field::ID].toDouble());
        f.account = obj[Field::ACCOUNT].toString();
        f.nickname = obj[Field::NICKNAME].toString();
        f.avatar = obj[Field::AVATAR].toString();
        f.signature = obj[Field::SIGNATURE].toString();
        f.online = obj[Field::ONLINE].toBool();
        f.remark = obj[Field::REMARK].toString();
        f.muted = obj[Field::MUTED].toBool();
        f.blocked = obj[Field::BLOCKED].toBool();
        return f;
    }
};

struct FriendListResponse
{
    QList<FriendInfo> friends;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        QJsonArray arr;
        for (const auto &f : friends)
            arr.append(f.toJson());      // 每个好友一个小对象
        obj[Field::FRIENDLIST] = arr;
        return obj;
    }

    static std::optional<FriendListResponse> fromJson(const QJsonObject &obj)
    {
        QJsonValue value = obj[Field::FRIENDLIST];
        if (!value.isArray())
            return std::nullopt;

        QJsonArray arr = value.toArray();

        FriendListResponse response;
        for (const QJsonValue &item : arr)
        {
            if (!item.isObject())
                return std::nullopt;

            auto friend_info = FriendInfo::fromJson(item.toObject());
            if (!friend_info.has_value())
                return std::nullopt;

            response.friends.append(friend_info.value());
        }

        return response;
    }
};

inline QString typeToString(MessageType type)
{
    for (const auto &entry : kMessageTypes)
    {
        if (entry.type == type)
            return QString::fromLatin1(entry.name);
    }

    return QStringLiteral("unknown");
}

inline MessageType stringToType(const QString &type)
{
    for (const auto &entry : kMessageTypes)
    {
        if (type == QLatin1String(entry.name))
            return entry.type;
    }

    return MessageType::Unknown;
}

// ---------------------------------------------------------------- 好友：搜索 / 申请

// 搜索候选
struct FriendCandidate
{
    qint64  id = 0;
    QString account;
    QString nickname;
    QString avatar;
    QString signature;
    bool    is_friend = false;   // 已经是好友
    bool    requested = false;   // 已经发过申请、还在等对方处理

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::ID] = static_cast<double>(id);
        obj[Field::ACCOUNT] = account;
        obj[Field::NICKNAME] = nickname;
        obj[Field::AVATAR] = avatar;
        obj[Field::SIGNATURE] = signature;
        obj[Field::IS_FRIEND] = is_friend;
        obj[Field::REQUESTED] = requested;
        return obj;
    }

    static std::optional<FriendCandidate> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::ID) || !obj[Field::ID].isDouble())
            return std::nullopt;

        FriendCandidate c;
        c.id = static_cast<qint64>(obj[Field::ID].toDouble());
        c.account = obj[Field::ACCOUNT].toString();
        c.nickname = obj[Field::NICKNAME].toString();
        c.avatar = obj[Field::AVATAR].toString();
        c.signature = obj[Field::SIGNATURE].toString();
        c.is_friend = obj[Field::IS_FRIEND].toBool();
        c.requested = obj[Field::REQUESTED].toBool();
        return c;
    }
};

struct FriendSearchRequest
{
    QString keyword;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::KEYWORD] = keyword;
        return obj;
    }

    static std::optional<FriendSearchRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::KEYWORD) || !obj[Field::KEYWORD].isString())
            return std::nullopt;
        return FriendSearchRequest{obj[Field::KEYWORD].toString()};
    }
};

struct FriendSearchResult
{
    QList<FriendCandidate> users;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        QJsonArray arr;
        for (const auto &u : users)
            arr.append(u.toJson());
        obj[Field::USERS] = arr;
        return obj;
    }

    static std::optional<FriendSearchResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::USERS) || !obj[Field::USERS].isArray())
            return std::nullopt;

        FriendSearchResult res;
        for (const QJsonValue &v : obj[Field::USERS].toArray())
        {
            if (!v.isObject()) continue;
            auto c = FriendCandidate::fromJson(v.toObject());
            if (c) res.users.append(*c);
        }
        return res;
    }
};

// 客户端 -> 服务端：发起好友申请
struct FriendRequestMsg
{
    qint64  to_id = 0;
    QString message;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::TO_ID] = static_cast<double>(to_id);
        obj[Field::MESSAGE] = message;
        return obj;
    }

    static std::optional<FriendRequestMsg> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        return FriendRequestMsg{static_cast<qint64>(obj[Field::TO_ID].toDouble()),
                                obj[Field::MESSAGE].toString()};
    }
};

// 服务端 -> 客户端：有人申请加你为好友
struct FriendRequestPush
{
    qint64  from_id = 0;
    QString from_account;
    QString from_nickname;
    QString message;
    qint64  ts = 0;             // 申请创建时间（服务端毫秒时间戳）

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::ACCOUNT] = from_account;
        obj[Field::NICKNAME] = from_nickname;
        obj[Field::MESSAGE] = message;
        obj[Field::TS] = static_cast<double>(ts);
        return obj;
    }

    static std::optional<FriendRequestPush> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FROM_ID) || !obj[Field::FROM_ID].isDouble())
            return std::nullopt;

        FriendRequestPush p;
        p.from_id = static_cast<qint64>(obj[Field::FROM_ID].toDouble());
        p.from_account = obj[Field::ACCOUNT].toString();
        p.from_nickname = obj[Field::NICKNAME].toString();
        p.message = obj[Field::MESSAGE].toString();
        p.ts = static_cast<qint64>(obj[Field::TS].toDouble());
        return p;
    }
};

// 客户端 -> 服务端：处理别人的好友申请
struct FriendRequestReply
{
    qint64 from_id = 0;
    bool   accept = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::ACCEPT] = accept;
        return obj;
    }

    static std::optional<FriendRequestReply> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FROM_ID) || !obj[Field::FROM_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::ACCEPT) || !obj[Field::ACCEPT].isBool())
            return std::nullopt;
        return FriendRequestReply{static_cast<qint64>(obj[Field::FROM_ID].toDouble()),
                                  obj[Field::ACCEPT].toBool()};
    }
};

// 待处理的好友申请列表（登录补推 + 打开“好友申请”页时拉取）
struct FriendRequestList
{
    QList<FriendRequestPush> requests;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        QJsonArray arr;
        for (const auto &r : requests)
            arr.append(r.toJson());
        obj[Field::USERS] = arr;
        return obj;
    }

    static std::optional<FriendRequestList> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::USERS) || !obj[Field::USERS].isArray())
            return std::nullopt;

        FriendRequestList list;
        for (const QJsonValue &v : obj[Field::USERS].toArray())
        {
            if (!v.isObject()) continue;
            auto r = FriendRequestPush::fromJson(v.toObject());
            if (r) list.requests.append(*r);
        }
        return list;
    }
};

// 通用操作结果（申请已发送 / 对方已同意 / 对方拒绝 ……）
struct OperationResult
{
    bool    ok = false;
    QString message;
    bool retryable = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::MESSAGE] = message;
        if (retryable) obj["retryable"] = true;
        return obj;
    }

    static std::optional<OperationResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        return OperationResult{obj[Field::RES].toBool(), obj[Field::MESSAGE].toString(),
                               obj.value("retryable").toBool()};
    }
};

// ---------------------------------------------------------------- 群聊

struct GroupCreateRequest
{
    QString name;
    QString avatar;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_NAME] = name;
        obj[Field::AVATAR] = avatar;
        return obj;
    }

    static std::optional<GroupCreateRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_NAME) || !obj[Field::GROUP_NAME].isString())
            return std::nullopt;
        return GroupCreateRequest{obj[Field::GROUP_NAME].toString(),
                                  obj[Field::AVATAR].toString()};
    }
};

struct GroupCreateResult
{
    bool    ok = false;
    qint64  group_id = 0;
    QString name;
    QString avatar;
    QString err;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NAME] = name;
        obj[Field::AVATAR] = avatar;
        obj[Field::ERR] = err;
        return obj;
    }

    static std::optional<GroupCreateResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;

        GroupCreateResult r;
        r.ok = obj[Field::RES].toBool();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.name = obj[Field::GROUP_NAME].toString();
        r.avatar = obj[Field::AVATAR].toString();
        r.err = obj[Field::ERR].toString();
        return r;
    }
};

struct GroupSearchRequest
{
    qint64 group_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = group_id;
        return obj;
    }

    static std::optional<GroupSearchRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        return GroupSearchRequest{obj[Field::GROUP_ID].toInteger()};
    }
};

struct GroupSearchResult
{
    bool    found = false;
    qint64  group_id = 0;
    QString name;
    QString avatar;
    int     member_count = 0;
    bool    joined = false;      // 我已经在群里
    bool    requested = false;   // 已经申请、等群主处理

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FOUND] = found;
        obj[Field::GROUP_ID] = group_id;
        obj[Field::GROUP_NAME] = name;
        obj[Field::AVATAR] = avatar;
        obj[Field::MEMBER_COUNT] = member_count;
        obj[Field::JOINED] = joined;
        obj[Field::REQUESTED] = requested;
        return obj;
    }

    static std::optional<GroupSearchResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FOUND) || !obj[Field::FOUND].isBool())
            return std::nullopt;

        GroupSearchResult r;
        r.found = obj[Field::FOUND].toBool();
        r.group_id = obj[Field::GROUP_ID].toInteger();
        r.name = obj[Field::GROUP_NAME].toString();
        r.avatar = obj[Field::AVATAR].toString();
        r.member_count = obj[Field::MEMBER_COUNT].toInt();
        r.joined = obj[Field::JOINED].toBool();
        r.requested = obj[Field::REQUESTED].toBool();
        return r;
    }
};

struct GroupJoinRequest
{
    qint64  group_id = 0;
    QString message;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = group_id;
        obj[Field::MESSAGE] = message;
        return obj;
    }

    static std::optional<GroupJoinRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        return GroupJoinRequest{obj[Field::GROUP_ID].toInteger(),
                                obj[Field::MESSAGE].toString()};
    }
};

// 服务端 -> 群主：有人申请入群
struct GroupRequestPush
{
    qint64  group_id = 0;
    QString group_name;
    qint64  from_id = 0;
    QString from_account;
    QString from_nickname;
    QString message;
    qint64  ts = 0;             // 申请创建时间（服务端毫秒时间戳）

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NAME] = group_name;
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::ACCOUNT] = from_account;
        obj[Field::NICKNAME] = from_nickname;
        obj[Field::MESSAGE] = message;
        obj[Field::TS] = static_cast<double>(ts);
        return obj;
    }

    static std::optional<GroupRequestPush> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;

        GroupRequestPush p;
        p.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        p.group_name = obj[Field::GROUP_NAME].toString();
        p.from_id = static_cast<qint64>(obj[Field::FROM_ID].toDouble());
        p.from_account = obj[Field::ACCOUNT].toString();
        p.from_nickname = obj[Field::NICKNAME].toString();
        p.message = obj[Field::MESSAGE].toString();
        p.ts = static_cast<qint64>(obj[Field::TS].toDouble());
        return p;
    }
};

struct GroupRequestReply
{
    qint64 group_id = 0;
    qint64 from_id = 0;
    bool   accept = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::ACCEPT] = accept;
        return obj;
    }

    static std::optional<GroupRequestReply> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::FROM_ID) || !obj[Field::FROM_ID].isDouble())
            return std::nullopt;

        return GroupRequestReply{static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
                                 static_cast<qint64>(obj[Field::FROM_ID].toDouble()),
                                 obj[Field::ACCEPT].toBool()};
    }
};

struct GroupRequestList
{
    QList<GroupRequestPush> requests;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        QJsonArray arr;
        for (const auto &r : requests)
            arr.append(r.toJson());
        obj[Field::USERS] = arr;
        return obj;
    }

    static std::optional<GroupRequestList> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::USERS) || !obj[Field::USERS].isArray())
            return std::nullopt;

        GroupRequestList list;
        for (const QJsonValue &v : obj[Field::USERS].toArray())
        {
            if (!v.isObject()) continue;
            auto r = GroupRequestPush::fromJson(v.toObject());
            if (r) list.requests.append(*r);
        }
        return list;
    }
};

struct GroupInfo
{
    qint64  group_id = 0;
    qint64  owner_id = 0;       // 群主 user_id
    QString name;
    QString avatar;
    int     member_count = 0;
    int     profile_version = 0; // 成员资料版本：和本地缓存比较，决定是否拉快照

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::OWNER_ID] = static_cast<double>(owner_id);
        obj[Field::GROUP_NAME] = name;
        obj[Field::AVATAR] = avatar;
        obj[Field::MEMBER_COUNT] = member_count;
        obj[Field::PROFILE_VERSION] = profile_version;
        return obj;
    }

    static std::optional<GroupInfo> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;

        GroupInfo g;
        g.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        g.owner_id = static_cast<qint64>(obj[Field::OWNER_ID].toDouble());
        g.name = obj[Field::GROUP_NAME].toString();
        g.avatar = obj[Field::AVATAR].toString();
        g.member_count = obj[Field::MEMBER_COUNT].toInt();
        g.profile_version = obj[Field::PROFILE_VERSION].toInt();
        return g;
    }
};

struct GroupListResponse
{
    QList<GroupInfo> groups;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        QJsonArray arr;
        for (const auto &g : groups)
            arr.append(g.toJson());
        obj[Field::GROUPS] = arr;
        return obj;
    }

    static std::optional<GroupListResponse> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUPS) || !obj[Field::GROUPS].isArray())
            return std::nullopt;

        GroupListResponse res;
        for (const QJsonValue &v : obj[Field::GROUPS].toArray())
        {
            if (!v.isObject()) continue;
            auto g = GroupInfo::fromJson(v.toObject());
            if (g) res.groups.append(*g);
        }
        return res;
    }
};

// ---------------------------------------------------------------- 群详情

// 群成员（详情页头像格用）
struct GroupMemberInfo
{
    qint64  user_id = 0;
    QString account;
    QString nickname;        // 账号昵称（全局）
    QString avatar;
    QString signature;
    bool    online = false;
    QString group_nickname;  // 群内昵称；没单独设过就是账号昵称
    bool    is_owner = false;
    qint64  joined_at = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::ID] = static_cast<double>(user_id);
        obj[Field::ACCOUNT] = account;
        obj[Field::NICKNAME] = nickname;
        obj[Field::AVATAR] = avatar;
        obj[Field::SIGNATURE] = signature;
        obj[Field::ONLINE] = online;
        obj[Field::GROUP_NICKNAME] = group_nickname;
        obj[Field::IS_OWNER] = is_owner;
        obj[Field::JOINED_AT] = static_cast<double>(joined_at);
        return obj;
    }

    static std::optional<GroupMemberInfo> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::ID) || !obj[Field::ID].isDouble())
            return std::nullopt;

        GroupMemberInfo m;
        m.user_id = static_cast<qint64>(obj[Field::ID].toDouble());
        m.account = obj[Field::ACCOUNT].toString();
        m.nickname = obj[Field::NICKNAME].toString();
        m.avatar = obj[Field::AVATAR].toString();
        m.signature = obj[Field::SIGNATURE].toString();
        m.online = obj[Field::ONLINE].toBool();
        m.group_nickname = obj[Field::GROUP_NICKNAME].toString();
        m.is_owner = obj[Field::IS_OWNER].toBool();
        m.joined_at = static_cast<qint64>(obj[Field::JOINED_AT].toDouble());
        return m;
    }
};

// 客户端 -> 服务端：打开群详情，要群信息和成员列表
struct GroupMemberListRequest
{
    qint64 group_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        return obj;
    }

    static std::optional<GroupMemberListRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        return GroupMemberListRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble())};
    }
};

// 服务端 -> 客户端：群详情。除了请求的响应，成员/昵称变更时也会主动广播一份，
// 这样开着的详情页能实时刷新。
struct GroupMemberListResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;
    QString group_name;
    QString group_avatar;
    qint64  owner_id = 0;
    int     profile_version = 0;
    QList<GroupMemberInfo> members;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NAME] = group_name;
        obj[Field::AVATAR] = group_avatar;
        obj[Field::OWNER_ID] = static_cast<double>(owner_id);
        obj[Field::PROFILE_VERSION] = profile_version;
        QJsonArray arr;
        for (const auto &m : members)
            arr.append(m.toJson());
        obj[Field::MEMBERS] = arr;
        return obj;
    }

    static std::optional<GroupMemberListResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;

        GroupMemberListResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.group_name = obj[Field::GROUP_NAME].toString();
        r.group_avatar = obj[Field::AVATAR].toString();
        r.owner_id = static_cast<qint64>(obj[Field::OWNER_ID].toDouble());
        r.profile_version = obj[Field::PROFILE_VERSION].toInt();

        for (const QJsonValue &v : obj[Field::MEMBERS].toArray())
        {
            if (!v.isObject()) continue;
            auto m = GroupMemberInfo::fromJson(v.toObject());
            if (m) r.members.append(*m);
        }
        return r;
    }
};

// 客户端 -> 服务端：改"我在本群的昵称"
struct GroupNicknameSetRequest
{
    qint64  group_id = 0;
    QString nickname;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NICKNAME] = nickname;
        return obj;
    }

    static std::optional<GroupNicknameSetRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::GROUP_NICKNAME) || !obj[Field::GROUP_NICKNAME].isString())
            return std::nullopt;
        return GroupNicknameSetRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
                                       obj[Field::GROUP_NICKNAME].toString()};
    }
};

struct GroupNicknameResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;
    QString nickname;        // 成功后生效的群内昵称

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NICKNAME] = nickname;
        return obj;
    }

    static std::optional<GroupNicknameResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;

        GroupNicknameResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.nickname = obj[Field::GROUP_NICKNAME].toString();
        return r;
    }
};

// 客户端 -> 服务端：改群名（所有成员都能改）
struct GroupRenameRequest
{
    qint64  group_id = 0;
    QString name;
    QString avatar;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NAME] = name;
        obj[Field::AVATAR] = avatar;
        return obj;
    }

    static std::optional<GroupRenameRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::GROUP_NAME) || !obj[Field::GROUP_NAME].isString())
            return std::nullopt;
        return GroupRenameRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
                                  obj[Field::GROUP_NAME].toString(),
                                  obj[Field::AVATAR].toString()};
    }
};

// 成功后服务端广播给全体在线成员；失败只回给发起人
struct GroupRenameResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;
    QString name;
    QString avatar;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::GROUP_NAME] = name;
        obj[Field::AVATAR] = avatar;
        return obj;
    }

    static std::optional<GroupRenameResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;

        GroupRenameResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.name = obj[Field::GROUP_NAME].toString();
        r.avatar = obj[Field::AVATAR].toString();
        return r;
    }
};

// 客户端 -> 服务端：邀请好友进群。普通成员发起 → 变成一条待群主审批的入群申请；
// 群主发起 → 直接入群。
struct GroupInviteRequest
{
    qint64  group_id = 0;
    qint64  to_id = 0;
    QString message;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        obj[Field::MESSAGE] = message;
        return obj;
    }

    static std::optional<GroupInviteRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        return GroupInviteRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
                                  static_cast<qint64>(obj[Field::TO_ID].toDouble()),
                                  obj[Field::MESSAGE].toString()};
    }
};

struct GroupInviteResult
{
    bool    ok = false;
    bool    added = false;       // true = 群主邀请，已直接入群
    QString message;
    qint64  group_id = 0;
    qint64  to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ADDED] = added;
        obj[Field::MESSAGE] = message;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<GroupInviteResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;

        GroupInviteResult r;
        r.ok = obj[Field::RES].toBool();
        r.added = obj[Field::ADDED].toBool();
        r.message = obj[Field::MESSAGE].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.to_id = static_cast<qint64>(obj[Field::TO_ID].toDouble());
        return r;
    }
};

// 客户端 -> 服务端：删除好友
struct FriendDeleteRequest
{
    qint64 to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<FriendDeleteRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        return FriendDeleteRequest{static_cast<qint64>(obj[Field::TO_ID].toDouble())};
    }
};

struct FriendDeleteResult
{
    bool    ok = false;
    QString err;
    qint64  to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<FriendDeleteResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;

        FriendDeleteResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.to_id = static_cast<qint64>(obj[Field::TO_ID].toDouble());
        return r;
    }
};

// 客户端 -> 服务端：个人资料修改
struct ProfileUpdateRequest
{
    QString nickname;
    QString signature;
    QString avatar;
    QString account;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::NICKNAME] = nickname;
        obj[Field::SIGNATURE] = signature;
        obj[Field::AVATAR] = avatar;
        obj[Field::ACCOUNT] = account;
        return obj;
    }

    static std::optional<ProfileUpdateRequest> fromJson(const QJsonObject &obj)
    {
        return ProfileUpdateRequest{obj[Field::NICKNAME].toString(),
                                    obj[Field::SIGNATURE].toString(),
                                    obj[Field::AVATAR].toString(),
                                    obj[Field::ACCOUNT].toString()};
    }
};

struct ProfileUpdateResult
{
    bool ok = false;
    QString err;
    qint64 uid = 0;
    QString account;
    QString nickname;
    QString signature;
    QString avatar;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::ACCOUNT] = account;
        obj[Field::NICKNAME] = nickname;
        obj[Field::SIGNATURE] = signature;
        obj[Field::AVATAR] = avatar;
        return obj;
    }

    static std::optional<ProfileUpdateResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        ProfileUpdateResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.uid = static_cast<qint64>(obj[Field::UID].toDouble());
        r.account = obj[Field::ACCOUNT].toString();
        r.nickname = obj[Field::NICKNAME].toString();
        r.signature = obj[Field::SIGNATURE].toString();
        r.avatar = obj[Field::AVATAR].toString();
        return r;
    }
};

struct ProfileUpdated
{
    qint64 uid = 0;
    QString account;
    QString nickname;
    QString signature;
    QString avatar;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::ACCOUNT] = account;
        obj[Field::NICKNAME] = nickname;
        obj[Field::SIGNATURE] = signature;
        obj[Field::AVATAR] = avatar;
        return obj;
    }

    static std::optional<ProfileUpdated> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::UID) || !obj[Field::UID].isDouble())
            return std::nullopt;
        ProfileUpdated p;
        p.uid = static_cast<qint64>(obj[Field::UID].toDouble());
        p.account = obj[Field::ACCOUNT].toString();
        p.nickname = obj[Field::NICKNAME].toString();
        p.signature = obj[Field::SIGNATURE].toString();
        p.avatar = obj[Field::AVATAR].toString();
        return p;
    }
};

struct FriendSettingsRequest
{
    qint64 uid = 0;
    QString remark;
    bool muted = false;
    bool blocked = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::REMARK] = remark;
        obj[Field::MUTED] = muted;
        obj[Field::BLOCKED] = blocked;
        return obj;
    }

    static std::optional<FriendSettingsRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::UID) || !obj[Field::UID].isDouble())
            return std::nullopt;
        return FriendSettingsRequest{static_cast<qint64>(obj[Field::UID].toDouble()),
                                     obj[Field::REMARK].toString(),
                                     obj[Field::MUTED].toBool(),
                                     obj[Field::BLOCKED].toBool()};
    }
};

struct FriendSettingsResult
{
    bool ok = false;
    QString err;
    qint64 uid = 0;
    QString remark;
    bool muted = false;
    bool blocked = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::REMARK] = remark;
        obj[Field::MUTED] = muted;
        obj[Field::BLOCKED] = blocked;
        return obj;
    }

    static std::optional<FriendSettingsResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        FriendSettingsResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.uid = static_cast<qint64>(obj[Field::UID].toDouble());
        r.remark = obj[Field::REMARK].toString();
        r.muted = obj[Field::MUTED].toBool();
        r.blocked = obj[Field::BLOCKED].toBool();
        return r;
    }
};

struct PresenceUpdate
{
    qint64 uid = 0;
    bool online = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::ONLINE] = online;
        return obj;
    }

    static std::optional<PresenceUpdate> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::UID) || !obj[Field::UID].isDouble())
            return std::nullopt;
        return PresenceUpdate{static_cast<qint64>(obj[Field::UID].toDouble()),
                              obj[Field::ONLINE].toBool()};
    }
};

struct TypingEvent
{
    qint64 from_id = 0;
    int peer_type = 0;
    qint64 peer_id = 0;
    bool typing = true;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::PEER_TYPE] = peer_type;
        obj[Field::PEER_ID] = static_cast<double>(peer_id);
        obj[Field::TYPING] = typing;
        return obj;
    }

    static std::optional<TypingEvent> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::PEER_TYPE) || !obj.contains(Field::PEER_ID))
            return std::nullopt;
        TypingEvent e;
        e.from_id = static_cast<qint64>(obj[Field::FROM_ID].toDouble());
        e.peer_type = obj[Field::PEER_TYPE].toInt();
        e.peer_id = static_cast<qint64>(obj[Field::PEER_ID].toDouble());
        e.typing = obj[Field::TYPING].toBool();
        return e;
    }
};

struct FriendProfileRequest
{
    qint64 uid = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::UID] = static_cast<double>(uid);
        return obj;
    }

    static std::optional<FriendProfileRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::UID) || !obj[Field::UID].isDouble())
            return std::nullopt;
        return FriendProfileRequest{static_cast<qint64>(obj[Field::UID].toDouble())};
    }
};

struct FriendProfileResult
{
    bool ok = false;
    QString err;
    qint64 uid = 0;
    FriendInfo profile;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::UID] = static_cast<double>(uid);
        obj[Field::PROFILE] = profile.toJson();
        return obj;
    }

    static std::optional<FriendProfileResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;

        FriendProfileResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.uid = static_cast<qint64>(obj[Field::UID].toDouble());
        if (obj.contains(Field::PROFILE) && obj[Field::PROFILE].isObject())
        {
            auto p = FriendInfo::fromJson(obj[Field::PROFILE].toObject());
            if (!p)
                return std::nullopt;
            r.profile = *p;
        }
        return r;
    }
};

struct GroupRemoveMemberRequest
{
    qint64 group_id = 0;
    qint64 to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<GroupRemoveMemberRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        return GroupRemoveMemberRequest{
            static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
            static_cast<qint64>(obj[Field::TO_ID].toDouble())};
    }
};

struct GroupRemoveMemberResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;
    qint64  to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<GroupRemoveMemberResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        GroupRemoveMemberResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.to_id = static_cast<qint64>(obj[Field::TO_ID].toDouble());
        return r;
    }
};

struct GroupLeaveRequest
{
    qint64 group_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        return obj;
    }

    static std::optional<GroupLeaveRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        return GroupLeaveRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble())};
    }
};

struct GroupLeaveResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        return obj;
    }

    static std::optional<GroupLeaveResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;

        GroupLeaveResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        return r;
    }
};

// 客户端 -> 服务端：群主把群主身份转让给指定成员
struct GroupTransferOwnerRequest
{
    qint64 group_id = 0;
    qint64 to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<GroupTransferOwnerRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TO_ID) || !obj[Field::TO_ID].isDouble())
            return std::nullopt;
        return GroupTransferOwnerRequest{
            static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
            static_cast<qint64>(obj[Field::TO_ID].toDouble())};
    }
};

struct GroupTransferOwnerResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;
    qint64  to_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TO_ID] = static_cast<double>(to_id);
        return obj;
    }

    static std::optional<GroupTransferOwnerResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;

        GroupTransferOwnerResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        r.to_id = static_cast<qint64>(obj[Field::TO_ID].toDouble());
        return r;
    }
};

// 客户端 -> 服务端：群主解散群聊
struct GroupDissolveRequest
{
    qint64 group_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        return obj;
    }

    static std::optional<GroupDissolveRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        return GroupDissolveRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble())};
    }
};

// 成功时广播给所有原成员；失败只回给发起人
struct GroupDissolveResult
{
    bool    ok = false;
    QString err;
    qint64  group_id = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::ERR] = err;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        return obj;
    }

    static std::optional<GroupDissolveResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        GroupDissolveResult r;
        r.ok = obj[Field::RES].toBool();
        r.err = obj[Field::ERR].toString();
        r.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        return r;
    }
};

// 客户端 -> 服务端：发群消息
struct GroupChatRequest
{
    qint64  group_id = 0;
    QString text;               // kind=0 文本；kind=1 图片 base64；kind=2 file_id
    int     kind = 0;
    QString file_name;
    qint64  file_size = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::TEXT] = text;
        obj[Field::KIND] = kind;
        obj[Field::FILE_NAME] = file_name;
        obj[Field::FILE_SIZE] = static_cast<double>(file_size);
        return obj;
    }

    static std::optional<GroupChatRequest> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TEXT) || !obj[Field::TEXT].isString())
            return std::nullopt;

        return GroupChatRequest{static_cast<qint64>(obj[Field::GROUP_ID].toDouble()),
                                obj[Field::TEXT].toString(),
                                obj[Field::KIND].toInt(),
                                obj[Field::FILE_NAME].toString(),
                                static_cast<qint64>(obj[Field::FILE_SIZE].toDouble())};
    }
};

// 服务端 -> 群成员：群消息推送
struct GroupChatPush
{
    qint64  group_id = 0;
    qint64  msg_id = 0;
    qint64  from_id = 0;
    QString text;
    int     kind = 0;           // 0=文本 1=图片（text 是 base64） 2=文件（text 是 file_id）
    QString file_name;
    qint64  file_size = 0;
    qint64  ts = 0;
    QString request_id;         // 发送者自己的 request_id，用于把“发送中”改成“已发送”
    bool ack_required = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::GROUP_ID] = static_cast<double>(group_id);
        obj[Field::MSG_ID] = static_cast<double>(msg_id);
        obj[Field::FROM_ID] = static_cast<double>(from_id);
        obj[Field::TEXT] = text;
        obj[Field::KIND] = kind;
        obj[Field::FILE_NAME] = file_name;
        obj[Field::FILE_SIZE] = static_cast<double>(file_size);
        obj[Field::TS] = static_cast<double>(ts);
        obj[Field::REQUEST_ID] = request_id;
        if (ack_required) obj["ack_required"] = true;
        return obj;
    }

    static std::optional<GroupChatPush> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::GROUP_ID) || !obj[Field::GROUP_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::FROM_ID) || !obj[Field::FROM_ID].isDouble())
            return std::nullopt;
        if (!obj.contains(Field::TEXT) || !obj[Field::TEXT].isString())
            return std::nullopt;

        GroupChatPush p;
        p.group_id = static_cast<qint64>(obj[Field::GROUP_ID].toDouble());
        p.msg_id = static_cast<qint64>(obj[Field::MSG_ID].toDouble());
        p.from_id = static_cast<qint64>(obj[Field::FROM_ID].toDouble());
        p.text = obj[Field::TEXT].toString();
        p.kind = obj[Field::KIND].toInt();
        p.file_name = obj[Field::FILE_NAME].toString();
        p.file_size = static_cast<qint64>(obj[Field::FILE_SIZE].toDouble());
        p.ts = static_cast<qint64>(obj[Field::TS].toDouble());
        p.ack_required = obj.value("ack_required").toBool();
        p.request_id = obj[Field::REQUEST_ID].toString();
        return p;
    }
};

// ---------------------------------------------------------------- 文件服务

struct FileUploadBegin
{
    QString name;
    qint64  size = 0;
    QString sha256;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FILE_NAME] = name;
        obj[Field::FILE_SIZE] = size;
        if (!sha256.isEmpty()) obj["sha256"] = sha256;
        return obj;
    }

    static std::optional<FileUploadBegin> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FILE_NAME) || !obj[Field::FILE_NAME].isString())
            return std::nullopt;
        return FileUploadBegin{obj[Field::FILE_NAME].toString(),
                               obj[Field::FILE_SIZE].toInteger(), obj.value("sha256").toString()};
    }
};

struct FileUploadBeginResult
{
    bool    ok = false;
    QString file_id;
    QString err;
    int nextSeq = 0;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::FILE_ID] = file_id;
        obj[Field::ERR] = err;
        obj["next_seq"] = nextSeq;
        return obj;
    }

    static std::optional<FileUploadBeginResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        return FileUploadBeginResult{obj[Field::RES].toBool(),
                                     obj[Field::FILE_ID].toString(),
                                     obj[Field::ERR].toString(), obj.value("next_seq").toInt()};
    }
};

struct FileUploadChunk
{
    QString file_id;
    int     seq = 0;
    QString data;           // base64 分片
    bool    last = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FILE_ID] = file_id;
        obj[Field::SEQ] = seq;
        obj[Field::DATA] = data;
        obj[Field::LAST] = last;
        return obj;
    }

    static std::optional<FileUploadChunk> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FILE_ID) || !obj[Field::FILE_ID].isString())
            return std::nullopt;

        FileUploadChunk c;
        c.file_id = obj[Field::FILE_ID].toString();
        c.seq = obj[Field::SEQ].toInt();
        c.data = obj[Field::DATA].toString();
        c.last = obj[Field::LAST].toBool();
        return c;
    }
};

struct FileUploadResult
{
    bool    ok = false;
    QString file_id;
    QString err;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::RES] = ok;
        obj[Field::FILE_ID] = file_id;
        obj[Field::ERR] = err;
        return obj;
    }

    static std::optional<FileUploadResult> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::RES) || !obj[Field::RES].isBool())
            return std::nullopt;
        return FileUploadResult{obj[Field::RES].toBool(),
                                obj[Field::FILE_ID].toString(),
                                obj[Field::ERR].toString()};
    }
};

struct FileDownload
{
    QString file_id;
    int startSeq = 0;
    bool verify = false;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FILE_ID] = file_id;
        if (verify) obj["verify"] = true;
        if (startSeq) obj["start_seq"] = startSeq;
        return obj;
    }

    static std::optional<FileDownload> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FILE_ID) || !obj[Field::FILE_ID].isString())
            return std::nullopt;
        return FileDownload{obj[Field::FILE_ID].toString(), obj.value("start_seq").toInt(),
                            obj.value("verify").toBool()};
    }
};

struct FileDownloadChunk
{
    QString file_id;
    int     seq = 0;
    int     total = 0;
    bool    last = false;
    QString data;
    QString sha256;

    QJsonObject toJson() const
    {
        QJsonObject obj;
        obj[Field::FILE_ID] = file_id;
        obj[Field::SEQ] = seq;
        obj[Field::TOTAL] = total;
        obj[Field::LAST] = last;
        obj[Field::DATA] = data;
        if (!sha256.isEmpty()) obj["sha256"] = sha256;
        return obj;
    }

    static std::optional<FileDownloadChunk> fromJson(const QJsonObject &obj)
    {
        if (!obj.contains(Field::FILE_ID) || !obj[Field::FILE_ID].isString())
            return std::nullopt;

        FileDownloadChunk c;
        c.file_id = obj[Field::FILE_ID].toString();
        c.seq = obj[Field::SEQ].toInt();
        c.total = obj[Field::TOTAL].toInt();
        c.last = obj[Field::LAST].toBool();
        c.data = obj[Field::DATA].toString();
        c.sha256 = obj.value("sha256").toString();
        return c;
    }
};

struct MessageData
{
    MessageType type = MessageType::Unknown;
    QString request_id;
    QJsonObject data;
};

// JSON序列化
inline QByteArray serializeMessage(const MessageData &msg)
{
    QJsonObject json;

    json["type"] = typeToString(msg.type);
    json["request_id"] = msg.request_id;
    json["data"] = msg.data;

    // QJsonObject -> QJsonDocument -> QByteArray
    return QJsonDocument(json).toJson(QJsonDocument::Compact);
}

// JSON反序列化
inline bool deserializeMessage(const QByteArray &data, MessageData &msg)
{
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(data, &error);

    if (error.error != QJsonParseError::NoError || !doc.isObject())
    {
        return false;
    }

    QJsonObject json = doc.object();

    // QJsonValue -> QString / QJsonObject
    msg.type = stringToType(json["type"].toString());
    msg.request_id = json["request_id"].toString();
    msg.data = json["data"].toObject();

    return msg.type != MessageType::Unknown;
}

// 将JSON封装为TCP消息帧
inline QByteArray pack(const MessageData &msg)
{
    QByteArray json = serializeMessage(msg);

    if (json.isEmpty() || json.size() > MAX_MESSAGE_SIZE)
    {
        return {};
    }

    // 消息大小字段统一为大端序
    MsgHeaderType msg_size = qToBigEndian(static_cast<MsgHeaderType>(json.size()));

    QByteArray frame(reinterpret_cast<const char*>(&msg_size), sizeof(MsgHeaderType));
    frame.append(json);

    return frame;
}

enum class MsgReadResult
{
    Incomplete,  // 数据还不完整，继续等待
    Complete,    // 成功获取一条完整消息
    Invalid      // 消息长度非法
};

// 从缓冲区中读取一条完整消息
inline MsgReadResult readMsgFromBuffer(QByteArray &buf, QByteArray &payload)
{
    if (buf.size() < sizeof(MsgHeaderType))
        return MsgReadResult::Incomplete;

    // 读缓冲区原始字节
    MsgHeaderType size = qFromBigEndian<MsgHeaderType>(buf.constData());

    if (size == 0 || size > MAX_MESSAGE_SIZE)
        return MsgReadResult::Invalid;

    if (buf.size() < sizeof(MsgHeaderType) + size)
        return MsgReadResult::Incomplete;

    payload = buf.mid(sizeof(MsgHeaderType), size);  // 读入一条完整消息
    buf.remove(0, sizeof(MsgHeaderType) + size);

    return MsgReadResult::Complete;
}



}

#endif // PROTOCOL_H
