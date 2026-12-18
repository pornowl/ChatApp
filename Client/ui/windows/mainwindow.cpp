#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QTimer>
#include <QMessageBox>
#include <QToolTip>
#include <QDialog>
#include <QPushButton>
#include <QJsonObject>
#include <QLabel>

#include "ui/chat/messagerenderer.h"
#include "conversationcontroller.h"
#include "ui/profile/avatar.h"
#include "chatpage.h"
#include "detailpagecontroller.h"
#include "ui/chat/connectionstatusbar.h"
#include "ui/profile/userprofilepopup.h"
#include "ui/common/theme.h"
#include "ui/common/windoweffects.h"
#include "ui/chat/chatnavigation.h"
#include "ui/chat/chatcomposer.h"
#include "ui/chat/conversationlist.h"
#include "attachmentcontroller.h"
#include "services/filetransferservice.h"
#include "net/filechannel.h"
#include "ui/chat/searchpopup.h"
#include "ui/chat/contactspanel.h"
#include "ui/dialogs/addfrienddialog.h"
#include "ui/dialogs/creategroupdialog.h"

#include <QEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QVBoxLayout>
#include <QButtonGroup>

#include <QApplication>
#include <QTextEdit>

static RequestSender senderFor(ChatClient *client)
{
    return [client](Protocol::MessageType type, const QJsonObject &data) {
        return client->sendMessage(type, data);
    };
}

MainWindow::MainWindow(const SelfInfo &info, ChatClient *sc, QWidget *parent)
    : FramelessWindow(parent), ui(new Ui::MainWindow), m_my_info(info), m_sc(sc),
      m_messages(info.uid, m_store),
      m_contacts(m_store, info.uid, senderFor(sc)),
      m_groups(m_store, info.uid, senderFor(sc)),
      m_search(m_store, m_contacts, m_groups)
{
    ui->setupUi(this);
    setupWindow();
    setupChatComponents();
    setupDetails();
    setupContactPresenter();
    setupGroupPresenter();
    setupContactsPanel();
    setupConnectionBanner();
    switchListPage(0);

    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });

    connect(m_sc, &ChatClient::connectionLost, &m_messages, &MessageService::pause);
    connect(m_sc, &ChatClient::sessionRestored, &m_messages, &MessageService::recover);
    connect(&m_messages, &MessageService::storageError, this, &MainWindow::showStorageError);
    connect(&m_groups, &GroupPresenter::storageError, this, &MainWindow::showStorageError);
    connect(&m_contacts, &ContactPresenter::storageError, this, &MainWindow::showStorageError);
    connect(m_conversations, &ConversationController::storageError, this, &MainWindow::showStorageError);
    connect(m_sc, &ChatClient::messageReceived, &m_messages, &MessageService::handleMessage);
    connect(&m_messages, &MessageService::sendRequested, m_sc, &ChatClient::sendMessage);
    connect(m_sc, &ChatClient::messageReceived, this, &MainWindow::onMessageReceived);

    if (!m_store.open(m_my_info.uid))
        QTimer::singleShot(0, this, [this] {
            QMessageBox::warning(this, tr("本地数据库不可用"),
                                 tr("无法保存或发送消息。请检查磁盘空间和数据目录写入权限后重新登录。"));
        });
    else
    {
        if (!LocalStore::saveAccountInfo(m_my_info.uid, m_my_info.account,
                                         m_my_info.nickname, m_my_info.avatar, m_my_info.signature))
            showStorageError(tr("本地账号资料保存失败"));
        m_conversations->restore();
        m_messages.recover();
    }

    m_contacts.refresh();
    m_groups.refresh();
}

void MainWindow::showStorageError(const QString &reason)
{
    QToolTip::showText(QCursor::pos(), reason, this, QRect(), 4000);
}

