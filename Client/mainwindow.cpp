#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QColor>
#include <QFont>
#include <QScrollBar>
#include <QDateTime>
#include <QTimer>
#include <QMessageBox>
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
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QKeyEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QUrl>
#include <QLabel>
#include <QResizeEvent>
#include <QPainter>
#include <algorithm>

#include "textbubble.h"
#include "factories/messagewidgetfactory.h"
#include "avatar.h"
#include "groupdetail.h"
#include "userprofilepopup.h"
#include "windowtitlebar.h"
#include "theme.h"
#include "windoweffects.h"
#include "icons/navicons.h"
#include "contactspanel.h"
#include "addfrienddialog.h"
#include "creategroupdialog.h"
#include "invitefriendsdialog.h"
#include "confirmdialog.h"
#include "memberprofiledialog.h"
#include "detailwindow.h"
#include "icons/plusbutton.h"

#include <QEvent>
#include <QListWidget>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QScrollArea>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>
#include <QButtonGroup>

#include <QShortcut>
#include <QApplication>
#include <QSizeGrip>
#include <QTextEdit>
#include <QMouseEvent>
#include <QFile>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#endif

// 图片边长超过该限制时不再实时渲染，改为文件消息发送。
constexpr int kMaxInlineImageEdge = 1280;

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

namespace
{
constexpr int RoleConversationLastTime = Qt::UserRole + 4;

// 会话列表项：记住最后一条消息的时间，供 QListWidget::sortItems 按时间排序。
class ConversationListItem : public QListWidgetItem
{
public:
    explicit ConversationListItem(qint64 last_time = 0)
    {
        setData(RoleConversationLastTime, last_time);
    }

    bool operator<(const QListWidgetItem &other) const override
    {
        const qint64 a = data(RoleConversationLastTime).toLongLong();
        const qint64 b = other.data(RoleConversationLastTime).toLongLong();
        if (a != b)
            return a < b;

        const int type_a = data(MainWindow::RoleType).toInt();
        const int type_b = other.data(MainWindow::RoleType).toInt();
        if (type_a != type_b)
            return type_a < type_b;
        return data(MainWindow::RoleId).toLongLong()
               < other.data(MainWindow::RoleId).toLongLong();
    }
};
}   // namespace

static RequestSender senderFor(ChatClient *client)
{
    return [client](Protocol::MessageType type, const QJsonObject &data) {
        return client->sendMessage(type, data);
    };
}

