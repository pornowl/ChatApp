#include "ui/windows/mainwindow.h"
#include "ui/windows/detailpagecontroller.h"
#include "ui/dialogs/addfrienddialog.h"
#include "ui/dialogs/creategroupdialog.h"
#include "ui/profile/userprofilepopup.h"
#include "ui/chat/textbubble.h"
#include "ui/common/theme.h"
#include "net/chatclient.h"
#include <QPushButton>
#include <QtTest>
#include <memory>

class PopupLifecycleTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"popup-XXXXXX"};
    std::unique_ptr<ChatClient> client;
    std::unique_ptr<MainWindow> window;
    int rounds = 1000;

    static void drain()
    {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    QPushButton *action(const QString &text)
    {
        auto *quickAdd = window->findChild<QPushButton *>("btnQuickAdd");
        if (!quickAdd) return nullptr;
        quickAdd->click();
        drain();
        auto *menu = window->findChild<QWidget *>("quickAddMenu");
        if (!menu) return nullptr;
        for (auto *button : menu->findChildren<QPushButton *>())
            if (button->text() == text) return button;
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir(data.path()).absolutePath().toLocal8Bit()));
        QCoreApplication::setOrganizationName("PopupLifecycleTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
        AppTheme::instance().initialize(qApp);
        const int n = qEnvironmentVariableIntValue("MYCHAT_POPUP_ROUNDS");
        if (n >= 2) rounds = n;
        qInfo() << "rounds" << rounds;
    }

    void init()
    {
        client = std::make_unique<ChatClient>();
        window = std::make_unique<MainWindow>(SelfInfo{101, "tester", "Tester", {}, {}}, client.get());
        window->show();
        drain();
    }

    void cleanup()
    {
        QList<QPointer<QWidget>> owned;
        for (auto *widget : window->findChildren<QWidget *>())
            if (widget->isWindow()) owned.append(widget);
        window.reset();
        client.reset();
        drain();
        for (const auto &child : owned) QVERIFY(child.isNull());
    }

    void emoji()
    {
        auto *button = window->findChild<QPushButton *>("btnEmoji");
        QVERIFY(button);
        QPointer<QWidget> first;
        for (int i = 0; i < rounds; ++i) {
            button->click();
            auto *panel = window->findChild<QWidget *>("emojiPanel");
            QVERIFY(panel && panel->isVisible());
            if (!i) first = panel;
            QCOMPARE(panel, first.data());
            panel->close();
            drain();
            QVERIFY(first && !first->isVisible());
        }
        QCOMPARE(window->findChildren<QWidget *>("emojiPanel").size(), 1);
    }

    void profile()
    {
        auto *button = window->findChild<QPushButton *>("btnAvatar");
        QVERIFY(button);
        QPointer<UserProfilePopup> first;
        for (int i = 0; i < rounds; ++i) {
            button->click();
            auto *panel = window->findChild<UserProfilePopup *>();
            QVERIFY(panel && panel->isVisible());
            if (!i) first = panel;
            QCOMPARE(panel, first.data());
            panel->hide();
            drain();
            QVERIFY(first && !first->isVisible());
        }
        QCOMPARE(window->findChildren<UserProfilePopup *>().size(), 1);
    }

    void quickAdd()
    {
        auto *button = window->findChild<QPushButton *>("btnQuickAdd");
        QVERIFY(button);
        QPointer<QWidget> current;
        int created = 0;
        for (int i = 0; i < rounds; ++i) {
            button->click();
            drain();
            const auto menus = window->findChildren<QWidget *>("quickAddMenu");
            QCOMPARE(menus.size(), 1);
            auto *menu = menus.first();
            QVERIFY(menu->isVisible());
            if (current != menu) ++created;
            current = menu;
            menu->close();
            drain();
            QVERIFY(current && !current->isVisible());
        }
        qInfo() << "quickAdd instances" << created;
        QCOMPARE(created, 1);
        const auto original = current->styleSheet();
        AppTheme::instance().toggle();
        button->click();
        QVERIFY(current && current->isVisible());
        QVERIFY(current->styleSheet() != original);
        current->close();
        AppTheme::instance().toggle();
        QCOMPARE(current->styleSheet(), original);
    }

    void addFriend()
    {
        for (int i = 0; i < rounds / 2; ++i) {
            auto *button = action("添加好友|群聊");
            QVERIFY(button);
            button->click();
            QPointer<AddFriendDialog> dialog = window->findChild<AddFriendDialog *>();
            QVERIFY(dialog && dialog->isVisible());
            dialog->close();
            drain();
            QVERIFY(dialog.isNull());
        }
    }

    void createGroup()
    {
        for (int i = 0; i < rounds / 2; ++i) {
            auto *button = action("创建群聊");
            QVERIFY(button);
            bool shown = false;
            QPointer<CreateGroupDialog> dialog;
            QTimer closer;
            closer.setSingleShot(true);
            connect(&closer, &QTimer::timeout, &closer, [&] {
                dialog = window->findChild<CreateGroupDialog *>();
                shown = dialog && dialog->isVisible();
                if (dialog) dialog->reject();
            });
            closer.start(0);
            button->click();
            QVERIFY(shown);
            QVERIFY(dialog.isNull());
            drain();
        }
    }

    void preview()
    {
        TextBubble bubble(window.get());
        QImage image(48, 48, QImage::Format_RGB32);
        image.fill(Qt::blue);
        bubble.setImage(image);
        bubble.show();
        auto *label = bubble.findChild<QLabel *>("labelImage");
        QVERIFY(label && label->isVisible());
        for (int i = 0; i < rounds / 2; ++i) {
            QTest::mouseClick(label, Qt::LeftButton);
            QPointer<QDialog> dialog = window->findChild<QDialog *>();
            QVERIFY(dialog && dialog->isVisible());
            dialog->close();
            drain();
            QVERIFY(dialog.isNull());
        }
    }

    void details()
    {
        auto *details = window->findChild<DetailPageController *>();
        QVERIFY(details);
        QPointer<QWidget> panel = window->findChild<QWidget *>("detailWindow");
        QVERIFY(panel);
        for (int i = 0; i < rounds; ++i) {
            if (i % 2) details->openGroup(3, "Group");
            else details->openFriend(2, "Friend");
            QVERIFY(panel && panel->isVisible());
            details->dismiss();
            drain();
            QVERIFY(panel && !panel->isVisible());
        }
        QCOMPARE(window->findChildren<QWidget *>("detailWindow").size(), 1);
    }
};

QTEST_MAIN(PopupLifecycleTest)
#include "popuplifecycletest.moc"
