#include "idempotencyfixture.h"
#include "services/fileservice.h"
#include "filetransferservice.h"

using Type = Protocol::MessageType;
using Frame = Protocol::MessageData;

class FileResumeTest : public QObject
{
    Q_OBJECT
    const QByteArray block = QByteArray(PartialFile::ChunkBytes, 'a');
    const QByteArray content = block + "tail";
    QTemporaryDir dir{"resume-XXXXXX"};

    static QString digest(const QByteArray &bytes)
    {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    }

    static qint64 partialSize(const QString &folder)
    {
        const auto files = QDir(folder + "/.mychat-parts").entryInfoList({"*.part"}, QDir::Files);
        // Windows 的目录项可能到写句柄关闭时才更新大小，用独立读句柄检查真实可读数据。
        if (files.isEmpty())
            return -1;
        QFile partial(files.first().absoluteFilePath());
        return partial.open(QIODevice::ReadOnly) ? partial.read(PartialFile::ChunkBytes).size() : -1;
    }

    static void save(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    }

private slots:
    void init()
    {
        QVERIFY(dir.isValid());
        auto db = QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(":memory:");
        QVERIFY(db.open() && ServerDatabase::initializeSchema() && IdempotencyTest::seed());
    }
    void cleanup() { IdempotencyTest::close(); }

