#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QColor>
#include <QFont>
#include <QScrollBar>
#include <QDateTime>
#include <QTimer>
#include <QUuid>
#include <QMessageBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QToolTip>
#include <QFileDialog>
#include <QGridLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QToolButton>
#include <QImage>
#include <QBuffer>
#include <QClipboard>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QResizeEvent>
#include <QPainter>
#include <algorithm>

#include "textbubble.h"
#include "avatar.h"
#include "groupdetail.h"

static QString stateText(int state)
{
    switch (state)
    {
    case -1: return QStringLiteral("发送失败");
        case 0: return QStringLiteral("发送中");
    case 1: return QStringLiteral("已发送");
        case 2: return QStringLiteral("已送达");
        case 3: return QStringLiteral("已读");
    default: break;
    }
    return QString();
}

static QString groupRequestKey(qint64 group_id, qint64 from_id)
{
    return QStringLiteral("%1|%2").arg(group_id).arg(from_id);
}

MainWindow::MainWindow(const SelfInfo &info, ChatClient *sc, QWidget *parent)
    : m_my_info(info), m_sc(sc),
      QWidget(parent), ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    ui->verticalLayout_4->addStretch(1);
    ui->listFriends->setIconSize(QSize(32, 32));
    ui->listGroups->setIconSize(QSize(32, 32));
    ui->listAddResult->setIconSize(QSize(28, 28));

    // 连接状态横幅：断线重连/会话过期时覆盖在窗口顶部
    m_connection_banner = new QLabel(this);
    m_connection_banner->setAlignment(Qt::AlignCenter);
    m_connection_banner->setWordWrap(true);
    m_connection_banner->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_connection_banner->setStyleSheet(
        QStringLiteral("background:#fff3cd; color:#7a5b00; font-size:12px; padding:4px;"));
    m_connection_banner->hide();

    connect(m_sc, &ChatClient::connectionLost, this, [this]()
    {
        showConnectionBanner(QStringLiteral("连接已断开，正在重连..."), QStringLiteral("#fff3cd"));
    });
    connect(m_sc, &ChatClient::sessionRestored, this, [this]()
    {
        showConnectionBanner(QStringLiteral("已恢复连接"), QStringLiteral("#d1e7dd"));
        // 断线期间好友/群可能变化，重连后重新拉取
        m_group_profiles_synced = false;
        m_sc->sendMessage(Protocol::MessageType::Friend_list, {});
        m_sc->sendMessage(Protocol::MessageType::Group_list, {});
        QTimer::singleShot(2000, this, [this]()
        {
            if (m_connection_banner)
                m_connection_banner->hide();
        });
    });
    connect(m_sc, &ChatClient::sessionExpired, this, [this](const QString &reason)
    {
        showConnectionBanner(reason.isEmpty()
                                 ? QStringLiteral("会话已过期，请重启客户端重新登录")
                                 : reason,
                             QStringLiteral("#f8d7da"));
    });

    ui->listChats->setContextMenuPolicy(Qt::CustomContextMenu);

    // 把标题行改造成 [群名 ........ “...”]：
    // “...”只在群聊里显示，点开就是群聊详情。为一个小按钮改整个 .ui 不划算，
    // 这里直接把原来的 labelChatTitle 包进一行里。
    if (QLayoutItem *title_item = ui->verticalLayout_3->takeAt(0))
    {
        QWidget *title_label = title_item->widget();
        delete title_item;

        auto *header = new QWidget(ui->chatPage);
        header->setObjectName(QStringLiteral("widgetChatHeader"));
        header->setFixedHeight(40);

        auto *header_layout = new QHBoxLayout(header);
        header_layout->setContentsMargins(12, 0, 6, 0);
        header_layout->setSpacing(4);

        if (title_label)
            header_layout->addWidget(title_label, 1);

        m_btn_chat_more = new QToolButton(header);
        m_btn_chat_more->setObjectName(QStringLiteral("btnChatMore"));
        m_btn_chat_more->setText(QStringLiteral("···"));
        m_btn_chat_more->setToolTip(QStringLiteral("群聊详情"));
        m_btn_chat_more->setCursor(Qt::PointingHandCursor);
        m_btn_chat_more->setFixedSize(36, 28);
        m_btn_chat_more->setStyleSheet(QStringLiteral(
            "QToolButton { border:none; background:transparent; color:#555555;"
            "              font-size:18px; font-weight:bold; padding-bottom:8px; }"
            "QToolButton:hover { background:#f0f0f0; border-radius:6px; }"));
        m_btn_chat_more->setVisible(false);
        connect(m_btn_chat_more, &QToolButton::clicked, this, &MainWindow::openChatDetail);
        header_layout->addWidget(m_btn_chat_more);

        ui->verticalLayout_3->insertWidget(0, header);
    }

    // 群聊详情页：stackChat 的第 3 页
    m_group_detail = new GroupDetailWidget(this);
    ui->stackChat->addWidget(m_group_detail);
    connect(m_group_detail, &GroupDetailWidget::backRequested, this, &MainWindow::closeGroupDetail);
    connect(m_group_detail, &GroupDetailWidget::groupNameSubmitted,
            this, &MainWindow::onGroupNameSubmitted);
    connect(m_group_detail, &GroupDetailWidget::myNicknameSubmitted,
            this, &MainWindow::onMyNicknameSubmitted);
    connect(m_group_detail, &GroupDetailWidget::inviteRequested,
            this, &MainWindow::inviteFriendsToGroup);
    connect(m_group_detail, &GroupDetailWidget::memberClicked,
            this, &MainWindow::showGroupMemberInfo);
    connect(m_group_detail, &GroupDetailWidget::leaveRequested,
            this, &MainWindow::onLeaveGroup);

    m_friend_detail = new FriendDetailWidget(this);
    ui->stackChat->addWidget(m_friend_detail);
    connect(m_friend_detail, &FriendDetailWidget::backRequested,
            this, &MainWindow::closeFriendDetail);
    connect(m_friend_detail, &FriendDetailWidget::deleteRequested,
            this, &MainWindow::onDeleteFriend);

    // 输入框的 Ctrl+V 要能识别"剪贴板里是图片"
    ui->editInput->installEventFilter(this);

    const QString tabStyle = QStringLiteral(
        "QPushButton { border:1px solid #cfd6e4; border-radius:6px; padding:4px 10px; background:#f7f9fc; }"
        "QPushButton:checked { background:#dce8ff; border-color:#5b8def; color:#1c4fb8; font-weight:bold; }");
    ui->btnTabFriends->setStyleSheet(tabStyle);
    ui->btnTabGroups->setStyleSheet(tabStyle);

    ui->btnAvatar->setText(QString());
    ui->btnAvatar->setIcon(Avatar::icon(m_my_info.avatar, 48, m_my_info.nickname));
    ui->btnAvatar->setIconSize(QSize(48, 48));
    m_avatar_by_user.insert(m_my_info.uid, m_my_info.avatar);

    connect(ui->scrollMsgs->verticalScrollBar(), &QScrollBar::rangeChanged,
            this, [this](int, int max)
    {
        if (m_stick_to_bottom)
            ui->scrollMsgs->verticalScrollBar()->setValue(max);
    });
    connect(ui->scrollMsgs->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int value)
    {
        m_stick_to_bottom = value >= ui->scrollMsgs->verticalScrollBar()->maximum() - 4;
    });

    connect(m_sc, &ChatClient::messageReceived, this, &MainWindow::onMessageReceived);

    ui->listFriends->clear();
    ui->listChats->clear();
    ui->listGroups->clear();
    m_conversations.clear();
    ensureRequestEntry();
    ensureGroupRequestEntry();

    if (!m_store.open(m_my_info.uid))
        qDebug() << "本地消息库不可用，本次会话不保存历史";
    else
    {
        m_store.saveAccountInfo(m_my_info.uid, m_my_info.account,
                                m_my_info.nickname, m_my_info.avatar);
        rebuildConversationsFromStore();
    }

    m_sc->sendMessage(Protocol::MessageType::Friend_list, {});
    m_sc->sendMessage(Protocol::MessageType::Group_list, {});
}

