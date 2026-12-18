#include "messagestream.h"
#include "requestdispatcher.h"
#include <QTcpSocket>
#include <QtTest>

using Type = Protocol::MessageType;
using Message = Protocol::MessageData;
using Result = Protocol::MsgReadResult;

struct Receiver
{
    // 各业务入口使用同一个记录器，逐条核对处理函数。
    Receiver &auth = *this;
    Receiver &friends = *this;
    Receiver &messages = *this;
    Receiver &groups = *this;
    Receiver &profile = *this;
    Receiver &files = *this;
    Type called = Type::Unknown;
    QTcpSocket *socket = nullptr;
    const Message *message = nullptr;

#define RECORD(method, type) \
    void method(QTcpSocket *s, const Message &m) { called = Type::type; socket = s; message = &m; }
    RECORD(handleRegisterMsg, Register)
    RECORD(handleLoginMsg, Login)
    RECORD(handleAccountCheckMsg, Account_check)
    RECORD(handleSingleChatMsg, Single_chat)
    RECORD(handleFriendListMsg, Friend_list)
    RECORD(handleMessageStatusMsg, Message_status)
    RECORD(handleFriendSearchMsg, Friend_search)
    RECORD(handleFriendRequestMsg, Friend_request)
    RECORD(handleFriendRequestReplyMsg, Friend_request_reply)
    RECORD(handleFriendRequestListMsg, Friend_request_list)
    RECORD(handleFriendDeleteMsg, Friend_delete)
    RECORD(handleFriendSettingsMsg, Friend_settings_update)
    RECORD(handleFriendProfileMsg, Friend_profile)
    RECORD(handleProfileUpdateMsg, Profile_update)
    RECORD(handleTypingMsg, Typing)
    RECORD(handleGroupCreateMsg, Group_create)
    RECORD(handleGroupSearchMsg, Group_search)
    RECORD(handleGroupJoinMsg, Group_join)
    RECORD(handleGroupRequestListMsg, Group_request_list)
    RECORD(handleGroupRequestReplyMsg, Group_request_reply)
    RECORD(handleGroupListMsg, Group_list)
    RECORD(handleGroupChatMsg, Group_chat)
    RECORD(handleGroupMemberListMsg, Group_member_list)
    RECORD(handleGroupNicknameSetMsg, Group_nickname_set)
    RECORD(handleGroupRenameMsg, Group_rename)
    RECORD(handleGroupInviteMsg, Group_invite)
    RECORD(handleGroupLeaveMsg, Group_leave)
    RECORD(handleGroupRemoveMemberMsg, Group_remove_member)
    RECORD(handleGroupTransferOwnerMsg, Group_transfer_owner)
    RECORD(handleGroupDissolveMsg, Group_dissolve)
    RECORD(handleFileUploadBeginMsg, File_upload_begin)
    RECORD(handleFileUploadChunkMsg, File_upload_chunk)
    RECORD(handleFileDownloadMsg, File_download)
#undef RECORD
};

using Dispatcher = RequestDispatcher<Receiver>;

class RequestDispatcherTest : public QObject
{
    Q_OBJECT
private slots:
    void routes()
    {
        QTcpSocket socket;
        int dispatched = 0;
        for (const auto &entry : Protocol::kMessageTypes) {
            Receiver receiver;
            const Message msg{entry.type, "id", {{"key", 42}}};
            if (!Dispatcher::dispatch(receiver, &socket, msg)) {
                QCOMPARE(receiver.called, Type::Unknown);
                continue;
            }
            ++dispatched;
            QVERIFY2(receiver.called == msg.type, entry.name);
            QCOMPARE(receiver.socket, &socket);
            QCOMPARE(receiver.message, &msg);
        }
        QCOMPARE(dispatched, 33);
    }

    void ignoresUnsupportedTypes()
    {
        Receiver receiver;
        for (Type type : {Type::Group_search_result, Type::Unknown,
                          static_cast<Type>(999)}) {
            QVERIFY(!Dispatcher::dispatch(receiver, nullptr, Message{type, {}, {}}));
            QCOMPARE(receiver.called, Type::Unknown);
        }
    }

    void splitAndCoalescedFrames()
    {
        MessageStream stream;
        Message msg;
        const auto first = Protocol::pack({Type::Login, "first", {{"key", 42}}});
        stream.append(first.left(2));
        QCOMPARE(stream.next(msg), Result::Incomplete);
        stream.append(first.mid(2, first.size() - 3));
        QCOMPARE(stream.next(msg), Result::Incomplete);
        stream.append(first.right(1) + Protocol::pack({Type::Friend_list, "second", {}}));
        QCOMPARE(stream.next(msg), Result::Complete);
        QCOMPARE(msg.request_id, QString("first"));
        QCOMPARE(msg.data.value("key").toInt(), 42);
        QCOMPARE(stream.next(msg), Result::Complete);
        QCOMPARE(msg.request_id, QString("second"));
        QCOMPARE(stream.next(msg), Result::Incomplete);
    }

    void invalidFrames()
    {
        Message msg;
        MessageStream badLength;
        badLength.append(QByteArray(4, char(0xff)));
        QCOMPARE(badLength.next(msg), Result::Invalid);

        MessageStream badJson;
        auto frame = Protocol::pack({Type::Login, "id", {}});
        frame.back() = '!';
        badJson.append(frame);
        QCOMPARE(badJson.next(msg), Result::Invalid);
    }
};

QTEST_GUILESS_MAIN(RequestDispatcherTest)
#include "requestdispatchertest.moc"