MainWindow::MainWindow(const SelfInfo &info, ChatClient *sc, QWidget *parent)
    : QWidget(parent), ui(new Ui::MainWindow), m_my_info(info), m_sc(sc),
      m_messages(info.uid, m_store), m_chat(*this, m_messages, m_store, info.uid),
      m_contacts(m_store, info.uid, senderFor(sc)),
      m_groups(m_store, info.uid, senderFor(sc)),
      m_search(m_store, m_contacts, m_groups),
      m_files(senderFor(sc))
{
    setupFileTransfers();
    ui->setupUi(this);
    setWindowFlag(Qt::FramelessWindowHint, true);
#ifdef Q_OS_WIN
    // Qt 的无边框窗口是 WS_POPUP，没有 WS_THICKFRAME；
    // 只有补上 WS_THICKFRAME，Windows 才会把 WM_NCHITTEST 返回的
    // HTLEFT/HTRIGHT/... 真正当作系统缩放操作。Qt 对 FramelessWindowHint
    // 的 WM_NCCALCSIZE 处理仍会把客户区铺满整个窗口，不会多出系统边框。
    if (QGuiApplication::platformName() == QStringLiteral("windows"))
    {
        if (HWND hwnd = reinterpret_cast<HWND>(winId()))
        {
            const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
            if (!(style & WS_THICKFRAME))
            {
                SetWindowLongPtr(hwnd, GWL_STYLE, style | WS_THICKFRAME);
                SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
                                 | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            }
        }
    }
#endif
    setWindowTitle(QStringLiteral("MyChat"));
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setMinimumSize(900, 560);
    resize(1100, 720);
    if (QScreen *screen = QGuiApplication::primaryScreen())
    {
        const QRect avail = screen->availableGeometry();
        move(avail.center() - rect().center());
    }
    ui->horizontalLayout_4->setContentsMargins(1, 37, 1, 1);

    // 左侧导航 + 会话列表和右侧聊天区放进 QSplitter，
    // 拖动中间把手可以自由调整会话列表与聊天区的宽度。
    {
        QLayoutItem *left_item = ui->horizontalLayout_4->takeAt(0);
        QLayout *left_layout = left_item ? left_item->layout() : nullptr;
        // 子布局的 QLayoutItem 就是 QLayout 自身，不能 delete；
        // 下面交给 m_left_panel 继续管理
        if (!left_layout)
            delete left_item;

        QLayoutItem *chat_item = ui->horizontalLayout_4->takeAt(0);
        delete chat_item;   // 只删除布局项包装，stackChat 控件本身保留

        m_left_panel = new QWidget(this);
        m_left_panel->setObjectName(QStringLiteral("leftPanel"));
        m_left_panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        if (left_layout)
        {
            left_layout->setParent(nullptr);
            m_left_panel->setLayout(left_layout);
            // 子布局变成顶层布局后会被套上窗口默认的 9px 边距，这里还原成 0，
            // 保持原来的左边距和列表/聊天区起始位置不变
            left_layout->setContentsMargins(0, 0, 0, 0);
        }

        // 头像区距离窗口左边界再远 2px：导航列增加 2px 左内边距；
        // 同时把导航列与列表列之间的间距收 2px，列表的起始位置保持不变。
        const QMargins nav_margins = ui->verticalLayout->contentsMargins();
        ui->verticalLayout->setContentsMargins(nav_margins.left() + 2, nav_margins.top(),
                                               nav_margins.right(), nav_margins.bottom());
        int nav_spacing = ui->horizontalLayout_3->spacing();
        if (nav_spacing < 0)
        {
            nav_spacing = style()->pixelMetric(QStyle::PM_LayoutHorizontalSpacing, nullptr, this);
            if (nav_spacing < 0)
                nav_spacing = 6;
        }
        ui->horizontalLayout_3->setSpacing(qMax(0, nav_spacing - 2));

        ui->stackList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->horizontalLayout_3->setStretch(0, 0);
        ui->horizontalLayout_3->setStretch(1, 1);

        m_main_splitter = new QSplitter(Qt::Horizontal, this);
        m_main_splitter->setObjectName(QStringLiteral("mainSplitter"));
        m_main_splitter->setChildrenCollapsible(false);
        m_main_splitter->setHandleWidth(6);
        m_main_splitter->addWidget(m_left_panel);
        m_main_splitter->addWidget(ui->stackChat);
        m_main_splitter->setStretchFactor(0, 0);
        m_main_splitter->setStretchFactor(1, 1);
        ui->horizontalLayout_4->addWidget(m_main_splitter);

        connect(m_main_splitter, &QSplitter::splitterMoved, this, [this](int, int)
        {
            m_list_width_customized = true;
            if (m_search_list && m_search_list->isVisible())
                updateSearchListGeometry();
        });

        // 布局完成后再把会话列表初始宽度对齐到原来的 220px
        QTimer::singleShot(0, this, [this]()
        {
            if (m_main_splitter && !m_list_width_customized)
                setListColumnWidth(ChatListWidth);
        });
    }

    // “添加好友 / 创建群聊”统一收进搜索栏右侧的 + 菜单
    auto *quick_add = new PlusButton(this);
    quick_add->setObjectName(QStringLiteral("btnQuickAdd"));
    quick_add->setToolTip(ui->btnQuickAdd->toolTip());
    ui->horizontalLayout_search->replaceWidget(ui->btnQuickAdd, quick_add);
    ui->btnQuickAdd->deleteLater();
    ui->btnQuickAdd = quick_add;
    connect(quick_add, &QPushButton::clicked, this, &MainWindow::on_btnQuickAdd_clicked);

    // 本地聊天记录搜索：输入框下方弹出的无边框结果列表，列表项复用 ChatItem
    ui->editSearch->setClearButtonEnabled(true);
    m_search_list = new QListWidget(this);
    m_search_list->setObjectName(QStringLiteral("listSearch"));
    m_search_list->setFrameShape(QFrame::NoFrame);
    m_search_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_search_list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_search_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_search_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_search_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_search_list->setUniformItemSizes(true);
    m_search_list->setFocusPolicy(Qt::NoFocus);
    m_search_list->hide();

    // 结果浮层阴影：光晕会画到列表矩形之外，所以给窗口底部预留一点空间
    auto *search_shadow = new QGraphicsDropShadowEffect(m_search_list);
    search_shadow->setBlurRadius(20);
    search_shadow->setOffset(0, 4);
    search_shadow->setColor(QColor(0, 0, 0, 70));
    m_search_list->setGraphicsEffect(search_shadow);

    m_search_scrollbar_hide_timer = new QTimer(this);
    m_search_scrollbar_hide_timer->setSingleShot(true);
    m_search_scrollbar_hide_timer->setInterval(1400);
    connect(m_search_scrollbar_hide_timer, &QTimer::timeout,
            this, &MainWindow::hideSearchScrollBar);
    connect(m_search_list->verticalScrollBar(), &QScrollBar::rangeChanged,
            this, [this](int, int) { showSearchScrollBar(); });
    connect(m_search_list->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int) { showSearchScrollBar(); });

    connect(ui->editSearch, &QLineEdit::textChanged, this, &MainWindow::runSearch);
    connect(m_search_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item)
    {
        if (!item || item->data(RoleId).toLongLong() <= 0)
            return;
        const auto type = static_cast<ContactType>(item->data(RoleType).toInt());
        const qint64 id = item->data(RoleId).toLongLong();
        const QString name = item->data(RoleName).toString();
        const qint64 local_id = item->data(RoleLocalId).toLongLong();
        hideSearchList();
        ui->editSearch->clear();
        m_chat.open(type, id, name, local_id);
        scrollToBubble(local_id);
    });
    ui->editSearch->installEventFilter(this);
    m_search_list->viewport()->installEventFilter(this);

    setupContactPresenter();
    setupGroupPresenter();
    setupContactsPanel();

    m_title_bar = new WindowTitleBar(QStringLiteral("MyChat"), this);
    m_title_bar->setThemeVisible(true);
    m_title_bar->setGeometry(1, 1, width() - 2, 36);
    m_title_bar->setDark(AppTheme::instance().isDark());
    m_title_bar->raise();
    connect(m_title_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_title_bar, &WindowTitleBar::maximizeRequested, this, [this]()
    {
        if (isMaximized())
            showNormal();
        else
            showMaximized();
        m_title_bar->setMaximized(isMaximized());
    });
    connect(m_title_bar, &WindowTitleBar::closeRequested, this, &QWidget::close);
    connect(m_title_bar, &WindowTitleBar::themeToggleRequested, this, []
    {
        AppTheme::instance().toggle();
    });
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode mode)
    {
        m_title_bar->setDark(mode == AppTheme::Mode::Dark);
        WindowEffects::apply(this, mode == AppTheme::Mode::Dark);
    });

    auto apply_search_theme = [this]()
    {
        const bool dark = AppTheme::instance().isDark();
        ui->editSearch->setStyleSheet(dark
            ? QStringLiteral("QLineEdit { background-color:#2b2d31; color:#e6e7ea;"
                             " border:1px solid #4a4d55; border-radius:6px; padding:4px 8px; }")
            : QStringLiteral("QLineEdit { background-color:#ffffff; color:#222222;"
                             " border:1px solid #d9dde5; border-radius:6px; padding:4px 8px; }"));
        QPalette p = ui->editSearch->palette();
        p.setColor(QPalette::Base, dark ? QColor(0x2b, 0x2d, 0x31) : QColor(Qt::white));
        p.setColor(QPalette::Text, dark ? QColor(0xe6, 0xe7, 0xea) : QColor(0x22, 0x22, 0x22));
        ui->editSearch->setPalette(p);
        ui->editSearch->setAutoFillBackground(true);
    };
    apply_search_theme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [apply_search_theme](AppTheme::Mode)
    {
        apply_search_theme();
    });

    setAcceptDrops(true);
    ui->verticalLayout_4->addStretch(1);

    WindowEffects::apply(this, AppTheme::instance().isDark());

    m_size_grip = new QSizeGrip(this);
    m_size_grip->setFixedSize(18, 18);
    m_size_grip->setCursor(Qt::SizeFDiagCursor);
    m_size_grip->raise();
    QTimer::singleShot(0, this, [this]()
    {
        if (!m_size_grip)
            return;
        m_size_grip->move(width() - 20, height() - 20);
        m_size_grip->setVisible(!isMaximized());
        m_size_grip->raise();
    });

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
        m_contacts.refresh();
        m_groups.refresh(true);
        m_contacts.refreshRequests();
        m_groups.refreshRequests();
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

    // 详情页放到聊天区右侧的无边框浮层里
    m_detail_window = new DetailWindow(this);
    m_detail_window->hide();

    // 群聊详情
    m_group_detail = new GroupDetailWidget(this);
    m_detail_window->addPage(m_group_detail, false);
    connect(m_group_detail, &GroupDetailWidget::backRequested, this, &MainWindow::closeGroupDetail);
    connect(m_group_detail, &GroupDetailWidget::groupNameSubmitted,
            this, &MainWindow::onGroupNameSubmitted);
    connect(m_group_detail, &GroupDetailWidget::groupTitleSubmitted, this,
            [this](const QString &name)
    {
        m_groups.rename(m_detail_group_id, name, m_groups.avatar(m_detail_group_id));
    });
    connect(m_group_detail, &GroupDetailWidget::groupAvatarSubmitted, this,
            [this](const QString &avatar)
    {
        if (!avatar.isEmpty())
            m_groups.rename(m_detail_group_id, m_groups.name(m_detail_group_id), avatar);
    });
    connect(m_group_detail, &GroupDetailWidget::myNicknameSubmitted,
            this, &MainWindow::onMyNicknameSubmitted);
    connect(m_group_detail, &GroupDetailWidget::inviteRequested,
            this, &MainWindow::inviteFriendsToGroup);
    connect(m_group_detail, &GroupDetailWidget::memberClicked,
            this, &MainWindow::showGroupMemberInfo);
    connect(m_group_detail, &GroupDetailWidget::leaveRequested,
            this, &MainWindow::onLeaveGroup);

    m_friend_detail = new FriendDetailWidget(this);
    m_detail_window->addPage(m_friend_detail, false);
    connect(m_friend_detail, &FriendDetailWidget::backRequested,
            this, &MainWindow::closeFriendDetail);
    connect(m_friend_detail, &FriendDetailWidget::deleteRequested,
            this, &MainWindow::onDeleteFriend);
    connect(m_friend_detail, &FriendDetailWidget::settingsRequested,
            this, [this](qint64 uid, const QString &remark, bool muted, bool blocked)
    {
        m_friend_detail->showStatus(QStringLiteral("正在保存..."));
        m_contacts.settings(uid, remark, muted, blocked);
    });

    // 点击详情浮层以外的地方 / 浮层失焦时关闭
    qApp->installEventFilter(this);
    m_detail_window->installEventFilter(this);

    // 输入框的 Ctrl+V 要能识别"剪贴板里是图片"
    ui->editInput->installEventFilter(this);

    ui->btnAvatar->setText(QString());
    ui->btnAvatar->setIcon(Avatar::icon(m_my_info.avatar, 48, m_my_info.nickname));
    ui->btnAvatar->setIconSize(QSize(48, 48));
    ui->labelPlaceHolder->setStyleSheet(QStringLiteral("color:#9aa0a6; font-size:13px;"));
    ui->stackChat->setCurrentIndex(0);
    m_contacts.cacheAvatar(m_my_info.uid, m_my_info.avatar);

    // 导航页按钮：QButtonGroup 负责互斥，ID 直接对应 stackList 的页索引
    m_nav_group = new QButtonGroup(this);
    m_nav_group->setExclusive(true);
    ui->btnChat->setCheckable(true);
    ui->btnContacts->setCheckable(true);
    m_nav_group->addButton(ui->btnChat, 0);
    m_nav_group->addButton(ui->btnContacts, 1);
    ui->btnChat->setChecked(true);
    connect(m_nav_group, &QButtonGroup::idClicked, this, &MainWindow::switchListPage);
    connect(ui->btnChat, &QPushButton::toggled, this, [this](bool) { applyNavIcons(); });
    connect(ui->btnContacts, &QPushButton::toggled, this, [this](bool) { applyNavIcons(); });
    switchListPage(0);

    auto *send_shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), this);
    connect(send_shortcut, &QShortcut::activated, this, &MainWindow::on_btnSend_clicked);
    auto *send_shortcut2 = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Enter")), this);
    connect(send_shortcut2, &QShortcut::activated, this, &MainWindow::on_btnSend_clicked);
    auto *escape_shortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(escape_shortcut, &QShortcut::activated, this, [this]()
    {
        if (m_detail_friend_id > 0)
            closeFriendDetail();
        else if (m_detail_group_id > 0)
            closeGroupDetail();
    });

    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });

    m_typing_timer = new QTimer(this);
    m_typing_timer->setSingleShot(true);
    connect(m_typing_timer, &QTimer::timeout, this, [this]()
    {
        if (m_chat.peerId() <= 0)
            return;
        Protocol::TypingEvent ev;
        ev.peer_type = (m_chat.peerType() == ContactType::Group) ? 1 : 0;
        ev.peer_id = m_chat.peerId();
        ev.typing = false;
        m_sc->sendMessage(Protocol::MessageType::Typing, ev.toJson());
    });

    connect(ui->editInput, &QTextEdit::textChanged, this, [this]()
    {
        if (m_chat.peerId() <= 0 || ui->editInput->toPlainText().isEmpty())
            return;

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_last_typing_ms < 1500)
            return;
        m_last_typing_ms = now;

        Protocol::TypingEvent ev;
        ev.peer_type = (m_chat.peerType() == ContactType::Group) ? 1 : 0;
        ev.peer_id = m_chat.peerId();
        ev.typing = true;
        m_sc->sendMessage(Protocol::MessageType::Typing, ev.toJson());
        m_typing_timer->start(1800);
    });

    ui->scrollMsgs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ui->scrollMsgs->setFrameShape(QFrame::NoFrame);
    ui->scrollMsgs->viewport()->installEventFilter(this);
    ui->scrollMsgs->installEventFilter(this);

    m_scrollbar_hide_timer = new QTimer(this);
    m_scrollbar_hide_timer->setSingleShot(true);
    m_scrollbar_hide_timer->setInterval(1400);
    connect(m_scrollbar_hide_timer, &QTimer::timeout, this, &MainWindow::hideChatScrollBar);

    // 搜索结果跳转定位：布局/滚动范围还在变化时反复校正，稳定后自动失效
    m_bubble_scroll_settle_timer = new QTimer(this);
    m_bubble_scroll_settle_timer->setSingleShot(true);
    m_bubble_scroll_settle_timer->setInterval(120);
    connect(m_bubble_scroll_settle_timer, &QTimer::timeout, this, [this]()
    {
        m_scroll_target_local_id = 0;
    });

    connect(ui->scrollMsgs->verticalScrollBar(), &QScrollBar::rangeChanged,
            this, [this](int, int max)
    {
        if (m_scroll_target_local_id > 0)
            applyPendingBubbleScroll();
        else if (m_stick_to_bottom)
            ui->scrollMsgs->verticalScrollBar()->setValue(max);
        showChatScrollBar();
    });
    connect(ui->scrollMsgs->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int value)
    {
        m_stick_to_bottom = value >= ui->scrollMsgs->verticalScrollBar()->maximum() - 4;
        showChatScrollBar();
    });

    connect(m_sc, &ChatClient::messageReceived, &m_messages, &MessageService::handleMessage);
    connect(&m_messages, &MessageService::sendRequested, m_sc, &ChatClient::sendMessage);
    connect(m_sc, &ChatClient::messageReceived, this, &MainWindow::onMessageReceived);

    ui->listChats->clear();
    m_conversations.clear();

    if (!m_store.open(m_my_info.uid))
        qDebug() << "本地消息库不可用，本次会话不保存历史";
    else
    {
        LocalStore::saveAccountInfo(m_my_info.uid, m_my_info.account,
                                m_my_info.nickname, m_my_info.avatar, m_my_info.signature);
        rebuildConversationsFromStore();
    }

    m_contacts.refresh();
    m_groups.refresh();
    showChatScrollBar();
}

