#include "addfrienddialog.h"
#include "ui/profile/profilecard.h"
#include "ui/profile/baseprofile.h"
#include "group_rules.h"
#include "net/chatclient.h"
#include "ui/common/theme.h"

#include <QHBoxLayout>
#include <QRadioButton>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

AddFriendDialog::AddFriendDialog(ChatClient *client, QWidget *parent)
    : AppDialog(parent, "addFriendDialog", QStringLiteral("添加好友|群聊"), {470, 340}), m_client(client)
{
    setAttribute(Qt::WA_DeleteOnClose);
    auto *root = body();
    root->setContentsMargins(17, 11, 17, 15);
    root->setSpacing(10);

    auto *row = new QHBoxLayout;
    auto *friends = new QRadioButton(tr("好友"), this);
    friends->setObjectName("friendMode");
    friends->setChecked(true);
    m_group = new QRadioButton(tr("群聊"), this);
    m_group->setObjectName("groupMode");
    m_search = new QLineEdit(this);
    m_search->setObjectName("searchInput");
    m_search->setClearButtonEnabled(true);
    auto *find = new QPushButton(tr("查找"), this);
    find->setObjectName("searchButton");
    find->setAutoDefault(false);
    find->setFixedSize(64, 34);
    row->addWidget(friends);
    row->addWidget(m_group);
    row->addWidget(m_search, 1);
    row->addWidget(find);
    root->addLayout(row);

    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack, 1);

    m_fail_page = new QWidget(m_stack);
    auto *fail_layout = new QVBoxLayout(m_fail_page);
    fail_layout->setContentsMargins(0, 0, 0, 0);
    m_fail_label = new QLabel(m_fail_page);
    m_fail_label->setObjectName("searchHint");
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
    m_message->setObjectName("requestMessage");
    m_message->setPlaceholderText(QStringLiteral("附带申请消息（可选）"));
    m_message->setMaxLength(120);
    result_layout->addWidget(m_message);

    m_send = new QPushButton(QStringLiteral("发送好友申请"), m_result_page);
    m_send->setObjectName("sendRequest");
    m_send->setAutoDefault(false);
    m_send->setFixedHeight(38);
    m_send->setEnabled(false);
    result_layout->addWidget(m_send);

    m_status = new QLabel(m_result_page);
    m_status->setWordWrap(true);
    m_status->hide();
    result_layout->addWidget(m_status);
    m_stack->addWidget(m_result_page);

    resetSearch();
    connect(m_group, &QRadioButton::toggled, this, [this] {
        m_search->clear();
        resetSearch();
        m_search->setFocus();
    });
    connect(m_search, &QLineEdit::textChanged, this, &AddFriendDialog::resetSearch);
    connect(m_search, &QLineEdit::returnPressed, this, &AddFriendDialog::search);
    connect(find, &QPushButton::clicked, this, &AddFriendDialog::search);
    connect(m_send, &QPushButton::clicked, this, &AddFriendDialog::sendRequest);
    if (m_client)
    {
        connect(m_client, &ChatClient::messageReceived, this, &AddFriendDialog::onClientMessage);
        connect(m_client, &ChatClient::connectionLost, this, [this] {
            resetSearch();
            showFailure(tr("连接已断开，请在重连后重新查找"));
        });
    }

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

void AddFriendDialog::resetSearch()
{
    m_target_id = 0;
    m_search_request_id.clear();
    m_request_id.clear();
    m_send->setEnabled(false);
    m_message->clear();
    setStatus({});
    const bool group = m_group->isChecked();
    m_search->setPlaceholderText(group ? tr("输入群 ID") : tr("输入好友账号"));
    showFailure(group ? tr("输入群 ID 后按回车查找") : tr("输入账号后按回车查找"));
}

void AddFriendDialog::search()
{
    resetSearch();
    const QString keyword = m_search->text().trimmed();
    if (keyword.isEmpty())
        return;
    const bool group = m_group->isChecked();
    qint64 id = 0;
    if (group)
    {
        bool ok = false;
        id = keyword.toLongLong(&ok);
        if (!ok || id <= 0 || keyword != QString::number(id))
            return showFailure(tr("请输入有效的数字群 ID"));
    }
    if (!m_client)
        return showFailure(tr("连接不可用，请稍后重试"));

    showFailure(tr("正在查找…"));
    using namespace Protocol;
    m_search_request_id = group
        ? m_client->sendMessage(MessageType::Group_search, GroupSearchRequest{id}.toJson())
        : m_client->sendMessage(MessageType::Friend_search, FriendSearchRequest{keyword}.toJson());
    if (m_search_request_id.isEmpty())
        showFailure(tr("连接不可用，请稍后重试"));
}

