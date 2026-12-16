#include "services/serverservices.h"
#include "requestdispatcher.h"
#include "serverdatabase.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>
#include <memory>

using Type = Protocol::MessageType;
using Message = Protocol::MessageData;

class RecordingGateway : public SessionGateway
{
public:
    QList<Message> replies;
    QList<QTcpSocket *> recipients;

    void attach(QTcpSocket *socket, qint64 id, const QString &account)
    {
        auto &client = m_clients[socket];
        client.m_user_id = id;
        client.m_account = client.m_nickname = account;
        bindUser(id, socket);
    }

    void sendMessage(QTcpSocket *socket, const Message &message) override
    {
        recipients.append(socket);
        replies.append(message);
    }

    bool sendFrame(QTcpSocket *socket, const QByteArray &frame, bool) override
    {
        MessageStream stream;
        stream.append(frame);
        Message msg;
        if (stream.next(msg) != Protocol::MsgReadResult::Complete)
            return false;
        sendMessage(socket, msg);
        return true;
    }
};

class ChatServicesTest : public QObject
{
    Q_OBJECT
    QTcpSocket alice, bob;
    RecordingGateway gateway;
    std::unique_ptr<ServerServices> services;

    bool dispatch(Type type, const QJsonObject &data)
    {
        return RequestDispatcher<ServerServices>::dispatch(*services, &alice, {type, "request", data});
    }

    QVariant scalar(const QString &sql)
    {
        QSqlQuery query;
        return query.exec(sql) && query.next() ? query.value(0) : QVariant();
    }

private slots:
    void init()
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open());
        QVERIFY(ServerDatabase::initializeSchema());
        QSqlQuery q;
        QVERIFY(q.exec("INSERT INTO users(user_id,account,password,nickname) VALUES "
                       "(1,'alice01','test','Alice'), (2,'bobby02','test','Bob')"));
        QVERIFY(q.exec("INSERT INTO friends(user_id,friend_id) VALUES(1,2),(2,1)"));
        gateway.replies.clear();
        gateway.recipients.clear();
        gateway.attach(&alice, 1, "alice01");
        gateway.attach(&bob, 2, "bobby02");
        services = std::make_unique<ServerServices>(gateway);
    }

    void cleanup()
    {
        services.reset();
        QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
    }

    void accountCheck()
    {
        QVERIFY(dispatch(Type::Account_check, Protocol::AccountCheckRequest{"alice01"}.toJson()));
        QCOMPARE(gateway.replies.size(), 1);
        const auto &reply = gateway.replies.first();
        QCOMPARE(reply.type, Type::Account_check_result);
        QCOMPARE(reply.request_id, QString("request"));
        const auto result = Protocol::AccountCheckResult::fromJson(reply.data);
        QVERIFY(result && result->ok && result->exists);
    }

    void privateRetry()
    {
        const auto data = Protocol::SingleChatRequest{2, "hello"}.toJson();
        QVERIFY(dispatch(Type::Single_chat, data));
        QVERIFY(dispatch(Type::Single_chat, data));
        QCOMPARE(scalar("SELECT COUNT(*) FROM messages").toInt(), 1);
        QCOMPARE(gateway.replies.size(), 4);
        QCOMPARE(gateway.recipients.first(), &bob);
        QCOMPARE(gateway.replies.first().data, gateway.replies.last().data);
    }

    void groupRetry()
    {
        QSqlQuery q;
        QVERIFY(q.exec("INSERT INTO groups(group_id,name,owner_id,created_at) VALUES(9,'group',1,0)"));
        QVERIFY(q.exec("INSERT INTO group_members(group_id,user_id,joined_at) VALUES(9,1,0),(9,2,0)"));
        const auto data = Protocol::GroupChatRequest{9, "hello"}.toJson();
        QVERIFY(dispatch(Type::Group_chat, data));
        QVERIFY(dispatch(Type::Group_chat, data));
        QCOMPARE(scalar("SELECT COUNT(*) FROM group_messages WHERE group_id=9").toInt(), 1);
        QVERIFY(gateway.recipients.contains(&bob));
        QCOMPARE(gateway.replies.first().type, Type::Group_chat);
    }

    void friendSettingsAndProfile()
    {
        const Protocol::FriendSettingsRequest settings{2, "Bob", true, false};
        QVERIFY(dispatch(Type::Friend_settings_update, settings.toJson()));
        QCOMPARE(scalar("SELECT remark FROM friends WHERE user_id=1 AND friend_id=2").toString(), QString("Bob"));
        const Protocol::ProfileUpdateRequest profile{"AliceNew", "hello", "", "alice01"};
        QVERIFY(dispatch(Type::Profile_update, profile.toJson()));
        QCOMPARE(gateway.session(&alice).m_nickname, QString("AliceNew"));
        QCOMPARE(scalar("SELECT nickname FROM users WHERE user_id=1").toString(), QString("AliceNew"));
    }

    void uploadWritesChunksAndReportsCompletion()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto &files = services->files;
        files.start(dir.path());
        QVERIFY(dispatch(Type::File_upload_begin, Protocol::FileUploadBegin{"demo.txt", 5}.toJson()));
        QCOMPARE(gateway.replies.size(), 1);
        const auto begin = Protocol::FileUploadBeginResult::fromJson(gateway.replies.first().data);
        QVERIFY(begin && begin->ok);
        const Protocol::FileUploadChunk first{begin->file_id, 0, "aGU=", false};
        const Protocol::FileUploadChunk last{begin->file_id, 1, "bGxv", true};
        QVERIFY(dispatch(Type::File_upload_chunk, first.toJson()));
        QVERIFY(dispatch(Type::File_upload_chunk, last.toJson()));
        QTRY_COMPARE(gateway.replies.size(), 2);
        QCOMPARE(gateway.recipients.last(), &alice);
        QCOMPARE(gateway.replies.last().type, Type::File_upload_result);
        const auto result = Protocol::FileUploadResult::fromJson(gateway.replies.last().data);
        QVERIFY(result && result->ok);
        QCOMPARE(result->file_id, begin->file_id);
        QFile file(files.filesDir() + '/' + begin->file_id);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("hello"));
    }

    void disconnectAbortsOnlyOwnerUpload()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto &files = services->files;
        files.start(dir.path());
        QSignalSpy aborts(&files, &FileService::requestAbortUpload);
        QVERIFY(dispatch(Type::File_upload_begin, Protocol::FileUploadBegin{"test.txt", 12}.toJson()));
        QCOMPARE(scalar("SELECT COUNT(*) FROM files").toInt(), 1);
        files.cleanupFileSessionsForSocket(&bob);
        QCOMPARE(aborts.size(), 0);
        files.cleanupFileSessionsForSocket(&alice);
        files.cleanupFileSessionsForSocket(&alice);
        QCOMPARE(aborts.size(), 1);
    }
};

QTEST_GUILESS_MAIN(ChatServicesTest)
#include "chatservicestest.moc"