void MainWindow::rebuildConversationsFromStore()
{
    const QList<LocalConversation> convs = m_store.conversations();   // last_time 降序

    for (int i = convs.size() - 1; i >= 0; --i)
    {
        const LocalConversation &c = convs.at(i);
        const auto type = static_cast<ContactType>(c.peer_type);

        QString name = c.peer_name;
        if (type == ContactType::Group)
        {
            Protocol::GroupInfo g;
            if (m_store.groupInfo(c.peer_id, g) && !g.name.isEmpty())
                name = g.name;
        }
        else
        {
            Protocol::FriendInfo p;
            if (m_store.userProfile(c.peer_id, p))
                name = p.nickname.isEmpty() ? p.account : p.nickname;
        }
        if (name.isEmpty())
            name = QStringLiteral("用户 #%1").arg(c.peer_id);

        ensureConversation(type, c.peer_id, name);
        updateConversationPreview(conversationKey(type, c.peer_id), c.last_text,
                                  QDateTime::fromMSecsSinceEpoch(c.last_time).toString("HH:mm"));
    }
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::onMessageReceived(const Protocol::MessageData &msg)
{
    switch (msg.type)
    {
    case Protocol::MessageType::Friend_list:
    {
        auto res = Protocol::FriendListResponse::fromJson(msg.data);
        if (!res)
        {
            qDebug() << "单聊消息格式错误:" << msg.data;
            break;
        }
        rebuildFriendList(res->friends);
        break;
    }
    case Protocol::MessageType::Friend_delete_result:
    {
        auto res = Protocol::FriendDeleteResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            if (m_detail_friend_id == res->to_id && m_friend_detail)
            {
                m_friend_detail->setDeleteEnabled(true);
                m_friend_detail->showStatus(res->err, true);
            }
            QToolTip::showText(QCursor::pos(), res->err, this, QRect(), 3000);
            break;
        }

        // 只删好友关系，不删本地会话/消息/资料；历史仍然可以渲染
        m_friends.remove(res->to_id);
        m_known_friend_ids.remove(res->to_id);

        for (int i = ui->listFriends->count() - 1; i >= 0; --i)
        {
            QListWidgetItem *item = ui->listFriends->item(i);
            if (item->data(RoleType).toInt() == static_cast<int>(ContactType::Friend)
                && item->data(RoleId).toLongLong() == res->to_id)
            {
                delete ui->listFriends->takeItem(i);
            }
        }

        if (m_detail_friend_id == res->to_id)
            closeFriendDetail();

        QToolTip::showText(QCursor::pos(), QStringLiteral("已删除好友"), this, QRect(), 3000);
        break;
    }
    case Protocol::MessageType::Single_chat:
    {
        auto push = Protocol::SingleChatPush::fromJson(msg.data);
        if (!push)
        {
        qDebug() << "未知消息类型:" << msg.data;
            break;
        }

        if (push->from_id == m_my_info.uid)
        {
            m_store.markSent(push->request_id, push->msg_id, push->ts);
            m_pending_sends.remove(push->request_id);

            if (TextBubble *b = m_bubble_by_request.value(push->request_id, nullptr))
            {
                b->setStatus(stateText(int(Protocol::MessageState::Sent)));
                m_bubble_by_msg.insert(push->msg_id, b);
                m_bubble_by_request.remove(push->request_id);
            }
            break;
        }

        Protocol::FriendInfo profile;
        const bool cached = m_store.userProfile(push->from_id, profile);

        QString name = cached
                           ? (profile.nickname.isEmpty() ? profile.account : profile.nickname)
                           : QStringLiteral("用户 #%1").arg(push->from_id);
        QString avatar = cached ? profile.avatar : m_avatar_by_user.value(push->from_id);

        updateContactName(ContactType::Friend, push->from_id, name);

        const QDateTime ts = push->ts > 0 ? QDateTime::fromMSecsSinceEpoch(push->ts)
                                          : QDateTime::currentDateTime();

        if (push->msg_id > 0 &&
            m_store.hasServerMessage(static_cast<int>(ContactType::Friend), push->msg_id))
        {
            qDebug() << "重复消息，忽略 msg_id =" << push->msg_id;
            break;
        }

        m_store.saveMessage(static_cast<int>(ContactType::Friend), push->from_id, false,
                            push->text, push->ts > 0 ? push->ts : ts.toMSecsSinceEpoch(),
                            push->msg_id, name, push->kind, 0,
                            push->from_id, avatar);

        const QString key = conversationKey(ContactType::Friend, push->from_id);

        TextBubble *bubble = nullptr;
        if (key == m_current_conv_key)
            bubble = addBubble(name, push->text, false, ts, StateNone,
                               avatar, push->kind, push->from_id);
        if (bubble && push->msg_id > 0)
            m_bubble_by_msg.insert(push->msg_id, bubble);

        if (push->kind == 2)
        {
            const QJsonObject meta = QJsonDocument::fromJson(push->text.toUtf8()).object();
            const QString fname = meta.value(QStringLiteral("name")).toString();
            if (fname.endsWith(QStringLiteral(".jpg")) || fname.endsWith(QStringLiteral(".png")))
            {
                const QString fid = meta.value(QStringLiteral("id")).toString();
                if (bubble && !fid.isEmpty())
                    m_image_bubbles.insert(fid, bubble);
                if (!fid.isEmpty() && !m_download_kinds.contains(fid))
                {
                    m_download_kinds[fid] = QStringLiteral("image");
                    Protocol::FileDownload dl;
                    dl.file_id = fid;
                    m_sc->sendMessage(Protocol::MessageType::File_download, dl.toJson());
                }
            }
        }

        ensureConversation(ContactType::Friend, push->from_id, name);
        updateConversationPreview(key, previewText(push->text, push->kind), ts.toString("HH:mm"));

        if (key == m_current_conv_key)
            setUnread(key, 0);
        else
            setUnread(key, m_unread.value(key) + 1);

        reportMessageState(push->msg_id,
                           key == m_current_conv_key ? Protocol::MessageState::Read
                                                     : Protocol::MessageState::Delivered);
        break;
    }
    case Protocol::MessageType::Message_status:
    {
        auto st = Protocol::MessageStatus::fromJson(msg.data);
        if (!st)
        {
            qDebug() << "群消息格式错误:" << msg.data;
            break;
        }

        m_store.setState(static_cast<int>(ContactType::Friend), st->msg_id, st->state);
        if (TextBubble *b = m_bubble_by_msg.value(st->msg_id, nullptr))
            b->setStatus(stateText(st->state));
        break;
    }
    case Protocol::MessageType::Friend_search_result:
    {
        auto res = Protocol::FriendSearchResult::fromJson(msg.data);
        if (!res)
        {
        ui->labelAddHint->setText(QStringLiteral("没有找到匹配的账号"));
            break;
        }

        ui->listAddResult->clear();
        if (res->users.isEmpty())
        {
            ui->labelAddHint->setText(QStringLiteral("没有找到匹配的账号"));
            break;
        }

        for (const auto &u : res->users)
        {
            QString text = u.nickname.isEmpty()
                               ? u.account
                               : QStringLiteral("%1（%2）").arg(u.nickname, u.account);
            if (u.is_friend)
                text += QStringLiteral("  · 已是好友");
            else if (u.requested)
                text += QStringLiteral("  · 已申请，等待处理");

            auto *item = new QListWidgetItem(text, ui->listAddResult);
            item->setData(RoleId, u.id);
            item->setIcon(Avatar::icon(u.avatar, 28, text));
            if (u.is_friend || u.requested)
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        }
        ui->labelAddHint->setText(QStringLiteral("共 %1 个结果，选中后发送申请").arg(res->users.size()));
        break;
    }
    case Protocol::MessageType::Friend_request_push:
    {
        auto push = Protocol::FriendRequestPush::fromJson(msg.data);
        if (!push)
            break;

        m_pending_requests.insert(push->from_id, *push);
        updateRequestEntry();
        if (ui->stackList->currentIndex() == 3)
            refreshRequestList();

        qDebug() << "收到好友申请，来自" << push->from_id << "，共"
                 << m_pending_requests.size() << "条待处理";
        break;
    }
    case Protocol::MessageType::Friend_request_list_result:
    {
        auto list = Protocol::FriendRequestList::fromJson(msg.data);
        if (!list)
            break;

        m_pending_requests.clear();
        for (const auto &r : list->requests)
            m_pending_requests.insert(r.from_id, r);

        updateRequestEntry();
        refreshRequestList();
        break;
    }
    case Protocol::MessageType::Operation_result:
    {
        auto res = Protocol::OperationResult::fromJson(msg.data);
        if (!res)
            break;

        qDebug() << "操作结果:" << res->ok << res->message;

        // 发送失败回执：把对应“发送中”气泡标成失败，并显示服务端原因
        if (!res->ok && !msg.request_id.isEmpty())
        {
            m_pending_sends.remove(msg.request_id);
            m_store.markFailed(msg.request_id);
            if (TextBubble *bubble = m_bubble_by_request.take(msg.request_id))
            {
                bubble->setStatus(res->message.isEmpty()
                                      ? stateText(-1)
                                      : res->message);
            }
        }

        ui->labelAddHint->setText(res->message);
        // 一律不弹窗：成功类由 Friend_list / Group_list 体现；
        // 失败也只用 3 秒自动消失的气泡提示一下，像“已读/已发送”那样轻量
        if (!res->ok)
            QToolTip::showText(QCursor::pos(), res->message, this, QRect(), 3000);
        break;
    }
    case Protocol::MessageType::Group_create_result:
    {
        auto res = Protocol::GroupCreateResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            QMessageBox::information(this, QStringLiteral("创建群聊失败"), res->err);
            break;
        }

        m_group_names.insert(res->group_id, res->name);
        QMessageBox::information(this, QStringLiteral("创建成功"),
                                 QStringLiteral("群「%1」已创建\n群号：%2\n\n把群号发给好友，他们可以申请加入。")
                                     .arg(res->name).arg(res->group_id));

        m_sc->sendMessage(Protocol::MessageType::Group_list, {});
        openConversation(ContactType::Group, res->group_id, res->name);
        break;
    }
    case Protocol::MessageType::Group_search_result:
    {
        auto res = Protocol::GroupSearchResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->found)
        {
            QMessageBox::information(this, QStringLiteral("加入群聊"),
                                     QStringLiteral("群号 %1 不存在").arg(res->group_id));
            break;
        }
        if (res->joined)
        {
            QMessageBox::information(this, QStringLiteral("加入群聊"),
                                     QStringLiteral("你已经在群「%1」里了").arg(res->name));
            break;
        }
        if (res->requested)
        {
            QMessageBox::information(this, QStringLiteral("加入群聊"),
                                     QStringLiteral("已经申请过了，等待群主处理"));
            break;
        }

        const auto answer = QMessageBox::question(
            this, QStringLiteral("加入群聊"),
            QStringLiteral("找到群「%1」（%2 人）\n\n是否发送加入申请？").arg(res->name).arg(res->member_count),
            QMessageBox::Yes | QMessageBox::No);
        if (answer != QMessageBox::Yes)
            break;

        Protocol::GroupJoinRequest req;
        req.group_id = res->group_id;
        req.message = QStringLiteral("%1 申请加入群聊").arg(m_my_info.nickname);
        m_sc->sendMessage(Protocol::MessageType::Group_join, req.toJson());
        break;
    }
    case Protocol::MessageType::Group_request_push:
    {
        auto push = Protocol::GroupRequestPush::fromJson(msg.data);
        if (!push)
            break;

        m_pending_group_requests.insert(groupRequestKey(push->group_id, push->from_id), *push);
        updateGroupRequestEntry();
        if (ui->stackList->currentIndex() == 4)
            refreshGroupRequestList();

        qDebug() << "收到群申请: group" << push->group_id << "from" << push->from_id;
        break;
    }
    case Protocol::MessageType::Group_request_list_result:
    {
        auto list = Protocol::GroupRequestList::fromJson(msg.data);
        if (!list)
            break;

        m_pending_group_requests.clear();
        for (const auto &r : list->requests)
            m_pending_group_requests.insert(groupRequestKey(r.group_id, r.from_id), r);

        updateGroupRequestEntry();
        refreshGroupRequestList();
        break;
    }
    case Protocol::MessageType::Group_list_result:
    {
        auto res = Protocol::GroupListResponse::fromJson(msg.data);
        if (!res)
            break;
        if (m_store.isOpen())
            m_store.upsertGroups(res->groups);

        rebuildGroupColumn(res->groups);

        // 成员数 / 群名可能变了；详情页开着就顺手刷新一下
        if (m_detail_group_id > 0)
            requestGroupDetail(m_detail_group_id);

        // 登录/重连后预加载所有群的成员资料，供本地消息渲染使用
        for (const Protocol::GroupInfo &g : res->groups)
        {
            const int local_version = m_store.groupProfileVersion(g.group_id);
            const int server_version = g.profile_version;
            if (!m_group_profiles_synced
                || local_version <= 0
                || (server_version > 0 && local_version < server_version))
            {
                requestGroupProfile(g.group_id);
            }
        }
        m_group_profiles_synced = true;
        break;
    }
    case Protocol::MessageType::Group_member_list_result:
    {
        auto res = Protocol::GroupMemberListResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            m_group_profile_requests.remove(res->group_id);
            if (res->group_id == m_detail_group_id)
                m_group_detail->showStatus(res->err, true);
            break;
        }

        // 快照写本地：整群事务覆盖，退群成员保留 active=0 供历史消息使用
        m_group_profile_requests.remove(res->group_id);
        if (!m_store.replaceGroupProfiles(res->group_id, res->profile_version, res->members))
            qWarning() << "保存群成员资料缓存失败 group =" << res->group_id;
        m_group_profile_versions[res->group_id] = res->profile_version;

        // 顺手缓存头像和“我在本群的昵称”：群消息气泡、@ 展示都要用
        for (const auto &m : res->members)
        {
            if (m.user_id == m_my_info.uid)
                m_my_group_nicknames[res->group_id] = m.group_nickname;
            if (!m.avatar.isEmpty())
                m_avatar_by_user[m.user_id] = m.avatar;
        }

        m_group_names[res->group_id] = res->group_name;
        m_group_owners[res->group_id] = res->owner_id;
        m_group_member_counts[res->group_id] = res->members.size();

        if (m_store.isOpen())
            m_store.updateGroupInfo(res->group_id, res->group_name, res->owner_id,
                                    res->members.size(), res->profile_version);

        if (res->group_id == m_detail_group_id)
        {
            m_group_members.clear();
            for (const auto &m : res->members)
                m_group_members.insert(m.user_id, m);

            m_group_detail->setGroupInfo(res->group_name, res->owner_id, res->members.size());
            m_group_detail->setMembers(res->members);
            m_group_detail->setMyNickname(m_my_group_nicknames.value(res->group_id,
                                                                     m_my_info.nickname));
        }

        // 快照到达后刷新当前群已有气泡的昵称/头像
        refreshGroupBubbles(res->group_id);
        break;
    }
    case Protocol::MessageType::Group_leave_result:
    {
        auto res = Protocol::GroupLeaveResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            if (m_group_detail && m_detail_group_id == res->group_id)
                m_group_detail->showStatus(res->err, true);
            QToolTip::showText(QCursor::pos(), res->err, this, QRect(), 3000);
            break;
        }

        // 服务端已经移除成员关系；本地保留历史消息，只移出群列表
        m_group_names.remove(res->group_id);
        m_group_owners.remove(res->group_id);
        m_group_member_counts.remove(res->group_id);
        m_group_profile_versions.remove(res->group_id);
        m_my_group_nicknames.remove(res->group_id);
        m_group_profile_requests.remove(res->group_id);
        m_group_members.clear();

        for (int i = ui->listGroups->count() - 1; i >= 0; --i)
        {
            QListWidgetItem *item = ui->listGroups->item(i);
            if (item->data(RoleType).toInt() == static_cast<int>(ContactType::Group)
                && item->data(RoleId).toLongLong() == res->group_id)
            {
                delete ui->listGroups->takeItem(i);
            }
        }

        if (m_detail_group_id == res->group_id)
            closeGroupDetail();

        QToolTip::showText(QCursor::pos(), QStringLiteral("已退出群聊"), this, QRect(), 3000);
        break;
    }
    case Protocol::MessageType::Group_nickname_result:
    {
        auto res = Protocol::GroupNicknameResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            // 重名 / 非法输入：直接显示在输入框下面，不弹窗
            if (res->group_id == m_detail_group_id)
                m_group_detail->setMyNicknameError(res->err);
            break;
        }

        m_my_group_nicknames[res->group_id] = res->nickname;
        if (res->group_id == m_detail_group_id)
        {
            m_group_detail->setMyNickname(res->nickname);
            m_group_detail->endMyNicknameEdit();
            m_group_detail->showStatus(QStringLiteral("群昵称已保存"));
        }
        break;
    }
    case Protocol::MessageType::Group_rename_result:
    {
        auto res = Protocol::GroupRenameResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            if (res->group_id == m_detail_group_id)
            {
                if (m_group_detail->isEditingGroupName())
                    m_group_detail->setGroupNameError(res->err);
                else
                    m_group_detail->showStatus(res->err, true);
            }
            break;
        }

        m_group_names[res->group_id] = res->name;
        updateContactName(ContactType::Group, res->group_id, res->name);
        updateGroupListText(res->group_id);

        if (res->group_id == m_detail_group_id)
        {
            m_group_detail->setGroupInfo(res->name, m_group_owners.value(res->group_id),
                                         m_group_member_counts.value(res->group_id));
            m_group_detail->endGroupNameEdit();
            m_group_detail->showStatus(QStringLiteral("群名称已修改"));
        }
        break;
    }
    case Protocol::MessageType::Group_invite_result:
    {
        auto res = Protocol::GroupInviteResult::fromJson(msg.data);
        if (!res)
            break;

        if (m_invite_expected > 0)
            --m_invite_expected;

        if (res->ok)
        {
            ++m_invite_ok;
            if (res->added)
                ++m_invite_added;

            // 群主直接拉人时，详情页的成员格要立刻多一个头像
            if (res->group_id == m_detail_group_id)
                requestGroupDetail(res->group_id);
        }
        else if (!res->message.isEmpty())
        {
            m_invite_errors.append(res->message);
        }

        // 一批邀请的回执都到齐了，用详情页顶部的提示条汇总，不弹窗
        if (m_invite_expected == 0)
        {
            QString summary;
            bool error = false;

            if (m_invite_ok == 0 && !m_invite_errors.isEmpty())
            {
                summary = m_invite_errors.first();
                error = true;
            }
            else if (m_invite_errors.isEmpty())
            {
                summary = m_invite_added > 0
                              ? QStringLiteral("已将 %1 位好友加入群聊").arg(m_invite_added)
                              : QStringLiteral("邀请已发送，等待群主同意");
            }
            else
            {
                summary = QStringLiteral("成功 %1 位，失败：%2")
                              .arg(m_invite_ok)
                              .arg(m_invite_errors.first());
                error = true;
            }

            if (m_detail_group_id > 0)
                m_group_detail->showStatus(summary, error);

            m_invite_ok = 0;
            m_invite_added = 0;
            m_invite_errors.clear();
        }
        break;
    }

    case Protocol::MessageType::File_upload_begin_result:
    {
        auto res = Protocol::FileUploadBeginResult::fromJson(msg.data);
        if (!res)
            break;

        if (!res->ok)
        {
            QMessageBox::warning(this, QStringLiteral("发送文件"), res->err);
            break;
        }

        m_upload_id = res->file_id;
        m_upload_seq = 0;

        constexpr int kChunk = 400 * 1024;
        for (int offset = 0; offset < m_upload_bytes.size(); offset += kChunk)
        {
            Protocol::FileUploadChunk chunk;
            chunk.file_id = m_upload_id;
            chunk.seq = m_upload_seq++;
            chunk.data = QString::fromLatin1(m_upload_bytes.mid(offset, kChunk).toBase64());
            chunk.last = (offset + kChunk >= m_upload_bytes.size());
            m_sc->sendMessage(Protocol::MessageType::File_upload_chunk, chunk.toJson());
        }
        break;
    }
    case Protocol::MessageType::File_upload_result:
    {
        auto res = Protocol::FileUploadResult::fromJson(msg.data);
        if (!res || !res->ok)
        {
            QMessageBox::warning(this, QStringLiteral("发送文件"),
                                 res ? res->err : QStringLiteral("上传失败"));
            break;
        }

        QJsonObject meta;
        meta[QStringLiteral("id")] = m_upload_id;
        meta[QStringLiteral("name")] = m_upload_name;
        meta[QStringLiteral("size")] = static_cast<double>(m_upload_bytes.size());

        const int kind = (m_upload_name.endsWith(QStringLiteral(".jpg"))
                          || m_upload_name.endsWith(QStringLiteral(".png"))) ? 2 : 2;
        Q_UNUSED(kind);

        sendMessageBody(QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact)), 2);
        m_upload_bytes.clear();
        break;
    }
    case Protocol::MessageType::File_download_chunk:
    {
        auto chunk = Protocol::FileDownloadChunk::fromJson(msg.data);
        if (!chunk)
            break;

        m_download_buffers[chunk->file_id].append(QByteArray::fromBase64(chunk->data.toLatin1()));
        if (!chunk->last)
            break;

        const QByteArray all = m_download_buffers.take(chunk->file_id);

        if (m_download_kinds.value(chunk->file_id) == QStringLiteral("image"))
        {
            if (TextBubble *b = m_image_bubbles.value(chunk->file_id, nullptr))
                b->setImageBytes(all);
            break;
        }

        const QString suggested = m_download_names.value(chunk->file_id, QStringLiteral("download.bin"));

        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("保存文件"), suggested);
        if (path.isEmpty())
            break;

        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
        {
            QMessageBox::warning(this, QStringLiteral("保存失败"), QStringLiteral("写不了这个路径"));
            break;
        }
        f.write(all);
        f.close();
        break;
    }

    case Protocol::MessageType::Group_chat:
    {
        auto push = Protocol::GroupChatPush::fromJson(msg.data);
        if (!push)
            break;

        const qint64 gid = push->group_id;
        const QString key = conversationKey(ContactType::Group, gid);
        const QString group_name = m_group_names.value(gid, QStringLiteral("群 %1").arg(gid));
        const bool is_self = (push->from_id == m_my_info.uid);
        const QDateTime ts = push->ts > 0 ? QDateTime::fromMSecsSinceEpoch(push->ts)
                                          : QDateTime::currentDateTime();
        // 群消息只带 from_id：昵称/头像优先从本地群成员缓存取
        Protocol::GroupMemberInfo profile;
        const bool has_profile = m_store.groupMemberProfile(gid, push->from_id, profile);

        QString who;
        QString avatar;
        if (is_self)
        {
            if (has_profile && !profile.group_nickname.isEmpty())
                m_my_group_nicknames[gid] = profile.group_nickname;
            who = m_my_group_nicknames.value(gid);
            if (who.isEmpty())
                who = m_my_info.nickname;
            avatar = m_my_info.avatar;
        }
        else if (has_profile)
        {
            who = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
            if (who.isEmpty())
                who = profile.account;
            if (who.isEmpty())
                who = QStringLiteral("用户 #%1").arg(push->from_id);
            avatar = profile.avatar;
        }
        else
        {
            // 缓存缺失：先默认头像渲染，异步拉群成员快照；快照回来再刷新气泡
            who = QStringLiteral("用户 #%1").arg(push->from_id);
            requestGroupProfile(gid);
        }

        // 自己发的群消息：按 request_id 认领本地“发送中”气泡，不重复入库/加气泡
        if (is_self && !push->request_id.isEmpty())
        {
            m_store.markSent(push->request_id, push->msg_id, push->ts);
            m_pending_sends.remove(push->request_id);

            if (TextBubble *b = m_bubble_by_request.take(push->request_id))
                b->setStatus(stateText(static_cast<int>(Protocol::MessageState::Sent)));

            ensureConversation(ContactType::Group, gid, group_name);
            updateConversationPreview(key, previewText(push->text, push->kind), ts.toString("HH:mm"));
            if (key == m_current_conv_key)
                setUnread(key, 0);
            break;
        }

        if (push->msg_id > 0 &&
            m_store.hasServerMessage(static_cast<int>(ContactType::Group), push->msg_id))
            break;

        const int state = is_self ? static_cast<int>(Protocol::MessageState::Sent) : 0;
        m_store.saveMessage(static_cast<int>(ContactType::Group), gid, is_self,
                            push->text, push->ts, push->msg_id, who, push->kind,
                            state, push->from_id, avatar);

        TextBubble *bubble = nullptr;
        if (key == m_current_conv_key)
            bubble = addBubble(who, push->text, is_self, ts,
                               is_self ? static_cast<int>(Protocol::MessageState::Sent)
                                       : StateNone,
                               avatar, push->kind, push->from_id);
        // 群消息不放进 m_bubble_by_msg：单聊 msg_id 和群聊 msg_id 是两张表，
        // 撞号后单聊的“已送达/已读”会串到群气泡上。
        Q_UNUSED(bubble);

        ensureConversation(ContactType::Group, gid, group_name);
        updateConversationPreview(key, previewText(push->text, push->kind), ts.toString("HH:mm"));

        if (key == m_current_conv_key)
            setUnread(key, 0);
        else if (!is_self)
            setUnread(key, m_unread.value(key) + 1);
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------- 消息气泡
TextBubble *MainWindow::addBubble(const QString &from, const QString &text,
                                  bool is_self, const QDateTime &time, int state,
                                  const QString &avatar, int kind, qint64 sender_id)
{
    const int maxw = qMax(120, ui->scrollMsgs->viewport()->width() * 2 / 3);

    auto *bubble = new TextBubble;
    bubble->setMessage(from, text, time, is_self, maxw, kind);
    bubble->setAvatar(avatar, from);
    bubble->setSenderId(sender_id);
    connect(bubble, &TextBubble::fileClicked, this,
            [this](const QString &id, const QString &name) { startDownload(id, name); });
    if (state != StateNone)
        bubble->setStatus(stateText(state));

    // 插在尾部弹簧之前；滚到底交给 rangeChanged 处理
    ui->verticalLayout_4->insertWidget(ui->verticalLayout_4->count() - 1, bubble);
    return bubble;
}

void MainWindow::reportMessageState(qint64 msg_id, Protocol::MessageState state)
{
    if (msg_id <= 0)
        return;

    Protocol::MessageStatus st;
    st.msg_id = msg_id;
    st.state = static_cast<int>(state);
    m_sc->sendMessage(Protocol::MessageType::Message_status, st.toJson());
}

void MainWindow::trackPendingSend(const PendingSend &pending, TextBubble *bubble)
{
    if (pending.request_id.isEmpty())
        return;

    if (bubble)
        m_bubble_by_request.insert(pending.request_id, bubble);

    m_pending_sends.insert(pending.request_id, pending);
    scheduleSendRetry(pending.request_id);
}

void MainWindow::scheduleSendRetry(const QString &request_id)
{
    if (request_id.isEmpty())
        return;

    QTimer::singleShot(SendTimeoutMs, this, [this, request_id]()
    {
        auto it = m_pending_sends.find(request_id);
        if (it == m_pending_sends.end())
            return;

        if (it->attempts >= SendMaxAttempts)
        {
            qDebug() << "发送重试次数用尽，标记失败 request_id =" << request_id;
            m_pending_sends.erase(it);
            m_store.markFailed(request_id);

            if (TextBubble *b = m_bubble_by_request.take(request_id))
                b->setStatus(stateText(-1));
            return;
        }

        ++it->attempts;
        qDebug() << "发送超时，重试 request_id =" << request_id
                 << "attempt =" << it->attempts;

        // 同一个 request_id 重发：服务端按发送者 + request_id 做幂等
        m_sc->sendMessage(it->type, it->data, it->request_id);
        scheduleSendRetry(request_id);
    });
}

void MainWindow::requestGroupProfile(qint64 group_id)
{
    if (group_id <= 0 || m_group_profile_requests.contains(group_id))
        return;

    Protocol::GroupMemberListRequest req;
    req.group_id = group_id;
    if (m_sc->sendMessage(Protocol::MessageType::Group_member_list, req.toJson()).isEmpty())
        return;

    m_group_profile_requests.insert(group_id);

    // 超时不阻塞渲染：气泡已经用默认头像显示，这里只结束请求状态
    QTimer::singleShot(ProfileTimeoutMs, this, [this, group_id]()
    {
        if (m_group_profile_requests.remove(group_id))
            qDebug() << "群成员资料请求超时，先使用默认头像 group =" << group_id;
    });
}

void MainWindow::refreshGroupBubbles(qint64 group_id)
{
    if (m_current_peer_type != ContactType::Group || m_current_peer_id != group_id)
        return;

    for (int i = 0; i < ui->verticalLayout_4->count(); ++i)
    {
        QLayoutItem *item = ui->verticalLayout_4->itemAt(i);
        auto *bubble = item ? qobject_cast<TextBubble *>(item->widget()) : nullptr;
        if (!bubble || bubble->senderId() <= 0)
            continue;

        const qint64 user_id = bubble->senderId();
        Protocol::GroupMemberInfo profile;
        QString name;
        QString avatar;

        if (user_id == m_my_info.uid)
        {
            name = m_my_group_nicknames.value(group_id);
            if (name.isEmpty())
                name = m_my_info.nickname;
            avatar = m_my_info.avatar;
        }
        else if (m_store.groupMemberProfile(group_id, user_id, profile))
        {
            name = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
            if (name.isEmpty())
                name = profile.account;
            avatar = profile.avatar;
        }
        else
        {
            continue;
        }

        bubble->setSenderProfile(name, avatar);
    }
}

void MainWindow::refreshFriendBubbles(qint64 uid)
{
    if (m_current_peer_type != ContactType::Friend || m_current_peer_id != uid)
        return;

    Protocol::FriendInfo profile;
    if (!m_store.userProfile(uid, profile))
        return;

    const QString name = profile.nickname.isEmpty() ? profile.account : profile.nickname;
    for (int i = 0; i < ui->verticalLayout_4->count(); ++i)
    {
        QLayoutItem *item = ui->verticalLayout_4->itemAt(i);
        auto *bubble = item ? qobject_cast<TextBubble *>(item->widget()) : nullptr;
        if (bubble && bubble->senderId() == uid)
            bubble->setSenderProfile(name, profile.avatar);
    }
}

void MainWindow::clearBubble()
{
    m_bubble_by_request.clear();
    m_bubble_by_msg.clear();

    while (ui->verticalLayout_4->count() > 1)
    {
        QLayoutItem *item = ui->verticalLayout_4->takeAt(0);
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
}


void MainWindow::rebuildFriendList(const QList<Protocol::FriendInfo> &friends)
{
    if (m_store.isOpen())
    {
        m_store.upsertUserProfiles(friends);
        if (m_current_peer_type == ContactType::Friend && m_current_peer_id > 0)
            refreshFriendBubbles(m_current_peer_id);
    }

    ui->listFriends->clear();
    ensureRequestEntry();

    // 邀请好友进群时要从这里选人
    m_friends.clear();
    for (const auto &f : friends)
        m_friends.insert(f.id, f);

    QSet<qint64> current;
    for (const auto &f : friends)
    {
        // if (f.id == m_my_info.uid) continue;

        current.insert(f.id);
        m_avatar_by_user.insert(f.id, f.avatar);
        addContact(ContactType::Friend, f.id,
                   f.nickname.isEmpty() ? f.account : f.nickname,
                   f.account, f.avatar);
    }

    if (m_friend_list_loaded)
    {
        for (qint64 id : current)
        {
            if (m_known_friend_ids.contains(id))
                continue;

            const QString name = contactDisplayName(ContactType::Friend, id);
            ensureConversation(ContactType::Friend, id, name);
            updateConversationPreview(conversationKey(ContactType::Friend, id),
                                      QString(), QString());
        qDebug() << "收到好友申请:" << id << name;
        }
    }
    m_known_friend_ids = current;
    m_friend_list_loaded = true;

    // 好友列表到了：把已有会话的头像补上（启动时从本地库重建的会话那时还没有头像）
    for (const auto &f : friends)
    {
        QListWidgetItem *chat = m_conversations.value(conversationKey(ContactType::Friend, f.id), nullptr);
        if (!chat || ui->listChats->row(chat) < 0)
            continue;

        if (auto *w = qobject_cast<ChatItem *>(ui->listChats->itemWidget(chat)))
            w->setAvatar(f.avatar, f.nickname.isEmpty() ? f.account : f.nickname);
    }

    if (ui->listFriends->count() <= 1)
    {
        auto *empty = new QListWidgetItem(QStringLiteral("还没有好友"), ui->listFriends);
        empty->setFlags(Qt::NoItemFlags);
        empty->setForeground(QColor(0x99, 0x99, 0x99));
        empty->setSizeHint(QSize(0, 48));
    }
    else
    {
        for (int i = 1; i < ui->listFriends->count(); ++i)
        {
            QListWidgetItem *it = ui->listFriends->item(i);
            const qint64 fid = it->data(RoleId).toLongLong();
            if (m_conversations.contains(conversationKey(ContactType::Friend, fid)))
                updateContactName(ContactType::Friend, fid, it->text());
        }
    }
}

QListWidgetItem *MainWindow::addContact(ContactType type, qint64 id,
                                        const QString &display_name, const QString &subtitle,
                                        const QString &avatar)
{
    auto *item = new QListWidgetItem(ui->listFriends);

    item->setData(RoleId, id);                      // qlonglong
    item->setData(RoleType, static_cast<int>(type));

    item->setText(display_name);
    item->setSizeHint(QSize(0, 52));

    item->setIcon(Avatar::icon(avatar, 32, display_name));

    QString tip = display_name;
    if (!subtitle.isEmpty() && subtitle != display_name)
        tip += QStringLiteral("\n") + subtitle;
    item->setToolTip(tip);

    if (type == ContactType::Group)
    {
        QFont f = item->font();
        f.setBold(true);
        item->setFont(f);
        item->setForeground(QColor(0x33, 0x66, 0xaa));
    }

    return item;
}

QString MainWindow::contactDisplayName(ContactType type, qint64 id) const
{
    for (int i = 0; i < ui->listFriends->count(); ++i)
    {
        QListWidgetItem *it = ui->listFriends->item(i);
        if (static_cast<ContactType>(it->data(RoleType).toInt()) == type
            && it->data(RoleId).toLongLong() == id)
        {
            return it->text();
        }
    }
    return QString::number(id);
}

void MainWindow::updateContactName(ContactType type, qint64 id, const QString &name)
{
    if (name.isEmpty())
        return;

    m_store.upsertConversation(static_cast<int>(type), id, name);

    for (int i = 0; i < ui->listFriends->count(); ++i)
    {
        QListWidgetItem *it = ui->listFriends->item(i);
        if (static_cast<ContactType>(it->data(RoleType).toInt()) != type)
            continue;
        if (it->data(RoleId).toLongLong() != id)
            continue;

        if (it->text() != name)
        {
            it->setText(name);
    qDebug() << "联系人改名:" << id << "->" << name;
        }
        break;
    }

    const QString key = conversationKey(type, id);
    if (QListWidgetItem *conv = m_conversations.value(key, nullptr))
    {
        if (ui->listChats->row(conv) >= 0 && conv->data(RoleName).toString() != name)
        {
            conv->setData(RoleName, name);
            if (auto *w = qobject_cast<ChatItem *>(ui->listChats->itemWidget(conv)))
                w->setName(name);
        }
    }

    if (key == m_current_conv_key)
        ui->labelChatTitle->setText(name);
}

// ---------------------------------------------------------------- 会话列表

QString MainWindow::conversationKey(ContactType type, qint64 id)
{
    const QChar prefix = (type == ContactType::Group) ? QLatin1Char('G') : QLatin1Char('F');
    return QString(prefix) + QLatin1Char(':') + QString::number(id);
}

QListWidgetItem *MainWindow::ensureConversation(ContactType type, qint64 id, const QString &title)
{
    const QString key = conversationKey(type, id);

    if (QListWidgetItem *existing = m_conversations.value(key, nullptr))
    {
        if (ui->listChats->row(existing) >= 0)   // 还在列表里就复用
            return existing;
        m_conversations.remove(key);
    }

    QString display_title = title;
    QString avatar_name = m_avatar_by_user.value(id);

    if (type == ContactType::Friend)
    {
        Protocol::FriendInfo p;
        if (m_store.userProfile(id, p))
        {
            display_title = p.nickname.isEmpty() ? p.account : p.nickname;
            avatar_name = p.avatar;
        }
    }
    else
    {
        Protocol::GroupInfo g;
        if (m_store.groupInfo(id, g) && !g.name.isEmpty())
            display_title = g.name;
    }

    auto *item = new QListWidgetItem;
    item->setData(RoleId, id);
    item->setData(RoleType, static_cast<int>(type));
    item->setData(RoleName, display_title);
    item->setSizeHint(QSize(0, 64));
    item->setToolTip(display_title);

    auto *widget = new ChatItem;
    widget->updateInfo(display_title, QStringLiteral("暂无消息"), QString());
    widget->setAvatar(avatar_name, display_title);
    widget->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    ui->listChats->insertItem(0, item);
    ui->listChats->setItemWidget(item, widget);

    m_conversations.insert(key, item);
    return item;
}

void MainWindow::updateConversationPreview(const QString &key, const QString &text, const QString &time)
{
    QListWidgetItem *item = m_conversations.value(key, nullptr);
    if (!item || ui->listChats->row(item) < 0)
        return;

    if (auto *widget = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
        widget->updateInfo(item->data(RoleName).toString(), text, time);

    item->setToolTip(item->data(RoleName).toString() + QStringLiteral("\n") + text);
}

void MainWindow::setUnread(const QString &key, int count)
{
    if (count <= 0)
        m_unread.remove(key);
    else
        m_unread[key] = count;

    QListWidgetItem *item = m_conversations.value(key, nullptr);
    if (!item || ui->listChats->row(item) < 0)
        return;

    if (auto *widget = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
        widget->setUnread(count);
}

// ---------------------------------------------------------------- 打开会话

void MainWindow::openConversation(ContactType type, qint64 id, const QString &title)
{
    m_current_peer_id = id;
    m_current_conv_key = conversationKey(type, id);
    m_current_peer_type = type;
    m_current_session_type = (type == ContactType::Group)
                                 ? Protocol::MessageType::Group_chat
                                 : Protocol::MessageType::Single_chat;

    // 从详情页切回来（或换会话）：收起详情，“...”只给群聊看
    m_detail_group_id = 0;
    if (m_btn_chat_more)
    {
        m_btn_chat_more->setVisible(type == ContactType::Group || type == ContactType::Friend);
        m_btn_chat_more->setToolTip(type == ContactType::Group ? QStringLiteral("群聊详情")
                                                               : QStringLiteral("好友详情"));
    }

    clearBubble();  // 清空消息气泡
    m_stick_to_bottom = true;

    // 群聊：本地缓存版本落后或没有缓存时拉一次成员快照
    if (type == ContactType::Group)
    {
        Protocol::GroupMemberInfo self_profile;
        if (m_store.groupMemberProfile(id, m_my_info.uid, self_profile)
            && !self_profile.group_nickname.isEmpty())
        {
            m_my_group_nicknames[id] = self_profile.group_nickname;
        }

        const int local_version = m_store.groupProfileVersion(id);
        const int server_version = m_group_profile_versions.value(id, 0);
        if (local_version <= 0 || (server_version > 0 && local_version < server_version))
            requestGroupProfile(id);
    }

    if (m_store.isOpen())
    {
        const bool is_group = (type == ContactType::Group);
        const QList<LocalMessage> history = m_store.messages(static_cast<int>(type), id);
        for (const LocalMessage &m : history)
        {
            QString who = m.is_self ? m_my_info.nickname : m.sender_name;
            QString avatar = m.is_self ? m_my_info.avatar : m.sender_avatar;

            Protocol::GroupMemberInfo profile;
            Protocol::FriendInfo friend_profile;
            if (is_group)
            {
                if (m.is_self)
                {
                    who = m_my_group_nicknames.value(id);
                    if (who.isEmpty())
                        who = m_my_info.nickname;
                }
                else if (m.sender_id > 0
                         && m_store.groupMemberProfile(id, m.sender_id, profile))
                {
                    who = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
                    if (who.isEmpty())
                        who = profile.account;
                    avatar = profile.avatar;
                }
            }
            else if (!m.is_self && m.sender_id > 0
                     && m_store.userProfile(m.sender_id, friend_profile))
            {
                who = friend_profile.nickname.isEmpty() ? friend_profile.account
                                                         : friend_profile.nickname;
                avatar = friend_profile.avatar;
            }

            if (who.isEmpty())
                who = title;

            // 群聊自己发的消息只允许“发送中/已发送/发送失败”，
            // 服务端确认过（server_id > 0）就显示已发送，不显示单聊的已送达/已读。
            int display_state = m.state;
            if (m.is_self && is_group)
                display_state = (m.state < 0) ? -1 : (m.server_id > 0 ? 1 : 0);

            if (avatar.isEmpty())
                avatar = m_avatar_by_user.value(m.sender_id > 0 ? m.sender_id : id);

            TextBubble *bubble = addBubble(who, m.body,
                                           m.is_self, QDateTime::fromMSecsSinceEpoch(m.ts),
                                           m.is_self ? display_state : StateNone,
                                           avatar, m.kind,
                                           m.sender_id > 0 ? m.sender_id
                                                           : (m.is_self ? m_my_info.uid : 0));
            if (bubble && m.server_id > 0 && !is_group)
                m_bubble_by_msg.insert(m.server_id, bubble);

            // 重试期间重新打开会话：把“发送中”气泡重新挂回 request_id，
            // 这样随后到达的回执/失败状态还能更新它
            if (bubble && m.is_self && m.state == 0 && !m.request_id.isEmpty())
                m_bubble_by_request.insert(m.request_id, bubble);


            if (bubble && m.kind == 2)
            {
                const QJsonObject meta = QJsonDocument::fromJson(m.body.toUtf8()).object();
                const QString fname = meta.value(QStringLiteral("name")).toString();
                const QString fid = meta.value(QStringLiteral("id")).toString();
                if (!fid.isEmpty()
                    && (fname.endsWith(QStringLiteral(".jpg")) || fname.endsWith(QStringLiteral(".png"))))
                {
                    m_image_bubbles.insert(fid, bubble);
                    if (!m_download_kinds.contains(fid))
                    {
                        m_download_kinds[fid] = QStringLiteral("image");
                        Protocol::FileDownload dl;
                        dl.file_id = fid;
                        m_sc->sendMessage(Protocol::MessageType::File_download, dl.toJson());
                    }
                }
            }
            if (!m.is_self && !is_group && m.server_id > 0
                && m.state < int(Protocol::MessageState::Read))
                reportMessageState(m.server_id, Protocol::MessageState::Read);
        }
    }

    QListWidgetItem *item = ensureConversation(type, id, title);   // 有就复用，没有才新建
    ui->listChats->setCurrentItem(item);
    ui->listChats->scrollToItem(item);
    setUnread(m_current_conv_key, 0);

    ui->labelChatTitle->setText(title);
    ui->stackChat->setCurrentIndex(1);
    ui->stackList->setMaximumWidth(ChatListWidth);   // 回到聊天页，列恢复窄宽度
    ui->editSearch->setMaximumWidth(ChatListWidth);
    ui->stackList->setCurrentIndex(0);
    ui->editInput->clear();
    ui->editInput->setFocus();
}

void MainWindow::on_listChats_itemClicked(QListWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsEnabled))
        return;

    const auto type = static_cast<ContactType>(item->data(RoleType).toInt());
    const qint64 id = item->data(RoleId).toLongLong();
    openConversation(type, id, item->data(RoleName).toString());
}

void MainWindow::on_listFriends_itemClicked(QListWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsEnabled))
        return;

    if (item->data(RoleId).toLongLong() == RequestEntryId)
    {
        ui->stackList->setCurrentIndex(3);      // page_requests
        refreshRequestList();
        m_sc->sendMessage(Protocol::MessageType::Friend_request_list, {});
        return;
    }

    const auto type = static_cast<ContactType>(item->data(RoleType).toInt());
    const qint64 id = item->data(RoleId).toLongLong();
    openConversation(type, id, item->text());
}