void MainWindow::setupWindow()
{
    setMinimumSize(900, 560);
    resize(1100, 720);
    setupFrame(QStringLiteral("MyChat"), true);

    ui->verticalLayout->setContentsMargins(2, 0, 0, 0);
    const int spacing = ui->horizontalLayout_3->spacing();
    ui->horizontalLayout_3->setSpacing(spacing < 0 ? 4 : qMax(0, spacing - 2));
    ui->stackList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->mainSplitter->setStretchFactor(0, 0);
    ui->mainSplitter->setStretchFactor(1, 1);
    connect(ui->mainSplitter, &QSplitter::splitterMoved, this, [this] {
        m_list_width_customized = true;
    });
    QTimer::singleShot(0, this, [this] {
        if (!m_list_width_customized)
            setListColumnWidth(ChatListWidth);
    });
}

void MainWindow::setupChatComponents()
{
    ui->btnAvatar->setText(QString());
    ui->btnAvatar->setIcon(Avatar::icon(m_my_info.avatar, 42, m_my_info.nickname, ui->btnAvatar->devicePixelRatioF()));
    ui->stackChat->setCurrentWidget(ui->chatHolderPage);
    m_contacts.cacheAvatar(m_my_info.uid, m_my_info.avatar);

    auto *navigation = new ChatNavigation(ui->btnChat, ui->btnContacts, ui->btnSettings,
                                          ui->btnAvatar, this);
    connect(navigation, &QButtonGroup::idClicked, this, &MainWindow::switchListPage);

    m_page = new ChatPage(ui);
    auto *list = new ConversationList(ui->listChats);
    auto *renderer = new MessageRenderer(*m_page->timeline(), m_my_info, m_store, m_contacts, m_groups);
    m_conversations = new ConversationController(*list, *m_page, *renderer, m_contacts, m_groups,
                                                 m_messages, m_store, m_my_info.uid);
    connect(m_conversations, &ConversationController::opening, this, [this] {
        m_searchPopup->dismiss();
        m_details->dismiss();
        if (!m_list_width_customized)
            setListColumnWidth(ChatListWidth);
        ui->stackList->setCurrentIndex(0);
        ui->btnChat->setChecked(true);
    });
    connect(m_conversations, &ConversationController::activeRemoved, this, [this] {
        m_details->dismiss();
        ui->stackChat->setCurrentWidget(ui->chatHolderPage);
    });

    setupAttachments(renderer);

    m_searchPopup = new SearchPopup(this, ui->editSearch, ui->stackList);
    qApp->installEventFilter(this);
    connect(m_searchPopup, &SearchPopup::searchRequested, this, [this](const QString &keyword) {
        m_searchPopup->present(m_search.search(keyword));
    });
    connect(m_searchPopup, &SearchPopup::selected, this,
            [this](int type, qint64 id, const QString &name, qint64 localId) {
        m_conversations->open(static_cast<ContactType>(type), id, name, localId);
    });

    auto *composer = m_page->composer();
    composer->setTextSender([this](const QString &text) {
        return m_conversations->send(text, 0);
    });
    connect(composer, &ChatComposer::typingChanged, this, [this](bool typing) {
        if (m_conversations->peerId() <= 0)
            return;
        Protocol::TypingEvent ev;
        ev.peer_type = m_conversations->peerType() == ContactType::Group ? 1 : 0;
        ev.peer_id = m_conversations->peerId();
        ev.typing = typing;
        m_sc->sendMessage(Protocol::MessageType::Typing, ev.toJson());
    });
}

