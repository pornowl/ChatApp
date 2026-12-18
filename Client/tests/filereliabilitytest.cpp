#include "chatscenariofixture.h"
#include "net/filechannel.h"
#include "services/filetransferservice.h"
#include "partialfile.h"
#include <algorithm>
#include <QSqlQuery>

namespace {
constexpr int chunk = PartialFile::ChunkBytes;
constexpr int limit = PartialFile::MaxBytes;

QString hashFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? PartialFile::digest(file) : QString();
}

// 各片内容不同，可识别断点偏移错误和重复写入。
bool generate(const QString &path, int size, int seed = 0)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    for (int seq = 0; size > 0; ++seq) {
        const int length = qMin(size, chunk);
        if (file.write(QByteArray(length, char(seed + seq))) != length) return false;
        size -= length;
    }
    return file.flush();
}

bool hasFirstChunk(const QString &folder, char firstByte)
{
    const QDir parts(folder + "/.mychat-parts");
    for (const auto &path : parts.entryList({"*.part"}, QDir::Files)) {
        QFile file(parts.filePath(path));
        if (file.open(QIODevice::ReadOnly) && file.read(chunk) == QByteArray(chunk, firstByte))
            return true;
    }
    return false;
}

struct Transfer {
    FileChannel channel;
    QList<int> starts, offsets, sent, received;
    QString uploadId;
    QList<QJsonObject> uploads;
    QStringList downloads, errors;
    bool holdUpload = false;
    bool holdDownload = false;
    bool corruptUpload = false;
    bool corruptDownload = false;
    FileTransferService files;

    static void corrupt(QJsonObject &data)
    {
        auto bytes = QByteArray::fromBase64(data["data"].toString().toLatin1());
        bytes[0] = char(bytes.at(0) ^ 1);
        data["data"] = QString::fromLatin1(bytes.toBase64());
    }

    explicit Transfer(Peer &peer)
        : channel(&peer.client),
          files([this](Type t, QJsonObject data) {
              if (t == Type::File_upload_chunk) {
                  sent.append(data["seq"].toInt());
                  if (corruptUpload && !data["seq"].toInt()) corrupt(data);
              }
              if (t == Type::File_download) offsets.append(data["start_seq"].toInt());
              return channel.send(t, data);
          })
    {
        QObject::connect(&channel, &FileChannel::messageReceived, &files, [this](Frame f) {
            if (f.type == Type::File_upload_begin_result) {
                starts.append(f.data["next_seq"].toInt());
                uploadId = f.data["file_id"].toString();
            }
            if (f.type == Type::File_download_chunk) {
                received.append(f.data["seq"].toInt());
                if (corruptDownload && !f.data["seq"].toInt()) corrupt(f.data);
                if (holdDownload) channel.setReadPaused(true);
            }
            files.handleMessage(f);
        });
        QObject::connect(&channel, &FileChannel::interrupted, &files, &FileTransferService::suspendTransfers);
        QObject::connect(&channel, &FileChannel::retryAvailable, &files, &FileTransferService::resumeTransfers);
        QObject::connect(&files, &FileTransferService::readPaused, &channel, &FileChannel::setReadPaused);
        files.setPendingBytes([this]() -> qint64 {
            return holdUpload && !sent.isEmpty() ? 1024 * 1024 : channel.pendingBytes();
        });
        QObject::connect(&files, &FileTransferService::uploaded, &files,
                         [this](const QString &, const QJsonObject &meta) { uploads.append(meta); });
        QObject::connect(&files, &FileTransferService::fileReady, &files,
                         [this](const QString &, const QString &path) { downloads.append(path); });
        QObject::connect(&files, &FileTransferService::failed, &files,
                         [this](const QString &reason) { errors.append(reason); });
    }

    void disconnectFile()
    {
        auto *socket = channel.findChild<ChatClient *>();
        QVERIFY(socket && socket->isEncrypted());
        socket->abort();
        holdUpload = holdDownload = false;
        channel.setReadPaused(false);
    }
};
}