void MainWindow::ensureRequestEntry()
{
    for (int i = 0; i < ui->listFriends->count(); ++i)
    {
        if (ui->listFriends->item(i)->data(RoleId).toLongLong() == RequestEntryId)
            return;
    }

    auto *entry = new QListWidgetItem(ui->listFriends);
    entry->setData(RoleId, RequestEntryId);
    entry->setData(RoleType, static_cast<int>(ContactType::Friend));
    entry->setSizeHint(QSize(0, 48));
    entry->setForeground(QColor(0x33, 0x66, 0xaa));
    ui->listFriends->insertItem(0, ui->listFriends->takeItem(ui->listFriends->count() - 1));

    updateRequestEntry();
}

void MainWindow::updateRequestEntry()
{
    for (int i = 0; i < ui->listFriends->count(); ++i)
    {
        QListWidgetItem *it = ui->listFriends->item(i);
        if (it->data(RoleId).toLongLong() != RequestEntryId)
            continue;

        const int n = m_pending_requests.size();
        it->setText(n > 0 ? QStringLiteral("好友申请（%1）").arg(n) : QStringLiteral("好友申请"));
        it->setToolTip(n > 0 ? QStringLiteral("有 %1 条待处理的好友申请").arg(n)
                             : QStringLiteral("暂无新的好友申请"));
        return;
    }
}