void MainWindow::rebuildConversationsFromStore()
{
    const QList<LocalConversation> convs = m_store.conversationRepo.conversations();   // last_time 降序

    for (int i = convs.size() - 1; i >= 0; --i)
    {
        const LocalConversation &c = convs.at(i);
        const auto type = static_cast<ContactType>(c.peer_type);

        QString name = c.peer_name;
        if (type == ContactType::Group)
        {
            Protocol::GroupInfo g;
            if (m_store.groupRepo.groupInfo(c.peer_id, g) && !g.name.isEmpty())
                name = g.name;
        }
        else
        {
            Protocol::FriendInfo p;
            if (m_store.friendRepo.userProfile(c.peer_id, p))
                name = p.remark.isEmpty()
                           ? (p.nickname.isEmpty() ? p.account : p.nickname)
                           : p.remark;
        }
        if (name.isEmpty())
            name = QStringLiteral("用户 #%1").arg(c.peer_id);

        const QString preview = MessageWidgetFactory::storedPreview(c.last_text);

        ensureConversation(type, c.peer_id, name);
        updateConversationPreview(ChatPresenter::conversationKey(type, c.peer_id), preview,
                                  QDateTime::fromMSecsSinceEpoch(c.last_time).toString("HH:mm"),
                                  c.last_time);
    }
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::onMessageReceived(const Protocol::MessageData &msg)
{
    if (msg.type != Protocol::MessageType::Operation_result)
        return;
    const auto result = Protocol::OperationResult::fromJson(msg.data);
    if (!result || result->ok)
        return;
    m_messages.reject(msg.request_id, result->message);
    QToolTip::showText(QCursor::pos(), result->message, this, QRect(), 3000);
}

// ---------------------------------------------------------------- 消息气泡
int MainWindow::currentBubbleMaxWidth() const
{
    // 行布局左右边距 16、头像 36、头像与气泡间距 8、气泡与弹簧间距 8，
    // 再留一点安全余量，保证气泡不会压到头像区域。
    return qMax(120, ui->scrollMsgs->viewport()->width() - 72);
}

void MainWindow::updateBubbleWidths()
{
    if (m_updating_bubble_widths)
        return;
    m_updating_bubble_widths = true;

    const int maxw = currentBubbleMaxWidth();
    for (int i = 0; i < ui->verticalLayout_4->count(); ++i)
    {
        QLayoutItem *item = ui->verticalLayout_4->itemAt(i);
        if (auto *bubble = item ? qobject_cast<TextBubble *>(item->widget()) : nullptr)
            bubble->setMaxContentWidth(maxw);
    }

    m_updating_bubble_widths = false;
}

TextBubble *MainWindow::addBubble(const QString &from, const QString &text,
                                  bool is_self, const QDateTime &time, int state,
                                  const QString &avatar, int kind, qint64 sender_id)
{
    const MessageWidgetFactory::Options options{
        from, avatar, sender_id, time, is_self,
        state == StateNone ? QString() : stateText(state), currentBubbleMaxWidth()
    };
    auto *bubble = MessageWidgetFactory::create(text, kind, options, ui->verticalLayout_4->parentWidget());
    if (bubble->isImageAttachment())
        m_image_bubbles.insert(bubble->fileId(), bubble);
    if (!is_self && !bubble->fileId().isEmpty())
        m_file_bubbles.insert(bubble->fileId(), bubble);
    connect(bubble, &TextBubble::fileClicked, this,
            [this](const QString &id, const QString &name) {
        m_files.downloadFile(id, LocalStore::downloadFilePath(id, name));
    });

    // 插在尾部弹簧之前；滚到底交给 rangeChanged 处理
    ui->verticalLayout_4->insertWidget(ui->verticalLayout_4->count() - 1, bubble);
    return bubble;
}

void MainWindow::showFailure(const QString &request, const QString &reason)
{
    if (auto *bubble = m_bubble_by_request.take(request))
        bubble->setStatus(reason.isEmpty() ? stateText(-1) : reason);
}

void MainWindow::showState(qint64 id, int state)
{
    if (auto *bubble = m_bubble_by_msg.value(id))
        bubble->setStatus(stateText(state));
}

void MainWindow::showSent(ContactType type, qint64 peer, const LocalMessage &m)
{
    if (auto *bubble = m_bubble_by_request.take(m.request_id))
    {
        bubble->setStatus(stateText(m.state));
        if (type == ContactType::Friend)
            m_bubble_by_msg.insert(m.server_id, bubble);
    }
    if (type == ContactType::Group)
    {
        const QString key = ChatPresenter::conversationKey(type, peer);
        ensureConversation(type, peer, m_groups.name(peer, tr("群 %1").arg(peer)));
        updateConversationPreview(key, MessageWidgetFactory::previewText(m.body, m.kind),
                                  QDateTime::fromMSecsSinceEpoch(m.ts).toString("HH:mm"), m.ts);
    }
}

void MainWindow::showIncoming(ContactType type, qint64 peer, const LocalMessage &m,
                              bool profile_missing, bool active)
{
    const bool group = type == ContactType::Group;
    const QDateTime time = QDateTime::fromMSecsSinceEpoch(m.ts);
    if (!group && peer == m_my_info.uid)
    {
        addBubble(m_my_info.nickname, m.body, false, time, StateNone, m_my_info.avatar, m.kind);
        return;
    }

    QString name = m.sender_name;
    QString avatar = m.sender_avatar;
    if (m.is_self)
    {
        name = m_groups.nickname(peer);
        if (name.isEmpty())
            name = m_my_info.nickname;
        avatar = m_my_info.avatar;
    }
    else if (profile_missing)
    {
        if (group)
            m_groups.requestProfile(peer);
        else
        {
            avatar = m_contacts.avatar(peer);
            m_contacts.requestProfile(peer);
        }
    }
    if (!group)
        updateContactName(type, peer, name);

    const QString key = ChatPresenter::conversationKey(type, peer);
    if (active)
    {
        auto *bubble = addBubble(name, m.body, m.is_self, time, m.is_self ? m.state : StateNone,
                                 avatar, m.kind, m.sender_id);
        if (!group && m.server_id > 0)
            m_bubble_by_msg.insert(m.server_id, bubble);
        if (bubble->isImageAttachment())
            m_files.downloadImage(bubble->fileId());
    }

    ensureConversation(type, peer, group ? m_groups.name(peer, tr("群 %1").arg(peer)) : name);
    updateConversationPreview(key, MessageWidgetFactory::previewText(m.body, m.kind), time.toString("HH:mm"), m.ts);
}

void MainWindow::refreshGroupBubbles(qint64 group_id)
{
    if (m_chat.peerType() != ContactType::Group || m_chat.peerId() != group_id)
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
            name = m_groups.nickname(group_id);
            if (name.isEmpty())
                name = m_my_info.nickname;
            avatar = m_my_info.avatar;
        }
        else if (m_store.groupRepo.groupMemberProfile(group_id, user_id, profile))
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
    if (m_chat.peerType() != ContactType::Friend || m_chat.peerId() != uid)
        return;

    Protocol::FriendInfo profile;
    if (!m_store.friendRepo.userProfile(uid, profile))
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
    m_bubble_by_local.clear();
    m_image_bubbles.clear();
    m_file_bubbles.clear();

    while (ui->verticalLayout_4->count() > 1)
    {
        QLayoutItem *item = ui->verticalLayout_4->takeAt(0);
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
}


QString MainWindow::contactDisplayName(ContactType type, qint64 id) const
{
    if (type == ContactType::Group)
    {
        const QString name = groupDisplayName(id);
        return name.isEmpty() ? QString::number(id) : name;
    }

    const auto it = m_contacts.friends().constFind(id);
    if (it != m_contacts.friends().constEnd())
    {
        const Protocol::FriendInfo &f = it.value();
        if (!f.remark.isEmpty())
            return f.remark;
        if (!f.nickname.isEmpty())
            return f.nickname;
        if (!f.account.isEmpty())
            return f.account;
    }
    return QString::number(id);
}

void MainWindow::updateContactName(ContactType type, qint64 id, const QString &name)
{
    if (name.isEmpty())
        return;

    m_store.conversationRepo.upsertConversation(static_cast<int>(type), id, name);

    const QString key = ChatPresenter::conversationKey(type, id);
    if (QListWidgetItem *conv = m_conversations.value(key, nullptr))
    {
        if (ui->listChats->row(conv) >= 0 && conv->data(RoleName).toString() != name)
        {
            conv->setData(RoleName, name);
            if (auto *w = qobject_cast<ChatItem *>(ui->listChats->itemWidget(conv)))
                w->setName(name);
        }
    }

    if (key == m_chat.currentKey())
        ui->labelChatTitle->setText(name);
}

// ---------------------------------------------------------------- 会话列表

QString MainWindow::groupDisplayName(qint64 group_id) const
{
    return m_groups.displayName(group_id);
}

QListWidgetItem *MainWindow::ensureConversation(ContactType type, qint64 id, const QString &title)
{
    const QString key = ChatPresenter::conversationKey(type, id);

    if (QListWidgetItem *existing = m_conversations.value(key, nullptr))
    {
        if (ui->listChats->row(existing) >= 0)   // 还在列表里就复用
            return existing;
        m_conversations.remove(key);
    }

    QString display_title = title;
    QString avatar_name = m_contacts.avatar(id);

    if (type == ContactType::Friend)
    {
        Protocol::FriendInfo p;
        if (m_store.friendRepo.userProfile(id, p))
        {
            display_title = p.remark.isEmpty()
                                ? (p.nickname.isEmpty() ? p.account : p.nickname)
                                : p.remark;
            avatar_name = p.avatar;
        }
    }
    else
    {
        Protocol::GroupInfo g;
        if (m_store.groupRepo.groupInfo(id, g) && !g.name.isEmpty())
            display_title = g.name;
        if (!g.avatar.isEmpty())
            avatar_name = g.avatar;
        else if (!m_groups.avatar(id).isEmpty())
            avatar_name = m_groups.avatar(id);
    }

    auto *item = new ConversationListItem;
    item->setData(RoleId, id);
    item->setData(RoleType, static_cast<int>(type));
    item->setData(RoleName, display_title);
    item->setSizeHint(QSize(0, 64));

    auto *widget = new ChatItem;
    widget->updateInfo(display_title, QStringLiteral("暂无消息"), QString());
    widget->setAvatar(avatar_name, display_title);
    widget->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    ui->listChats->insertItem(0, item);
    ui->listChats->setItemWidget(item, widget);

    m_conversations.insert(key, item);
    sortConversationList();
    return item;
}

void MainWindow::updateConversationPreview(const QString &key, const QString &text,
                                           const QString &time, qint64 ts)
{
    QListWidgetItem *item = m_conversations.value(key, nullptr);
    if (!item || ui->listChats->row(item) < 0)
        return;

    if (auto *widget = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
        widget->updateInfo(item->data(RoleName).toString(), text, time);

    item->setData(RoleConversationLastTime, ts);
    item->setToolTip(QString());
    sortConversationList();
}

void MainWindow::sortConversationList()
{
    // sortItems 使用 ConversationListItem 的 operator<，这里按最后消息时间降序
    ui->listChats->sortItems(Qt::DescendingOrder);
}

bool MainWindow::isChatPageVisible() const
{
    return ui->stackList->currentIndex() == 0 && ui->stackChat->currentIndex() == 1;
}

bool MainWindow::isFriendMuted(qint64 uid) const
{
    return m_contacts.friends().value(uid).muted;
}

void MainWindow::setUnread(const QString &key, int count)
{
    QListWidgetItem *item = m_conversations.value(key, nullptr);
    if (!item || ui->listChats->row(item) < 0)
        return;

    if (auto *widget = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
        widget->setUnread(count);
}

// ---------------------------------------------------------------- 打开会话

void MainWindow::showConversation(ContactType type, qint64 id, const QString &title,
                                  const QList<LocalMessage> &history)
{
    hideSearchList();
    m_scroll_target_local_id = 0;
    if (m_bubble_scroll_settle_timer)
        m_bubble_scroll_settle_timer->stop();

    if (m_detail_window && m_detail_window->isVisible())
        closeDetailWindow();

    if (type == ContactType::Friend)
        updatePresence(id, m_contacts.online(id));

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

    // 单聊：历史缓存缺失时补拉一次好友资料，快照回来刷新当前气泡
    if (type == ContactType::Friend)
    {
        Protocol::FriendInfo cached_profile;
        if (!m_store.friendRepo.userProfile(id, cached_profile))
            m_contacts.requestProfile(id);
    }

    if (type == ContactType::Group)
        m_groups.prepareConversation(id);

    const bool is_group = type == ContactType::Group;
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
                who = m_groups.nickname(id);
                if (who.isEmpty())
                    who = m_my_info.nickname;
            }
            else if (m.sender_id > 0
                     && m_store.groupRepo.groupMemberProfile(id, m.sender_id, profile))
            {
                who = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
                if (who.isEmpty())
                    who = profile.account;
                avatar = profile.avatar;
            }
        }
        else if (!m.is_self && m.sender_id > 0
                 && m_store.friendRepo.userProfile(m.sender_id, friend_profile))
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
            avatar = m_contacts.avatar(m.sender_id > 0 ? m.sender_id : id);

        TextBubble *bubble = addBubble(who, m.body,
                                       m.is_self, QDateTime::fromMSecsSinceEpoch(m.ts),
                                       m.is_self ? display_state : StateNone,
                                       avatar, m.kind,
                                       m.sender_id > 0 ? m.sender_id
                                                       : (m.is_self ? m_my_info.uid : 0));
        if (bubble)
            m_bubble_by_local.insert(m.local_id, bubble);
        if (bubble && m.server_id > 0 && !is_group)
            m_bubble_by_msg.insert(m.server_id, bubble);

        // 重试期间重新打开会话：把“发送中”气泡重新挂回 request_id，
        // 这样随后到达的回执/失败状态还能更新它
        if (bubble && m.is_self && m.state == 0 && !m.request_id.isEmpty())
            m_bubble_by_request.insert(m.request_id, bubble);


        if (bubble->isImageAttachment())
            m_files.downloadImage(bubble->fileId());

        // 重新登录后校验历史文件消息：缓存标记为已下载但文件不在了，
        // 就把状态清掉重新显示下载按钮；Download 目录下已有文件则直接恢复已下载状态。
        if (!m.is_self && !bubble->fileId().isEmpty())
        {
            const QString fname = bubble->fileName();
            const QString fid = bubble->fileId();
            QString path = m.file_path;
            if (path.isEmpty() || !QFile::exists(path))
            {
                const QString candidate = LocalStore::downloadFilePath(fid, fname);
                if (QFile::exists(candidate))
                    path = candidate;
            }

            if (!path.isEmpty() && QFile::exists(path))
            {
                bubble->setFileDownloaded();
                if (m_store.isOpen() && (!m.file_downloaded || m.file_path != path))
                    m_store.messageRepo.markFileDownloaded(fid, path);
            }
            else if (m.file_downloaded && m_store.isOpen())
            {
                m_store.messageRepo.clearFileDownloaded(fid);
            }
        }
    }

    QListWidgetItem *item = ensureConversation(type, id, title);   // 有就复用，没有才新建
    ui->listChats->setCurrentItem(item);
    ui->listChats->scrollToItem(item);

    ui->labelChatTitle->setText(title);
    if (type == ContactType::Friend)
        updatePresence(id, m_contacts.online(id));
    ui->stackChat->setCurrentIndex(1);
    if (!m_list_width_customized)
        setListColumnWidth(ChatListWidth);   // 用户没拖过把手时，回到聊天页恢复默认窄宽度
    ui->stackList->setCurrentIndex(0);
    // 从通信录点好友/群进入会话时，也把左侧导航切回“消息”
    if (!ui->btnChat->isChecked())
        ui->btnChat->setChecked(true);
    ui->editInput->clear();
    ui->editInput->setFocus();
}

