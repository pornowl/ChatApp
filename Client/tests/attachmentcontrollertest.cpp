#include "ui_mainwindow.h"
#include "ui/windows/attachmentcontroller.h"
#include "ui/windows/chatpage.h"
#include "ui/windows/conversationcontroller.h"
#include "ui/chat/chatcomposer.h"
#include "ui/chat/conversationlist.h"
#include "ui/chat/messagerenderer.h"
#include "ui/chat/messagetimeline.h"
#include "ui/chat/textbubble.h"
#include "ui/common/theme.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "services/filetransferservice.h"
#include "selfinfo.h"

#include <QClipboard>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QtTest>

using Type = Protocol::MessageType;
using Peer = MessageService::ContactType;

namespace {
struct Scene
{
    SelfInfo self{101, "tester", "Tester", {}, {}};
    LocalStore store;
    MessageService messages{self.uid, store};
    RequestSender offline = [](Type, const QJsonObject &) { return QString(); };
    ContactPresenter contacts{store, self.uid, offline};
    GroupPresenter groups{store, self.uid, offline};
    QList<Protocol::MessageData> requests;
    FileTransferService files{[this](Type type, const QJsonObject &data) {
        const auto request = QString::number(requests.size() + 1);
        requests.append({type, request, data});
        return request;
    }};
    Ui::MainWindow ui;
    QWidget window;
    ChatPage *page;
    ConversationController *conversations;
    AttachmentController *attachments;

    Scene()
    {
        ui.setupUi(&window);
        ui.stackList->setCurrentIndex(0);
        page = new ChatPage(&ui);
        auto *list = new ConversationList(ui.listChats);
        auto *renderer = new MessageRenderer(*page->timeline(), self, store, contacts, groups);
        conversations = new ConversationController(*list, *page, *renderer, contacts, groups,
                                                   messages, store, self.uid);
        attachments = new AttachmentController(&window, *page, *conversations, files, store.messageRepo);
        window.show();
    }

    void complete(const QString &id)
    {
        const Protocol::FileUploadBeginResult begin{true, id, {}};
        files.handleMessage({Type::File_upload_begin_result, requests.first().request_id, begin.toJson()});
        QTRY_VERIFY(requests.size() > 1 && requests.last().type == Type::File_upload_chunk
                    && requests.last().data.value(Field::LAST).toBool());
        const Protocol::FileUploadResult result{true, id, {}};
        files.handleMessage({Type::File_upload_result, {}, result.toJson()});
    }
};
}

class AttachmentControllerTest : public QObject
{
    Q_OBJECT
    int m_account = 0;
    QTemporaryDir data{"attachments-XXXXXX"};

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        AppTheme::instance().initialize(qApp);
    }

    void clipboardImage_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<bool>("asFile");
        QTest::newRow("inline") << 1280 << false;
        QTest::newRow("large") << 1281 << true;
    }

    void clipboardImage()
    {
        if (QGuiApplication::platformName() != "offscreen")
            QSKIP("Only use the offscreen clipboard");
        QFETCH(int, width);
        QFETCH(bool, asFile);
        Scene scene;
        QVERIFY(scene.store.open(100 + ++m_account));
        scene.conversations->open(Peer::Friend, 7, "Alice");
        QSignalSpy uploaded(&scene.files, &FileTransferService::uploaded);
        QImage image(width, 8, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QGuiApplication::clipboard()->setImage(image);
        QTest::keyClick(scene.ui.editInput, Qt::Key_V, Qt::ControlModifier);
        QGuiApplication::clipboard()->clear();
        QTRY_COMPARE(scene.requests.size(), 1);
        scene.complete("photo");
        QCOMPARE(uploaded.size(), 1);
        const auto args = uploaded.first();
        QCOMPARE(args[0].toString(), QString("F:7"));
        QCOMPARE(args[1].toJsonObject()["as_file"].toBool(), asFile);
        auto decoded = QImage::fromData(args[2].toByteArray(), asFile ? "PNG" : "JPEG");
        QCOMPARE(decoded.size(), image.size());
        const auto &bubbles = scene.page->timeline()->bubbles();
        QCOMPARE(bubbles.size(), 1);
        QCOMPARE(bubbles.first()->fileId(), QString("photo"));
        QCOMPARE(bubbles.first()->isImageAttachment(), !asFile);
    }

    void largeImageKeepsSourceFile()
    {
        Scene scene;
        QVERIFY(scene.store.open(100 + ++m_account));
        scene.conversations->open(Peer::Friend, 7, "Alice");
        QImage image(12, 1281, QImage::Format_RGB32);
        image.fill(Qt::green);
        const auto path = data.filePath("original.bmp");
        QVERIFY(image.save(path));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QSignalSpy uploaded(&scene.files, &FileTransferService::uploaded);
        scene.page->composer()->imageSubmitted(image, path);
        QTRY_COMPARE(scene.requests.size(), 1);
        scene.complete("original");
        QCOMPARE(uploaded.size(), 1);
        const auto meta = uploaded.first()[1].toJsonObject();
        QCOMPARE(meta["name"].toString(), QString("original.bmp"));
        QVERIFY(meta["as_file"].toBool());
        QVERIFY(uploaded.first()[2].toByteArray().isEmpty());
        QByteArray sent;
        for (const auto &frame : scene.requests)
            if (frame.type == Type::File_upload_chunk)
                sent += QByteArray::fromBase64(frame.data.value(Field::DATA).toString().toLatin1());
        QCOMPARE(sent, source.readAll());
    }

    void dropOnlyOnChatPage()
    {
        Scene scene;
        QVERIFY(scene.store.open(100 + ++m_account));
        scene.conversations->open(Peer::Friend, 7, "Alice");
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        const auto path = data.filePath("drop.png");
        QVERIFY(image.save(path));
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(path)});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        const QPointF pos(10, 10);
#else
        const QPoint pos(10, 10);