void MainWindow::refreshRequestList()
{
    ui->listRequests->clear();

    QList<qint64> ids = m_pending_requests.keys();
    std::sort(ids.begin(), ids.end());

    for (qint64 id : ids)
    {
        const Protocol::FriendRequestPush &r = m_pending_requests[id];
        const QString who = r.from_nickname.isEmpty() ? r.from_account : r.from_nickname;

        QString text = QStringLiteral("%1（%2）").arg(who, r.from_account);
        if (!r.message.isEmpty())
            text += QStringLiteral("\n%1").arg(r.message);

        auto *item = new QListWidgetItem(text, ui->listRequests);
        item->setData(RoleId, id);
        item->setSizeHint(QSize(0, 44));
    }

    ui->labelRequestsHint->setText(m_pending_requests.isEmpty()
        ? QStringLiteral("暂无待处理的好友申请")
        : QStringLiteral("共 %1 条待处理，选中后同意或拒绝").arg(m_pending_requests.size()));
    }

void MainWindow::removePendingRequest(qint64 from_id)
{
    m_pending_requests.remove(from_id);
    updateRequestEntry();
    refreshRequestList();
}

void MainWindow::on_btnRequestsBack_clicked()
{
    ui->stackList->setCurrentIndex(1);
}

void MainWindow::on_btnAcceptRequest_clicked()
{
    QListWidgetItem *item = ui->listRequests->currentItem();
    if (!item)
    {
        ui->labelRequestsHint->setText(QStringLiteral("先在列表里选中一条申请"));
        return;
    }

    Protocol::FriendRequestReply reply;
    reply.from_id = item->data(RoleId).toLongLong();
    reply.accept = true;
    m_sc->sendMessage(Protocol::MessageType::Friend_request_reply, reply.toJson());

    removePendingRequest(reply.from_id);
}