void MainWindow::setupAttachments(MessageRenderer *renderer)
{
    auto *channel = new FileChannel(m_sc, this);
    auto *files = new FileTransferService([channel](Protocol::MessageType type, const QJsonObject &data) {
        return channel->send(type, data);
    }, channel);
    files->setPendingBytes([channel] { return channel->pendingBytes(); });
    connect(files, &FileTransferService::readPaused, channel, &FileChannel::setReadPaused);
    connect(channel, &FileChannel::messageReceived, files, &FileTransferService::handleMessage);
    connect(channel, &FileChannel::interrupted, files, &FileTransferService::suspendTransfers);
    connect(channel, &FileChannel::retryAvailable, files, &FileTransferService::resumeTransfers);
    connect(m_sc, &ChatClient::sessionExpired, files, &FileTransferService::cancelAll);
    connect(renderer, &MessageRenderer::imageRequested, files, &FileTransferService::downloadImage);
    auto *attachments = new AttachmentController(this, *m_page, *m_conversations, *files, m_store.messageRepo);
    connect(attachments, &AttachmentController::storageError, this, &MainWindow::showStorageError);
    connect(renderer, &MessageRenderer::storageError, this, &MainWindow::showStorageError);
    connect(attachments, &AttachmentController::warning, this,
            [this](const QString &title, const QString &reason) {
        auto *warning = new QMessageBox(QMessageBox::Warning, title, reason, QMessageBox::Ok, this);
        warning->setModal(false);
        warning->setAttribute(Qt::WA_DeleteOnClose);
        warning->show();
    });
}

void MainWindow::setupConnectionBanner()
{
    auto *banner = new ConnectionStatusBar(this);
    connect(m_sc, &ChatClient::connectionLost, banner, &ConnectionStatusBar::connectionLost);
    connect(m_sc, &ChatClient::sessionExpired, banner, &ConnectionStatusBar::sessionExpired);
    connect(m_sc, &ChatClient::sessionRestored, banner, &ConnectionStatusBar::sessionRestored);
    connect(m_sc, &ChatClient::sessionRestored, this, [this] {
        // 断线期间好友/群可能变化，重连后重新拉取
        m_contacts.refresh();
        m_groups.refresh(true);
        m_contacts.refreshRequests();
        m_groups.refreshRequests();
    });
}

void MainWindow::setupDetails()
{
    m_details = new DetailPageController(ui->scrollMsgs, ui->editInput, m_my_info, m_contacts, m_groups);
    connect(m_page, &ChatPage::detailsRequested, this, [this] {
        const auto id = m_conversations->peerId();
        const auto name = m_conversations->displayName(m_conversations->peerType(), id);
        if (m_conversations->peerType() == ContactType::Group)
            m_details->openGroup(id, name);
        else
            m_details->openFriend(id, name);
    });
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    m_details->dismiss();
    delete ui;
}

void MainWindow::onMessageReceived(const Protocol::MessageData &msg)
{
    if (msg.type != Protocol::MessageType::Operation_result)
        return;
    const auto result = Protocol::OperationResult::fromJson(msg.data);
    if (!result || result->ok)
        return;
    QToolTip::showText(QCursor::pos(), result->message, this, QRect(), 3000);
}

void MainWindow::setupContactPresenter()
{
    connect(m_sc, &ChatClient::messageReceived, &m_contacts, &ContactPresenter::handleMessage);
    connect(&m_contacts, &ContactPresenter::changed, this, &MainWindow::refreshContactsPanel);
    connect(&m_contacts, &ContactPresenter::selfUpdated, this,
            [this](const Protocol::ProfileUpdateResult &r) {
        if (!r.ok)
        {
            QMessageBox::warning(this, tr("资料修改失败"), r.err);
            return;
        }
        m_my_info.account = r.account;
        m_my_info.nickname = r.nickname;
        m_my_info.signature = r.signature;
        m_my_info.avatar = r.avatar;
        ui->btnAvatar->setIcon(Avatar::icon(r.avatar, 42, r.nickname, ui->btnAvatar->devicePixelRatioF()));
        QToolTip::showText(QCursor::pos(), tr("资料已更新"), this, QRect(), 2500);
    });
}