void MainWindow::on_listChats_itemClicked(QListWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsEnabled))
        return;

    const auto type = static_cast<ContactType>(item->data(RoleType).toInt());
    const qint64 id = item->data(RoleId).toLongLong();
    m_chat.open(type, id, item->data(RoleName).toString());
}

void MainWindow::setupContactPresenter()
{
    connect(m_sc, &ChatClient::messageReceived, &m_contacts, &ContactPresenter::handleMessage);
    connect(&m_contacts, &ContactPresenter::changed, this, &MainWindow::refreshContactsPanel);
    connect(&m_contacts, &ContactPresenter::typing, this, &MainWindow::showTyping);
    connect(&m_contacts, &ContactPresenter::presence, this, [this](qint64 uid, bool online) {
        updatePresence(uid, online);
        if (m_group_members.contains(uid))
        {
            m_group_members[uid].online = online;
            if (m_detail_group_id > 0)
                m_group_detail->setMemberPresence(uid, online);
        }
    });
    connect(&m_contacts, &ContactPresenter::listReady, this,
            [this](const QList<Protocol::FriendInfo> &friends, const QSet<qint64> &added) {
        if (m_chat.peerType() == ContactType::Friend && m_chat.peerId() > 0)
            refreshFriendBubbles(m_chat.peerId());
        for (const auto &f : friends)
        {
            const auto key = ChatPresenter::conversationKey(ContactType::Friend, f.id);
            const auto name = contactDisplayName(ContactType::Friend, f.id);
            if (added.contains(f.id) && !m_conversations.contains(key))
            {
                ensureConversation(ContactType::Friend, f.id, name);
                updateConversationPreview(key, {}, {}, 0);
            }
            if (auto *item = m_conversations.value(key))
            {
                updateContactName(ContactType::Friend, f.id, name);
                if (auto *w = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
                    w->setAvatar(f.avatar, name);
            }
        }
    });
    connect(&m_contacts, &ContactPresenter::removed, this,
            [this](qint64 uid, bool ok, const QString &error) {
        if (m_detail_friend_id == uid)
        {
            if (ok)
                closeFriendDetail();
            else
            {
                m_friend_detail->setDeleteEnabled(true);
                m_friend_detail->showStatus(error, true);
            }
        }
        QToolTip::showText(QCursor::pos(), ok ? tr("已删除好友") : error, this, QRect(), 3000);
    });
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
        ui->btnAvatar->setIcon(Avatar::icon(r.avatar, 48, r.nickname));
        QToolTip::showText(QCursor::pos(), tr("资料已更新"), this, QRect(), 2500);
    });
    connect(&m_contacts, &ContactPresenter::profileReady, this,
            [this](const Protocol::FriendInfo &f) {
        const auto name = f.remark.isEmpty() ? (f.nickname.isEmpty() ? f.account : f.nickname) : f.remark;
        if (m_contacts.friends().contains(f.id))
            updateContactName(ContactType::Friend, f.id, name);
        const auto key = ChatPresenter::conversationKey(ContactType::Friend, f.id);
        if (auto *item = m_conversations.value(key))
            if (auto *w = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
                w->setAvatar(f.avatar, name);
        refreshFriendBubbles(f.id);
        updatePresence(f.id, m_contacts.online(f.id));
        if (m_detail_friend_id == f.id)
        {
            m_friend_detail->setFriend(f.id, f.account, name, f.avatar);
            m_friend_detail->setProfileDetails(f.signature, f.remark, f.muted, f.blocked);
            m_detail_window->reposition(ui->scrollMsgs);
        }
    });
    connect(&m_contacts, &ContactPresenter::settingsSaved, this,
            [this](const Protocol::FriendSettingsResult &r) {
        if (r.ok)
        {
            if (r.muted)
                m_chat.clearUnread(ChatPresenter::conversationKey(ContactType::Friend, r.uid));
            updateContactName(ContactType::Friend, r.uid, contactDisplayName(ContactType::Friend, r.uid));
        }
        if (m_detail_friend_id == r.uid)
            m_friend_detail->showStatus(r.ok ? tr("好友设置已保存") : r.err, !r.ok);
    });
}

void MainWindow::setupGroupPresenter()
{
    connect(m_sc, &ChatClient::messageReceived, &m_groups, &GroupPresenter::handleMessage);
    connect(&m_groups, &GroupPresenter::changed, this, &MainWindow::refreshContactsPanel);
    connect(&m_groups, &GroupPresenter::status, this, [this](qint64 id, const QString &text, bool error) {
        if (m_detail_group_id == id && id > 0)
            m_group_detail->showStatus(text, error);
    });
    connect(&m_groups, &GroupPresenter::notice, this, [this](const QString &text) {
        if (!text.isEmpty())
            QToolTip::showText(QCursor::pos(), text, this, QRect(), 3000);
    });
    connect(&m_groups, &GroupPresenter::created, this, [this](const Protocol::GroupCreateResult &r) {
        if (r.ok)
            m_chat.open(ContactType::Group, r.group_id, r.name);
        else
            QMessageBox::information(this, tr("创建群聊失败"), r.err);
    });
    connect(&m_groups, &GroupPresenter::listReady, this, [this](const QList<Protocol::GroupInfo> &groups) {
        for (const auto &g : groups)
        {
            if (m_conversations.contains(ChatPresenter::conversationKey(ContactType::Group, g.group_id)))
                updateContactName(ContactType::Group, g.group_id, groupDisplayName(g.group_id));
            if (m_detail_group_id == g.group_id)
            {
                m_group_detail->setGroupRemark(m_groups.remark(g.group_id));
                m_groups.requestProfile(g.group_id);
            }
        }
    });
    connect(&m_groups, &GroupPresenter::membersReady, this,
            [this](const Protocol::GroupMemberListResult &r) {
        for (const auto &member : r.members)
            if (!member.avatar.isEmpty())
                m_contacts.cacheAvatar(member.user_id, member.avatar);
        if (m_detail_group_id == r.group_id)
        {
            m_group_members.clear();
            for (const auto &member : r.members)
                m_group_members.insert(member.user_id, member);
            m_group_detail->setGroupInfo(r.group_name, r.owner_id, r.members.size(), r.group_avatar);
            m_group_detail->setMembers(r.members);
            m_group_detail->setMyNickname(m_groups.nickname(r.group_id, m_my_info.nickname));
            m_detail_window->reposition(ui->scrollMsgs);
        }
        refreshGroupBubbles(r.group_id);
    });
    connect(&m_groups, &GroupPresenter::departed, this, [this](qint64 id, bool dissolved) {
        if (m_detail_group_id == id)
        {
            m_group_members.clear();
            closeGroupDetail();
        }
        QToolTip::showText(QCursor::pos(), dissolved ? tr("群聊已解散") : tr("已退出群聊"), this, QRect(), 3000);
    });
    connect(&m_groups, &GroupPresenter::infoChanged, this, [this](qint64 id) {
        updateContactName(ContactType::Group, id, groupDisplayName(id));
        if (m_detail_group_id == id)
        {
            const auto g = m_groups.info(id);
            m_group_detail->setGroupInfo(g.name, g.owner_id, g.member_count, g.avatar);
        }
    });
    connect(&m_groups, &GroupPresenter::nicknameError, this, [this](qint64 id, const QString &error) {
        if (m_detail_group_id == id)
            m_group_detail->setMyNicknameError(error);
    });
    connect(&m_groups, &GroupPresenter::nicknameSaving, this, [this](qint64 id) {
        if (m_detail_group_id == id)
            m_group_detail->setMyNicknameHint(tr("正在保存…"));
    });
    connect(&m_groups, &GroupPresenter::nicknameSaved, this, [this](qint64 id, const QString &name) {
        if (m_detail_group_id == id)
        {
            m_group_detail->setMyNickname(name);
            m_group_detail->endMyNicknameEdit();
        }
    });
}