void MainWindow::on_btnRejectRequest_clicked()
{
    QListWidgetItem *item = ui->listRequests->currentItem();
    if (!item)
    {
        ui->labelRequestsHint->setText(QStringLiteral("先在列表里选中一条申请"));
        return;
    }

    Protocol::FriendRequestReply reply;
    reply.from_id = item->data(RoleId).toLongLong();
    reply.accept = false;
    m_sc->sendMessage(Protocol::MessageType::Friend_request_reply, reply.toJson());

    removePendingRequest(reply.from_id);
}


void MainWindow::on_btnChat_clicked()
{
    ui->stackList->setMaximumWidth(ChatListWidth);
    ui->editSearch->setMaximumWidth(ChatListWidth);
    ui->stackList->setCurrentIndex(0);
}

void MainWindow::on_btnContacts_clicked()
{
    ui->stackList->setMaximumWidth(ContactsWidth);
    ui->editSearch->setMaximumWidth(ContactsWidth);
    ui->stackList->setCurrentIndex(1);
}

// ---------------------------------------------------------------- 添加好友

void MainWindow::on_btnAddFriend_clicked()
{
    ui->stackList->setCurrentIndex(2);          // page_add
    ui->labelAddHint->setText(QStringLiteral("按账号或昵称搜索，选中后发送申请"));
    ui->editAddSearch->setFocus();
    ui->editAddSearch->selectAll();
}