void MainWindow::setupGroupPresenter()
{
    connect(m_sc, &ChatClient::messageReceived, &m_groups, &GroupPresenter::handleMessage);
    connect(&m_groups, &GroupPresenter::changed, this, &MainWindow::refreshContactsPanel);

    connect(&m_groups, &GroupPresenter::notice, this, [this](const QString &text) {
        if (!text.isEmpty())
            QToolTip::showText(QCursor::pos(), text, this, QRect(), 3000);
    });
    connect(&m_groups, &GroupPresenter::created, this, [this](const Protocol::GroupCreateResult &r) {
        if (r.ok)
            m_conversations->open(ContactType::Group, r.group_id, r.name);
        else
            QMessageBox::information(this, tr("创建群聊失败"), r.err);
    });
}

void MainWindow::setupContactsPanel()
{
    m_contacts_panel = new ContactsPanel(ui->page_3);
    ui->verticalLayout_contacts->addWidget(m_contacts_panel, 1);

    connect(m_contacts_panel, &ContactsPanel::friendActivated, this, [this](qint64 id) {
        m_conversations->open(ContactType::Friend, id);
    });
    connect(m_contacts_panel, &ContactsPanel::groupActivated, this, [this](qint64 id) {
        m_conversations->open(ContactType::Group, id);
    });
    connect(m_contacts_panel, &ContactsPanel::friendRequestReplied,
            &m_contacts, &ContactPresenter::reply);
    connect(m_contacts_panel, &ContactsPanel::groupRequestReplied, &m_groups, &GroupPresenter::reply);
    connect(m_contacts_panel, &ContactsPanel::friendRequestsRefreshRequested,
            &m_contacts, &ContactPresenter::refreshRequests);
    connect(m_contacts_panel, &ContactsPanel::groupRequestsRefreshRequested,
            &m_groups, &GroupPresenter::refreshRequests);

    refreshContactsPanel();
}

void MainWindow::refreshContactsPanel()
{
    if (!m_contacts_panel)
        return;
    const auto data = m_contacts.panel(m_groups);
    m_contacts_panel->setFriends(data.friends);
    m_contacts_panel->setGroups(data.groups);
    m_contacts_panel->setFriendRequests(data.friendRequests);
    m_contacts_panel->setGroupRequests(data.groupRequests);
}

void MainWindow::on_btnAvatar_clicked()
{
    if (m_profile_dialog)
    {
        m_profile_dialog->showAt(ui->btnAvatar);
        return;
    }

    auto *popup = new UserProfilePopup(this);
    m_profile_dialog = popup;
    popup->setProfile(m_my_info.nickname, m_my_info.account, m_my_info.signature,
                      m_my_info.avatar);

    connect(popup, &UserProfilePopup::profileChanged, this,
            [this](const QString &nickname, const QString &account,
                   const QString &signature, const QString &avatar)
    {
        m_contacts.updateSelf(nickname, account, signature, avatar);
    });
    connect(popup, &QObject::destroyed, this, [this]()
    {
        m_profile_dialog = nullptr;
    });

    popup->showAt(ui->btnAvatar);
}

void MainWindow::applyTheme()
{
    const AppTheme &t = AppTheme::instance();

    m_page->applyTheme();
    m_details->applyTheme();
    applyQuickAddTheme();

    // QSplitterHandle 只作为不可见的拖拽热区，悬停/按下都不画颜色条
    ui->mainSplitter->setStyleSheet(QStringLiteral(
        "QSplitter#mainSplitter { background:transparent; }"
        "QSplitter#mainSplitter::handle { background:transparent; }"));

    ui->labelPlaceHolder->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                                            .arg(t.css(t.textSecondary())));
}

void MainWindow::setListColumnWidth(int list_width)
{
    const QList<int> sizes = ui->mainSplitter->sizes();
    if (sizes.size() < 2)
        return;

    const int total = sizes.at(0) + sizes.at(1);
    if (total <= 0)
        return;

    // 导航列宽 = 会话列表列在左侧面板内的起始 x
    const int nav_width = ui->stackList->mapTo(ui->leftPanel, QPoint(0, 0)).x();
    const int target_left = qBound(0, nav_width + list_width, total);
    if (sizes.at(0) == target_left)
        return;

    ui->mainSplitter->setSizes({target_left, total - target_left});
}

