#include "chatpage.h"
#include "ui_mainwindow.h"
#include "detailwindow.h"
#include "ui/chat/chatcomposer.h"
#include "ui/chat/messagetimeline.h"
#include "ui/common/theme.h"

ChatPage::ChatPage(Ui::MainWindow *form) : QObject(form->chatPage), ui(form)
{
    m_timeline = new MessageTimeline(ui->scrollMsgs, ui->verticalLayout_4);
    m_composer = new ChatComposer(ui->editInput, ui->btnSend, ui->btnEmoji, ui->btnImage, ui->btnFile);
    ui->btnChatMore->hide();
    connect(ui->btnChatMore, &QToolButton::clicked, this, &ChatPage::detailsRequested);
    m_typingTimer.setSingleShot(true);
    connect(&m_typingTimer, &QTimer::timeout, this, [this] {
        m_typingSender = 0;
        renderTitle();
    });
}

bool ChatPage::isCurrent() const
{
    return ui->stackList->currentIndex() == 0 && ui->stackChat->currentWidget() == ui->chatPage;
}

bool ChatPage::canReadMessages() const
{
    const auto *window = ui->chatPage->window();
    return isCurrent() && ui->chatPage->isVisible() && window->isActiveWindow()
        && !window->isMinimized() && m_timeline->followingLatest();
}

void ChatPage::clear()
{
    m_typingTimer.stop();
    m_typingSender = 0;
    m_composer->reset();
    m_timeline->clear();
    m_name.clear();
    ui->labelChatTitle->clear();
    ui->btnChatMore->hide();
}

void ChatPage::open(const QString &name, bool group, bool online)
{
    clear();
    m_group = group;
    m_online = online;
    setName(name);
    ui->btnChatMore->setToolTip(group ? tr("群聊详情") : tr("好友详情"));
    ui->btnChatMore->show();
    ui->stackChat->setCurrentWidget(ui->chatPage);
    ui->editInput->setFocus();
}

void ChatPage::setName(const QString &name)
{
    m_name = name;
    renderTitle();
}

void ChatPage::setOnline(bool online)
{
    m_online = online;
    renderTitle();
}

void ChatPage::setTyping(qint64 sender, bool typing, const QString &member)
{
    if (sender <= 0 || (!typing && sender != m_typingSender))
        return;
    m_typingSender = typing ? sender : 0;
    m_member = member;
    if (typing)
        m_typingTimer.start(2500);
    else
        m_typingTimer.stop();
    renderTitle();
}

void ChatPage::renderTitle()
{
    QString title = m_name;
    if (m_typingSender)
        title += m_group ? tr("（%1 正在输入...）").arg(m_member.isEmpty() ? tr("有人") : m_member)
                         : tr("（正在输入...）");
    else if (!m_group)
        title += m_online ? tr("（在线）") : tr("（离线）");
    ui->labelChatTitle->setText(title);
}

void ChatPage::applyTheme()
{
    const auto &t = AppTheme::instance();
    // 聊天页与输入框同色；消息滚动区做成圆角卡片
    ui->chatPage->setAttribute(Qt::WA_StyledBackground, true);
    ui->chatPage->setStyleSheet(QStringLiteral("QWidget#chatPage { background:%1; }")
                                    .arg(t.css(t.cardBg())));
    ui->verticalLayout_3->setContentsMargins(10, 0, 10, 6);
    ui->verticalLayout_3->setSpacing(6);
    // 聊天消息卡片的最小宽度要对齐群详情浮层宽度（浮层是按 scrollMsgs 右边缘定位的）。
    // stackChat 还要加上聊天页左右 10px 的内边距，否则可见聊天区会比详情窄 20px。
    const QMargins chat_margins = ui->verticalLayout_3->contentsMargins();
    ui->scrollMsgs->setMinimumWidth(DetailWindow::DetailWidth);
    ui->stackChat->setMinimumWidth(DetailWindow::DetailWidth
                                   + chat_margins.left() + chat_margins.right());
    ui->scrollMsgs->setStyleSheet(QStringLiteral(
        "QScrollArea#scrollMsgs { background:%1; border:1px solid %2; border-radius:12px; }")
        .arg(t.css(t.cardBg()), t.css(t.borderColor())));
    ui->scrollMsgs->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
    ui->scrollAreaWidgetContents->setStyleSheet(QStringLiteral("background:transparent;"));
    ui->btnChatMore->setStyleSheet(QStringLiteral(
        "QToolButton { border:none; background:transparent; color:%1;"
        " font-size:18px; font-weight:bold; padding-bottom:8px; }"
        "QToolButton:hover { background:%2; border-radius:6px; }")
        .arg(t.css(t.textSecondary()), t.css(t.hoverBg())));
}