void MainWindow::on_btnAddBack_clicked()
{
    ui->stackList->setCurrentIndex(1);
}

void MainWindow::on_btnAddSearch_clicked()
{
    const QString keyword = ui->editAddSearch->text().trimmed();
    if (keyword.isEmpty())
    {
        ui->labelAddHint->setText(QStringLiteral("请先输入账号或昵称"));
        return;
    }

    ui->listAddResult->clear();
    ui->labelAddHint->setText(QStringLiteral("搜索中…"));

    Protocol::FriendSearchRequest req;
    req.keyword = keyword;
    m_sc->sendMessage(Protocol::MessageType::Friend_search, req.toJson());
}

void MainWindow::on_btnAddRequest_clicked()
{
    QListWidgetItem *item = ui->listAddResult->currentItem();
    if (!item || !(item->flags() & Qt::ItemIsEnabled))
    {
        ui->labelAddHint->setText(QStringLiteral("按账号或昵称搜索，选中后发送申请"));
        return;
    }

    Protocol::FriendRequestMsg req;
    req.to_id = item->data(RoleId).toLongLong();
        req.message = QStringLiteral("%1 想加你为好友").arg(m_my_info.nickname);
    m_sc->sendMessage(Protocol::MessageType::Friend_request, req.toJson());

    ui->labelAddHint->setText(QStringLiteral("请先输入账号或昵称"));
}

void MainWindow::on_btnSend_clicked()
{
    const QString text = ui->editInput->toPlainText().trimmed();
    if (text.isEmpty())
        return;

    sendMessageBody(text, 0);
    ui->editInput->clear();
}

void MainWindow::sendMessageBody(const QString &body, int kind)
{
    if (m_current_peer_id <= 0)
        return;

    // 群消息判定：除了当前会话类型，再看一眼这个 id 是不是已知群。
    // 会话类型万一没同步（比如从历史恢复、或建群后切了页面），也不会把群消息当私聊发出去
    const bool is_group = (m_current_session_type == Protocol::MessageType::Group_chat)
                          || m_group_names.contains(m_current_peer_id);

    if (is_group)
    {
        qDebug() << "[send] group msg -> group" << m_current_peer_id
                 << " session_type=" << int(m_current_session_type);

        m_stick_to_bottom = true;
        const QDateTime now = QDateTime::currentDateTime();
        const qint64 gid = m_current_peer_id;
        const qint64 ts = now.toMSecsSinceEpoch();

        Protocol::GroupChatRequest req;
        req.group_id = gid;
        req.text = body;
        req.kind = kind;

        PendingSend pending;
        pending.request_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        pending.type = Protocol::MessageType::Group_chat;
        pending.data = req.toJson();
        pending.peer_type = static_cast<int>(ContactType::Group);
        pending.peer_id = gid;
        pending.body = body;
        pending.ts = ts;
        pending.kind = kind;
        pending.attempts = 1;

        // 即使当前没连上，也先建立本地“发送中”；后续按次数重试
        m_sc->sendMessage(pending.type, pending.data, pending.request_id);

        const int peer_type = static_cast<int>(ContactType::Group);
        m_store.saveOutgoing(peer_type, gid, body, ts, pending.request_id, 0, kind);

        const QString self_name = m_my_group_nicknames.value(gid).isEmpty()
                                      ? m_my_info.nickname
                                      : m_my_group_nicknames.value(gid);
        TextBubble *bubble = addBubble(self_name, body, true, now, 0, m_my_info.avatar, kind,
                                       m_my_info.uid);
        trackPendingSend(pending, bubble);
        updateConversationPreview(m_current_conv_key, previewText(body, kind), now.toString("HH:mm"));
        return;
    }

    // 生成消息气泡：自己发的一定跟到底，即使用户之前翻到了上面
    m_stick_to_bottom = true;
    const QDateTime now = QDateTime::currentDateTime();
    const int peer_type = static_cast<int>(m_current_peer_type);

    if (m_current_peer_id == m_my_info.uid)
    {
        const qint64 ts = now.toMSecsSinceEpoch();
        const int read_state = static_cast<int>(Protocol::MessageState::Read);

        m_store.saveOutgoing(peer_type, m_current_peer_id, body, ts, QString(), read_state, kind);
        addBubble(m_my_info.nickname, body, true, now, read_state, m_my_info.avatar, kind);

        // 接收方（左侧）：同一条消息作为"收到"的那一条
        m_store.saveMessage(peer_type, m_current_peer_id, false, body, ts, 0, QString(), kind);
        addBubble(m_my_info.nickname, body, false, now, StateNone, m_my_info.avatar, kind);

        updateConversationPreview(m_current_conv_key, previewText(body, kind), now.toString("HH:mm"));
        return;
    }

    Protocol::SingleChatRequest req;
    req.to_id = m_current_peer_id;
    req.text = body;
    req.kind = kind;

    PendingSend pending;
    pending.request_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    pending.type = Protocol::MessageType::Single_chat;
    pending.data = req.toJson();
    pending.peer_type = peer_type;
    pending.peer_id = m_current_peer_id;
    pending.body = body;
    pending.ts = now.toMSecsSinceEpoch();
    pending.kind = kind;
    pending.attempts = 1;

    // 没连上服务端也先保留“发送中”，由重试逻辑决定最终失败
    m_sc->sendMessage(pending.type, pending.data, pending.request_id);

    m_store.saveOutgoing(peer_type, m_current_peer_id, body, pending.ts, pending.request_id, 0, kind);

    TextBubble *bubble = addBubble(m_my_info.nickname, body, true, now, 0, m_my_info.avatar, kind);
    trackPendingSend(pending, bubble);

    updateConversationPreview(m_current_conv_key, previewText(body, kind), now.toString("HH:mm"));
}

QString MainWindow::previewText(const QString &body, int kind) const
{
    if (kind == 1)
        return QStringLiteral("[图片]");

    return body;
}

void MainWindow::on_btnImage_clicked()
{
    if (m_current_peer_id <= 0)
    {
        return;
    }

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择图片"), QString(),
        QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp *.gif)"));
    if (path.isEmpty())
        return;

    QImage img(path);
    if (img.isNull())
    {
        QMessageBox::warning(this, QStringLiteral("发送图片"), QStringLiteral("这个文件读不出来"));
        return;
    }

    sendImage(img);
}

