#include "confirmdialog.h"
#include "theme.h"
#include "windowtitlebar.h"

#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QVBoxLayout>

ConfirmDialog::ConfirmDialog(const QString &title, const QString &message,
                             const QString &confirmText, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("confirmDialog"));
    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowModality(Qt::WindowModal);
    setWindowTitle(title);
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(380 + 32, 190 + 32);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("confirmCard"));
    m_card->setAttribute(Qt::WA_StyledBackground, true);
    m_shadow = new QGraphicsDropShadowEffect(m_card);
    m_shadow->setBlurRadius(24);
    m_shadow->setOffset(0, 4);
    m_shadow->setColor(QColor(0, 0, 0, 120));
    m_card->setGraphicsEffect(m_shadow);
    outer->addWidget(m_card);

    m_title_bar = new WindowTitleBar(title, m_card);
    m_title_bar->setMaximizeVisible(false);
    m_title_bar->setDark(AppTheme::instance().isDark());
    m_title_bar->setStyleSheet(QStringLiteral(
        "QWidget#windowTitleBar { background:transparent; border:none; }"));
    m_title_bar->setGeometry(1, 1, 380 - 2, 36);
    m_title_bar->raise();
    connect(m_title_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_title_bar, &WindowTitleBar::closeRequested, this, &QDialog::reject);
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode mode)
    {
        m_title_bar->setDark(mode == AppTheme::Mode::Dark);
        applyTheme();
    });

    auto *root = new QVBoxLayout(m_card);
    root->setContentsMargins(24, 50, 24, 18);
    root->setSpacing(10);

    m_message = new QLabel(message, m_card);
    m_message->setWordWrap(true);
    root->addWidget(m_message);
    root->addStretch(1);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_cancel = new QPushButton(QStringLiteral("取消"), m_card);
    m_confirm = new QPushButton(confirmText, m_card);
    m_cancel->setFixedSize(78, 34);
    m_confirm->setFixedSize(90, 34);
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_confirm);
    root->addLayout(buttons);

    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_confirm, &QPushButton::clicked, this, &QDialog::accept);

    applyTheme();

    if (parentWidget())
    {
        const QRect g = parentWidget()->window()->frameGeometry();
        move(g.center() - rect().center());
    }
}

void ConfirmDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_title_bar && m_card)
        m_title_bar->setGeometry(1, 1, m_card->width() - 2, 36);
}

void ConfirmDialog::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    setStyleSheet(QStringLiteral(
        "QDialog#confirmDialog { background:transparent; }"));
    if (m_card)
        m_card->setStyleSheet(QStringLiteral(
            "QFrame#confirmCard { background:%1; border:1px solid %2; border-radius:14px; }")
            .arg(t.css(t.windowBg()), t.css(t.borderColor())));
    if (m_shadow)
        m_shadow->setColor(QColor(0, 0, 0, t.isDark() ? 170 : 110));
    if (m_title_bar)
        m_title_bar->setStyleSheet(QStringLiteral(
            "QWidget#windowTitleBar { background:transparent; border:none; }"));
    if (m_message)
        m_message->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                                     .arg(t.css(t.textPrimary())));
    if (m_cancel)
        m_cancel->setStyleSheet(QStringLiteral(
            "QPushButton { border:1px solid %1; border-radius:6px; background:%2; color:%3; }")
            .arg(t.css(t.borderColor()), t.css(t.panelBg()), t.css(t.textPrimary())));
    if (m_confirm)
        m_confirm->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white;"
            " font-weight:600; }"
            "QPushButton:hover { background:%2; }")
            .arg(t.css(t.danger()), t.css(t.danger().lighter(115))));
}