void MainWindow::switchListPage(int index)
{
    const int width = (index == 1) ? ContactsWidth : ChatListWidth;
    if (!m_list_width_customized)
        setListColumnWidth(width);
    ui->stackList->setCurrentIndex(index);

    if (index == 1)
    {
        m_details->dismiss();
        // 通信录页右侧显示空会话占位页，而不是停留在上一个聊天页面
        ui->stackChat->setCurrentWidget(ui->chatHolderPage);
        refreshContactsPanel();
        m_contacts.refreshRequests();
        m_groups.refreshRequests();
    }
    else
    {
        // 回到消息页时恢复当前会话；没有打开的会话就继续显示占位页
        const bool has_conversation = !m_conversations->currentKey().isEmpty();
        ui->stackChat->setCurrentWidget(has_conversation ? ui->chatPage : ui->chatHolderPage);
        m_conversations->resume();
    }
}

void MainWindow::on_btnQuickAdd_clicked()
{
    if (!m_quick_add_menu)
        setupQuickAddMenu();

    const QPoint pos = ui->btnQuickAdd->mapToGlobal(QPoint(0, ui->btnQuickAdd->height() + 4));
    m_quick_add_menu->move(pos);
    m_quick_add_menu->show();
}

void MainWindow::setupQuickAddMenu()
{
    auto *menu = WindowEffects::createPopup(this);
    menu->setObjectName(QStringLiteral("quickAddMenu"));
    menu->setFixedSize(160, 86);
    auto *layout = new QVBoxLayout(menu);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(2);

    auto *create = new QPushButton(QStringLiteral("创建群聊"), menu);
    auto *add = new QPushButton(QStringLiteral("添加好友|群聊"), menu);
    create->setFixedHeight(34);
    add->setFixedHeight(34);
    layout->addWidget(create);
    layout->addWidget(add);

    connect(create, &QPushButton::clicked, this, [this, menu]()
    {
        menu->close();
        openCreateGroupDialog();
    });
    connect(add, &QPushButton::clicked, this, [this, menu]()
    {
        menu->close();
        openAddFriendDialog();
    });

    m_quick_add_menu = menu;
    applyQuickAddTheme();
}

void MainWindow::applyQuickAddTheme()
{
    if (!m_quick_add_menu)
        return;
    const AppTheme &t = AppTheme::instance();
    m_quick_add_menu->setStyleSheet(QStringLiteral(
        "QWidget#quickAddMenu { background:%1; border:1px solid %2; border-radius:8px; }"
        "QPushButton { border:none; background:transparent; color:%3; text-align:left;"
        " padding:7px 12px; border-radius:6px; font-size:13px; }"
        "QPushButton:hover { background:%4; }")
        .arg(t.css(t.panelBg()), t.css(t.borderColor()),
             t.css(t.textPrimary()), t.css(t.hoverBg())));
}

void MainWindow::openAddFriendDialog()
{
    if (!m_add_friend_dialog)
    {
        m_add_friend_dialog = new AddFriendDialog(m_sc, this);
        connect(m_add_friend_dialog, &QObject::destroyed, this, [this]()
        {
            m_add_friend_dialog = nullptr;
        });
    }
    m_add_friend_dialog->show();
    m_add_friend_dialog->raise();
    m_add_friend_dialog->activateWindow();
}

void MainWindow::changeEvent(QEvent *event)
{
    FramelessWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange || event->type() == QEvent::WindowStateChange)
        QTimer::singleShot(0, this, [this] { m_conversations->resume(); });
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress && m_searchPopup)
        m_searchPopup->dismissIfOutside(qobject_cast<QWidget *>(watched));

    return QWidget::eventFilter(watched, event);
}

void MainWindow::openCreateGroupDialog()
{
    CreateGroupDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_groups.create(dialog.groupName(), dialog.avatarData());
}
