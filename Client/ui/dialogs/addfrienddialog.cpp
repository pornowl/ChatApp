#include "addfrienddialog.h"
#include "ui/profile/profilecard.h"
#include "ui/profile/baseprofile.h"
#include "ui/profile/avatar.h"
#include "net/chatclient.h"
#include "ui/common/theme.h"

#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

AddFriendDialog::AddFriendDialog(ChatClient *client, QWidget *parent)
    : AppDialog(parent, "addFriendDialog", QStringLiteral("添加好友"), {470, 340}), m_client(client)
{
    setAttribute(Qt::WA_DeleteOnClose);
    auto *root = body();
    root->setContentsMargins(17, 11, 17, 15);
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

    auto *card = new ProfileCard("addFriendResultCard", m_result_page);
    m_profile = card->profile();
    result_layout->addWidget(card);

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

    finishSetup();
    m_search->setFocus();
}

void AddFriendDialog::applyContentTheme()
{
    const AppTheme &t = AppTheme::instance();
    if (m_fail_label)
        m_fail_label->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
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
    m_profile->setInfo(candidate.avatar, display,
                       candidate.account.isEmpty()
                           ? QStringLiteral("账号未知")
                           : QStringLiteral("账号：%1").arg(candidate.account));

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