void AddFriendDialog::showResult(qint64 id, bool joined, bool requested, bool full)
{
    const bool group = m_group->isChecked();
    m_target_id = id;
    const bool canSend = !joined && !requested && !full;
    m_send->setEnabled(canSend);
    m_message->setEnabled(canSend);
    if (joined)
        m_send->setText(group ? tr("已加入该群聊") : tr("你们已经是好友，不可重复申请"));
    else if (requested)
    {
        m_send->setText(group ? tr("已发送入群申请") : tr("已发送好友申请"));
        setStatus(group ? tr("等待群主审批") : tr("已经发送过申请，等待对方处理"));
    }
    else if (full)
        m_send->setText(tr("群成员已满"));
    else
        m_send->setText(group ? tr("发送入群申请") : tr("发送好友申请"));

    m_stack->setCurrentWidget(m_result_page);
    if (canSend)
        m_message->setFocus();
}

void AddFriendDialog::sendRequest()
{
    if (!m_client || m_target_id <= 0 || !m_send->isEnabled())
        return;

    const bool group = m_group->isChecked();
    QString message = m_message->text().trimmed();
    if (message.isEmpty())
        message = group ? tr("你好，我想加入群聊") : tr("你好，我想加你为好友");

    using namespace Protocol;
    m_request_id = group
        ? m_client->sendMessage(MessageType::Group_join, GroupJoinRequest{m_target_id, message}.toJson())
        : m_client->sendMessage(MessageType::Friend_request, FriendRequestMsg{m_target_id, message}.toJson());
    if (m_request_id.isEmpty())
        return setStatus(tr("连接不可用，请稍后重试"), true);

    m_send->setEnabled(false);
    m_message->setEnabled(false);
    setStatus(group ? tr("正在发送入群申请…") : tr("正在发送好友申请…"));
}

void AddFriendDialog::onClientMessage(const Protocol::MessageData &msg)
{
    using namespace Protocol;
    const bool group = m_group->isChecked();
    if (!m_search_request_id.isEmpty() && msg.request_id == m_search_request_id)
    {
        m_search_request_id.clear();
        const QString keyword = m_search->text().trimmed();
        if (msg.type == MessageType::Operation_result)
        {
            const auto error = OperationResult::fromJson(msg.data);
            return showFailure(error ? error->message : tr("查找失败，请重试"));
        }
        if (group && msg.type == MessageType::Group_search_result)
        {
            const auto result = GroupSearchResult::fromJson(msg.data);
            if (!result || !result->found || result->group_id != keyword.toLongLong())
                return showFailure(tr("未找到群聊，请检查群 ID"));
            m_profile->setInfo(result->avatar, result->name,
                               tr("群 ID：%1  ·  %2 人").arg(result->group_id).arg(result->member_count));
            return showResult(result->group_id, result->joined, result->requested,
                              result->member_count >= GroupRules::kMemberLimit);
        }
        if (!group && msg.type == MessageType::Friend_search_result)
        {
            const auto result = FriendSearchResult::fromJson(msg.data);
            if (result)
            {
                for (const auto &user : result->users)
                {
                    if (user.account.compare(keyword, Qt::CaseInsensitive) != 0)
                        continue;
                    m_profile->setInfo(user.avatar, user.nickname.isEmpty() ? user.account : user.nickname,
                                       tr("账号：%1").arg(user.account));
                    return showResult(user.id, user.is_friend, user.requested);
                }
            }
            return showFailure(tr("未找到用户，请检查好友账号"));
        }
        return showFailure(tr("查找失败，请重试"));
    }

    if (msg.type != MessageType::Operation_result)
        return;
    // 审批或解散通知只影响当前正在查看的群。
    if (group && m_target_id > 0 && msg.request_id.isEmpty()
        && msg.data.value(Field::GROUP_ID).toInteger() == m_target_id)
    {
        if (msg.data.value(Field::GROUP_DISSOLVED).toBool())
        {
            resetSearch();
            return showFailure(msg.data.value(Field::MESSAGE).toString());
        }
        search();
        return;
    }
    if (m_request_id.isEmpty() || msg.request_id != m_request_id)
        return;
    m_request_id.clear();
    const auto result = OperationResult::fromJson(msg.data);
    const bool ok = result && result->ok;
    setStatus(result ? result->message : tr("申请失败，请重试"), !ok);
    m_send->setEnabled(!ok);
    m_message->setEnabled(!ok);
    if (ok)
        m_send->setText(group ? tr("已发送入群申请") : tr("已发送好友申请"));
}
