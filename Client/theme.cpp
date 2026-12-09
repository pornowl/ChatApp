#include "theme.h"

#include <QApplication>
#include <QPalette>
#include <QSettings>
#include <QStyleFactory>

AppTheme &AppTheme::instance()
{
    static AppTheme theme;
    return theme;
}

AppTheme::AppTheme(QObject *parent)
    : QObject(parent)
{
}

void AppTheme::initialize(QApplication *app)
{
    if (!app)
        return;

    QSettings settings;
    m_mode = settings.value(QStringLiteral("ui/theme"), QStringLiteral("light")).toString()
                     == QStringLiteral("dark")
                 ? Mode::Dark
                 : Mode::Light;

    app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    applyPalette(app, m_mode);
    app->setStyleSheet(styleSheet(m_mode));
}

void AppTheme::setMode(Mode mode)
{
    if (m_mode == mode)
        return;

    m_mode = mode;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/theme"),
                      mode == Mode::Dark ? QStringLiteral("dark") : QStringLiteral("light"));

    if (auto *app = qobject_cast<QApplication *>(QApplication::instance()))
    {
        applyPalette(app, m_mode);
        app->setStyleSheet(styleSheet(m_mode));
    }
    emit modeChanged(m_mode);
}

void AppTheme::toggle()
{
    setMode(m_mode == Mode::Light ? Mode::Dark : Mode::Light);
}

QColor AppTheme::windowBg() const
{
    return m_mode == Mode::Dark ? QColor(0x1e, 0x1f, 0x22) : QColor(0xf4, 0xf5, 0xf7);
}

QColor AppTheme::panelBg() const
{
    return m_mode == Mode::Dark ? QColor(0x26, 0x27, 0x2b) : QColor(0xff, 0xff, 0xff);
}

QColor AppTheme::cardBg() const
{
    return m_mode == Mode::Dark ? QColor(0x2b, 0x2d, 0x31) : QColor(0xff, 0xff, 0xff);
}

QColor AppTheme::textPrimary() const
{
    return m_mode == Mode::Dark ? QColor(0xe6, 0xe7, 0xea) : QColor(0x22, 0x22, 0x22);
}

QColor AppTheme::textSecondary() const
{
    return m_mode == Mode::Dark ? QColor(0x9a, 0xa0, 0xa6) : QColor(0x88, 0x88, 0x88);
}

QColor AppTheme::borderColor() const
{
    return m_mode == Mode::Dark ? QColor(0x3a, 0x3c, 0x42) : QColor(0xe5, 0xe7, 0xeb);
}

QColor AppTheme::accent() const
{
    return m_mode == Mode::Dark ? QColor(0x5b, 0x8d, 0xef) : QColor(0x3d, 0x7b, 0xf0);
}

QColor AppTheme::hoverBg() const
{
    return m_mode == Mode::Dark ? QColor(0x30, 0x32, 0x3a) : QColor(0xf0, 0xf4, 0xfa);
}

QColor AppTheme::bubbleSelf() const
{
    return m_mode == Mode::Dark ? QColor(0x2f, 0x6b, 0x4f) : QColor(0x95, 0xec, 0x69);
}

QColor AppTheme::bubbleOther() const
{
    return m_mode == Mode::Dark ? QColor(0x30, 0x32, 0x3a) : QColor(0xee, 0xf1, 0xf5);
}

QColor AppTheme::bubbleText() const
{
    return m_mode == Mode::Dark ? QColor(0xe8, 0xe9, 0xeb) : QColor(0x22, 0x22, 0x22);
}

QColor AppTheme::danger() const
{
    return m_mode == Mode::Dark ? QColor(0xff, 0x7b, 0x72) : QColor(0xd9, 0x30, 0x25);
}

QColor AppTheme::success() const
{
    return m_mode == Mode::Dark ? QColor(0x63, 0xd6, 0x8a) : QColor(0x2e, 0x7d, 0x32);
}

QColor AppTheme::mutedText() const
{
    return m_mode == Mode::Dark ? QColor(0x8b, 0x90, 0x9a) : QColor(0x99, 0x99, 0x99);
}

QString AppTheme::css(const QColor &color) const
{
    return color.name(QColor::HexRgb);
}

QString AppTheme::scrollBarStyle() const
{
    const QString handle = isDark() ? QStringLiteral("#5a5f68") : QStringLiteral("#B8B8B8");
    const QString hover = isDark() ? QStringLiteral("#7b818c") : QStringLiteral("#999999");
    return QStringLiteral(R"(
        QScrollBar:vertical {
            width: 8px;
            background: transparent;
            margin: 4px 0px 4px 0px;
            border: none;
        }
        QScrollBar::handle:vertical {
            background: %1;
            border: 1px solid %1;
            border-radius: 4px;
            min-height: 30px;
        }
        QScrollBar::handle:vertical:hover { background: %2; border-color: %2; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
            border: none;
        }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
            background: transparent;
        }
    )").arg(handle, hover);
}

