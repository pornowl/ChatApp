#include "appdialog.h"
#include "theme.h"
#include "windoweffects.h"
#include "windowtitlebar.h"

#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QIcon>
#include <QPushButton>
#include <QVBoxLayout>

QFrame *DialogLayout::addShadowCard(QDialog *dialog, const QString &name)
{
    dialog->setAttribute(Qt::WA_TranslucentBackground);
    dialog->setStyleSheet(QStringLiteral("QDialog#%1 { background:transparent; }").arg(dialog->objectName()));
    auto *outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(shadowMargin, shadowMargin, shadowMargin, shadowMargin);
    auto *card = new QFrame(dialog);
    card->setObjectName(name);
    card->setAttribute(Qt::WA_StyledBackground);
    auto *shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(24);
    shadow->setOffset(0, 4);
    card->setGraphicsEffect(shadow);
    outer->addWidget(card);

    auto refresh = [card, shadow] {
        const auto &t = AppTheme::instance();
        card->setStyleSheet(QStringLiteral(
            "QFrame#%1 { background:%2; border:1px solid %3; border-radius:14px; }")
            .arg(card->objectName(), t.css(t.windowBg()), t.css(t.borderColor())));
        shadow->setColor(QColor(0, 0, 0, t.isDark() ? 170 : 110));
    };
    QObject::connect(&AppTheme::instance(), &AppTheme::modeChanged, card, refresh);
    refresh();
    return card;
}

void DialogLayout::centerOnParent(QDialog *dialog)
{
    if (auto *parent = dialog->parentWidget())
        dialog->move(parent->window()->frameGeometry().center() - dialog->rect().center());
}

AppDialog::AppDialog(QWidget *parent, const QString &name, const QString &title,
                     QSize size, const QString &cardName)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
{
    setObjectName(name);
    setWindowTitle(title);
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setWindowModality(Qt::WindowModal);
    m_surface = this;
    if (!cardName.isEmpty()) {
        m_surface = DialogLayout::addShadowCard(this, cardName);
        const int padding = 2 * DialogLayout::shadowMargin;
        size += QSize(padding, padding);
    }
    setFixedSize(size);

    auto *layout = new QVBoxLayout(m_surface);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    m_titleBar = new WindowTitleBar(title, m_surface);
    m_titleBar->setMaximizeVisible(false);
    if (m_surface != this)
        m_titleBar->setStyleSheet(QStringLiteral("QWidget#windowTitleBar { background:transparent; border:none; }"));
    layout->addWidget(m_titleBar);
    m_body = new QVBoxLayout;
    layout->addLayout(m_body, 1);

    connect(m_titleBar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_titleBar, &WindowTitleBar::closeRequested, this, &QDialog::reject);
    connect(m_titleBar, &WindowTitleBar::themeToggleRequested, &AppTheme::instance(), &AppTheme::toggle);
}

void AppDialog::finishSetup()
{
    // 子类控件全部就绪后再调用主题钩子。
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, &AppDialog::refreshTheme);
    refreshTheme();
    DialogLayout::centerOnParent(this);
}

void AppDialog::refreshTheme()
{
    const auto &t = AppTheme::instance();
    m_titleBar->setDark(t.isDark());
    if (m_surface == this) {
        setStyleSheet(QStringLiteral("QDialog#%1 { background:%2; }").arg(objectName(), t.css(t.windowBg())));
        WindowEffects::apply(this, t.isDark());
    }
    applyContentTheme();
}

QPushButton *AppDialog::addActions(const QString &text, int width, Action action, QWidget *leading)
{
    auto *row = new QHBoxLayout;
    if (leading)
        row->addWidget(leading);
    row->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("取消"), m_surface);
    auto *submit = new QPushButton(text, m_surface);
    cancel->setFixedSize(78, 34);
    submit->setFixedSize(width, 34);
    row->addWidget(cancel);
    row->addWidget(submit);
    m_body->addLayout(row);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    auto refresh = [cancel, submit, action] {
        const auto &t = AppTheme::instance();
        const QColor color = action == Action::Destructive ? t.danger() : t.accent();
        cancel->setStyleSheet(QStringLiteral(
            "QPushButton { border:1px solid %1; border-radius:6px; background:%2; color:%3; }")
            .arg(t.css(t.borderColor()), t.css(t.panelBg()), t.css(t.textPrimary())));
        submit->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white; font-weight:600; }"
            "QPushButton:hover { background:%2; }"
            "QPushButton:disabled { background:%3; color:%4; }")
            .arg(t.css(color), t.css(color.lighter(115)), t.css(t.hoverBg()), t.css(t.mutedText())));
    };
    connect(&AppTheme::instance(), &AppTheme::modeChanged, submit, refresh);
    refresh();
    return submit;
}
