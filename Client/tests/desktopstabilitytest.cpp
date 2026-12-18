#include "chatscenariofixture.h"
#include "ui/windows/mainwindow.h"
#include "ui/windows/conversationcontroller.h"
#include "ui/windows/detailpagecontroller.h"
#include "ui/chat/textbubble.h"
#include <QApplication>
#include <QDialog>
#include <QLabel>

class DesktopStabilityTest : public ChatScenarioFixture
{
    Q_OBJECT
private slots:
    void initTestCase() { setupScenario(); }
    void cleanupTestCase() { stopHost(); }

    void sustainedConversations()
    {
        Peer a, b, c;
        signIn(a, "soak01");
        signIn(b, "soak02");
        signIn(c, "soak03");
        if (QTest::currentTestFailed()) return;
        MainWindow window(a.info, &a.client);
        window.show();
        addFriend(a, b);
        addFriend(a, c);
        auto *chat = window.findChild<ConversationController *>();
        auto *details = window.findChild<DetailPageController *>();
        QVERIFY(chat && details);
        auto *quickAdd = window.findChild<QPushButton *>("btnQuickAdd");
        QVERIFY(quickAdd);
        QPointer<QWidget> menu;
        QSignalSpy errors(chat, &ConversationController::storageError);
        QImage img(48, 48, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QByteArray png;
        QBuffer out(&png);
        QVERIFY(out.open(QIODevice::WriteOnly) && img.save(&out, "PNG"));
        const auto image = QString::fromLatin1(png.toBase64());
        const int seconds = qEnvironmentVariableIntValue("MYCHAT_SOAK_SECONDS");
        const int duration = seconds > 0 ? seconds : 12;
        QElapsedTimer clock;
        clock.start();
        int cycles = 0, previews = 0;
        int count[2] = {};
        qInfo() << "Test PID" << QCoreApplication::applicationPid() << "host PID" << host.processId();
        while (clock.elapsed() < qint64(duration) * 1000 || cycles < 2) {
            const auto start = clock.elapsed();
            const int index = cycles % 2;
            auto &peer = index ? c : b;
            const auto id = peer.info.uid;
            for (auto *p : {&a, &b, &c}) {
                QVERIFY(p->client.sessionReady());
                p->inbox.clear();
            }
            chat->open(MainWindow::ContactType::Friend, id, peer.info.nickname);
            QCOMPARE(chat->peerId(), id);
            const auto text = QString::number(cycles);
            QVERIFY(chat->send(text, 0));
            QTRY_COMPARE(peer.last(Type::Single_chat)["text"].toString(), text);
            const auto msgId = peer.last(Type::Single_chat)["msg_id"].toInteger();
            peer.send(Type::Message_status, Protocol::MessageStatus{msgId, 3}.toJson());
            const bool picture = cycles % 10 == 0;
            peer.send(Type::Single_chat, Protocol::SingleChatRequest{
                a.info.uid, picture ? image : text, picture ? 1 : 0}.toJson());
            QTRY_COMPARE(a.last(Type::Single_chat)["from_id"].toInteger(), id);
            QCOMPARE(a.last(Type::Single_chat)["text"].toString(), picture ? image : text);
            count[index] += 2;
            if (picture) {
                QLabel *preview = nullptr;
                for (auto *label : window.findChildren<QLabel *>("labelImage"))
                    if (label->isVisible()) preview = label;
                QVERIFY(preview);
                QTest::mouseClick(preview, Qt::LeftButton);
                auto *dialog = window.findChild<QDialog *>();
                QVERIFY(dialog && dialog->isVisible());
                QPointer<QDialog> guard(dialog);
                dialog->close();
                QTRY_VERIFY(!guard);
                ++previews;
            }
            if (cycles % 5 == 0) {
                quickAdd->click();
                if (!cycles) menu = window.findChild<QWidget *>("quickAddMenu");
                QVERIFY(menu && menu->isVisible());
                menu->close();
                QVERIFY(!menu->isVisible());
                details->openFriend(id, peer.info.nickname);
                auto *panel = window.findChild<QWidget *>("detailWindow");
                QVERIFY(panel && panel->isVisible());
                details->dismiss();
                QVERIFY(!panel->isVisible());
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            const int bubbles = window.findChildren<TextBubble *>().size();
            QVERIFY(bubbles <= 202);
            QVERIFY(errors.isEmpty());
            ++cycles;
            if (cycles % 30 == 0 || cycles == 1)
                qInfo() << "seconds" << clock.elapsed()/1000 << "cycles" << cycles << "bubbles" << bubbles
                        << "widgets" << QApplication::allWidgets().size()
                        << "objects" << window.findChildren<QObject *>().size();
            const auto wait = start + 2000 - clock.elapsed();
            if (wait > 0) QTest::qWait(int(wait));
        }
        LocalStore check;
        QVERIFY(check.open(a.info.uid));
        for (int i = 0; i < 2; ++i) {
            const auto id = i ? c.info.uid : b.info.uid;
            const auto rows = check.messageRepo.messages(0, id, count[i] + 1);
            QCOMPARE(rows.size(), count[i]);
            for (int j = 0; j < rows.size(); ++j) {
                const auto seq = 2 * (j / 2) + i;
                QCOMPARE(rows[j].is_self, j % 2 == 0);
                QCOMPARE(rows[j].body, j % 2 && seq % 10 == 0 ? image : QString::number(seq));
            }
        }
        QVERIFY(check.messageRepo.pendingOutgoing().isEmpty());
        qInfo() << "elapsed ms" << clock.elapsed() << "cycles" << cycles << "previews" << previews;
    }
};

QTEST_MAIN(DesktopStabilityTest)
#include "desktopstabilitytest.moc"
