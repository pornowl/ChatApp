#include "idempotencyfixture.h"
#include "chatserver.h"
#include "filechannel.h"
#include "filetransferservice.h"
#include "tokens.h"

#include <QProcess>
#include <QStandardPaths>

using Type = Protocol::MessageType;
using Frame = Protocol::MessageData;

class FileChannelTest : public QObject
{
    Q_OBJECT
    QTemporaryDir dir{"channel-XXXXXX"};

    static void login(ChatClient &client, quint16 port, qint64 uid, const QString &account)
    {
        QString token, error;
        QVERIFY2(TokenStore::issue(uid, token, error), qPrintable(error));
        client.connectToEndpoint("127.0.0.1", port);
        QTRY_VERIFY(client.isEncrypted());
        QSignalSpy frames(&client, &ChatClient::messageReceived);
        Protocol::LoginRequest req{account, {}, token};
        QVERIFY(!client.sendMessage(Type::Login, req.toJson()).isEmpty());
        QTRY_VERIFY(!frames.isEmpty());
        const auto response = frames.first().first().value<Frame>();
        QCOMPARE(response.type, Type::Login);
        auto result = Protocol::LoginResponse::fromJson(response.data);
        QVERIFY(result && result->ok && result->uid == uid);
        client.setSession(account, result->token);
    }

private slots:
    void oneTimeBinding()
    {
        IdempotencyTest::Gateway gateway;
        FileChannelService channels(gateway);
        using Action = FileChannelService::Action;
        auto *chat = &gateway.alice;
        auto *other = &gateway.bob;
        gateway.session(other).m_user_id = 0;
        QCOMPARE(channels.route(chat, {Type::File_channel_ticket, "ticket", {}}), Action::Handled);
        const auto grant = gateway.replies.takeLast().data;
        const Frame bind{Type::File_channel_bind, "bind", grant};
        gateway.session(chat).fileTicketExpiry = QDeadlineTimer(0);
        QCOMPARE(channels.route(other, bind), Action::Disconnect);
        QCOMPARE(channels.route(chat, {Type::File_channel_ticket, "new", {}}), Action::Handled);
        const Frame fresh{Type::File_channel_bind, "bind", gateway.replies.takeLast().data};
        QCOMPARE(channels.route(other, bind), Action::Disconnect);
        QCOMPARE(channels.route(other, fresh), Action::Handled);
        QCOMPARE(gateway.findSocketByUserId(1), chat);
        QCOMPARE(channels.route(other, {Type::File_download, "get", {}}), Action::Dispatch);
        QCOMPARE(channels.route(other, {Type::Single_chat, "msg", {}}), Action::Disconnect);
        channels.detach(other);
        gateway.session(other) = ClientInfo{};
        QCOMPARE(channels.route(other, fresh), Action::Disconnect);
        QCOMPARE(channels.route(chat, {Type::File_download, "get", {}}), Action::Handled);
        QCOMPARE(gateway.replies.last().type, Type::Operation_result);
    }