void MainWindow::sendImage(QImage img)
{
    if (img.isNull() || m_current_peer_id <= 0)
        return;

    if (img.width() > 1280 || img.height() > 1280)
        img = img.scaled(1280, 1280, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QByteArray bytes;
    {
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        img.save(&buffer, "JPEG", 80);
    }

    for (int quality = 70; bytes.size() > 600 * 1024 && quality >= 30; quality -= 10)
    {
        bytes.clear();
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        img.save(&buffer, "JPEG", quality);
    }
    if (bytes.size() > 700 * 1024)
    {
        QMessageBox::warning(this, QStringLiteral("发送图片"),
                             QStringLiteral("压缩后还是太大，换一张小一点的吧"));
        return;
    }

    m_upload_bytes = bytes;
    m_upload_name = QStringLiteral("图片_%1.jpg").arg(QDateTime::currentDateTime().toString("HHmmss"));
    m_download_kinds[QStringLiteral("pending")] = QStringLiteral("image");

    Protocol::FileUploadBegin req;
    req.name = m_upload_name;
    req.size = bytes.size();
    m_sc->sendMessage(Protocol::MessageType::File_upload_begin, req.toJson());
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == ui->editInput && event->type() == QEvent::KeyPress)
    {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->matches(QKeySequence::Paste))
        {
            const QMimeData *data = QGuiApplication::clipboard()->mimeData();
            if (data && data->hasImage())
            {
                const QImage img = qvariant_cast<QImage>(data->imageData());
                if (!img.isNull())
                {
                    sendImage(img);
                    return true;
                }
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}


void MainWindow::on_btnFile_clicked()
{
    if (m_current_peer_id <= 0)
    {
        return;
    }

    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("选择文件"));
    if (path.isEmpty())
        return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
    {
        return;
    }
    m_upload_bytes = f.readAll();
    f.close();
    m_upload_name = QFileInfo(path).fileName();

    if (m_upload_bytes.isEmpty() || m_upload_bytes.size() > 50LL * 1024 * 1024)
    {
        QMessageBox::warning(this, QStringLiteral("发送文件"),
                             QStringLiteral("文件为空或超过 50MB"));
        return;
    }

    Protocol::FileUploadBegin req;
    req.name = m_upload_name;
    req.size = m_upload_bytes.size();
    m_sc->sendMessage(Protocol::MessageType::File_upload_begin, req.toJson());
}

void MainWindow::startDownload(const QString &file_id, const QString &name)
{
    if (file_id.isEmpty())
        return;

    m_download_names[file_id] = name;
    m_download_buffers[file_id].clear();

    Protocol::FileDownload req;
    req.file_id = file_id;
    m_sc->sendMessage(Protocol::MessageType::File_download, req.toJson());
}

void MainWindow::on_btnEmoji_clicked()
{
    if (!m_emoji_panel)
        buildEmojiPanel();

    if (m_emoji_panel->isVisible())
    {
        m_emoji_panel->hide();
        return;
    }

    m_emoji_panel->adjustSize();
    const QPoint anchor = ui->btnEmoji->mapToGlobal(QPoint(0, -m_emoji_panel->height() - 6));
    m_emoji_panel->move(anchor);
    m_emoji_panel->show();
}

void MainWindow::buildEmojiPanel()
{
    static const QStringList emojis = {
        QStringLiteral("😀"), QStringLiteral("😃"), QStringLiteral("😄"), QStringLiteral("😁"),
        QStringLiteral("😆"), QStringLiteral("😅"), QStringLiteral("😂"), QStringLiteral("🤣"),
        QStringLiteral("😊"), QStringLiteral("😇"), QStringLiteral("🙂"), QStringLiteral("🙃"),
        QStringLiteral("😉"), QStringLiteral("😍"), QStringLiteral("🥰"), QStringLiteral("😘"),
        QStringLiteral("😜"), QStringLiteral("😝"), QStringLiteral("🤪"), QStringLiteral("🤨"),
        QStringLiteral("😎"), QStringLiteral("🥳"), QStringLiteral("😏"), QStringLiteral("😒"),
        QStringLiteral("😏"), QStringLiteral("😒"), QStringLiteral("😞"), QStringLiteral("😔"),
        QStringLiteral("😟"), QStringLiteral("😕"), QStringLiteral("🙁"), QStringLiteral("😣"),
        QStringLiteral("😖"), QStringLiteral("😫"), QStringLiteral("😩"), QStringLiteral("🥺"),
        QStringLiteral("😢"), QStringLiteral("😭"), QStringLiteral("😤"), QStringLiteral("😠"),
        QStringLiteral("😡"), QStringLiteral("🤯"), QStringLiteral("😳"), QStringLiteral("😱"),
        QStringLiteral("😨"), QStringLiteral("😰"), QStringLiteral("😥"), QStringLiteral("🤗"),
        QStringLiteral("🤔"), QStringLiteral("🤭"), QStringLiteral("🤫"), QStringLiteral("🤥"),
        QStringLiteral("😴"), QStringLiteral("🤤"), QStringLiteral("😷"), QStringLiteral("🤒"),
        QStringLiteral("👍"), QStringLiteral("👎"), QStringLiteral("👌"), QStringLiteral("✌️"),
        QStringLiteral("👍"), QStringLiteral("👎"), QStringLiteral("👌"), QStringLiteral("✌️"),
        QStringLiteral("🙌"), QStringLiteral("🙏"), QStringLiteral("💪"), QStringLiteral("👋"),
        QStringLiteral("❤️"), QStringLiteral("💔"), QStringLiteral("💯"), QStringLiteral("🔥"),
        QStringLiteral("🐶"), QStringLiteral("🎉"), QStringLiteral("🎁"), QStringLiteral("🌹"),
        QStringLiteral("🍺"), QStringLiteral("☕"), QStringLiteral("🍚"), QStringLiteral("🌙"),
        QStringLiteral("🐶"), QStringLiteral("🐱"), QStringLiteral("🐷"), QStringLiteral("🐔"),
    };

    m_emoji_panel = new QWidget(this, Qt::Popup);
    m_emoji_panel->setObjectName(QStringLiteral("emojiPanel"));
    m_emoji_panel->setStyleSheet(QStringLiteral(
        "QWidget { background:#ffffff; border:1px solid #e0e0e0; }"));

    auto *grid = new QGridLayout(m_emoji_panel);
    grid->setContentsMargins(6, 6, 6, 6);
    grid->setSpacing(1);

    QFont emoji_font(QStringLiteral("Segoe UI Emoji"));
    emoji_font.setPointSize(14);

    int index = 0;
    for (const QString &e : emojis)
    {
        auto *btn = new QToolButton(m_emoji_panel);
        btn->setText(e);
        btn->setFont(emoji_font);
        btn->setAutoRaise(true);
        btn->setFixedSize(32, 32);
        btn->setStyleSheet(QStringLiteral("QToolButton { border:none; }"
                                          "QToolButton:hover { background:#eef3ff; border-radius:4px; }"));

        connect(btn, &QToolButton::clicked, this, [this, e]()
        {
            QTextCursor cursor = ui->editInput->textCursor();
            cursor.insertText(e);
            ui->editInput->setTextCursor(cursor);
        });

        grid->addWidget(btn, index / 8, index % 8);
        ++index;
    }
}


void MainWindow::ensureGroupRequestEntry()
{
    for (int i = 0; i < ui->listGroups->count(); ++i)
    {
        if (ui->listGroups->item(i)->data(RoleId).toLongLong() == GroupRequestEntryId)
            return;
    }

    auto *entry = new QListWidgetItem(ui->listGroups);
    entry->setData(RoleId, GroupRequestEntryId);
    entry->setData(RoleType, static_cast<int>(ContactType::Group));
    entry->setSizeHint(QSize(0, 44));
    entry->setForeground(QColor(0x33, 0x66, 0xaa));
    ui->listGroups->insertItem(0, ui->listGroups->takeItem(ui->listGroups->count() - 1));

    updateGroupRequestEntry();
}

void MainWindow::updateGroupRequestEntry()
{
    for (int i = 0; i < ui->listGroups->count(); ++i)
    {
        QListWidgetItem *it = ui->listGroups->item(i);
        if (it->data(RoleId).toLongLong() != GroupRequestEntryId)
            continue;

        const int n = m_pending_group_requests.size();
        it->setToolTip(n > 0 ? QStringLiteral("有 %1 条待处理的群组申请").arg(n)
                             : QStringLiteral("暂无新的群组申请"));
        return;
    }
}

void MainWindow::rebuildGroupColumn(const QList<Protocol::GroupInfo> &groups)
{
    ui->listGroups->clear();
    ensureGroupRequestEntry();

    for (const auto &g : groups)
    {
        m_group_names.insert(g.group_id, g.name);
        m_group_owners[g.group_id] = g.owner_id;
        m_group_member_counts[g.group_id] = g.member_count;
        m_group_profile_versions[g.group_id] = g.profile_version;

        if (m_conversations.contains(conversationKey(ContactType::Group, g.group_id)))
            updateContactName(ContactType::Group, g.group_id, g.name);

        auto *item = new QListWidgetItem(QStringLiteral("%1（%2 人）").arg(g.name).arg(g.member_count),
                                         ui->listGroups);
        item->setData(RoleId, g.group_id);
        item->setData(RoleType, static_cast<int>(ContactType::Group));
        item->setData(RoleName, g.name);
        item->setSizeHint(QSize(0, 44));
    }
}

void MainWindow::refreshGroupRequestList()
{
    ui->listGroupRequests->clear();

    QStringList keys = m_pending_group_requests.keys();
    std::sort(keys.begin(), keys.end());

    for (const QString &k : keys)
    {
        const Protocol::GroupRequestPush &r = m_pending_group_requests[k];
        const QString who = r.from_nickname.isEmpty() ? r.from_account : r.from_nickname;

        QString text = QStringLiteral("群「%1」：%2（%3）").arg(r.group_name, who, r.from_account);
        if (!r.message.isEmpty())
            text += QStringLiteral("\n%1").arg(r.message);

        auto *item = new QListWidgetItem(text, ui->listGroupRequests);
        item->setData(RoleId, r.group_id);
        item->setData(RoleType, static_cast<int>(ContactType::Group));
        item->setData(Qt::UserRole + 3, r.from_id);
        item->setSizeHint(QSize(0, 52));
    }

    ui->labelGroupRequestsHint->setText(
        m_pending_group_requests.isEmpty()
        ? QStringLiteral("有 %1 条待处理的群组申请").arg(0)
        : QStringLiteral("群组申请（%1）").arg(m_pending_group_requests.size()));
}

void MainWindow::on_btnCreateGroup_clicked()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("创建群聊"),
                                               QStringLiteral("群名称（最多 20 字）："),
                                               QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;

    Protocol::GroupCreateRequest req;
    req.name = name.trimmed();
    m_sc->sendMessage(Protocol::MessageType::Group_create, req.toJson());
}

void MainWindow::on_btnJoinGroup_clicked()
{
    bool ok = false;
    const int group_id = QInputDialog::getInt(this, QStringLiteral("加入群聊"),
                                              QStringLiteral("输入 6 位群号："),
                                              100000, 100000, 999999, 1, &ok);
    if (!ok)
        return;

    Protocol::GroupSearchRequest req;
    req.group_id = group_id;
    m_sc->sendMessage(Protocol::MessageType::Group_search, req.toJson());
}

void MainWindow::on_listGroups_itemClicked(QListWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsEnabled))
        return;

    const qint64 id = item->data(RoleId).toLongLong();

    if (id == GroupRequestEntryId)
    {
        ui->stackList->setCurrentIndex(4);      // page_group_requests
        refreshGroupRequestList();
        m_sc->sendMessage(Protocol::MessageType::Group_request_list, {});
        return;
    }

    openConversation(ContactType::Group, id, item->data(RoleName).toString());
}

void MainWindow::on_btnGroupRequestsBack_clicked()
{
    ui->stackList->setCurrentIndex(1);
}

void MainWindow::on_btnAcceptGroupRequest_clicked()
{
    replyGroupRequest(true);
}

void MainWindow::on_btnRejectGroupRequest_clicked()
{
    replyGroupRequest(false);
}

void MainWindow::replyGroupRequest(bool accept)
{
    QListWidgetItem *item = ui->listGroupRequests->currentItem();
    if (!item)
    {
        ui->labelGroupRequestsHint->setText(QStringLiteral("先在列表里选中一条申请"));
        return;
    }

    const qint64 group_id = item->data(RoleId).toLongLong();
    const qint64 from_id = item->data(Qt::UserRole + 3).toLongLong();

    Protocol::GroupRequestReply reply;
    reply.group_id = group_id;
    reply.from_id = from_id;
    reply.accept = accept;
    m_sc->sendMessage(Protocol::MessageType::Group_request_reply, reply.toJson());

    m_pending_group_requests.remove(groupRequestKey(group_id, from_id));
    updateGroupRequestEntry();
    refreshGroupRequestList();
}

void MainWindow::on_btnTabFriends_clicked()
{
    ui->btnTabFriends->setChecked(true);
    ui->stackContacts->setCurrentIndex(0);
}

void MainWindow::on_btnTabGroups_clicked()
{
    ui->btnTabGroups->setChecked(true);
    ui->stackContacts->setCurrentIndex(1);
}
// ---------------------------------------------------------------- 会话列表右键菜单

void MainWindow::on_listChats_customContextMenuRequested(const QPoint &pos)
{
    QListWidgetItem *item = ui->listChats->itemAt(pos);
    if (!item)
        return;

    const qint64 id = item->data(RoleId).toLongLong();
    const ContactType type = static_cast<ContactType>(item->data(RoleType).toInt());
    const QString key = conversationKey(type, id);

    // 仿微信：白底、无图标的小弹窗
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background:#ffffff; border:1px solid #e5e5e5; padding:4px; }"
        "QMenu::item { padding:7px 28px 7px 16px; color:#333333; }"
        "QMenu::item:selected { background:#f2f2f2; }"));

    QAction *del = menu.addAction(QStringLiteral("删除消息"));

    QAction *chosen = menu.exec(ui->listChats->mapToGlobal(pos));
    if (chosen == del)
        deleteConversation(key);
}

void MainWindow::deleteConversation(const QString &key)
{
    QListWidgetItem *item = m_conversations.value(key, nullptr);
    if (!item)
        return;

    const int type = item->data(RoleType).toInt();
    const qint64 id = item->data(RoleId).toLongLong();

    m_store.deleteConversation(type, id);

    if (key == m_current_conv_key)
    {
        clearBubble();
        m_detail_group_id = 0;
        m_current_conv_key.clear();
        m_current_peer_id = 0;
        m_current_session_type = Protocol::MessageType::Unknown;
        ui->editInput->clear();
        ui->labelChatTitle->clear();
        ui->stackChat->setCurrentIndex(0);
    }

    m_unread.remove(key);
    m_conversations.remove(key);

    const int row = ui->listChats->row(item);
    if (row >= 0)
        delete ui->listChats->takeItem(row);
}

// ---------------------------------------------------------------- 群聊详情

void MainWindow::openGroupDetail()
{
    if (m_current_peer_type != ContactType::Group || m_current_peer_id <= 0)
        return;

    m_detail_group_id = m_current_peer_id;
    m_group_members.clear();

    // 先用群列表里的信息垫一下，成员列表到了再刷新
    const QString name = m_group_names.value(m_detail_group_id, ui->labelChatTitle->text());
    m_group_detail->setGroup(m_detail_group_id, m_my_info.uid);
    m_group_detail->setGroupInfo(name, m_group_owners.value(m_detail_group_id),
                                 m_group_member_counts.value(m_detail_group_id));
    m_group_detail->setMyNickname(m_my_group_nicknames.value(m_detail_group_id,
                                                             m_my_info.nickname));

    ui->stackChat->setCurrentIndex(GroupDetailPageIndex);
    requestGroupDetail(m_detail_group_id);
}