void MainWindow::setupContactsPanel()
{
    m_contacts_panel = new ContactsPanel(ui->page_3);
    ui->verticalLayout_contacts->addWidget(m_contacts_panel, 1);

    connect(m_contacts_panel, &ContactsPanel::friendActivated, this, [this](qint64 uid)
    {
        m_chat.open(ContactType::Friend, uid,
                         contactDisplayName(ContactType::Friend, uid));
    });
    connect(m_contacts_panel, &ContactsPanel::groupActivated, this, [this](qint64 group_id)
    {
        m_chat.open(ContactType::Group, group_id, groupDisplayName(group_id));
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

void MainWindow::updatePresence(qint64 uid, bool online)
{
    if (uid <= 0)
        return;

    if (m_chat.peerType() == ContactType::Friend && m_chat.peerId() == uid)
        ui->labelChatTitle->setText(QStringLiteral("%1（%2）")
                                        .arg(contactDisplayName(ContactType::Friend, uid),
                                             online ? QStringLiteral("在线") : QStringLiteral("离线")));
}

void MainWindow::showTyping(qint64 uid, int peer_type, qint64 peer_id, bool typing)
{
    if (!typing)
        return;

    if (peer_type == 0)
    {
        if (m_chat.peerType() == ContactType::Friend && m_chat.peerId() == uid)
        {
            const QString name = contactDisplayName(ContactType::Friend, uid);
            ui->labelChatTitle->setText(QStringLiteral("%1（正在输入...）").arg(name));
        }
        QTimer::singleShot(2500, this, [this, uid]()
        {
            if (m_chat.peerType() != ContactType::Friend || m_chat.peerId() != uid)
                return;
            const QString name = contactDisplayName(ContactType::Friend, uid);
            const bool online = m_contacts.online(uid);
            ui->labelChatTitle->setText(QStringLiteral("%1（%2）")
                                            .arg(name, online ? QStringLiteral("在线")
                                                              : QStringLiteral("离线")));
        });
        return;
    }

    if (m_chat.peerType() == ContactType::Group && m_chat.peerId() == peer_id)
    {
        Protocol::GroupMemberInfo profile;
        QString name = QStringLiteral("有人");
        if (m_store.groupRepo.groupMemberProfile(peer_id, uid, profile))
            name = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
        ui->labelChatTitle->setText(QStringLiteral("%1（%2 正在输入...）")
                                        .arg(m_groups.name(peer_id), name));

        QTimer::singleShot(2500, this, [this, peer_id]()
        {
            if (m_chat.peerType() == ContactType::Group && m_chat.peerId() == peer_id)
                ui->labelChatTitle->setText(m_groups.name(peer_id));
        });
    }
}

// ---------------------------------------------------------------- 本地消息搜索

void MainWindow::runSearch(const QString &text)
{
    if (!m_search_list)
        return;

    const QString keyword = text.trimmed();
    if (keyword.isEmpty())
    {
        hideSearchList();
        return;
    }

    const auto results = m_search.search(keyword);
    m_search_list->clear();

    if (results.isEmpty())
    {
        // 无结果时的占位项
        auto *item = new QListWidgetItem;
        item->setFlags(Qt::NoItemFlags);
        item->setSizeHint(QSize(0, 64));

        auto *empty = new QLabel(QStringLiteral("查找结果为空"), m_search_list);
        empty->setObjectName(QStringLiteral("labelSearchEmpty"));
        empty->setAlignment(Qt::AlignCenter);
        empty->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        m_search_list->addItem(item);
        m_search_list->setItemWidget(item, empty);
    }
    else
    {
        // 每条搜索结果都重新构造一个 QListWidgetItem，
        // 并用 chatitem.ui 新建一个 ChatItem 作为它的列表项控件（不使用会话列表里的旧控件）
        for (const auto &r : results)
        {
            auto *item = new QListWidgetItem;
            item->setData(RoleId, r.peer_id);
            item->setData(RoleType, r.peer_type);
            item->setData(RoleName, r.name);
            item->setData(RoleLocalId, r.local_id);
            item->setSizeHint(QSize(0, 64));

            auto *widget = new ChatItem;
            widget->updateInfo(r.name, r.summary, r.time);
            widget->setAvatar(r.avatar, r.name);
            widget->setAttribute(Qt::WA_TransparentForMouseEvents, true);

            m_search_list->addItem(item);
            m_search_list->setItemWidget(item, widget);
        }
    }

    updateSearchListGeometry();
    m_search_list->show();
    m_search_list->raise();

    // 列表内高度/滚动范围在显示后才会结算，下一轮事件循环再决定滚动条
    QTimer::singleShot(0, this, [this]()
    {
        if (!m_search_list || !m_search_list->isVisible())
            return;

        QScrollBar *bar = m_search_list->verticalScrollBar();
        if (bar->maximum() <= 0)
        {
            bar->hide();
            if (m_search_scrollbar_hide_timer)
                m_search_scrollbar_hide_timer->stop();
        }
        else
        {
            showSearchScrollBar();
        }
    });
}

void MainWindow::hideSearchList()
{
    if (m_search_scrollbar_hide_timer)
        m_search_scrollbar_hide_timer->stop();
    if (!m_search_list)
        return;

    m_search_list->verticalScrollBar()->hide();
    m_search_list->hide();
    m_search_list->clear();
}

void MainWindow::updateSearchListGeometry()
{
    if (!m_search_list)
        return;

    // 宽度固定为左侧列表列宽，高度按列表项总高增长；但不能越过主窗口下边界
    const QPoint anchor = ui->editSearch->mapTo(this,
                                                QPoint(0, ui->editSearch->height() + 4));
    int width = ui->stackList->width();
    if (width <= 0)
        width = ChatListWidth;

    int content_height = 0;
    for (int i = 0; i < m_search_list->count(); ++i)
    {
        const QListWidgetItem *item = m_search_list->item(i);
        content_height += item->sizeHint().height();
    }

    // 下方给阴影留出空间，避免光晕被主窗口下边界裁掉
    const int max_height = qMax(0, height() - anchor.y() - 20);
    const int list_height = qMin(content_height, max_height);
    // 整体右移 15px：避免浮层左边缘与下方会话项重合
    const int list_x = anchor.x() + 15;
    m_search_list->setFixedWidth(width);
    m_search_list->setFixedHeight(list_height);
    m_search_list->move(list_x, anchor.y());
}

void MainWindow::showSearchScrollBar()
{
    if (!m_search_list || !m_search_list->isVisible())
        return;

    QScrollBar *bar = m_search_list->verticalScrollBar();
    if (bar->maximum() <= 0)   // 当前高度装得下全部结果，不需要滚动条
    {
        bar->hide();
        if (m_search_scrollbar_hide_timer)
            m_search_scrollbar_hide_timer->stop();
        return;
    }

    bar->setVisible(true);
    if (m_search_scrollbar_hide_timer)
        m_search_scrollbar_hide_timer->start();
}

void MainWindow::hideSearchScrollBar()
{
    if (!m_search_list)
        return;

    QScrollBar *bar = m_search_list->verticalScrollBar();
    if (bar->maximum() <= 0)
    {
        bar->hide();
        return;
    }
    if (bar->isSliderDown() || bar->underMouse())
    {
        if (m_search_scrollbar_hide_timer)
            m_search_scrollbar_hide_timer->start(800);
        return;
    }
    bar->hide();
}

void MainWindow::scrollToBubble(qint64 local_id)
{
    if (local_id <= 0 || !m_bubble_by_local.contains(local_id))
        return;

    if (TextBubble *bubble = m_bubble_by_local.value(local_id, nullptr))
        bubble->flashHighlight();

    // 不要跟随底部；等本轮布局结算后再定位到目标气泡
    m_scroll_target_local_id = local_id;
    m_stick_to_bottom = false;

    // 立即尝试一次；如果这时滚动范围还没结算完，后面的 rangeChanged 会继续校正
    applyPendingBubbleScroll();
    QTimer::singleShot(0, this, [this, local_id]()
    {
        if (m_scroll_target_local_id == local_id)
            applyPendingBubbleScroll();
    });
}

void MainWindow::applyPendingBubbleScroll()
{
    if (m_scroll_target_local_id <= 0)
        return;

    TextBubble *bubble = m_bubble_by_local.value(m_scroll_target_local_id, nullptr);
    if (!bubble)
        return;

    if (QLayout *message_layout = ui->scrollAreaWidgetContents->layout())
        message_layout->activate();

    QScrollBar *bar = ui->scrollMsgs->verticalScrollBar();
    if (bar->maximum() <= 0)
    {
        // 滚动范围还没出来，保持待定位状态，等 rangeChanged 再次触发
        if (m_bubble_scroll_settle_timer)
            m_bubble_scroll_settle_timer->start();
        return;
    }

    const int y = bubble->mapTo(ui->scrollAreaWidgetContents, QPoint(0, 0)).y();
    const int target = qBound(bar->minimum(), y - 8, bar->maximum());
    m_stick_to_bottom = false;
    bar->setValue(target);
    showChatScrollBar();

    // 布局可能还会触发几次 rangeChanged；等范围稳定一段时间后再清除目标
    if (m_bubble_scroll_settle_timer)
        m_bubble_scroll_settle_timer->start();
}

void MainWindow::showChatScrollBar()
{
    if (!m_scrollbar_hide_timer)
        return;

    QScrollBar *bar = ui->scrollMsgs->verticalScrollBar();
    bar->setVisible(true);
    m_scrollbar_hide_timer->start();
}

void MainWindow::hideChatScrollBar()
{
    QScrollBar *bar = ui->scrollMsgs->verticalScrollBar();
    if (bar->isSliderDown() || bar->underMouse())
    {
        m_scrollbar_hide_timer->start(800);
        return;
    }
    bar->hide();
}

void MainWindow::applyTheme()
{
    const AppTheme &t = AppTheme::instance();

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

    if (m_detail_window)
    {
        m_detail_window->setStyleSheet(QStringLiteral(
            "QWidget#detailWindow { background:%1; border:1px solid %2; }")
            .arg(t.css(t.cardBg()), t.css(t.borderColor())));
        WindowEffects::apply(m_detail_window, t.isDark(), false);
    }

    ui->scrollMsgs->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
    ui->listChats->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());

    if (m_main_splitter)
    {
        // QSplitterHandle 只作为不可见的拖拽热区，悬停/按下都不画颜色条
        m_main_splitter->setStyleSheet(QStringLiteral(
            "QSplitter#mainSplitter { background:transparent; }"
            "QSplitter#mainSplitter::handle { background:transparent; }"));
    }

    if (m_search_list)
    {
        // 浅灰色底 + 阴影，让结果浮层从主窗口白色背景里区分出来
        const QColor search_bg = t.isDark() ? QColor(0x33, 0x35, 0x3b)
                                            : QColor(0xee, 0xf0, 0xf3);
        m_search_list->setStyleSheet(QStringLiteral(
            "QListWidget#listSearch { background:%1; border:none; outline:0; }"
            "QLabel#labelSearchEmpty { color:%2; font-size:12px; }")
            .arg(t.css(search_bg), t.css(t.textSecondary())));
        m_search_list->viewport()->setStyleSheet(
            QStringLiteral("background:%1;").arg(t.css(search_bg)));
        m_search_list->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());

        if (auto *shadow = qobject_cast<QGraphicsDropShadowEffect *>(m_search_list->graphicsEffect()))
            shadow->setColor(QColor(0, 0, 0, t.isDark() ? 150 : 70));
    }

    if (m_btn_chat_more)
        m_btn_chat_more->setStyleSheet(QStringLiteral(
            "QToolButton { border:none; background:transparent; color:%1;"
            " font-size:18px; font-weight:bold; padding-bottom:8px; }"
            "QToolButton:hover { background:%2; border-radius:6px; }")
            .arg(t.css(t.textSecondary()), t.css(t.hoverBg())));

    ui->labelPlaceHolder->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                                            .arg(t.css(t.textSecondary())));

    if (m_emoji_panel)
    {
        m_emoji_panel->setStyleSheet(QStringLiteral(
            "QWidget#emojiPanel { background:%1; border:1px solid %2; border-radius:8px; }"
            "QScrollArea#emojiScroll { border:none; background:transparent; }"
            "QWidget#emojiContent { background:transparent; }"
            "QToolButton { border:none; background:transparent; }"
            "QToolButton:hover { background:%3; border-radius:5px; }"
            "QScrollBar:vertical { background:transparent; width:7px; margin:2px; }"
            "QScrollBar::handle:vertical { background:%4; border-radius:3px; min-height:24px; }"
            "QScrollBar::handle:vertical:hover { background:%5; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }")
            .arg(t.css(t.panelBg()), t.css(t.borderColor()), t.css(t.hoverBg()),
                 t.css(t.textSecondary().lighter(135)),
                 t.css(t.textSecondary())));
    }

    applyNavIcons();
}