    void uploadAfterRestart()
    {
        IdempotencyTest::Gateway gateway;
        const auto root = dir.filePath("server");
        const Protocol::FileUploadBegin request{"disk.bin", content.size(), digest(content)};
        {
            FileService server(gateway);
            server.start(root);
            server.handleFileUploadBeginMsg(&gateway.alice, {Type::File_upload_begin, "a", request.toJson()});
            QTRY_COMPARE(gateway.replies.size(), 1);
            const auto begin = Protocol::FileUploadBeginResult::fromJson(gateway.replies.takeFirst().data);
            QVERIFY(begin && begin->ok && begin->nextSeq == 0);
            const Protocol::FileUploadChunk first{begin->file_id, 0, QString::fromLatin1(block.toBase64()), false};
            server.handleFileUploadChunkMsg(&gateway.alice, {Type::File_upload_chunk, "1", first.toJson()});
            QTRY_COMPARE(partialSize(server.filesDir()), block.size());
            server.cleanupFileSessionsForSocket(&gateway.alice);
        }
        FileService server(gateway);
        server.start(root);
        server.handleFileUploadBeginMsg(&gateway.bob, {Type::File_upload_begin, "b", request.toJson()});
        QTRY_COMPARE(gateway.replies.size(), 1);
        const auto other = Protocol::FileUploadBeginResult::fromJson(gateway.replies.takeFirst().data);
        QVERIFY(other && other->ok && other->nextSeq == 0);
        server.cleanupFileSessionsForSocket(&gateway.bob);

        const auto source = dir.filePath("disk.bin");
        save(source, content);
        QList<int> sequences;
        FileTransferService client([&](Type type, const QJsonObject &data) {
            if (type == Type::File_upload_begin)
                server.handleFileUploadBeginMsg(&gateway.alice, {type, "u", data});
            else
            {
                sequences.append(data[Field::SEQ].toInt());
                server.handleFileUploadChunkMsg(&gateway.alice, {type, "u", data});
            }
            return QString("u");
        });
        QSignalSpy done(&client, &FileTransferService::uploaded);
        client.uploadFile("F:2", source, true);
        QTRY_COMPARE(gateway.replies.size(), 1);
        const auto response = gateway.replies.takeFirst();
        const auto grant = Protocol::FileUploadBeginResult::fromJson(response.data);
        QVERIFY(grant && grant->ok && grant->nextSeq == 1);
        client.handleMessage(response);
        QTRY_COMPARE(gateway.replies.size(), 1);
        client.handleMessage(gateway.replies.takeFirst());
        QCOMPARE(done.size(), 1);
        QCOMPARE(sequences, QList<int>{1});
        QFile result(server.filesDir() + "/" + grant->file_id);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), content);
    }

    void downloadAfterRestart()
    {
        IdempotencyTest::Gateway gateway;
        FileService server(gateway);
        server.start(dir.filePath("origin"));
        const Protocol::FileUploadBegin upload{"file.bin", content.size()};
        server.handleFileUploadBeginMsg(&gateway.alice, {Type::File_upload_begin, "u", upload.toJson()});
        const auto grant = Protocol::FileUploadBeginResult::fromJson(gateway.replies.takeFirst().data);
        QVERIFY(grant && grant->ok);
        const auto id = grant->file_id;
        for (int i = 0; i < 2; ++i)
        {
            const auto bytes = i ? QByteArray("tail") : block;
            const Protocol::FileUploadChunk part{id, i, QString::fromLatin1(bytes.toBase64()), i == 1};
            server.handleFileUploadChunkMsg(&gateway.alice, {Type::File_upload_chunk, "s", part.toJson()});
        }
        QTRY_COMPARE(gateway.replies.size(), 1);
        gateway.replies.clear();
        const auto folder = dir.filePath("download");
        const auto path = folder + "/file.bin";
        QList<int> starts;
        auto send = [&](Type type, const QJsonObject &data) {
            starts.append(data.value("start_seq").toInt());
            server.handleFileDownloadMsg(&gateway.alice, {type, "d", data});
            return QString("d");
        };
        {
            FileTransferService old(send);
            old.downloadFile(id, path);
            QTRY_COMPARE(gateway.replies.size(), 2);
            old.handleMessage(gateway.replies.takeFirst());
            gateway.replies.clear();
            QTRY_COMPARE(partialSize(folder), block.size());
            QVERIFY(!QFileInfo::exists(path));
        }
        FileTransferService client(send);
        QSignalSpy done(&client, &FileTransferService::fileReady);
        client.downloadFile(id, path);
        QTRY_COMPARE(gateway.replies.size(), 1);
        QCOMPARE(starts, QList<int>({0, 1}));
        const auto response = gateway.replies.takeFirst();
        QCOMPARE(response.data.value(Field::SEQ).toInt(), 1);
        client.handleMessage(response);
        QTRY_COMPARE(done.size(), 1);
        QFile result(path);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), content);
    }

    void changedSourceStopsRetry()
    {
        QList<Frame> requests;
        FileTransferService client([&](Type type, const QJsonObject &data) {
            requests.append({type, "u", data});
            return QString("u");
        });
        const auto path = dir.filePath("changed.bin");
        save(path, content);
        QSignalSpy errors(&client, &FileTransferService::failed);
        client.uploadFile("F:1", path, true);
        QTRY_COMPARE(requests.size(), 1);
        client.suspendTransfers();
        save(path, block + "diff");
        client.resumeTransfers();
        QTRY_COMPARE(errors.size(), 1);
        QCOMPARE(requests.size(), 1);
    }

    void corruptedDownloadNeverCommitted()
    {
        QStringList requests;
        FileTransferService client([&](Type, const QJsonObject &) {
            requests.append("get");
            return QString("get");
        });
        QSignalSpy errors(&client, &FileTransferService::failed);
        const auto path = dir.filePath("corrupt.bin");
        client.downloadFile("id", path);
        QTRY_COMPARE(requests.size(), 1);
        const Protocol::FileDownloadChunk part{"id", 0, 1, true, "YmFk", digest("good")};
        client.handleMessage({Type::File_download_chunk, "get", part.toJson()});
        QTRY_COMPARE(errors.size(), 1);
        QVERIFY(!QFile::exists(path));
    }

    void retryOnce()
    {
        QList<int> starts;
        FileTransferService client([&](Type, const QJsonObject &req) {
            starts.append(req.value("start_seq").toInt());
            return QString::number(starts.size());
        });
        const auto folder = dir.filePath("retry");
        QSignalSpy errors(&client, &FileTransferService::failed);
        client.downloadFile("id", folder + "/retry.bin");
        QTRY_COMPARE(starts.size(), 1);
        const Protocol::FileDownloadChunk part{"id", 0, 2, false, QString::fromLatin1(block.toBase64()), digest(content)};
        client.handleMessage({Type::File_download_chunk, "1", part.toJson()});
        QTRY_COMPARE(partialSize(folder), block.size());
        client.suspendTransfers();
        client.resumeTransfers();
        QTRY_COMPARE(starts.size(), 2);
        QCOMPARE(starts.last(), 1);
        client.suspendTransfers();
        client.resumeTransfers();
        QCOMPARE(errors.size(), 1);
        QCOMPARE(starts.size(), 2);
    }
};

QTEST_GUILESS_MAIN(FileResumeTest)
#include "fileresumetest.moc"