class FileReliabilityTest : public ChatScenarioFixture
{
    Q_OBJECT
    Peer alice, bob;
    const QString legacyId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString folder, source, target;

    void startUpload(Transfer &t)
    {
        t.files.uploadFile("F:" + QString::number(bob.info.uid), source, true);
    }

    void share(const QJsonObject &meta)
    {
        QVERIFY(!meta["id"].toString().isEmpty());
        const auto text = QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact));
        const auto key = alice.send(Type::Single_chat,
            Protocol::SingleChatRequest{bob.info.uid, text, 2}.toJson());
        QVERIFY(!key.isEmpty());
        QTRY_COMPARE(bob.last(Type::Single_chat)["text"].toString(), text);
    }

    void uploadAndShare(Transfer &t)
    {
        const auto count = t.uploads.size();
        startUpload(t);
        QTRY_COMPARE_WITH_TIMEOUT(t.uploads.size(), count + 1, 20000);
        const auto &meta = t.uploads.last();
        QCOMPARE(meta["size"].toInteger(), QFileInfo(source).size());
        QCOMPARE(hashFile(dir.filePath("files/" + meta["id"].toString())), hashFile(source));
        share(meta);
    }

private slots:
    void initTestCase()
    {
        // 用旧版 files 表启动真实服务端，验证自动补列。
        {
            QVERIFY(dir.isValid());
            QVERIFY(QDir().mkpath(dir.filePath("files")));
            QVERIFY(generate(dir.filePath("files/" + legacyId), 77, 6));
            auto db = QSqlDatabase::addDatabase("QSQLITE", "legacy");
            db.setDatabaseName(dir.filePath("chatserver.db"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TABLE files(file_id TEXT PRIMARY KEY, owner_id INTEGER NOT NULL,"
                           "name TEXT NOT NULL, size INTEGER NOT NULL, created_at INTEGER NOT NULL)"));
            q.prepare("INSERT INTO files VALUES(?,1,'legacy.bin',77,1)");
            q.addBindValue(legacyId);
            QVERIFY(q.exec());
        }
        QSqlDatabase::removeDatabase("legacy");
        setupScenario();
        if (QTest::currentTestFailed()) return;
        signIn(alice, "transfer01");
        signIn(bob, "transfer02");
        if (!QTest::currentTestFailed()) addFriend(alice, bob);
    }

    void cleanupTestCase()
    {
        alice.client.closeConnection();
        bob.client.closeConnection();
        stopHost();
    }

    void init()
    {
        folder = dir.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVERIFY(QDir().mkpath(folder));
        source = folder + QStringLiteral("/测试 附件.bin");
        target = folder + "/received.bin";
        QVERIFY(alice.client.sessionReady() && bob.client.sessionReady());
    }

    void sizes_data()
    {
        QTest::addColumn<int>("size");
        QTest::newRow("empty") << 0;
        QTest::newRow("one-byte") << 1;
        QTest::newRow("below-chunk") << chunk - 1;
        QTest::newRow("exact-chunk") << chunk;
        QTest::newRow("above-chunk") << chunk + 1;
        QTest::newRow("over-limit") << limit + 1;
    }

    void sizes()
    {
        QFETCH(int, size);
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, size));
        if (!size || size > limit) {
            startUpload(up);
            QTRY_COMPARE(up.errors.size(), 1);
            QVERIFY(up.starts.isEmpty() && up.sent.isEmpty() && up.uploads.isEmpty());
            return;
        }
        uploadAndShare(up);
        if (QTest::currentTestFailed()) return;
        QCOMPARE(up.uploads.first()["name"].toString(), QFileInfo(source).fileName());
        down.files.downloadFile(up.uploads.first()["id"].toString(), target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(up.sent.size(), (size + chunk - 1) / chunk);
        QCOMPARE(up.sent, down.received);
        QCOMPARE(hashFile(target), hashFile(source));
        QVERIFY(up.errors.isEmpty() && down.errors.isEmpty());
    }

    void legacyFileAfterMigration()
    {
        Transfer down(bob);
        share({{"id", legacyId}, {"name", "legacy.bin"}, {"size", 77}});
        down.files.downloadFile(legacyId, target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(hashFile(target), hashFile(dir.filePath("files/" + legacyId)));
    }

    void interruptBothDirections()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, 3 * chunk + 7, 33));
        up.holdUpload = true;
        startUpload(up);
        QTRY_VERIFY(hasFirstChunk(dir.filePath("files"), 33));
        up.disconnectFile();
        QVERIFY(alice.client.sessionReady());
        QTRY_COMPARE(up.uploads.size(), 1);
        QCOMPARE(up.starts, QList<int>({0, 1}));
        QCOMPARE(up.sent, QList<int>({0, 1, 2, 3}));
        share(up.uploads.first());
        down.holdDownload = true;
        down.files.downloadFile(up.uploads.first()["id"].toString(), target);
        QTRY_VERIFY(hasFirstChunk(folder, 33));
        QVERIFY(!QFile::exists(target));
        down.disconnectFile();
        QVERIFY(bob.client.sessionReady());
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(down.offsets, QList<int>({0, 1}));
        QCOMPARE(down.received, up.sent);
        QCOMPARE(hashFile(target), hashFile(source));
        QVERIFY(up.errors.isEmpty() && down.errors.isEmpty());
    }

    void changedSource()
    {
        Transfer up(alice);
        QVERIFY(generate(source, chunk + 21, 44));
        up.holdUpload = true;
        startUpload(up);
        QTRY_VERIFY(hasFirstChunk(dir.filePath("files"), 44));
        up.disconnectFile();
        QVERIFY(generate(source, chunk + 21, 45));
        QTRY_COMPARE(up.errors.size(), 1);
        QVERIFY(up.uploads.isEmpty());
        QCOMPARE(up.starts.size(), 1);
        uploadAndShare(up);
        QCOMPARE(up.starts, QList<int>({0, 0}));
    }

    void corruptedChunks()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, chunk + 1, 50));
        up.corruptUpload = true;
        startUpload(up);
        QTRY_COMPARE(up.errors.size(), 1);
        QVERIFY(up.uploads.isEmpty());
        QVERIFY(!QFile::exists(dir.filePath("files/" + up.uploadId)));
        up.corruptUpload = false;
        uploadAndShare(up);
        if (QTest::currentTestFailed()) return;
        QCOMPARE(up.starts, QList<int>({0, 0}));
        const auto id = up.uploads.first()["id"].toString();
        down.corruptDownload = true;
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.errors.size(), 1);
        QVERIFY(!QFile::exists(target) && down.downloads.isEmpty());
        down.corruptDownload = false;
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(down.offsets, QList<int>({0, 0}));
        QCOMPARE(hashFile(target), hashFile(source));
    }

    void damagedServerCopy()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, chunk + 3, 61));
        uploadAndShare(up);
        if (QTest::currentTestFailed()) return;
        const auto id = up.uploads.first()["id"].toString();
        QVERIFY(generate(dir.filePath("files/" + id), chunk + 3, 62));
        down.files.downloadFile(id, target);
        QTRY_VERIFY(!down.downloads.isEmpty() || !down.errors.isEmpty());
        QVERIFY2(down.downloads.isEmpty(), "corrupt server copy reported as downloaded");
        QVERIFY(!QFile::exists(target));
        QCOMPARE(down.errors.size(), 1);
        QVERIFY(down.received.isEmpty());
        QVERIFY(generate(dir.filePath("files/" + id), chunk + 3, 61));
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(hashFile(target), hashFile(source));
    }

    void serverCommitFailure()
    {
        Transfer up(alice);
        QVERIFY(generate(source, chunk + 29, 64));
        up.holdUpload = true;
        startUpload(up);
        QTRY_VERIFY(hasFirstChunk(dir.filePath("files"), 64));
        QVERIFY(!up.uploadId.isEmpty());
        // 模拟写入过程正常，但最终路径被占用，临时文件无法提交。
        const auto blocked = dir.filePath("files/" + up.uploadId);
        QVERIFY(QDir().mkdir(blocked));
        up.holdUpload = false;
        QTRY_COMPARE(up.errors.size(), 1);
        QVERIFY(up.uploads.isEmpty());
        QVERIFY(QFileInfo(blocked).isDir());
        uploadAndShare(up);
        QCOMPARE(up.starts, QList<int>({0, 1}));
    }

    void restartDuringUpload()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, 2 * chunk + 3, 65));
        up.holdUpload = true;
        startUpload(up);
        QTRY_VERIFY(hasFirstChunk(dir.filePath("files"), 65));
        host.kill();
        QVERIFY(host.waitForFinished(5000));
        QTRY_VERIFY(!alice.client.isEncrypted() && !bob.client.isEncrypted());
        up.holdUpload = false;
        startHost();
        QTRY_VERIFY_WITH_TIMEOUT(alice.client.sessionReady() && bob.client.sessionReady(), 15000);
        QTRY_COMPARE_WITH_TIMEOUT(up.uploads.size(), 1, 10000);
        QCOMPARE(up.starts, QList<int>({0, 1}));
        QCOMPARE(up.sent, QList<int>({0, 1, 2}));
        share(up.uploads.first());
        down.files.downloadFile(up.uploads.first()["id"].toString(), target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(hashFile(target), hashFile(source));
        QVERIFY(up.errors.isEmpty() && down.errors.isEmpty());
    }

    void downloadQueueAndWriteFailure()
    {
        Transfer up(alice), down(bob);
        QHash<QString, QString> expected;
        for (int i = 0; i < 5; ++i) {
            QVERIFY(generate(source, chunk + 13, 70 + i));
            uploadAndShare(up);
            if (QTest::currentTestFailed()) return;
            expected.insert(target + QString::number(i), hashFile(source));
        }
        // 目的目录被普通文件占用，打开临时文件应失败，并释放下载名额。
        const auto first = up.uploads.first()["id"].toString();
        down.files.downloadFile(first, source + "/invalid.bin");
        QTRY_COMPARE(down.errors.size(), 1);
        QVERIFY(down.downloads.isEmpty());
        for (int i = 0; i < 5; ++i) {
            const auto id = up.uploads[i]["id"].toString();
            const auto path = target + QString::number(i);
            down.files.downloadFile(id, path);
            down.files.downloadFile(id, path);
        }
        QTRY_COMPARE_WITH_TIMEOUT(down.downloads.size(), 5, 15000);
        QCOMPARE(down.offsets.size(), 5);
        QCOMPARE(down.errors.size(), 1);
        for (auto it = expected.cbegin(); it != expected.cend(); ++it)
            QCOMPARE(hashFile(it.key()), it.value());
    }

    void existingDestination()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, chunk + 1, 80));
        uploadAndShare(up);
        if (QTest::currentTestFailed()) return;
        const auto id = up.uploads.first()["id"].toString();
        QVERIFY(generate(target, chunk + 1, 81));
        const auto original = hashFile(target);
        down.files.downloadFile(id, target);
        QTRY_VERIFY(!down.downloads.isEmpty() || !down.errors.isEmpty());
        QCOMPARE(hashFile(target), original);
        QVERIFY2(down.downloads.isEmpty(), "an unrelated file was treated as a successful download");
        QCOMPARE(down.errors.size(), 1);
        QVERIFY(QFile::rename(target, target + ".old"));
        QVERIFY(QFile::copy(source, target));
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(down.offsets, QList<int>({1, 1}));
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.downloads.size(), 2);
        QCOMPARE(down.offsets.size(), 2);
        QVERIFY(generate(target, chunk + 1, 81));
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.errors.size(), 2);
        QCOMPARE(down.downloads.size(), 2);
        QCOMPARE(hashFile(target), original);
    }

    void destinationAppearsDuringDownload()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, 2 * chunk + 17, 82));
        uploadAndShare(up);
        if (QTest::currentTestFailed()) return;
        const auto id = up.uploads.first()["id"].toString();
        down.holdDownload = true;
        down.files.downloadFile(id, target);
        QTRY_VERIFY(hasFirstChunk(folder, 82));
        QVERIFY(generate(target, 11, 83));
        const auto original = hashFile(target);
        down.holdDownload = false;
        down.channel.setReadPaused(false);
        QTRY_COMPARE(down.errors.size(), 1);
        QVERIFY(down.downloads.isEmpty());
        QCOMPARE(hashFile(target), original);
        QVERIFY(QFile::rename(target, target + ".old"));
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(hashFile(target), hashFile(source));
    }

    void interruptedTwice()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, 3 * chunk + 9, 85));
        uploadAndShare(up);
        if (QTest::currentTestFailed()) return;
        const auto id = up.uploads.first()["id"].toString();
        down.holdDownload = true;
        down.files.downloadFile(id, target);
        QTRY_VERIFY(hasFirstChunk(folder, 85));
        down.disconnectFile();
        down.holdDownload = true;
        QTRY_COMPARE(down.received.size(), 2);
        down.disconnectFile();
        QTRY_COMPARE(down.errors.size(), 1);
        QVERIFY(!QFile::exists(target));
        QCOMPARE(down.offsets, QList<int>({0, 1}));
        down.files.downloadFile(id, target);
        QTRY_COMPARE(down.downloads.size(), 1);
        QCOMPARE(hashFile(target), hashFile(source));
    }

    void maximumFileAndChatLatency()
    {
        Transfer up(alice), down(bob);
        QVERIFY(generate(source, limit, 87));
        const auto expected = hashFile(source);
        QVERIFY(!expected.isEmpty());
        measureChat("idle", nullptr, nullptr);
        if (QTest::currentTestFailed()) return;
        measureChat("upload", &up, nullptr);
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(up.uploads.size(), 1, 30000);
        QCOMPARE(up.sent.size(), 128);
        share(up.uploads.first());
        measureChat("download", &down, &up.uploads.first());
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(down.downloads.size(), 1, 30000);
        QCOMPARE(down.received, up.sent);
        QCOMPARE(QFileInfo(target).size(), qint64(limit));
        QCOMPARE(hashFile(target), expected);
        QVERIFY(up.errors.isEmpty() && down.errors.isEmpty());
    }

