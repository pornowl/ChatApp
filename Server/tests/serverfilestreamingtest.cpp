#include "idempotencyfixture.h"
#include "services/fileservice.h"

using namespace IdempotencyTest;

class ServerFileStreamingTest : public QObject
{
    Q_OBJECT

    static QString start(FileService &service, Gateway &gateway, qint64 size)
    {
        const Protocol::FileUploadBegin req{"sample.bin", size};
        service.handleFileUploadBeginMsg(&gateway.alice, {Type::File_upload_begin, "start", req.toJson()});
        const auto result = Protocol::FileUploadBeginResult::fromJson(gateway.replies.takeFirst().data);
        return result && result->ok ? result->file_id : QString();
    }

    static void send(FileService &service, Gateway &gateway, const QString &id,
                     int seq, const QString &encoded, bool last)
    {
        const Protocol::FileUploadChunk chunk{id, seq, encoded, last};
        service.handleFileUploadChunkMsg(&gateway.alice, {Type::File_upload_chunk, {}, chunk.toJson()});
    }

private slots:
    void init()
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open() && ServerDatabase::initializeSchema() && seed());
    }

    void cleanup() { IdempotencyTest::close(); }

    void roundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Gateway gateway;
        FileService service(gateway);
        service.start(dir.path());
        const QByteArray first(400 * 1024, 'x');
        const auto id = start(service, gateway, first.size() + 3);
        QVERIFY(!id.isEmpty());
        send(service, gateway, id, 0, QString::fromLatin1(first.toBase64()), false);
        QVERIFY(!QFile::exists(service.filesDir() + "/" + id));
        send(service, gateway, id, 1, "ZW5k", true);
        QTRY_COMPARE(gateway.replies.size(), 1);
        const auto result = Protocol::FileUploadResult::fromJson(gateway.replies.takeFirst().data);
        QVERIFY(result && result->ok);
        service.handleFileDownloadMsg(&gateway.alice, {Type::File_download, "get", Protocol::FileDownload{id}.toJson()});
        QTRY_COMPARE(gateway.replies.size(), 2);
        QByteArray received;
        for (int i = 0; i < 2; ++i)
        {
            const auto &frame = gateway.replies[i];
            QCOMPARE(frame.request_id, QString("get"));
            const auto chunk = Protocol::FileDownloadChunk::fromJson(frame.data);
            QVERIFY(chunk && chunk->total == 2 && chunk->seq == i && chunk->last == (i == 1));
            received.append(QByteArray::fromBase64(chunk->data.toLatin1()));
        }
        QCOMPARE(received, first + "end");
    }

    void rejectInvalidStream_data()
    {
        QTest::addColumn<int>("seq");
        QTest::addColumn<QString>("encoded");
        QTest::newRow("gap") << 2 << QString("YQ==");
        QTest::newRow("short") << 1 << QString("YQ==");
        QTest::newRow("long") << 1 << QString("YWJj");
        QTest::newRow("invalid") << 1 << QString("**");
    }

    void rejectInvalidStream()
    {
        QFETCH(int, seq);
        QFETCH(QString, encoded);
        QTemporaryDir dir;
        Gateway gateway;
        FileService service(gateway);
        service.start(dir.path());
        const auto id = start(service, gateway, 3);
        QVERIFY(!id.isEmpty());
        send(service, gateway, id, 0, "YQ==", false);
        send(service, gateway, id, seq, encoded, true);
        QTRY_COMPARE(gateway.replies.size(), 1);
        const auto result = Protocol::FileUploadResult::fromJson(gateway.replies.first().data);
        QVERIFY(result && !result->ok);
        QCOMPARE(scalar("SELECT COUNT(*) FROM files").toInt(), 0);
        QVERIFY(!QFile::exists(service.filesDir() + "/" + id));
    }

    void missingFileGetsImmediateResponse()
    {
        QTemporaryDir dir;
        Gateway gateway;
        FileService service(gateway);
        service.start(dir.path());
        const auto id = start(service, gateway, 3);
        QVERIFY(!id.isEmpty());
        service.handleFileDownloadMsg(&gateway.alice, {Type::File_download, "get", Protocol::FileDownload{id}.toJson()});
        QTRY_COMPARE(gateway.replies.size(), 1);
        QCOMPARE(gateway.replies.first().request_id, QString("get"));
        QCOMPARE(gateway.replies.first().type, Type::Operation_result);
        const auto status = Protocol::OperationResult::fromJson(gateway.replies.first().data);
        QVERIFY(status && !status->ok);
    }

    void disconnected()
    {
        QTemporaryDir dir;
        Gateway gateway;
        FileService service(gateway);
        service.start(dir.path());
        const auto id = start(service, gateway, 3);
        QVERIFY(!id.isEmpty());
        send(service, gateway, id, 0, "YQ==", false);
        service.cleanupFileSessionsForSocket(&gateway.alice);
        QCOMPARE(scalar("SELECT COUNT(*) FROM files").toInt(), 0);
        QVERIFY(!QFile::exists(service.filesDir() + "/" + id));
    }
};

QTEST_GUILESS_MAIN(ServerFileStreamingTest)
#include "serverfilestreamingtest.moc"
