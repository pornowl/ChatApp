#include "ui/common/framelesswindow.h"
#include "ui/common/theme.h"
#include "ui/common/windowtitlebar.h"
#include "ui/chat/connectionstatusbar.h"

#include <QSizeGrip>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

class TestWindow : public FramelessWindow
{
public:
    explicit TestWindow(bool fixed)
    {
        new QVBoxLayout(this);
        if (fixed)
            setFixedSize(450, 380);
        else
            resize(600, 420);
        setupFrame("MyChat", !fixed);
    }
};

class FramelessWindowTest : public QObject
{
    Q_OBJECT
    QTemporaryDir settings{"frame-XXXXXX"};

private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("FrameTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        AppTheme::instance().initialize(qApp);
    }

    void fixedWindow()
    {
        TestWindow window(true);
        window.show();
        QVERIFY(window.windowFlags().testFlag(Qt::FramelessWindowHint));
        auto *bar = window.findChild<WindowTitleBar *>();
        auto *max = window.findChild<QToolButton *>("btnTitleMax");
        auto *theme = window.findChild<QToolButton *>("btnTitleTheme");
        auto *close = window.findChild<QToolButton *>("btnTitleClose");
        QVERIFY(bar && max && theme && close);
        QVERIFY(max->isHidden());
        QVERIFY(theme->isHidden());
        QVERIFY(!window.findChild<QSizeGrip *>());
        QTest::mouseDClick(bar, Qt::LeftButton);
        QVERIFY(!window.isMaximized());
        window.resize(900, 800);
        QCOMPARE(window.size(), QSize(450, 380));
        close->click();
        QVERIFY(window.isHidden());
    }

    void resizeAndBanner()
    {
        TestWindow window(false);
        ConnectionStatusBar banner(&window);
        window.show();
        banner.connectionLost();
        auto *bar = window.findChild<WindowTitleBar *>();
        auto *grip = window.findChild<QSizeGrip *>();
        QVERIFY(bar && grip && grip->isVisible());
        window.resize(740, 510);
        QCOMPARE(bar->geometry(), QRect(1, 1, 738, bar->height()));
        QCOMPARE(window.layout()->contentsMargins().top(), bar->geometry().bottom() + 1);
        QCOMPARE(banner.y(), bar->geometry().bottom() + 1);
        QCOMPARE(banner.width(), window.width());
        QCOMPARE(grip->geometry().bottomRight(), window.rect().bottomRight() - QPoint(2, 2));
    }

    void windowState()
    {
        TestWindow window(false);
        window.show();
        auto *bar = window.findChild<WindowTitleBar *>();
        auto *grip = window.findChild<QSizeGrip *>();
        auto *max = window.findChild<QToolButton *>("btnTitleMax");
        auto *min = window.findChild<QToolButton *>("btnTitleMin");
        QVERIFY(bar && grip && max && min);
        QVERIFY(max->isVisible());
        const auto normalText = max->text();
        max->click();
        QTRY_VERIFY(window.isMaximized());
        QVERIFY(grip->isHidden());
        QVERIFY(max->text() != normalText);
        QTest::mouseDClick(bar, Qt::LeftButton);
        QTRY_VERIFY(!window.isMaximized());
        QCOMPARE(max->text(), normalText);
        QTRY_VERIFY(grip->isVisible());
        min->click();
        QTRY_VERIFY(window.isMinimized());
    }

    void titleAndTheme()
    {
        TestWindow window(false);
        window.show();
        auto *bar = window.findChild<WindowTitleBar *>();
        auto *button = window.findChild<QToolButton *>("btnTitleTheme");
        QVERIFY(bar && button && button->isVisible());
        window.setWindowTitle("New title");
        bool updated = false;
        for (auto *label : bar->findChildren<QLabel *>())
            updated |= label->text() == "New title";
        QVERIFY(updated);
        const auto icon = button->text();
        const bool dark = AppTheme::instance().isDark();
        button->click();
        QCOMPARE(AppTheme::instance().isDark(), !dark);
        QVERIFY(button->text() != icon);
        button->click();
        QCOMPARE(button->text(), icon);
    }
};

QTEST_MAIN(FramelessWindowTest)
#include "framelesswindowtest.moc"