private:
    // 首片发出或收到后才启动计时链，每次只有一条聊天消息在途。
    void measureChat(const QString &phase, Transfer *transfer, const QJsonObject *download)
    {
        QEventLoop loop;
        QElapsedTimer clock;
        QList<qint64> samples;
        QString key, body;
        constexpr int count = 50;
        auto next = [&] {
            body = phase + "-" + QString::number(samples.size());
            const auto data = Protocol::SingleChatRequest{bob.info.uid, body}.toJson();
            clock.start();
            key = alice.send(Type::Single_chat, data);
        };
        connect(&bob.client, &ChatClient::messageReceived, &loop, [&](const Frame &f) {
            if (f.type != Type::Single_chat || f.request_id != key) return;
            samples.append(clock.nsecsElapsed());
            QCOMPARE(f.data["text"].toString(), body);
            if (samples.size() == count) loop.quit();
            else next();
        });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        if (!transfer) {
            next();
        } else if (download) {
            connect(&transfer->channel, &FileChannel::messageReceived, &loop, [&](const Frame &f) {
                if (key.isEmpty() && f.type == Type::File_download_chunk) next();
            });
            transfer->files.downloadFile(download->value("id").toString(), target);
        } else {
            connect(&transfer->files, &FileTransferService::uploadProgress, &loop, next,
                    Qt::SingleShotConnection);
            startUpload(*transfer);
        }
        loop.exec();
        QCOMPARE(samples.size(), count);
        if (transfer) {
            QVERIFY(transfer->errors.isEmpty());
            QVERIFY(transfer->downloads.isEmpty() && transfer->uploads.isEmpty());
        }
        std::sort(samples.begin(), samples.end());
        qInfo() << phase << "TLS chat latency ms, n=50 p50" << samples[24] / 1e6
                << "p95" << samples[47] / 1e6 << "max" << samples.last() / 1e6;
    }

};

QTEST_MAIN(FileReliabilityTest)
#include "filereliabilitytest.moc"