void MainWindow::applyNavIcons()
{
    const AppTheme &t = AppTheme::instance();
    const QColor color = t.textSecondary();
    const QColor selected_color = t.success();

    const QString nav_style = QStringLiteral(
        "QPushButton { border:none; background:transparent; }"
        "QPushButton:hover { background:%1; border-radius:8px; }"
        "QPushButton:checked { background:transparent; }")
        .arg(t.css(t.hoverBg()));

    const QList<QPushButton *> nav_buttons = {
        ui->btnChat, ui->btnContacts, ui->btnSettings
    };
    for (QPushButton *b : nav_buttons)
    {
        if (!b)
            continue;
        b->setText(QString());
        b->setMinimumSize(48, 48);
        b->setMaximumSize(48, 48);
        b->setIconSize(QSize(26, 26));
        b->setStyleSheet(nav_style);
    }

    auto set_nav_icon = [&](QPushButton *b, const QIcon &icon)
    {
        const QIcon::Mode mode = b->isChecked() ? QIcon::Selected : QIcon::Normal;
        b->setIcon(QIcon(icon.pixmap(48, 48, mode)));
        b->update();
    };

    set_nav_icon(ui->btnChat, NavIcons::chat(color, selected_color));
    ui->btnChat->setToolTip(QStringLiteral("聊天"));
    set_nav_icon(ui->btnContacts, NavIcons::contacts(color, selected_color));
    ui->btnContacts->setToolTip(QStringLiteral("通讯录"));

    ui->btnAvatar->setMinimumSize(48, 48);
    ui->btnAvatar->setMaximumSize(48, 48);
    ui->btnAvatar->setIconSize(QSize(42, 42));
    ui->btnAvatar->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:transparent; border-radius:8px; }"
        "QPushButton:hover { background:%1; }").arg(t.css(t.hoverBg())));

    set_nav_icon(ui->btnSettings, NavIcons::settings(color, selected_color));
    ui->btnSettings->setToolTip(QStringLiteral("设置"));
}

void MainWindow::setListColumnWidth(int list_width)
{
    if (!m_main_splitter || !m_left_panel || !ui->stackList)
        return;

    const QList<int> sizes = m_main_splitter->sizes();
    if (sizes.size() < 2)
        return;

    const int total = sizes.at(0) + sizes.at(1);
    if (total <= 0)
        return;

    // 导航列宽 = 会话列表列在左侧面板内的起始 x
    const int nav_width = ui->stackList->mapTo(m_left_panel, QPoint(0, 0)).x();
    const int target_left = qBound(0, nav_width + list_width, total);
    if (sizes.at(0) == target_left)
        return;

    m_main_splitter->setSizes({target_left, total - target_left});
}

void MainWindow::switchListPage(int index)
{
    const int width = (index == 1) ? ContactsWidth : ChatListWidth;
    if (!m_list_width_customized)
        setListColumnWidth(width);
    ui->stackList->setCurrentIndex(index);
    applyNavIcons();

    if (index == 1)
    {
        if (m_detail_window && m_detail_window->isVisible())
            closeDetailWindow();
        // 通信录页右侧显示空会话占位页，而不是停留在上一个聊天页面
        ui->stackChat->setCurrentIndex(0);
        refreshContactsPanel();
        m_contacts.refreshRequests();
        m_groups.refreshRequests();
    }
    else
    {
        // 回到消息页时恢复当前会话；没有打开的会话就继续显示占位页
        const bool has_conversation = !m_chat.currentKey().isEmpty();
        ui->stackChat->setCurrentIndex(has_conversation ? 1 : 0);
        m_chat.resume();
    }

    // 列宽变化要等布局结束后才能体现到搜索结果浮层上
    QTimer::singleShot(0, this, [this]()
    {
        if (m_search_list && m_search_list->isVisible())
            updateSearchListGeometry();
    });
}

void MainWindow::on_btnQuickAdd_clicked()
{
    if (m_quick_add_menu)
    {
        m_quick_add_menu->close();
        m_quick_add_menu->deleteLater();
        m_quick_add_menu = nullptr;
    }

    const AppTheme &t = AppTheme::instance();
    auto *menu = new QWidget(this, Qt::Popup);
    menu->setObjectName(QStringLiteral("quickAddMenu"));
    menu->setFixedSize(160, 86);
    menu->setStyleSheet(QStringLiteral(
        "QWidget#quickAddMenu { background:%1; border:1px solid %2; border-radius:8px; }"
        "QPushButton { border:none; background:transparent; color:%3; text-align:left;"
        " padding:7px 12px; border-radius:6px; font-size:13px; }"
        "QPushButton:hover { background:%4; }")
        .arg(t.css(t.panelBg()), t.css(t.borderColor()),
             t.css(t.textPrimary()), t.css(t.hoverBg())));

    auto *layout = new QVBoxLayout(menu);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(2);

    auto *create = new QPushButton(QStringLiteral("创建群聊"), menu);
    auto *add = new QPushButton(QStringLiteral("添加好友"), menu);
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
    const QPoint pos = ui->btnQuickAdd->mapToGlobal(QPoint(0, ui->btnQuickAdd->height() + 4));
    menu->move(pos);
    menu->show();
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

void MainWindow::on_btnChat_clicked()
{
    switchListPage(0);
}

void MainWindow::on_btnContacts_clicked()
{
    switchListPage(1);
}

// ---------------------------------------------------------------- 添加好友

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
    if (m_chat.peerId() <= 0)
        return;

    // 发送新消息时以最新消息为准，取消尚未完成的搜索跳转定位
    m_scroll_target_local_id = 0;
    if (m_bubble_scroll_settle_timer)
        m_bubble_scroll_settle_timer->stop();

    m_stick_to_bottom = true;
    m_chat.send(body, kind);
}

void MainWindow::showOutgoing(const LocalMessage &m)
{
    const QDateTime time = QDateTime::fromMSecsSinceEpoch(m.ts);
    QString name = m_chat.peerType() == ContactType::Group
                       ? m_groups.nickname(m_chat.peerId()) : QString();
    if (name.isEmpty())
        name = m_my_info.nickname;
    auto *bubble = addBubble(name, m.body, true, time, m.state, m_my_info.avatar, m.kind, m.sender_id);
    if (!m.request_id.isEmpty())
        m_bubble_by_request.insert(m.request_id, bubble);
    updateConversationPreview(m_chat.currentKey(), MessageWidgetFactory::previewText(m.body, m.kind), time.toString("HH:mm"), m.ts);
}

void MainWindow::on_btnImage_clicked()
{
    if (m_chat.peerId() <= 0)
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

    // 尺寸超过上限的图片按文件发送，不进入实时图片渲染流程。
    if (img.width() > kMaxInlineImageEdge || img.height() > kMaxInlineImageEdge)
    {
        m_files.uploadFile(m_chat.currentKey(), path, true);
        return;
    }

    sendImage(img);
}