void MainWindow::closeGroupDetail()
{
    m_detail_group_id = 0;
    ui->stackChat->setCurrentIndex(ChatPageIndex);
    ui->editInput->setFocus();
}

void MainWindow::openChatDetail()
{
    if (m_current_peer_id <= 0)
        return;

    if (m_current_peer_type == ContactType::Group)
        openGroupDetail();
    else
        openFriendDetail();
}

void MainWindow::openFriendDetail()
{
    if (m_current_peer_type != ContactType::Friend || m_current_peer_id <= 0)
        return;

    m_detail_friend_id = m_current_peer_id;
    m_detail_group_id = 0;

    Protocol::FriendInfo profile;
    QString account;
    QString nickname;
    QString avatar;

    if (m_store.userProfile(m_detail_friend_id, profile))
    {
        account = profile.account;
        nickname = profile.nickname;
        avatar = profile.avatar;
    }
    else if (m_friends.contains(m_detail_friend_id))
    {
        const Protocol::FriendInfo &f = m_friends[m_detail_friend_id];
        account = f.account;
        nickname = f.nickname;
        avatar = f.avatar;
    }
    else
    {
        account = contactDisplayName(ContactType::Friend, m_detail_friend_id);
        nickname = account;
        avatar = m_avatar_by_user.value(m_detail_friend_id);
    }

    m_friend_detail->setFriend(m_detail_friend_id, account, nickname, avatar);
    ui->stackChat->setCurrentIndex(FriendDetailPageIndex);
}

void MainWindow::closeFriendDetail()
{
    m_detail_friend_id = 0;
    ui->stackChat->setCurrentIndex(ChatPageIndex);
    ui->editInput->setFocus();
}

void MainWindow::onDeleteFriend(qint64 uid)
{
    if (uid <= 0)
        return;

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("删除好友"),
        QStringLiteral("确定删除该好友吗？聊天记录不会删除。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (answer != QMessageBox::Yes)
        return;

    m_friend_detail->setDeleteEnabled(false);
    m_friend_detail->showStatus(QStringLiteral("正在删除..."));

    Protocol::FriendDeleteRequest req;
    req.to_id = uid;
    m_sc->sendMessage(Protocol::MessageType::Friend_delete, req.toJson());
}

void MainWindow::onLeaveGroup()
{
    if (m_current_peer_type != ContactType::Group || m_current_peer_id <= 0)
        return;

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("退出群聊"),
        QStringLiteral("确定退出该群聊吗？聊天记录不会删除。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (answer != QMessageBox::Yes)
        return;

    if (m_group_detail)
        m_group_detail->showStatus(QStringLiteral("正在退出..."));

    Protocol::GroupLeaveRequest req;
    req.group_id = m_current_peer_id;
    m_sc->sendMessage(Protocol::MessageType::Group_leave, req.toJson());
}

void MainWindow::requestGroupDetail(qint64 group_id)
{
    if (group_id <= 0)
        return;

    Protocol::GroupMemberListRequest req;
    req.group_id = group_id;
    m_sc->sendMessage(Protocol::MessageType::Group_member_list, req.toJson());
}

void MainWindow::showGroupMemberInfo(qint64 user_id)
{
    if (!m_group_members.contains(user_id))
        return;

    const Protocol::GroupMemberInfo m = m_group_members.value(user_id);
    const QString shown = m.group_nickname.isEmpty() ? m.nickname : m.group_nickname;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("成员资料"));
    dlg.setMinimumWidth(300);

    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(20, 20, 20, 16);
    layout->setSpacing(10);

    auto *avatar = new QLabel(&dlg);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setPixmap(Avatar::pixmap(m.avatar, 72, shown));
    layout->addWidget(avatar);

    auto *name = new QLabel(&dlg);
    name->setText(shown.isEmpty() ? m.account : shown);
    name->setAlignment(Qt::AlignCenter);
    name->setStyleSheet(QStringLiteral("font-size:16px; font-weight:600; color:#222222;"));
    layout->addWidget(name);

    auto add_line = [&layout, &dlg](const QString &key, const QString &value)
    {
        auto *row = new QHBoxLayout;

        auto *k = new QLabel(key, &dlg);
        k->setStyleSheet(QStringLiteral("color:#888888; font-size:12px;"));
        k->setFixedWidth(64);

        auto *v = new QLabel(value, &dlg);
        v->setStyleSheet(QStringLiteral("color:#333333; font-size:13px;"));
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->setWordWrap(true);

        row->addWidget(k);
        row->addWidget(v, 1);
        layout->addLayout(row);
    };

    add_line(QStringLiteral("账号"), m.account);
    add_line(QStringLiteral("昵称"), m.nickname);
    add_line(QStringLiteral("群昵称"), m.group_nickname);
    add_line(QStringLiteral("身份"), m.is_owner ? QStringLiteral("群主") : QStringLiteral("成员"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    dlg.exec();
}

void MainWindow::onGroupNameSubmitted(const QString &name)
{
    if (m_detail_group_id <= 0)
        return;

    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
    {
        m_group_detail->setGroupNameError(QStringLiteral("群名称不能为空"));
        return;
    }
    if (trimmed.size() > 20)
    {
        m_group_detail->setGroupNameError(QStringLiteral("群名称最多 20 个字"));
        return;
    }
    if (trimmed == m_group_names.value(m_detail_group_id))
    {
        m_group_detail->endGroupNameEdit();
        return;
    }

    Protocol::GroupRenameRequest req;
    req.group_id = m_detail_group_id;
    req.name = trimmed;

    if (m_sc->sendMessage(Protocol::MessageType::Group_rename, req.toJson()).isEmpty())
    {
        m_group_detail->setGroupNameError(QStringLiteral("未连接服务器，修改没有发出去"));
        return;
    }

    m_group_detail->setGroupNameHint(QStringLiteral("正在保存…"));
}

void MainWindow::onMyNicknameSubmitted(const QString &nickname)
{
    if (m_detail_group_id <= 0)
        return;

    const QString trimmed = nickname.trimmed();
    if (trimmed.isEmpty())
    {
        m_group_detail->setMyNicknameError(QStringLiteral("群昵称不能为空"));
        return;
    }
    if (trimmed.size() > 20)
    {
        m_group_detail->setMyNicknameError(QStringLiteral("群昵称最多 20 个字"));
        return;
    }

    const QString old_nick = m_my_group_nicknames.value(m_detail_group_id, m_my_info.nickname);
    if (trimmed == old_nick)
    {
        m_group_detail->endMyNicknameEdit();
        return;
    }

    // 先在本地比一遍：已经有人在用这个名字时立刻在输入框下面提示，不等服务端往返
    for (auto it = m_group_members.constBegin(); it != m_group_members.constEnd(); ++it)
    {
        const Protocol::GroupMemberInfo &m = it.value();
        if (m.user_id == m_my_info.uid || m.group_nickname.isEmpty())
            continue;

        if (QString::compare(m.group_nickname, trimmed, Qt::CaseInsensitive) == 0)
        {
            m_group_detail->setMyNicknameError(QStringLiteral("这个群昵称已经被其他成员用了"));
            return;
        }
    }

    Protocol::GroupNicknameSetRequest req;
    req.group_id = m_detail_group_id;
    req.nickname = trimmed;

    if (m_sc->sendMessage(Protocol::MessageType::Group_nickname_set, req.toJson()).isEmpty())
    {
        m_group_detail->setMyNicknameError(QStringLiteral("未连接服务器，修改没有发出去"));
        return;
    }

    m_group_detail->setMyNicknameHint(QStringLiteral("正在保存…"));
}

void MainWindow::inviteFriendsToGroup()
{
    if (m_detail_group_id <= 0)
        return;

    if (m_invite_expected > 0)
    {
        m_group_detail->showStatus(QStringLiteral("上一批邀请还在处理中，请稍候"));
        return;
    }

    // 好友里排除自己和已经在群里的
    QList<Protocol::FriendInfo> candidates;
    for (auto it = m_friends.constBegin(); it != m_friends.constEnd(); ++it)
    {
        const Protocol::FriendInfo &f = it.value();
        if (f.id == m_my_info.uid)
            continue;
        if (m_group_members.contains(f.id))
            continue;
        candidates.append(f);
    }

    if (candidates.isEmpty())
    {
        m_group_detail->showStatus(QStringLiteral("没有可以邀请的好友了（好友可能已经在群里）"), true);
        return;
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const Protocol::FriendInfo &a, const Protocol::FriendInfo &b)
    {
        const QString an = a.nickname.isEmpty() ? a.account : a.nickname;
        const QString bn = b.nickname.isEmpty() ? b.account : b.nickname;
        return an.localeAwareCompare(bn) < 0;
    });

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("邀请好友进群"));
    dlg.setMinimumSize(320, 420);

    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(8);

    auto *hint = new QLabel(QStringLiteral("勾选好友后点“邀请”。群主邀请会直接入群，其他成员邀请需要群主同意。"),
                            &dlg);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#888888; font-size:12px;"));
    layout->addWidget(hint);

    auto *list = new QListWidget(&dlg);
    list->setIconSize(QSize(32, 32));
    for (const Protocol::FriendInfo &f : candidates)
    {
        const QString shown = f.nickname.isEmpty() ? f.account : f.nickname;
        auto *item = new QListWidgetItem(QStringLiteral("%1（%2）").arg(shown, f.account), list);
        item->setIcon(Avatar::icon(f.avatar, 32, shown));
        item->setData(Qt::UserRole, f.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    layout->addWidget(list, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("邀请"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return;

    int expected = 0;
    for (int i = 0; i < list->count(); ++i)
    {
        QListWidgetItem *item = list->item(i);
        if (!item || item->checkState() != Qt::Checked)
            continue;

        Protocol::GroupInviteRequest req;
        req.group_id = m_detail_group_id;
        req.to_id = item->data(Qt::UserRole).toLongLong();
        req.message = QStringLiteral("%1 邀请好友加入群聊").arg(m_my_info.nickname);

        if (!m_sc->sendMessage(Protocol::MessageType::Group_invite, req.toJson()).isEmpty())
            ++expected;
    }

    if (expected == 0)
    {
        m_group_detail->showStatus(QStringLiteral("未连接服务器，邀请没有发出去"), true);
        return;
    }

    m_invite_expected = expected;
    m_invite_ok = 0;
    m_invite_added = 0;
    m_invite_errors.clear();
}

void MainWindow::updateGroupListText(qint64 group_id)
{
    const QString name = m_group_names.value(group_id);
    const int count = m_group_member_counts.value(group_id, 0);

    for (int i = 0; i < ui->listGroups->count(); ++i)
    {
        QListWidgetItem *item = ui->listGroups->item(i);
        if (item->data(RoleId).toLongLong() != group_id)
            continue;

        item->setData(RoleName, name);
        item->setText(count > 0 ? QStringLiteral("%1（%2 人）").arg(name).arg(count) : name);
        break;
    }
}


void MainWindow::showConnectionBanner(const QString &text, const QString &color)
{
    if (!m_connection_banner)
        return;

    m_connection_banner->setStyleSheet(
        QStringLiteral("background:%1; color:#333; font-size:12px; padding:4px;").arg(color));
    m_connection_banner->setText(text);
    m_connection_banner->setGeometry(0, 0, width(), 30);
    m_connection_banner->show();
    m_connection_banner->raise();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_connection_banner)
        m_connection_banner->setGeometry(0, 0, width(), 30);
}