#endif
        scene.ui.stackList->setCurrentIndex(1);
        QDragEnterEvent hidden(pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&scene.window, &hidden);
        QVERIFY(!hidden.isAccepted());
        scene.ui.stackList->setCurrentIndex(0);
        QDragEnterEvent enter(pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&scene.window, &enter);
        QVERIFY(enter.isAccepted());
        QVERIFY(scene.requests.isEmpty());
        QDropEvent drop(pos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&scene.window, &drop);
        QVERIFY(drop.isAccepted());
        QTRY_COMPARE(scene.requests.size(), 1);
        QCOMPARE(scene.requests.first().type, Type::File_upload_begin);
    }

    void switchDuringUpload()
    {
        Scene scene;
        QVERIFY(scene.store.open(100 + ++m_account));
        QSignalSpy warning(scene.attachments, &AttachmentController::warning);
        QSignalSpy outgoing(&scene.messages, &MessageService::outgoingReady);
        const auto path = data.filePath("sample.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("hello"), 5);
        file.close();
        scene.page->composer()->fileSelected(path);
        QVERIFY(scene.requests.isEmpty());
        scene.conversations->open(Peer::Friend, 7, "Alice");
        scene.page->composer()->fileSelected(path);
        QTRY_COMPARE(scene.requests.size(), 1);
        scene.conversations->open(Peer::Group, 7, "Team");
        scene.complete("doc");
        QCOMPARE(warning.size(), 1);
        QVERIFY(outgoing.isEmpty());
        QVERIFY(scene.page->timeline()->bubbles().isEmpty());
    }

    void downloadUpdatesStore()
    {
        Scene scene;
        QVERIFY(scene.store.open(100 + ++m_account));
        auto &repo = scene.store.messageRepo;
        const QString body = R"({"id":"doc","name":"notes.txt","size":2})";
        QVERIFY(repo.saveMessage(0, 7, false, body, 1000, 1, "Alice", 2, 0, 7));
        scene.conversations->open(Peer::Friend, 7, "Alice");
        scene.page->timeline()->downloadRequested("doc", "notes.txt");
        QTRY_COMPARE(scene.requests.size(), 1);
        QCOMPARE(scene.requests.first().type, Type::File_download);
        Protocol::FileDownloadChunk part{"doc", 0, 1, true, "aGk="};
        part.sha256 = QString::fromLatin1(QCryptographicHash::hash("hi", QCryptographicHash::Sha256).toHex());
        scene.files.handleMessage({Type::File_download_chunk, "1", part.toJson()});
        QTRY_VERIFY(QFile::exists(LocalStore::downloadFilePath("doc", "notes.txt")));
        QTRY_VERIFY(repo.messages(0, 7).value(0).file_downloaded);
        const auto rows = repo.messages(0, 7);
        QCOMPARE(rows.size(), 1);
        QVERIFY(rows.first().file_downloaded);
        QFile file(rows.first().file_path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("hi"));
    }
};

QTEST_MAIN(AttachmentControllerTest)
#include "attachmentcontrollertest.moc"