void MainWindow::showDownloadedImage(const QString &id, const QByteArray &bytes)
{
    // 自己发给自己的图片可能同时对应左右两个气泡。
    for (auto *bubble : m_image_bubbles.values(id))
        bubble->setImageBytes(bytes);
}

void MainWindow::setupFileTransfers()
{
    connect(m_sc, &ChatClient::messageReceived, &m_files, &FileTransferService::handleMessage);
    connect(m_sc, &ChatClient::connectionLost, &m_files, &FileTransferService::cancelAll);
    connect(&m_files, &FileTransferService::failed, this, [this](const QString &reason) {
        QMessageBox::warning(this, tr("文件传输"), reason);
    });
    connect(&m_files, &FileTransferService::uploaded, this,
            [this](const QString &conversation, const QJsonObject &meta, const QByteArray &bytes) {
        if (conversation != m_chat.currentKey() || conversation.isEmpty())
        {
            QMessageBox::warning(this, tr("文件传输"), tr("会话已切换，文件未发送。请返回原会话重新发送。"));
            return;
        }

        const QString body = QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact));
        sendMessageBody(body, 2);
        showDownloadedImage(meta["id"].toString(), bytes);
    });
    connect(&m_files, &FileTransferService::imageReady, this, &MainWindow::showDownloadedImage);
    connect(&m_files, &FileTransferService::fileReady, this,
            [this](const QString &id, const QString &path) {
        if (m_store.isOpen())
            m_store.messageRepo.markFileDownloaded(id, path);
        if (auto *bubble = m_file_bubbles.value(id))
            bubble->setFileDownloaded();
    });
}

void MainWindow::sendImage(QImage img)
{
    if (img.isNull() || m_chat.peerId() <= 0)
        return;

    // 超过尺寸上限：以文件形式发送，客户端不把它渲染成图片。
    if (img.width() > kMaxInlineImageEdge || img.height() > kMaxInlineImageEdge)
    {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!img.save(&buffer, "PNG"))
        {
            QMessageBox::warning(this, QStringLiteral("发送图片"),
                                 QStringLiteral("无法保存这张图片"));
            return;
        }
        m_files.uploadBytes(m_chat.currentKey(), QStringLiteral("图片_%1.png")
                            .arg(QDateTime::currentDateTime().toString("HHmmss")),
                        bytes, true);
        return;
    }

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

    m_files.uploadBytes(m_chat.currentKey(), QStringLiteral("图片_%1.jpg")
                        .arg(QDateTime::currentDateTime().toString("HHmmss")),
                    bytes, false);
}

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (result && (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG"))
    {
        MSG *msg = static_cast<MSG *>(message);
        if (msg && msg->message == WM_NCHITTEST && !isMaximized() && !isFullScreen())
        {
            RECT rect;
            if (GetWindowRect(msg->hwnd, &rect))
            {
                const int x = GET_X_LPARAM(msg->lParam);
                const int y = GET_Y_LPARAM(msg->lParam);

                // 只在窗口矩形内判断；边框宽度按 DPI 缩放
                if (x >= rect.left && x < rect.right
                    && y >= rect.top && y < rect.bottom)
                {
                    const int border = qMax(4, qRound(6 * devicePixelRatioF()));
                    const bool left = x < rect.left + border;
                    const bool right = x >= rect.right - border;
                    const bool top = y < rect.top + border;
                    const bool bottom = y >= rect.bottom - border;

                    LRESULT hit = 0;
                    if (top && left)
                        hit = HTTOPLEFT;
                    else if (top && right)
                        hit = HTTOPRIGHT;
                    else if (bottom && left)
                        hit = HTBOTTOMLEFT;
                    else if (bottom && right)
                        hit = HTBOTTOMRIGHT;
                    else if (left)
                        hit = HTLEFT;
                    else if (right)
                        hit = HTRIGHT;
                    else if (top)
                        hit = HTTOP;
                    else if (bottom)
                        hit = HTBOTTOM;

                    if (hit != 0)
                    {
                        *result = static_cast<qintptr>(hit);
                        return true;
                    }
                }
            }
        }
    }
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
    Q_UNUSED(result);
#endif

    return QWidget::nativeEvent(eventType, message, result);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // Frameless 窗口在部分 Windows/Qt 组合下拿不到原生缩放循环，
    // 这里再提供一套基于鼠标事件的边缘缩放兜底。
    if (m_detail_window && m_detail_window->isVisible())
    {
        if (event->type() == QEvent::MouseButtonPress)
        {
            auto *clicked = qobject_cast<QWidget *>(watched);
            bool resize_click = false;
            if (m_size_grip
                && (clicked == m_size_grip || (clicked && m_size_grip->isAncestorOf(clicked))))
            {
                resize_click = true;
            }
            if (auto *me = dynamic_cast<QMouseEvent *>(event))
            {
                const QPoint local = mapFromGlobal(me->globalPosition().toPoint());
                const int edge = 10;
                if (local.x() >= 0 && local.x() < width()
                    && local.y() >= 0 && local.y() < height()
                    && (local.x() < edge || local.x() > width() - edge
                        || local.y() < edge || local.y() > height() - edge))
                {
                    resize_click = true;
                }
            }
            if (!resize_click && clicked && !m_detail_window->isAncestorOf(clicked)
                && clicked->window() != m_detail_window
                && !qobject_cast<QDialog *>(clicked->window()))
            {
                closeDetailWindow();
            }
        }
    }

    if (watched == this && m_detail_window && m_detail_window->isVisible()
        && (event->type() == QEvent::Move || event->type() == QEvent::Resize))
    {
        m_detail_window->reposition(ui->scrollMsgs);
    }

    // 点击搜索框/结果列表以外的地方关闭搜索结果浮层
    if (m_search_list && m_search_list->isVisible()
        && event->type() == QEvent::MouseButtonPress)
    {
        auto *clicked = qobject_cast<QWidget *>(watched);

        // 鼠标按下会先以 QWindow 事件的形式经过全局过滤器，再分发到具体 QWidget。
        // 这里必须忽略 QWindow 那一层，否则点击结果项时会在事件到达列表前
        // 就被误判成“点击外部”，先把浮层隐藏、搜索框清空，导致 itemClicked 不触发。
        if (clicked)
        {
            const bool inside_search = clicked == m_search_list
                || m_search_list->isAncestorOf(clicked)
                || clicked == ui->editSearch
                || ui->editSearch->isAncestorOf(clicked);
            if (!inside_search)
            {
                hideSearchList();
                ui->editSearch->clear();
            }
        }
    }

    // 滚轮/鼠标进入结果列表时临时显示滚动条，之后由定时器隐藏
    if (m_search_list && (watched == m_search_list || watched == m_search_list->viewport())
        && (event->type() == QEvent::Wheel || event->type() == QEvent::Enter))
    {
        showSearchScrollBar();
    }

    // 搜索框重新获得焦点且文字还在时恢复结果浮层
    if (watched == ui->editSearch && event->type() == QEvent::FocusIn
        && m_search_list && !m_search_list->isVisible()
        && !ui->editSearch->text().trimmed().isEmpty())
    {
        runSearch(ui->editSearch->text());
    }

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

    if ((watched == ui->scrollMsgs || watched == ui->scrollMsgs->viewport())
        && event->type() == QEvent::Resize)
    {
        updateBubbleWidths();
    }

    if ((watched == ui->scrollMsgs || watched == ui->scrollMsgs->viewport())
        && (event->type() == QEvent::Wheel || event->type() == QEvent::Enter))
    {
        showChatScrollBar();
    }

    return QWidget::eventFilter(watched, event);
}


void MainWindow::on_btnFile_clicked()
{
    if (m_chat.peerId() <= 0)
    {
        return;
    }

    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("选择文件"));
    if (path.isEmpty())
        return;

    m_files.uploadFile(m_chat.currentKey(), path, false);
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
        QStringLiteral("😞"), QStringLiteral("😔"), QStringLiteral("😟"), QStringLiteral("😕"),
        QStringLiteral("🙁"), QStringLiteral("😣"), QStringLiteral("😖"), QStringLiteral("😫"),
        QStringLiteral("😩"), QStringLiteral("🥺"), QStringLiteral("😢"), QStringLiteral("😭"),
        QStringLiteral("😤"), QStringLiteral("😠"), QStringLiteral("😡"), QStringLiteral("🤯"),
        QStringLiteral("😳"), QStringLiteral("😱"), QStringLiteral("😨"), QStringLiteral("😰"),
        QStringLiteral("🤔"), QStringLiteral("🤭"), QStringLiteral("🤫"), QStringLiteral("🤥"),
        QStringLiteral("😴"), QStringLiteral("🤤"), QStringLiteral("😷"), QStringLiteral("🤒"),
        QStringLiteral("👍"), QStringLiteral("👎"), QStringLiteral("👌"), QStringLiteral("✌️"),
        QStringLiteral("🙌"), QStringLiteral("🙏"), QStringLiteral("💪"), QStringLiteral("👋"),
        QStringLiteral("❤️"), QStringLiteral("💔"), QStringLiteral("💯"), QStringLiteral("🔥"),
        QStringLiteral("🐶"), QStringLiteral("🎉"), QStringLiteral("🎁"), QStringLiteral("🌹"),
        QStringLiteral("🍺"), QStringLiteral("☕"), QStringLiteral("🍚"), QStringLiteral("🌙"),
        QStringLiteral("🐱"), QStringLiteral("🐷"), QStringLiteral("🐔"),
    };

    m_emoji_panel = new QWidget(this, Qt::Popup);
    m_emoji_panel->setObjectName(QStringLiteral("emojiPanel"));
    m_emoji_panel->setFixedSize(236, 210);

    auto *panel_layout = new QVBoxLayout(m_emoji_panel);
    panel_layout->setContentsMargins(1, 1, 1, 1);
    panel_layout->setSpacing(0);

    auto *scroll = new QScrollArea(m_emoji_panel);
    scroll->setObjectName(QStringLiteral("emojiScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setAlignment(Qt::AlignTop);
    panel_layout->addWidget(scroll);

    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("emojiContent"));
    auto *grid = new QGridLayout(content);
    grid->setContentsMargins(6, 6, 6, 6);
    grid->setSpacing(2);
    grid->setAlignment(Qt::AlignTop);
    grid->setSizeConstraint(QLayout::SetMinAndMaxSize);

    QFont emoji_font(QStringLiteral("Segoe UI Emoji"));
    emoji_font.setPointSize(12);

    constexpr int kColumns = 7;
    int index = 0;
    for (const QString &e : emojis)
    {
        auto *btn = new QToolButton(content);
        btn->setText(e);
        btn->setFont(emoji_font);
        btn->setAutoRaise(true);
        btn->setFixedSize(28, 28);

        connect(btn, &QToolButton::clicked, this, [this, e]()
        {
            QTextCursor cursor = ui->editInput->textCursor();
            cursor.insertText(e);
            ui->editInput->setTextCursor(cursor);
        });

        grid->addWidget(btn, index / kColumns, index % kColumns);
        ++index;
    }

    scroll->setWidget(content);
    applyTheme();
}


