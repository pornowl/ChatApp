#include "ui/common/theme.h"
#include "ui/common/editablerow.h"
#include "ui/profile/frienddetail.h"
#include "ui/profile/groupdetail.h"
#include "ui/common/windowtitlebar.h"
#include "ui/dialogs/addfrienddialog.h"
#include "ui/dialogs/confirmdialog.h"
#include "ui/dialogs/creategroupdialog.h"
#include "ui/dialogs/invitefriendsdialog.h"
#include "ui/dialogs/memberprofiledialog.h"
#include "ui/profile/avatar.h"
#include "ui/profile/baseprofile.h"
#include "ui/profile/detailscrollarea.h"
#include "ui/profile/profilecard.h"

#include <QCheckBox>
#include <QLineEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

class UiComponentsTest : public QObject
{
    Q_OBJECT

    QTemporaryDir settings;

    static QPushButton *button(QWidget &widget, const QString &text)
    {
        for (auto *b : widget.findChildren<QPushButton *>())
            if (b->text() == text)
                return b;
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("UiComponentsTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        AppTheme::instance().initialize(qApp);
    }

    void dialogLayout()
    {
        AddFriendDialog add(nullptr);
        CreateGroupDialog create;
        InviteFriendsDialog invite({}, {});
        ConfirmDialog confirm("Confirm", "Question", "OK");
        const QList<QDialog *> dialogs{&add, &create, &invite, &confirm};
        const QList<QSize> sizes{{470, 340}, {400, 312}, {472, 612}, {412, 222}};
        for (int i = 0; i < dialogs.size(); ++i) {
            auto *dialog = dialogs.at(i);
            dialog->show();
            QCoreApplication::processEvents();
            QCOMPARE(dialog->size(), sizes.at(i));
            QCOMPARE(dialog->windowModality(), Qt::WindowModal);
            QVERIFY(dialog->windowFlags().testFlag(Qt::FramelessWindowHint));
            auto *bar = dialog->findChild<WindowTitleBar *>();
            QVERIFY(bar);
            QVERIFY(bar->isVisible());
            QCOMPARE(bar->height(), 36);
            QVERIFY(bar->width() >= bar->parentWidget()->width() - 4);
            auto *max = bar->findChild<QToolButton *>("btnTitleMax");
            QVERIFY(max && max->isHidden());
            for (auto *input : dialog->findChildren<QLineEdit *>())
                if (input->isVisible())
                    QVERIFY(input->mapTo(dialog, QPoint()).y() >= bar->mapTo(dialog, QPoint()).y() + bar->height());
            dialog->hide();
        }
    }

    void actionsAndTheme()
    {
        ConfirmDialog confirm("Confirm", "Question", "OK");
        auto *accept = button(confirm, "OK");
        auto *cancel = button(confirm, QStringLiteral("取消"));
        auto *close = confirm.findChild<QToolButton *>("btnTitleClose");
        auto *card = confirm.findChild<QFrame *>("confirmCard");
        QVERIFY(accept && cancel && close && card && card->graphicsEffect());
        const auto style = card->styleSheet();
        AppTheme::instance().toggle();
        QVERIFY(style != card->styleSheet());
        AppTheme::instance().toggle();
        QCOMPARE(style, card->styleSheet());
        QSignalSpy rejected(&confirm, &QDialog::rejected);
        confirm.show();
        cancel->click();
        QCOMPARE(rejected.size(), 1);
        confirm.show();
        close->click();
        QCOMPARE(rejected.size(), 2);
        confirm.show();
        accept->click();
        QCOMPARE(confirm.result(), int(QDialog::Accepted));
    }

    void validationAndSelection()
    {
        CreateGroupDialog create;
        auto *submit = button(create, QStringLiteral("创建"));
        auto *name = create.findChild<QLineEdit *>();
        QVERIFY(name && submit);
        name->setText("Team");
        QVERIFY(!submit->isEnabled());

        Protocol::FriendInfo a, b;
        a.id = 1;
        b.id = 2;
        a.nickname = "Alice";
        b.nickname = "Bob";
        InviteFriendsDialog invite({a, b}, {1});
        auto *send = button(invite, QStringLiteral("邀请"));
        QVERIFY(send && !send->isEnabled());
        const auto boxes = invite.findChildren<QCheckBox *>();
        QCOMPARE(boxes.size(), 2);
        for (auto *box : boxes)
            if (box->isEnabled())
                box->click();
        QCOMPARE(invite.selectedIds(), QList<qint64>{2});
        QVERIFY(send->isEnabled());
        send->click();
        QCOMPARE(invite.result(), int(QDialog::Accepted));
    }

    void profileAndScrollArea()
    {
        QWidget parent;
        auto *scroll = new DetailScrollArea(&parent, "detail", 24);
        auto *card = new ProfileCard("profile", scroll->widget());
        scroll->contentLayout()->addWidget(card);
        QVERIFY(!card->profile()->isEditable());
        QCOMPARE(scroll->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        QCOMPARE(scroll->contentLayout()->contentsMargins().bottom(), 24);
        MemberProfileDialog member({}, false, false);
        MemberProfileDialog owner({}, true, true);
        QCOMPARE(member.windowType(), Qt::Popup);
        QVERIFY(owner.height() > member.height());
        auto *remove = button(owner, QStringLiteral("移出群聊"));
        QVERIFY(remove);
        remove->click();
        QVERIFY(owner.removeRequested());
        QVERIFY(!owner.transferRequested());
    }

    void inlineEditing()
    {
        FriendDetailWidget contact;
        contact.setFriend(7, "alice", "Alice", "");
        auto *remark = contact.findChild<EditableRow *>("friendRemarkRow");
        QVERIFY(remark);
        QSignalSpy saved(&contact, &FriendDetailWidget::settingsRequested);
        remark->beginEdit("  Bob  ");
        auto *input = remark->findChild<QLineEdit *>();
        QVERIFY(input);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(saved.size(), 1);
        QCOMPARE(contact.remark(), QString("Bob"));
        QVERIFY(!remark->isEditing());

        GroupDetailWidget group;
        group.setGroup(9, 7);
        group.setGroupInfo("Team", 7, 2);
        group.beginGroupNameEdit();
        group.beginMyNicknameEdit();
        QVERIFY(!group.isEditingGroupName());
        QVERIFY(group.isEditingMyNickname());
        for (auto *row : group.findChildren<EditableRow *>()) {
            if (row->isEditing()) {
                auto *editor = row->findChild<QLineEdit *>();
                QVERIFY(editor);
                QTest::keyClick(editor, Qt::Key_Escape);
            }
        }
        QVERIFY(!group.isEditingMyNickname());
    }

    void avatarRoundTrip()
    {
        QVERIFY(Avatar::encode({}).isEmpty());
        QPixmap source(256, 256);
        source.fill(Qt::red);
        const auto decoded = Avatar::rawPixmap(Avatar::encode(source));
        QCOMPARE(decoded.size(), QSize(128, 128));
        const auto circle = Avatar::circle(decoded, 48, 2);
        QCOMPARE(circle.size(), QSize(96, 96));
        QCOMPARE(circle.devicePixelRatio(), 2.0);
        QCOMPARE(circle.toImage().pixelColor(0, 0).alpha(), 0);
        QCOMPARE(circle.toImage().pixelColor(48, 48), QColor(Qt::red));
    }
};

QTEST_MAIN(UiComponentsTest)
#include "uicomponentstest.moc"