    void independentTlsConnections()
    {
        QVERIFY(dir.isValid());
        const QString script = QFINDTESTDATA("../../tools/gen_dev_cert.py");
        QString python = QStandardPaths::findExecutable("python");
        if (python.isEmpty())
            python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty() || QProcess::execute(python, {"-c", "import cryptography"}) != 0)
            QSKIP("TLS fixture needs Python and tools/requirements.txt");
        const auto certs = dir.filePath("certs");
        QCOMPARE(QProcess::execute(python, {script, "--out", certs}), 0);
        qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(dir.path()).toLocal8Bit());
        qputenv("MYCHAT_TLS_CA", (certs + "/server.crt").toLocal8Bit());
        qunsetenv("MYCHAT_TLS_CERT");
        qunsetenv("MYCHAT_TLS_KEY");
        qunsetenv("MYCHAT_TLS_INSECURE");

        ChatServer server(nullptr, 0);
        QVERIFY(server.isReady());
        QVERIFY(IdempotencyTest::seed());
        ChatClient alice, bob;
        login(alice, server.serverPort(), 1, "alice01");
        login(bob, server.serverPort(), 2, "bobby02");
        FileChannel channel(&alice);
        QList<Frame> files;
        QStringList toAlice, toBob;
        connect(&channel, &FileChannel::messageReceived, this, [&](const Frame &frame) { files.append(frame); });
        connect(&alice, &ChatClient::messageReceived, this, [&](const Frame &frame) {
            QVERIFY(frame.type != Type::File_download_chunk && frame.type != Type::File_upload_result);
            if (frame.type == Type::Single_chat)
                toAlice.append(frame.request_id);
        });
        connect(&bob, &ChatClient::messageReceived, this, [&](const Frame &frame) {
            if (frame.type == Type::Single_chat)
                toBob.append(frame.request_id);
        });

        const QByteArray bytes(400 * 1024, 'x');
        const auto begin = channel.send(Type::File_upload_begin, Protocol::FileUploadBegin{"file", bytes.size()}.toJson());
        QVERIFY(!begin.isEmpty());
        QTRY_COMPARE(files.size(), 1);
        QVERIFY(channel.ready());
        QCOMPARE(files.first().request_id, begin);
        const auto result = Protocol::FileUploadBeginResult::fromJson(files.takeFirst().data);
        QVERIFY(result && result->ok);
        const auto id = result->file_id;
        auto *data = channel.findChild<ChatClient *>();
        QVERIFY(data && data->isEncrypted());
        channel.setReadPaused(true);
        const Protocol::FileUploadChunk chunk{id, 0, QString::fromLatin1(bytes.toBase64()), true};
        QVERIFY(!channel.send(Type::File_upload_chunk, chunk.toJson()).isEmpty());
        QTRY_VERIFY(data->bytesAvailable() > 0);
        const auto duringUpload = alice.sendMessage(Type::Single_chat,
            Protocol::SingleChatRequest{2, "while uploading", 0}.toJson());
        QTRY_VERIFY(toAlice.contains(duringUpload) && toBob.contains(duringUpload));
        QVERIFY(files.isEmpty());
        channel.setReadPaused(false);
        QTRY_COMPARE(files.size(), 1);
        QCOMPARE(files.first().type, Type::File_upload_result);
        const auto uploaded = Protocol::FileUploadResult::fromJson(files.takeFirst().data);
        QVERIFY(uploaded && uploaded->ok && uploaded->file_id == id);

        channel.setReadPaused(true);
        const auto download = Protocol::FileDownload{id}.toJson();
        const auto get = channel.send(Type::File_download, download);
        QVERIFY(!get.isEmpty());
        QTRY_VERIFY(data->bytesAvailable() > 0);
        const auto first = alice.sendMessage(Type::Single_chat, Protocol::SingleChatRequest{2, "hello", 0}.toJson());
        const auto second = bob.sendMessage(Type::Single_chat, Protocol::SingleChatRequest{1, "reply", 0}.toJson());
        QTRY_VERIFY(toAlice.contains(first) && toAlice.contains(second));
        QTRY_VERIFY(toBob.contains(first) && toBob.contains(second));
        QVERIFY(files.isEmpty());
        channel.setReadPaused(false);
        QTRY_COMPARE(files.size(), 1);
        QCOMPARE(files.first().request_id, get);
        const auto part = Protocol::FileDownloadChunk::fromJson(files.takeFirst().data);
        QVERIFY(part && part->last);
        QCOMPARE(QByteArray::fromBase64(part->data.toLatin1()), bytes);

        data->abort();
        QTRY_VERIFY(!channel.ready());
        QVERIFY(alice.isEncrypted() && alice.hasSession());
        QVERIFY(!channel.send(Type::File_download, download).isEmpty());
        QTRY_COMPARE(files.size(), 1);
        QCOMPARE(files.first().type, Type::File_download_chunk);
        files.clear();
        FileTransferService transfers([&](Type type, const QJsonObject &data) {
            return channel.send(type, data);
        });
        connect(&channel, &FileChannel::messageReceived, &transfers, &FileTransferService::handleMessage);
        connect(&channel, &FileChannel::interrupted, &transfers, &FileTransferService::suspendTransfers);
        connect(&channel, &FileChannel::retryAvailable, &transfers, &FileTransferService::resumeTransfers);
        bool hold = false;
        transfers.setPendingBytes([&]() -> qint64 { return hold ? 1024 * 1024 : channel.pendingBytes(); });
        connect(&transfers, &FileTransferService::uploadProgress, &transfers, [&](qint64 sent, qint64) {
            if (sent == bytes.size())
                hold = true;
        });
        QSignalSpy completed(&transfers, &FileTransferService::uploaded);
        QSignalSpy errors(&transfers, &FileTransferService::failed);
        QFile source(dir.filePath("resume.bin"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(bytes + "end"), bytes.size() + 3);
        source.close();
        transfers.uploadFile("F:2", source.fileName(), true);
        const auto firstSaved = [&] {
            const QDir parts(dir.filePath("files/.mychat-parts"));
            const auto entries = parts.entryInfoList({"*.part"}, QDir::Files);
            if (entries.isEmpty())
                return false;
            QFile file(entries.first().absoluteFilePath());
            return file.open(QIODevice::ReadOnly) && file.read(bytes.size()) == bytes;
        };
        QTRY_VERIFY(hold && firstSaved());
        auto *interrupted = channel.findChild<ChatClient *>();
        QVERIFY(interrupted && interrupted->isEncrypted());
        interrupted->abort();
        hold = false;
        QTRY_COMPARE(completed.size(), 1);
        QVERIFY(errors.isEmpty());
        QCOMPARE(files.size(), 3);
        QCOMPARE(files.at(1).type, Type::File_upload_begin_result);
        QCOMPARE(files.at(1).data.value("next_seq").toInt(), 1);
        QVERIFY(alice.isEncrypted() && bob.isEncrypted());
        alice.closeConnection();
        QTRY_VERIFY(!channel.ready());
        bob.closeConnection();
        QTRY_COMPARE(server.findChildren<QSslSocket *>().size(), 0);
    }

    void cleanupTestCase() { IdempotencyTest::close(); }
};

QTEST_GUILESS_MAIN(FileChannelTest)
#include "filechanneltest.moc"