void MainWindow::openCreateGroupDialog()
{
    CreateGroupDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_groups.create(dialog.groupName(), dialog.avatarData());
}

// ---------------------------------------------------------------- 会话列表右键菜单

void MainWindow::on_listChats_customContextMenuRequested(const QPoint &pos)
{
    QListWidgetItem *item = ui->listChats->itemAt(pos);
    if (!item)
        return;

    const qint64 id = item->data(RoleId).toLongLong();
    const ContactType type = static_cast<ContactType>(item->data(RoleType).toInt());
    const QString key = ChatPresenter::conversationKey(type, id);

    // 仿微信：白底、无图标的小弹窗
    QMenu menu(this);
    const AppTheme &menu_theme = AppTheme::instance();
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background:%1; border:1px solid %2; padding:4px; }"
        "QMenu::item { padding:7px 28px 7px 16px; color:%3; }"
        "QMenu::item:selected { background:%4; }")
        .arg(menu_theme.css(menu_theme.panelBg()),
             menu_theme.css(menu_theme.borderColor()),
             menu_theme.css(menu_theme.textPrimary()),
             menu_theme.css(menu_theme.hoverBg())));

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

    const bool active = key == m_chat.currentKey();
    m_chat.remove(static_cast<ContactType>(type), id);

    if (active)
    {
        clearBubble();
        m_detail_group_id = 0;
        ui->editInput->clear();
        ui->labelChatTitle->clear();
        ui->stackChat->setCurrentIndex(0);
    }

    m_conversations.remove(key);

    const int row = ui->listChats->row(item);
    if (row >= 0)
        delete ui->listChats->takeItem(row);
}

// ---------------------------------------------------------------- 群聊详情

void MainWindow::openGroupDetail()
{
    if (m_chat.peerType() != ContactType::Group || m_chat.peerId() <= 0)
        return;

    m_detail_group_id = m_chat.peerId();
    m_group_members.clear();

    // 先用群列表里的信息垫一下，成员列表到了再刷新
    const QString name = m_groups.name(m_detail_group_id, ui->labelChatTitle->text());
    m_group_detail->setGroup(m_detail_group_id, m_my_info.uid);
    m_group_detail->setGroupInfo(name, m_groups.info(m_detail_group_id).owner_id,
                                 m_groups.info(m_detail_group_id).member_count,
                                 m_groups.avatar(m_detail_group_id));
    const QString remark = m_groups.remark(m_detail_group_id);
    m_group_detail->setGroupRemark(remark);
    m_group_detail->setMyNickname(m_groups.nickname(m_detail_group_id, m_my_info.nickname));

    m_detail_window->setCurrentPage(m_group_detail);
    m_detail_window->showAt(ui->scrollMsgs);
    m_groups.requestProfile(m_detail_group_id);
}

void MainWindow::closeGroupDetail()
{
    m_detail_group_id = 0;
    if (m_detail_window)
        m_detail_window->hide();
    ui->editInput->setFocus();
}

void MainWindow::openChatDetail()
{
    if (m_chat.peerId() <= 0)
        return;

    if (m_chat.peerType() == ContactType::Group)
        openGroupDetail();
    else
        openFriendDetail();
}

void MainWindow::openFriendDetail()
{
    if (m_chat.peerType() != ContactType::Friend || m_chat.peerId() <= 0)
        return;

    m_detail_friend_id = m_chat.peerId();
    m_detail_group_id = 0;

    const auto profile = m_contacts.profile(m_detail_friend_id);
    const QString account = profile.account.isEmpty() ? contactDisplayName(ContactType::Friend, m_detail_friend_id)
                                                      : profile.account;
    const QString name = profile.remark.isEmpty() ? profile.nickname : profile.remark;
    m_friend_detail->setFriend(m_detail_friend_id, account, name.isEmpty() ? account : name, profile.avatar);
    m_friend_detail->setProfileDetails(profile.signature, profile.remark, profile.muted, profile.blocked);
    m_detail_window->setCurrentPage(m_friend_detail);
    m_detail_window->showAt(ui->scrollMsgs);
}

void MainWindow::closeFriendDetail()
{
    m_detail_friend_id = 0;
    if (m_detail_window)
        m_detail_window->hide();
    ui->editInput->setFocus();
}

void MainWindow::closeDetailWindow()
{
    m_detail_friend_id = 0;
    m_detail_group_id = 0;
    if (m_detail_window)
        m_detail_window->hide();
}

void MainWindow::onDeleteFriend(qint64 uid)
{
    if (uid <= 0)
        return;

    ConfirmDialog confirm(QStringLiteral("删除好友"),
                          QStringLiteral("确定删除该好友吗？聊天记录不会删除。"),
                          QStringLiteral("删除"), this);
    if (confirm.exec() != QDialog::Accepted)
        return;

    m_friend_detail->setDeleteEnabled(false);
    m_friend_detail->showStatus(QStringLiteral("正在删除..."));

    m_contacts.remove(uid);
}

void MainWindow::onLeaveGroup()
{
    if (m_chat.peerType() != ContactType::Group || m_chat.peerId() <= 0)
        return;

    const qint64 group_id = m_chat.peerId();
    const bool is_owner = m_groups.info(group_id).owner_id == m_my_info.uid;

    if (is_owner)
    {
        ConfirmDialog confirm(QStringLiteral("解散群聊"),
                              QStringLiteral("确定解散该群聊吗？解散后所有成员将被移出，群聊不可恢复。"),
                              QStringLiteral("解散"), this);
        if (confirm.exec() != QDialog::Accepted)
            return;

        if (m_group_detail)
            m_group_detail->showStatus(QStringLiteral("正在解散..."));

        m_groups.dissolve(group_id);
        return;
    }

    ConfirmDialog confirm(QStringLiteral("退出群聊"),
                          QStringLiteral("确定退出该群聊吗？聊天记录不会删除。"),
                          QStringLiteral("退出"), this);
    if (confirm.exec() != QDialog::Accepted)
        return;

    if (m_group_detail)
        m_group_detail->showStatus(QStringLiteral("正在退出..."));

    m_groups.leave(group_id);
}

void MainWindow::showGroupMemberInfo(qint64 user_id)
{
    if (!m_group_members.contains(user_id))
        return;

    const Protocol::GroupMemberInfo member = m_group_members.value(user_id);
    const qint64 group_id = m_detail_group_id;
    const qint64 owner_id = m_groups.info(group_id).owner_id;
    const bool can_manage = owner_id == m_my_info.uid
                            && user_id != m_my_info.uid
                            && user_id != owner_id;

    MemberProfileDialog dlg(member, can_manage, can_manage, this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString shown = member.group_nickname.isEmpty() ? member.nickname
                                                          : member.group_nickname;
    if (dlg.transferRequested())
    {
        ConfirmDialog confirm(QStringLiteral("转移群主"),
                              QStringLiteral("确定将群主身份转移给 %1 吗？转移后你将成为普通成员。")
                                  .arg(shown),
                              QStringLiteral("转移"), this);
        if (confirm.exec() != QDialog::Accepted)
            return;

        m_group_detail->showStatus(QStringLiteral("正在转移群主..."));
        m_groups.transfer(group_id, user_id);
        return;
    }

    if (!dlg.removeRequested())
        return;

    ConfirmDialog confirm(QStringLiteral("移出群聊"),
                          QStringLiteral("确定将 %1 移出群聊吗？聊天记录不会删除。").arg(shown),
                          QStringLiteral("移出"), this);
    if (confirm.exec() != QDialog::Accepted)
        return;

    m_group_detail->showStatus(QStringLiteral("正在移出..."));
    m_groups.removeMember(group_id, user_id);
}

void MainWindow::onGroupNameSubmitted(const QString &name)
{
    if (m_detail_group_id <= 0)
        return;

    const QString remark = name.trimmed();
    m_groups.setRemark(m_detail_group_id, remark);

    m_group_detail->setGroupRemark(remark);
    m_group_detail->endGroupNameEdit();
    m_group_detail->showStatus(remark.isEmpty()
                                   ? QStringLiteral("群备注已清除")
                                   : QStringLiteral("群备注已保存"));

}

void MainWindow::onMyNicknameSubmitted(const QString &nickname)
{
    if (m_detail_group_id > 0)
        m_groups.setNickname(m_detail_group_id, nickname, m_my_info.nickname, m_group_members);
}

void MainWindow::inviteFriendsToGroup()
{
    if (!m_groups.canInvite(m_detail_group_id))
        return;

    const auto candidates = m_contacts.inviteCandidates();
    const qint64 group_id = m_detail_group_id;
    QSet<qint64> member_ids;
    for (auto it = m_group_members.constBegin(); it != m_group_members.constEnd(); ++it)
        member_ids.insert(it.key());
    InviteFriendsDialog dlg(candidates, member_ids, this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QList<qint64> selected = dlg.selectedIds();
    if (selected.isEmpty())
        return;

    m_groups.invite(group_id, selected, m_my_info.nickname);
}

void MainWindow::showConnectionBanner(const QString &text, const QString &color)
{
    if (!m_connection_banner)
        return;

    m_connection_banner->setStyleSheet(
        QStringLiteral("background:%1; color:#333; font-size:12px; padding:4px;").arg(color));
    m_connection_banner->setText(text);
    m_connection_banner->setGeometry(0, 37, width(), 30);
    m_connection_banner->show();
    m_connection_banner->raise();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateBubbleWidths();
    if (m_search_list && m_search_list->isVisible())
        updateSearchListGeometry();
    if (m_connection_banner)
        m_connection_banner->setGeometry(0, 37, width(), 30);
    if (m_title_bar)
        m_title_bar->setGeometry(1, 1, qMax(0, width() - 2), 36);
    if (m_size_grip)
    {
        m_size_grip->move(width() - 20, height() - 20);
        m_size_grip->setVisible(!isMaximized());
        m_size_grip->raise();
    }
}

void MainWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && m_title_bar)
        m_title_bar->setMaximized(isMaximized());
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (m_chat.peerId() <= 0)
        return;

    for (const QUrl &url : event->mimeData()->urls())
    {
        const QString path = url.toLocalFile();
        if (path.isEmpty())
            continue;
        QImage img(path);
        if (!img.isNull())
        {
            sendImage(img);
            event->acceptProposedAction();
            return;
        }
    }
}
