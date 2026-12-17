#include <QtTest>
#include "filetransferservice.h"

using Type = Protocol::MessageType;

class FileTransferTest : public QObject
{
    Q_OBJECT

    QList<Protocol::MessageData> sent;
    FileTransferService service{[this](Type type, const QJsonObject &data) {
        const QString id = QString::number(sent.size() + 1);
        sent.append(Protocol::MessageData{type, id, data});
        return id;
    }};

    void chunk(QString request, QString id, int seq, bool last, QByteArray bytes)
    {
        Protocol::FileDownloadChunk part{id, seq, 2, last, QString::fromLatin1(bytes.toBase64())};
        if (id == "f" && seq == 0)
            part.sha256 = QString::fromLatin1(QCryptographicHash::hash("abcd", QCryptographicHash::Sha256).toHex());
        service.handleMessage({Type::File_download_chunk, request, part.toJson()});
    }

private slots:
    void cleanup()
    {
        service.cancelAll();
        sent.clear();
    }

    void uploadPreservesBytesAndDestination()
    {
        QSignalSpy ready(&service, &FileTransferService::uploaded);
        QSignalSpy errors(&service, &FileTransferService::failed);
        const QByteArray bytes = QByteArray(400 * 1024, 'a') + "end";
        service.uploadBytes("group", "a.png", bytes, true);
        service.uploadBytes("friend", "b", "other", false);
        QCOMPARE(errors.size(), 1);
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent.first().type, Type::File_upload_begin);

        Protocol::FileUploadBeginResult begin{true, "file", {}};
        service.handleMessage({Type::File_upload_begin_result, "old", begin.toJson()});
        QCOMPARE(sent.size(), 1);
        service.handleMessage({Type::File_upload_begin_result, "1", begin.toJson()});
        QTRY_COMPARE(sent.size(), 3);
        QByteArray received;
        for (int i = 1; i <= 2; ++i)
        {
            QCOMPARE(sent[i].type, Type::File_upload_chunk);
            auto part = Protocol::FileUploadChunk::fromJson(sent[i].data);
            QVERIFY(part.has_value());
            QCOMPARE(part->seq, i - 1);
            QCOMPARE(part->last, i == 2);
            received += QByteArray::fromBase64(part->data.toLatin1());
        }
        QCOMPARE(received, bytes);
        Protocol::FileUploadResult result{true, "old", {}};
        service.handleMessage({Type::File_upload_result, {}, result.toJson()});
        QVERIFY(ready.isEmpty());
        result.file_id = "file";
        service.handleMessage({Type::File_upload_result, {}, result.toJson()});
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first()[0].toString(), QString("group"));
        QVERIFY(ready.first()[1].toJsonObject()["as_file"].toBool());
        QCOMPARE(ready.first()[2].toByteArray(), bytes);
    }

    void parallelDownloadsAndCache()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("sub/file.bin");
        QSignalSpy images(&service, &FileTransferService::imageReady);
        QSignalSpy files(&service, &FileTransferService::fileReady);
        service.downloadFile("f", path);
        service.downloadImage("i");
        service.downloadImage("i");
        QTRY_COMPARE(sent.size(), 2);
        chunk("1", "f", 0, false, "ab");
        QVERIFY(!QFile::exists(path));
        chunk("2", "i", 0, false, "img");
        chunk("1", "f", 1, true, "cd");
        chunk("2", "i", 1, true, "data");
        QTRY_COMPARE(images.size(), 1);
        QCOMPARE(images.first()[1].toByteArray(), QByteArray("imgdata"));
        QTRY_COMPARE(files.size(), 1);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("abcd"));
        service.downloadFile("f", path);
        QTRY_COMPARE(files.size(), 2);
        QTRY_COMPARE(sent.size(), 2);
    }

    void interruptedTransfersCanRestart()
    {
        QSignalSpy errors(&service, &FileTransferService::failed);
        QSignalSpy images(&service, &FileTransferService::imageReady);
        service.uploadBytes("chat", "a", {}, false);
        QVERIFY(sent.isEmpty());
        service.uploadBytes("chat", "a", "data", false);
        service.downloadImage("i");
        QTRY_COMPARE(sent.size(), 2);
        chunk("2", "i", 0, false, "old");
        service.cancelAll();
        QCOMPARE(errors.size(), 2);
        service.uploadBytes("chat", "a", "new", false);
        service.downloadImage("i");
        QTRY_COMPARE(sent.size(), 4);
        chunk("2", "i", 1, true, "late");
        QVERIFY(images.isEmpty());
        chunk("4", "i", 1, true, "out of order");
        QCOMPARE(errors.size(), 3);
        service.downloadImage("i");
        QTRY_COMPARE(sent.size(), 5);
        chunk("5", "i", 0, false, "new");
        chunk("5", "i", 1, true, "image");
        QTRY_COMPARE(images.size(), 1);
        QCOMPARE(images.first()[1].toByteArray(), QByteArray("newimage"));
    }
};

QTEST_GUILESS_MAIN(FileTransferTest)
#include "filetransfertest.moc"
