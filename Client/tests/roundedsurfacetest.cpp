#include "ui/chat/chatcomposer.h"
#include "ui/common/theme.h"
#include "ui/common/windoweffects.h"
#include "ui/dialogs/addfrienddialog.h"
#include "ui/dialogs/creategroupdialog.h"
#include "ui/profile/avatar.h"
#include "ui/profile/avatarbutton.h"

#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QtTest>

class RoundedSurfaceTest : public QObject
{
    Q_OBJECT
    QTemporaryDir settings;

    static void verifyCorners(QWidget *window)
    {
        QVERIFY(window);
        QVERIFY(window->testAttribute(Qt::WA_TranslucentBackground));
        window->show();
        QCoreApplication::processEvents();
        const auto image = window->grab().toImage();
        const auto r = image.rect();
        for (auto point : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
            QCOMPARE(qAlpha(image.pixel(point)), 0);
        QCOMPARE(qAlpha(image.pixel(r.center())), 255);
        window->hide();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("RoundedSurfaceTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        AppTheme::instance().initialize(qApp);
    }

    void avatarEdges()
    {
        QPixmap source(120, 80);
        source.fill(Qt::red);
        for (qreal ratio : {1.0, 1.25, 1.5, 2.0}) {
            for (const auto &avatar : {Avatar::circle(source, 40, ratio),
                                       Avatar::pixmap({}, 40, "A", ratio)}) {
                QCOMPARE(avatar.devicePixelRatio(), ratio);
                QCOMPARE(avatar.width(), qRound(40 * ratio));
                const auto image = avatar.toImage();
                QCOMPARE(qAlpha(image.pixel(0, 0)), 0);
                QCOMPARE(qAlpha(image.pixel(image.rect().center())), 255);
                int partial = 0;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) {
                        const int alpha = qAlpha(image.pixel(x, y));
                        partial += alpha > 0 && alpha < 255;
                    }
                QVERIFY(partial > image.width());
            }
        }
        AvatarButton button;
        button.setAvatarSize(48);
        auto *label = button.findChild<QLabel *>();
        QVERIFY(label && label->mask().isEmpty());
    }

    void corners_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::newRow("light") << false;
        QTest::newRow("dark") << true;
    }

    void corners()
    {
        QFETCH(bool, dark);
        AppTheme::instance().setMode(dark ? AppTheme::Mode::Dark : AppTheme::Mode::Light);
        AddFriendDialog add(nullptr);
        CreateGroupDialog create;
        verifyCorners(&add);
        verifyCorners(&create);
        QTextEdit input;
        QPushButton send, emoji, image, file;
        ChatComposer composer(&input, &send, &emoji, &image, &file);
        emoji.click();
        verifyCorners(input.findChild<QWidget *>("emojiPanel"));
        auto *popup = WindowEffects::createPopup(&input);
        popup->setStyleSheet("background:white; border-radius:8px;");
        verifyCorners(popup);
    }
};

QTEST_MAIN(RoundedSurfaceTest)
#include "roundedsurfacetest.moc"
