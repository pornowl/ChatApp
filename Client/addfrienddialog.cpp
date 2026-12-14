#include "addfrienddialog.h"
#include "avatar.h"
#include "net/chatclient.h"
#include "theme.h"
#include "windowtitlebar.h"
#include "windoweffects.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QVBoxLayout>

AddFriendDialog::AddFriendDialog(ChatClient *client, QWidget *parent)
    : QDialog(parent), m_client(client)
{
    setObjectName(QStringLiteral("addFriendDialog"));
    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QStringLiteral("添加好友"));
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setFixedSize(470, 340);

    m_title_bar = new WindowTitleBar(QStringLiteral("添加好友"), this);
    m_title_bar->setMaximizeVisible(false);
    m_title_bar->setDark(AppTheme::instance().isDark());
    m_title_bar->setGeometry(1, 1, width() - 2, 36);
    m_title_bar->raise();
    connect(m_title_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_title_bar, &WindowTitleBar::closeRequested, this, &QWidget::close);
    connect(m_title_bar, &WindowTitleBar::themeToggleRequested, this, []()
    {
        AppTheme::instance().toggle();
    });
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode mode)
    {
        m_title_bar->setDark(mode == AppTheme::Mode::Dark);
        WindowEffects::apply(this, mode == AppTheme::Mode::Dark);
        applyTheme();
    });

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 48, 18, 16);
    root->setSpacing(10);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(QStringLiteral("输入对方账号，按回车搜索"));
    m_search->setClearButtonEnabled(true);
    root->addWidget(m_search);

    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack, 1);

    m_fail_page = new QWidget(m_stack);
    auto *fail_layout = new QVBoxLayout(m_fail_page);
    fail_layout->setContentsMargins(0, 0, 0, 0);
    m_fail_label = new QLabel(QStringLiteral("输入账号后按回车查找"), m_fail_page);
    m_fail_label->setAlignment(Qt::AlignCenter);
    m_fail_label->setWordWrap(true);
    fail_layout->addWidget(m_fail_label);
    m_stack->addWidget(m_fail_page);

    m_result_page = new QWidget(m_stack);
    auto *result_layout = new QVBoxLayout(m_result_page);
    result_layout->setContentsMargins(0, 0, 0, 0);
    result_layout->setSpacing(10);

    m_result_card = new QFrame(m_result_page);
    m_result_card->setObjectName(QStringLiteral("addFriendResultCard"));
    auto *card_layout = new QHBoxLayout(m_result_card);
    card_layout->setContentsMargins(14, 12, 14, 12);
    card_layout->setSpacing(14);

    m_avatar = new QLabel(m_result_card);
    m_avatar->setFixedSize(64, 64);
    m_avatar->setAlignment(Qt::AlignCenter);
    card_layout->addWidget(m_avatar);

    auto *info = new QVBoxLayout;
    info->setSpacing(3);
    m_name = new QLabel(m_result_card);
    m_account = new QLabel(m_result_card);
    m_signature = new QLabel(m_result_card);
    m_signature->setWordWrap(true);
    info->addWidget(m_name);
    info->addWidget(m_account);
    info->addWidget(m_signature);
    card_layout->addLayout(info, 1);
    result_layout->addWidget(m_result_card);

    m_message = new QLineEdit(m_result_page);
    m_message->setPlaceholderText(QStringLiteral("附带申请消息（可选）"));
    m_message->setMaxLength(120);
    result_layout->addWidget(m_message);

    m_send = new QPushButton(QStringLiteral("发送好友申请"), m_result_page);
    m_send->setFixedHeight(38);
    m_send->setEnabled(false);
    result_layout->addWidget(m_send);

    m_status = new QLabel(m_result_page);
    m_status->setWordWrap(true);
    m_status->hide();
    result_layout->addWidget(m_status);
    m_stack->addWidget(m_result_page);

    m_stack->setCurrentWidget(m_fail_page);

    connect(m_search, &QLineEdit::returnPressed, this, &AddFriendDialog::searchAccount);
    connect(m_send, &QPushButton::clicked, this, &AddFriendDialog::sendRequest);
    if (m_client)
        connect(m_client, &ChatClient::messageReceived,
                this, &AddFriendDialog::onClientMessage);

    WindowEffects::apply(this, AppTheme::instance().isDark());
    applyTheme();

    if (parentWidget())
    {
        const QRect g = parentWidget()->window()->frameGeometry();
        move(g.center() - rect().center());
    }
    m_search->setFocus();
}

void AddFriendDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_title_bar)
        m_title_bar->setGeometry(1, 1, width() - 2, 36);
}

void AddFriendDialog::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    setStyleSheet(QStringLiteral("QDialog#addFriendDialog { background:%1; }")
                      .arg(t.css(t.windowBg())));
    if (m_fail_label)
        m_fail_label->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                                        .arg(t.css(t.textSecondary())));
    if (m_result_card)
        m_result_card->setStyleSheet(QStringLiteral(
            "QFrame#addFriendResultCard { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(t.css(t.cardBg()), t.css(t.borderColor())));
    if (m_name)
        m_name->setStyleSheet(QStringLiteral("font-size:16px; font-weight:600; color:%1;")
                                  .arg(t.css(t.textPrimary())));
    if (m_account)
        m_account->setStyleSheet(QStringLiteral("font-size:12px; color:%1;")
                                     .arg(t.css(t.textSecondary())));
    if (m_signature)
        m_signature->setStyleSheet(QStringLiteral("font-size:12px; color:%1;")
                                       .arg(t.css(t.textSecondary())));
    if (m_send)
        m_send->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white;"
            " font-size:14px; font-weight:600; }"
            "QPushButton:hover { background:%2; }"
            "QPushButton:disabled { background:%3; color:%4; }")
            .arg(t.css(t.accent()), t.css(t.accent().lighter(115)),
                 t.css(t.hoverBg()), t.css(t.mutedText())));
}

