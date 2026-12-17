#include "filetransferservice.h"

#include <QCryptographicHash>
#include <QLineEdit>
#include <QtTest>

using Type = Protocol::MessageType;
using Frame = Protocol::MessageData;

class FileStreamingTest : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;

    static Frame begin(const QString &request, const QString &id)
    {
        return {Type::File_upload_begin_result, request, Protocol::FileUploadBeginResult{true, id, {}}.toJson()};
    }

    static Frame part(const QString &request, const QString &id, int seq, int total, const QByteArray &bytes)
    {
        Protocol::FileDownloadChunk chunk{id, seq, total, seq == total - 1, QString::fromLatin1(bytes.toBase64())};
        chunk.sha256 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        return {Type::File_download_chunk, request, chunk.toJson()};
    }

private slots:
    void streamAtLimit()
    {
        QVERIFY(dir.isValid());
        QFile source(dir.filePath("large.bin"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCryptographicHash expected(QCryptographicHash::Sha256);
        for (int i = 0; i < 50; ++i)
        {
            const QByteArray block(1024 * 1024, char(i));
            QCOMPARE(source.write(block), block.size());
            expected.addData(block);
        }
        source.close();

        const auto path = dir.filePath("result/file.bin");
        int requests = 0;
        int chunks = 0;
        int ticks = 0;
        int ticksAtStart = 0;
        bool valid = true;
        qint64 pending = 1024 * 1024;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&] { ++ticks; });
        timer.start(1);
        FileTransferService files([&](Type type, const QJsonObject &data) -> QString {
            ++requests;
            valid &= QThread::currentThread() == thread();
            if (type == Type::File_download)
                return "download";
            if (type == Type::File_upload_begin)
                return "upload";
            const auto chunk = Protocol::FileUploadChunk::fromJson(data);
            if (!chunk || chunk->seq != chunks || QFileInfo::exists(path))
            {
                valid = false;
                return {};
            }
            if (!chunks)
                ticksAtStart = ticks;
            ++chunks;
            Protocol::FileDownloadChunk received{"remote", chunk->seq, 128, chunk->last, chunk->data};
            if (!chunk->seq)
                received.sha256 = QString::fromLatin1(expected.result().toHex());
            files.handleMessage({Type::File_download_chunk, "download", received.toJson()});
            return "chunk";
        });
        files.setPendingBytes([&] { return pending; });
        QLineEdit input;
        input.show();
        int handledAt = 0;
        connect(&files, &FileTransferService::uploadProgress, &input, [&](qint64, qint64) {
            if (chunks == 8)
                QTimer::singleShot(0, &input, [&] {
                    QTest::keyClicks(&input, "chat");
                    handledAt = chunks;
                });
        });
        QSignalSpy ready(&files, &FileTransferService::fileReady);
        QSignalSpy uploaded(&files, &FileTransferService::uploaded);
        QSignalSpy errors(&files, &FileTransferService::failed);
        files.downloadFile("remote", path);
        files.uploadFile("F:1", source.fileName(), false);
        QTRY_COMPARE(requests, 2);
        files.handleMessage(begin("upload", "remote"));
        QTest::qWait(45);
        QCOMPARE(chunks, 0);
        pending = 0;
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 15000);
        QVERIFY(valid);
        QCOMPARE(chunks, 128);
        QVERIFY(ticks > ticksAtStart);
        QCOMPARE(input.text(), QString("chat"));
        QVERIFY(handledAt >= 8 && handledAt < chunks);
        QVERIFY(errors.isEmpty());
        files.handleMessage({Type::File_upload_result, {}, Protocol::FileUploadResult{true, "remote", {}}.toJson()});
        QCOMPARE(uploaded.size(), 1);
        QVERIFY(uploaded.first()[2].toByteArray().isEmpty());
        QCOMPARE(uploaded.first()[1].toJsonObject()["size"].toInteger(), source.size());
        QFile result(path);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCryptographicHash actual(QCryptographicHash::Sha256);
        QVERIFY(actual.addData(&result));
        QCOMPARE(actual.result(), expected.result());
    }

    void cancellationAndLateFrames()
    {
        int requests = 0;
        FileTransferService files([&](Type, const QJsonObject &) { return QString::number(++requests); });
        QSignalSpy ready(&files, &FileTransferService::fileReady);
        QSignalSpy paused(&files, &FileTransferService::readPaused);
        const auto path = dir.filePath("cancel.bin");
        files.downloadFile("doc", path);
        QTRY_COMPARE(requests, 1);
        for (int i = 0; i < 4; ++i)
            files.handleMessage(part("1", "doc", i, 5, "old"));
        QCOMPARE(paused.size(), 1);
        QVERIFY(paused.first().first().toBool());
        files.cancelAll();
        files.downloadFile("doc", path);
        QTRY_COMPARE(requests, 2);
        QTRY_COMPARE(paused.size(), 2);
        QVERIFY(!paused.last().first().toBool());
        QVERIFY(!QFile::exists(path));
        files.handleMessage(part("1", "doc", 4, 5, "late"));
        files.handleMessage(part("2", "doc", 0, 1, "new"));
        QTRY_COMPARE(ready.size(), 1);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("new"));
    }

    void invalidChunkAndDestination()
    {
        int requests = 0;
        FileTransferService files([&](Type, const QJsonObject &) { return QString::number(++requests); });
        QSignalSpy errors(&files, &FileTransferService::failed);
        QSignalSpy ready(&files, &FileTransferService::fileReady);
        const auto path = dir.filePath("bad.bin");
        files.downloadFile("bad", path);
        QTRY_COMPARE(requests, 1);
        auto bad = part("1", "bad", 0, 1, "test");
        bad.data[Field::DATA] = "***";
        files.handleMessage(bad);
        QTRY_COMPARE(errors.size(), 1);
        QVERIFY(!QFile::exists(path));
        files.downloadFile("bad", path);
        QTRY_COMPARE(requests, 2);
        files.handleMessage(part("2", "bad", 1, 2, "out of order"));
        QCOMPARE(errors.size(), 2);
        files.downloadFile("no", dir.path());
        QTRY_COMPARE(errors.size(), 3);
        QVERIFY(ready.isEmpty());
    }

    void concurrentLimitAndDuplicate()
    {
        int requests = 0;
        FileTransferService files([&](Type, const QJsonObject &) { return QString::number(++requests); });
        for (const auto &id : {"a", "b", "c", "d", "d"})
            files.downloadImage(id);
        QTRY_COMPARE(requests, 3);
        const Protocol::OperationResult missing{false, "missing"};
        files.handleMessage({Type::Operation_result, "unrelated", missing.toJson()});
        QCOMPARE(requests, 3);
        files.handleMessage({Type::Operation_result, "1", missing.toJson()});
        QTRY_COMPARE(requests, 4);
        files.cancelAll();
    }

    void cancelAndRestartUpload()
    {
        QList<Frame> sent;
        FileTransferService files([&](Type type, const QJsonObject &data) {
            sent.append({type, {}, data});
            return QString::number(sent.size());
        });
        QSignalSpy ready(&files, &FileTransferService::uploaded);
        files.uploadBytes("old", "a", QByteArray(500000, 'a'), true);
        files.handleMessage(begin("1", "old"));
        files.cancelAll();
        files.uploadBytes("new", "b", "replacement", true);
        files.handleMessage(begin("2", "new"));
        QTRY_COMPARE(sent.size(), 3);
        const auto chunk = Protocol::FileUploadChunk::fromJson(sent.last().data);
        QVERIFY(chunk && chunk->file_id == "new" && chunk->last);
        QCOMPARE(QByteArray::fromBase64(chunk->data.toLatin1()), QByteArray("replacement"));
        files.handleMessage({Type::File_upload_result, {}, Protocol::FileUploadResult{true, "old", {}}.toJson()});
        QVERIFY(ready.isEmpty());
        files.handleMessage({Type::File_upload_result, {}, Protocol::FileUploadResult{true, "new", {}}.toJson()});
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first()[0].toString(), QString("new"));
    }

    void asyncImage()
    {
        QList<Frame> sent;
        FileTransferService files([&](Type type, const QJsonObject &data) {
            sent.append({type, {}, data});
            return QString::number(sent.size());
        });
        QSignalSpy preview(&files, &FileTransferService::previewReady);
        QImage image(320, 240, QImage::Format_RGB32);
        image.fill(Qt::red);
        files.uploadImage("G:1", image, {});
        QVERIFY(sent.isEmpty());
        QTRY_COMPARE(sent.size(), 1);
        files.handleMessage(begin("1", "photo"));
        QTRY_COMPARE(sent.size(), 2);
        files.handleMessage({Type::File_upload_result, {}, Protocol::FileUploadResult{true, "photo", {}}.toJson()});
        QTRY_COMPARE(preview.size(), 1);
        QCOMPARE(preview.first()[1].value<QImage>().size(), image.size());
    }
};

QTEST_MAIN(FileStreamingTest)
#include "filestreamingtest.moc"
