#include "ui/windows/mainwindow.h"
#include "ui/chat/chatcomposer.h"
#include "ui/chat/chatnavigation.h"
#include "ui/chat/conversationlist.h"
#include "ui/chat/messagetimeline.h"
#include "ui/chat/searchpopup.h"
#include "ui/chat/textbubble.h"
#include "ui/common/theme.h"

#include <QClipboard>
#include <QSplitter>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextEdit>
#include <QToolButton>
#include <QtTest>

class MainWindowTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"mainwindow-XXXXXX"};

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        QCoreApplication::setOrganizationName("ChatWindowTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
        AppTheme::instance().initialize(qApp);
    }

    void navigation()
    {
        QWidget parent;
        QPushButton chat, contacts, settings, avatar;
        ChatNavigation navigation(&chat, &contacts, &settings, &avatar, &parent);
        QSignalSpy clicks(&navigation, &QButtonGroup::idClicked);
        QCOMPARE(navigation.checkedId(), 0);
        contacts.click();
        QCOMPARE(clicks.size(), 1);
        QCOMPARE(navigation.checkedId(), 1);
        QVERIFY(!chat.isChecked());
        chat.setChecked(true);
        QCOMPARE(navigation.checkedId(), 0);
        QCOMPARE(clicks.size(), 1);
    }

    void composer()
    {
        QTextEdit input;
        QPushButton send, emoji, image, file;
        ChatComposer composer(&input, &send, &emoji, &image, &file);
        QSignalSpy submitted(&composer, &ChatComposer::textSubmitted);
        QSignalSpy typing(&composer, &ChatComposer::typingChanged);
        input.setPlainText("  ");
        send.click();
        QVERIFY(submitted.isEmpty());
        composer.reset();
        typing.clear();
        input.setPlainText(" hello ");
        input.insertPlainText("A");
        QCOMPARE(typing.size(), 1);
        send.click();
        QCOMPARE(submitted.size(), 1);
        QCOMPARE(submitted.first().first().toString(), QString("A hello"));
        QVERIFY(input.toPlainText().isEmpty());
        composer.reset();
        input.setPlainText("new");
        QCOMPARE(typing.size(), 2);
        composer.reset();
        QTest::qWait(1900);
        QCOMPARE(typing.size(), 2);
    }

    void emojiAndImagePaste()
    {
        QTextEdit input;
        QPushButton send, emoji, image, file;
        ChatComposer composer(&input, &send, &emoji, &image, &file);
        emoji.click();
        auto *panel = input.findChild<QWidget *>("emojiPanel");
        QVERIFY(panel && panel->isVisible());
        auto *choice = panel->findChild<QToolButton *>();
        QVERIFY(choice && !choice->text().isEmpty());
        choice->click();
        QCOMPARE(input.toPlainText(), choice->text());
        composer.reset();
        QVERIFY(!panel->isVisible());

        // 仅使用离屏插件的进程内剪贴板，避免改动桌面剪贴板。
        if (QGuiApplication::platformName() != "offscreen")
            return;
        QSignalSpy images(&composer, &ChatComposer::imageSubmitted);
        QImage pixels(8, 8, QImage::Format_RGB32);
        pixels.fill(Qt::green);
        QGuiApplication::clipboard()->setImage(pixels);
        QTest::keyClick(&input, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(images.size(), 1);
        QCOMPARE(images.first().first().value<QImage>(), pixels);
        QVERIFY(input.toPlainText().isEmpty());
        QGuiApplication::clipboard()->clear();
    }

    void conversationOrderAndIdentity()
    {
        QListWidget view;
        ConversationList list(&view);
        list.add("F:7", 0, 7, "Alice", {});
        list.add("G:7", 1, 7, "Team", {});
        list.add("F:7", 0, 7, "Duplicate", {});
        QCOMPARE(view.count(), 2);
        list.setPreview("F:7", "Hello", "09:00", 50);
        list.setPreview("G:7", "World", "09:01", 60);
        list.select("G:7");
        QCOMPARE(view.currentRow(), 0);
        list.setName("F:7", "Bob");
        list.setPreview("F:7", "Latest", "09:02", 70);
        list.select("F:7");
        QCOMPARE(view.currentRow(), 0);
        QSignalSpy opened(&list, &ConversationList::opened);
        emit view.itemClicked(view.currentItem());
        QCOMPARE(opened.size(), 1);
        QCOMPARE(opened.first().at(2).toString(), QString("Bob"));
        list.remove("F:7");
        QVERIFY(!list.contains("F:7"));
        QCOMPARE(view.count(), 1);
    }

    void timelineReceiptsAndReset()
    {
        QScrollArea view;
        auto *content = new QWidget;
        auto *layout = new QVBoxLayout(content);
        view.setWidget(content);
        view.setWidgetResizable(true);
        MessageTimeline timeline(&view, layout);
        auto *first = timeline.addBubble("Me", "Hello", true, {}, 0);
        timeline.indexMessage(first, 1, 0, "pending");
        timeline.showSent("pending", 9, 1);
        timeline.showState(9, 3);
        auto *label = first->findChild<QLabel *>("labelTime");
        QVERIFY(label && label->text().contains(QStringLiteral("已读")));
        timeline.indexMessage(first, 1, 0, "old");
        timeline.scrollToBubble(1);
        timeline.clear();
        QCOMPARE(layout->count(), 1);
        QVERIFY(timeline.bubbles().isEmpty());
        auto *second = timeline.addBubble("Me", "Next", true, {}, 0);
        timeline.indexMessage(second, 2, 0, "new");
        timeline.showFailure("old", "stale");
        timeline.showState(9, 2);
        QVERIFY(label->text().contains(QStringLiteral("已读")));
        timeline.showFailure("new", "retry");
        auto *status = second->findChild<QLabel *>("labelTime");
        QVERIFY(status && status->text().contains("retry"));
        QCoreApplication::processEvents();
        QCOMPARE(timeline.bubbles().size(), 1);
    }

    void searchAndOpenConversation()
    {
        {
            LocalStore store;
            QVERIFY(store.open(101));
            QVERIFY(store.conversationRepo.upsertConversation(0, 7, "Alice"));
            for (int i = 1; i <= 28; ++i)
                QVERIFY(store.messageRepo.saveMessage(0, 7, false,
                    i == 3 ? "needle" : "other", 1000 + i, i, "Alice", 0, 1, 7));
        }
        ChatClient client;
        MainWindow window({101, "tester", "Tester", {}, {}}, &client);
        window.show();
        QCoreApplication::processEvents();
        auto *edit = window.findChild<QLineEdit *>("editSearch");
        auto *popup = window.findChild<SearchPopup *>();
        auto *stack = window.findChild<QStackedWidget *>("stackChat");
        auto *pages = window.findChild<QStackedWidget *>("stackList");
        auto *area = window.findChild<QScrollArea *>("scrollMsgs");
        auto *timeline = window.findChild<MessageTimeline *>();
        auto *contacts = window.findChild<QPushButton *>("btnContacts");
        QVERIFY(edit && popup && stack && pages && area && timeline && contacts);
        auto *splitter = window.findChild<QSplitter *>("mainSplitter");
        auto *more = window.findChild<QToolButton *>("btnChatMore");
        QVERIFY(splitter && more);
        QCOMPARE(splitter->count(), 2);
        QCOMPARE(splitter->widget(1), stack);
        QVERIFY(splitter->widget(0)->isAncestorOf(pages));
        QVERIFY(more->isHidden());
        contacts->click();
        QCOMPARE(pages->currentIndex(), 1);
        edit->setText("no-such-result");
        QVERIFY(popup->isVisible());
        QCOMPARE(popup->count(), 1);
        QVERIFY(!(popup->item(0)->flags() & Qt::ItemIsEnabled));
        QTest::mouseClick(contacts, Qt::LeftButton);
        QVERIFY(popup->isHidden());
        QVERIFY(edit->text().isEmpty());

        edit->setText("needle");
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(popup->count(), 1);
        QSignalSpy selected(popup, &SearchPopup::selected);
        QTest::mouseClick(popup->viewport(), Qt::LeftButton, Qt::NoModifier,
                          popup->visualItemRect(popup->item(0)).center());
        QCOMPARE(selected.size(), 1);
        QVERIFY(popup->isHidden());
        QCOMPARE(pages->currentIndex(), 0);
        QCOMPARE(stack->currentIndex(), 1);
        QVERIFY(more->isVisible());
        QCOMPARE(timeline->bubbles().size(), 28);
        auto *bar = area->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > 0);
        QTRY_VERIFY(bar->value() < bar->maximum());
        auto *target = timeline->bubbles().at(2);
        QTRY_VERIFY(area->viewport()->rect().contains(target->mapTo(area->viewport(), QPoint(5, 10))));
        auto *input = window.findChild<QTextEdit *>("editInput");
        auto *composer = window.findChild<ChatComposer *>();
        QVERIFY(input && composer);
        QSignalSpy sent(composer, &ChatComposer::textSubmitted);
        input->setPlainText("new message");
        input->setFocus();
        QTest::keyClick(input, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(sent.size(), 1);
        QCOMPARE(timeline->bubbles().size(), 29);
        QTRY_COMPARE(bar->value(), bar->maximum());
    }
};

QTEST_MAIN(MainWindowTest)
#include "mainwindowtest.moc"