void AddFriendDialog::showFailure(const QString &text)
{
    if (m_fail_label)
        m_fail_label->setText(text);
    m_stack->setCurrentWidget(m_fail_page);
}

void AddFriendDialog::setStatus(const QString &text, bool error)
{
    if (!m_status)
        return;
    m_status->setText(text);
    m_status->setVisible(!text.isEmpty());
    m_status->setStyleSheet(QStringLiteral("font-size:12px; color:%1;")
                                .arg(AppTheme::instance().css(
                                    error ? AppTheme::instance().danger()
                                          : AppTheme::instance().success())));
}

void AddFriendDialog::searchAccount()
{
    const QString account = m_search->text().trimmed();
    m_target = Protocol::FriendCandidate();
    m_search_request_id.clear();
    m_request_id.clear();
    m_send->setEnabled(false);
    setStatus(QString());

    if (account.isEmpty())
    {
        showFailure(QStringLiteral("请输入要查找的账号"));
        return;
    }
    if (!m_client)
    {
        showFailure(QStringLiteral("连接不可用，请稍后重试"));
        return;
    }

    showFailure(QStringLiteral("正在查找…"));
    Protocol::FriendSearchRequest req;
    req.keyword = account;
    m_search_request_id = m_client->sendMessage(Protocol::MessageType::Friend_search, req.toJson());
    if (m_search_request_id.isEmpty())
        showFailure(QStringLiteral("连接不可用，请稍后重试"));
}

void AddFriendDialog::showCandidate(const Protocol::FriendCandidate &candidate)
{
    m_target = candidate;
    const QString display = candidate.nickname.isEmpty() ? candidate.account : candidate.nickname;
    m_avatar->setPixmap(Avatar::pixmap(candidate.avatar, 64, display));
    m_name->setText(display);
    m_account->setText(QStringLiteral("账号：%1").arg(candidate.account));
    m_signature->setText(candidate.signature.isEmpty()
                             ? QStringLiteral("这个人还没有填写签名")
                             : candidate.signature);

    const bool can_send = !candidate.is_friend && !candidate.requested;
    m_send->setEnabled(can_send);
    m_message->setEnabled(can_send);
    if (candidate.is_friend)
    {
        m_send->setText(QStringLiteral("你们已经是好友，不可重复申请"));
        setStatus(QString());
    }
    else if (candidate.requested)
    {
        m_send->setText(QStringLiteral("已发送好友申请"));
        setStatus(QStringLiteral("已经发送过申请，等待对方处理"));
    }
    else
    {
        m_send->setText(QStringLiteral("发送好友申请"));
        setStatus(QString());
    }

    m_stack->setCurrentWidget(m_result_page);
    if (can_send)
        m_message->setFocus();
}

void AddFriendDialog::sendRequest()
{
    if (!m_client || m_target.id <= 0)
        return;

    QString message = m_message->text().trimmed();
    if (message.isEmpty())
        message = QStringLiteral("你好，我想加你为好友");

    Protocol::FriendRequestMsg req;
    req.to_id = m_target.id;
    req.message = message;
    m_request_id = m_client->sendMessage(Protocol::MessageType::Friend_request, req.toJson());
    if (m_request_id.isEmpty())
    {
        setStatus(QStringLiteral("连接不可用，请稍后重试"), true);
        return;
    }

    m_send->setEnabled(false);
    setStatus(QStringLiteral("正在发送好友申请…"));
}

void AddFriendDialog::onClientMessage(const Protocol::MessageData &msg)
{
    if (msg.type == Protocol::MessageType::Friend_search_result)
    {
        if (msg.request_id != m_search_request_id)
            return;

        auto result = Protocol::FriendSearchResult::fromJson(msg.data);
        if (!result)
        {
            showFailure(QStringLiteral("用户查找失败，请检查所填写的账号是否正确。"));
            return;
        }

        const QString account = m_search->text().trimmed();
        for (const Protocol::FriendCandidate &candidate : result->users)
        {
            if (candidate.account.compare(account, Qt::CaseInsensitive) == 0)
            {
                showCandidate(candidate);
                return;
            }
        }
        showFailure(QStringLiteral("用户查找失败，请检查所填写的账号是否正确。"));
        return;
    }

    if (msg.type == Protocol::MessageType::Operation_result)
    {
        if (msg.request_id != m_request_id)
            return;

        auto result = Protocol::OperationResult::fromJson(msg.data);
        if (!result)
            return;

        setStatus(result->message, !result->ok);
        if (result->ok)
        {
            m_target.requested = true;
            m_send->setEnabled(false);
            m_message->setEnabled(false);
        }
        else
        {
            m_send->setEnabled(!m_target.is_friend && !m_target.requested);
        }
    }
}