void AppTheme::applyPalette(QApplication *app, Mode mode)
{
    QPalette p;
    if (mode == Mode::Light)
    {
        p.setColor(QPalette::Window, QColor(0xf4, 0xf5, 0xf7));
        p.setColor(QPalette::WindowText, QColor(0x22, 0x22, 0x22));
        p.setColor(QPalette::Base, QColor(0xff, 0xff, 0xff));
        p.setColor(QPalette::AlternateBase, QColor(0xf7, 0xf8, 0xfa));
        p.setColor(QPalette::Text, QColor(0x22, 0x22, 0x22));
        p.setColor(QPalette::Button, QColor(0xff, 0xff, 0xff));
        p.setColor(QPalette::ButtonText, QColor(0x22, 0x22, 0x22));
        p.setColor(QPalette::Highlight, QColor(0x3d, 0x7b, 0xf0));
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::PlaceholderText, QColor(0x99, 0x9e, 0xa6));
    }
    else
    {
        p.setColor(QPalette::Window, QColor(0x1e, 0x1f, 0x22));
        p.setColor(QPalette::WindowText, QColor(0xe6, 0xe7, 0xea));
        p.setColor(QPalette::Base, QColor(0x26, 0x27, 0x2b));
        p.setColor(QPalette::AlternateBase, QColor(0x2b, 0x2d, 0x31));
        p.setColor(QPalette::Text, QColor(0xe6, 0xe7, 0xea));
        p.setColor(QPalette::Button, QColor(0x2b, 0x2d, 0x31));
        p.setColor(QPalette::ButtonText, QColor(0xe6, 0xe7, 0xea));
        p.setColor(QPalette::Highlight, QColor(0x5b, 0x8d, 0xef));
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::PlaceholderText, QColor(0x8b, 0x90, 0x9a));
    }
    app->setPalette(p);
}

QString AppTheme::styleSheet(Mode mode) const
{
    if (mode == Mode::Dark)
    {
        return QStringLiteral(
            "QWidget#MainWindow, QWidget#LoginWindow { background:#1e1f22; border:1px solid #3a3c42; }"
            "QWidget#windowTitleBar { background:#26272b; border-bottom:1px solid #3a3c42; }"
            "QWidget#windowTitleBar QLabel { color:#e6e7ea; font-size:12px; font-weight:600; }"
            "QWidget#windowTitleBar QToolButton { color:#c8c9ce; border:none; background:transparent;"
            "  font-size:15px; padding:2px 10px; }"
            "QWidget#windowTitleBar QToolButton:hover { background:#363840; }"
            "QWidget#windowTitleBar #btnTitleClose:hover { background:#c42b1c; color:white; }"
            "QListWidget, QListView { background:#26272b; color:#e6e7ea; border:none; }"
            "QPushButton#btnSystem { border:none; background:transparent; color:#c8c9ce; font-size:12px; }"
            "QPushButton#btnSystem:hover { background:#30323a; border-radius:6px; }"
            "QLineEdit#editSearch { background-color:#2b2d31; color:#e6e7ea; }"
            "QListWidget::item { color:#e6e7ea; }"
            "QListWidget::item:hover { background:#30323a; }"
            "QListWidget::item:selected { background:#3b4a6b; color:white; }"
            "QListView::item { color:#e6e7ea; }"
            "QListView::item:hover { background:#30323a; }"
            "QListView::item:selected { background:#3b4a6b; color:white; }"
            "QLineEdit, QTextEdit { background-color:#2b2d31; color:#e6e7ea;"
            "  border:1px solid #4a4d55; border-radius:6px; padding:4px 8px; }"
            "QLabel { color:#e6e7ea; }"
            "QPushButton { background:#2b2d31; color:#e6e7ea; border:1px solid #4a4d55;"
            "  border-radius:6px; padding:5px 10px; }"
            "QPushButton:hover { background:#363840; }"
            "QScrollArea { background:#1e1f22; }"
            "QToolTip { background:#2b2d31; color:#e6e7ea; border:1px solid #4a4d55; }"
            "QDialog { background:#1e1f22; color:#e6e7ea; }");
    }

    return QStringLiteral(
        "QWidget#MainWindow, QWidget#LoginWindow { background:#f4f5f7; border:1px solid #c9d0dc; }"
        "QWidget#windowTitleBar { background:#ffffff; border-bottom:1px solid #e5e7eb; }"
        "QWidget#windowTitleBar QLabel { color:#333333; font-size:12px; font-weight:600; }"
        "QWidget#windowTitleBar QToolButton { color:#666666; border:none; background:transparent;"
        "  font-size:15px; padding:2px 10px; }"
        "QWidget#windowTitleBar QToolButton:hover { background:#eef2f7; }"
        "QWidget#windowTitleBar #btnTitleClose:hover { background:#e81123; color:white; }"
        "QListWidget, QListView { background:#ffffff; color:#222222; border:none; }"
        "QPushButton#btnSystem { border:none; background:transparent; color:#555555; font-size:12px; }"
        "QPushButton#btnSystem:hover { background:#eef3ff; border-radius:6px; }"
        "QLineEdit#editSearch { background-color:#ffffff; color:#222222; }"
        "QListWidget::item { padding:4px; color:#222222; }"
        "QListWidget::item:hover { background:#f4f7fb; }"
        "QListWidget::item:selected { background:#e8f0ff; color:#1b3f7a; }"
        "QListView::item { color:#222222; }"
        "QListView::item:hover { background:#f4f7fb; }"
        "QListView::item:selected { background:#e8f0ff; color:#1b3f7a; }"
        "QLineEdit, QTextEdit { background-color:#ffffff; color:#222222;"
        "  border:1px solid #d9dde5; border-radius:6px; padding:4px 8px; }"
        "QLabel { color:#222222; }"
        "QPushButton { background:#ffffff; color:#222222; border:1px solid #d9dde5;"
        "  border-radius:6px; padding:5px 10px; }"
        "QPushButton:hover { background:#f4f7fb; }"
        "QScrollArea { background:#f4f5f7; }"
        "QToolTip { background:#ffffff; color:#222222; border:1px solid #d9dde5; }"
        "QDialog { background:#f4f5f7; color:#222222; }");
}
