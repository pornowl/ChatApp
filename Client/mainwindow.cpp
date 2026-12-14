#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QColor>
#include <QFont>
#include <QScrollBar>
#include <QDateTime>
#include <QTimer>
#include <QUuid>
#include <QMessageBox>
#include <QLineEdit>
#include <QMenu>
#include <QToolTip>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QSaveFile>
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
#include "avatar.h"
#include "groupdetail.h"
#include "userprofilepopup.h"
#include "windowtitlebar.h"
#include "theme.h"
#include "windoweffects.h"
#include "icons/navicons.h"
#include "contactmodel.h"
#include "contactdelegate.h"
#include "addfrienddialog.h"
#include "creategroupdialog.h"
#include "invitefriendsdialog.h"
#include "confirmdialog.h"
#include "memberprofiledialog.h"
#include "detailwindow.h"
#include "icons/plusbutton.h"

#include <QEvent>
#include <QListView>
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

static QString groupRequestKey(qint64 group_id, qint64 from_id)
{
    return QStringLiteral("%1|%2").arg(group_id).arg(from_id);
}

// 搜索结果里的时间：今天只显示时分，今年显示月日，跨年显示完整日期
static QString searchResultTime(qint64 ts)
{
    if (ts <= 0)
        return QString();
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(ts);
    const QDate today = QDate::currentDate();
    if (dt.date() == today)
        return dt.toString(QStringLiteral("HH:mm"));
    if (dt.date().year() == today.year())
        return dt.toString(QStringLiteral("MM-dd HH:mm"));
    return dt.toString(QStringLiteral("yyyy-MM-dd"));
}

MainWindow::MainWindow(const SelfInfo &info, ChatClient *sc, QWidget *parent)
    : m_my_info(info), m_sc(sc),
      QWidget(parent), ui(new Ui::MainWindow)
{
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
    ui->btnCreateGroup->setVisible(false);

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
        openConversation(type, id, name, local_id);
        scrollToBubble(local_id);
    });
    ui->editSearch->installEventFilter(this);
    m_search_list->viewport()->installEventFilter(this);

    m_friend_model = new ContactModel(this);
    m_group_model = new ContactModel(this);
    ui->listFriends->setModel(m_friend_model);
    ui->listGroups->setModel(m_group_model);
    ui->listFriends->setItemDelegate(new ContactDelegate(ui->listFriends));
    ui->listGroups->setItemDelegate(new ContactDelegate(ui->listGroups));
    for (QListView *view : {ui->listFriends, ui->listGroups})
    {
        view->setUniformItemSizes(true);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        view->setSpacing(0);
        view->setFrameShape(QFrame::NoFrame);
    }
    connect(ui->listFriends, &QListView::clicked, this, &MainWindow::on_listFriends_clicked);
    connect(ui->listGroups, &QListView::clicked, this, &MainWindow::on_listGroups_clicked);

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
        if (m_detail_group_id <= 0)
            return;
        Protocol::GroupRenameRequest req;
        req.group_id = m_detail_group_id;
        req.name = name.trimmed();
        req.avatar = m_group_avatars.value(m_detail_group_id);
        if (req.name.isEmpty())
            return;
        m_group_detail->showStatus(QStringLiteral("正在保存..."));
        m_sc->sendMessage(Protocol::MessageType::Group_rename, req.toJson());
    });
    connect(m_group_detail, &GroupDetailWidget::groupAvatarSubmitted, this,
            [this](const QString &avatar)
    {
        if (m_detail_group_id <= 0 || avatar.isEmpty())
            return;
        Protocol::GroupRenameRequest req;
        req.group_id = m_detail_group_id;
        req.name = m_group_names.value(m_detail_group_id);
        req.avatar = avatar;
        if (req.name.isEmpty())
            return;
        m_group_detail->showStatus(QStringLiteral("正在保存..."));
        m_sc->sendMessage(Protocol::MessageType::Group_rename, req.toJson());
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
        Protocol::FriendSettingsRequest req;
        req.uid = uid;
        req.remark = remark;
        req.muted = muted;
        req.blocked = blocked;
        m_sc->sendMessage(Protocol::MessageType::Friend_settings_update, req.toJson());
        m_friend_detail->showStatus(QStringLiteral("正在保存..."));
    });

    // 点击详情浮层以外的地方 / 浮层失焦时关闭
    qApp->installEventFilter(this);
    m_detail_window->installEventFilter(this);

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
    ui->labelPlaceHolder->setStyleSheet(QStringLiteral("color:#9aa0a6; font-size:13px;"));
    ui->stackChat->setCurrentIndex(0);
    m_avatar_by_user.insert(m_my_info.uid, m_my_info.avatar);

    m_btn_system = new QPushButton(QStringLiteral("系统"), this);
    m_btn_system->setObjectName(QStringLiteral("btnSystem"));
    m_btn_system->setMinimumSize(64, 40);
    m_btn_system->setCursor(Qt::PointingHandCursor);
    connect(m_btn_system, &QPushButton::clicked, this, &MainWindow::openSystemCenter);
    ui->verticalLayout->insertWidget(3, m_btn_system);

    m_system_badge = new QLabel(m_btn_system);
    m_system_badge->setAlignment(Qt::AlignCenter);
    m_system_badge->setFixedSize(16, 16);
    m_system_badge->setStyleSheet(QStringLiteral(
        "QLabel { background:#e5484d; color:white; border-radius:8px;"
        " font-size:9px; font-weight:bold; }"));
    m_system_badge->hide();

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

    refreshSystemBadge();
    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });

    m_typing_timer = new QTimer(this);
    m_typing_timer->setSingleShot(true);
    connect(m_typing_timer, &QTimer::timeout, this, [this]()
    {
        if (m_current_peer_id <= 0)
            return;
        Protocol::TypingEvent ev;
        ev.peer_type = (m_current_peer_type == ContactType::Group) ? 1 : 0;
        ev.peer_id = m_current_peer_id;
        ev.typing = false;
        m_sc->sendMessage(Protocol::MessageType::Typing, ev.toJson());
    });

    connect(ui->editInput, &QTextEdit::textChanged, this, [this]()
    {
        if (m_current_peer_id <= 0 || ui->editInput->toPlainText().isEmpty())
            return;

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_last_typing_ms < 1500)
            return;
        m_last_typing_ms = now;

        Protocol::TypingEvent ev;
        ev.peer_type = (m_current_peer_type == ContactType::Group) ? 1 : 0;
        ev.peer_id = m_current_peer_id;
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

    connect(m_sc, &ChatClient::messageReceived, this, &MainWindow::onMessageReceived);

    m_friend_model->clear();
    ui->listChats->clear();
    m_group_model->clear();
    m_conversations.clear();
    ensureRequestEntry();
    ensureGroupRequestEntry();

    if (!m_store.open(m_my_info.uid))
        qDebug() << "本地消息库不可用，本次会话不保存历史";
    else
    {
        m_store.saveAccountInfo(m_my_info.uid, m_my_info.account,
                                m_my_info.nickname, m_my_info.avatar, m_my_info.signature);
        rebuildConversationsFromStore();
        refreshSystemBadge();
    }

    m_sc->sendMessage(Protocol::MessageType::Friend_list, {});
    m_sc->sendMessage(Protocol::MessageType::Group_list, {});
    showChatScrollBar();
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
                name = p.remark.isEmpty()
                           ? (p.nickname.isEmpty() ? p.account : p.nickname)
                           : p.remark;
        }
        if (name.isEmpty())
            name = QStringLiteral("用户 #%1").arg(c.peer_id);

        QString preview = c.last_text;
        if (preview.startsWith(QLatin1Char('{')))
        {
            const QJsonObject meta = QJsonDocument::fromJson(preview.toUtf8()).object();
            if (meta.contains(QStringLiteral("id")) && meta.contains(QStringLiteral("name")))
                preview = previewText(preview, 2);
        }

        ensureConversation(type, c.peer_id, name);
        updateConversationPreview(conversationKey(type, c.peer_id), preview,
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

        const QModelIndex removed =
            m_friend_model->indexOf(static_cast<int>(ContactType::Friend), res->to_id);
        if (removed.isValid())
            m_friend_model->removeAt(removed.row());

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
        if (!cached)
            requestFriendProfile(push->from_id);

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
            const bool as_file = meta.value(QStringLiteral("as_file")).toBool();
            if (!as_file
                && (fname.endsWith(QStringLiteral(".jpg")) || fname.endsWith(QStringLiteral(".png"))))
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
    case Protocol::MessageType::Friend_request_push:
    {
        auto push = Protocol::FriendRequestPush::fromJson(msg.data);
        if (!push)
            break;

        m_pending_requests.insert(push->from_id, *push);
        updateRequestEntry();
        if (ui->stackList->currentIndex() == 3)
            refreshRequestList();

        if (m_store.isOpen())
        {
            const QString who = push->from_nickname.isEmpty() ? push->from_account : push->from_nickname;
            m_store.addSystemMessage(QStringLiteral("friend_request"), push->from_id,
                                     QStringLiteral("好友申请"),
                                     QStringLiteral("%1（%2）：%3")
                                         .arg(who, push->from_account, push->message),
                                     QDateTime::currentMSecsSinceEpoch());
            refreshSystemBadge();
        }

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
    case Protocol::MessageType::System_notice:
    {
        auto notice = Protocol::SystemNotice::fromJson(msg.data);
        if (!notice)
            break;
        if (m_store.isOpen())
        {
            m_store.addSystemMessage(notice->kind, 0, notice->title, notice->body,
                                     QDateTime::currentMSecsSinceEpoch());
            refreshSystemBadge();
        }
        break;
    }
    case Protocol::MessageType::Profile_update_result:
    {
        auto res = Protocol::ProfileUpdateResult::fromJson(msg.data);
        if (!res)
            break;
        if (!res->ok)
        {
            QMessageBox::warning(this, QStringLiteral("资料修改失败"), res->err);
            break;
        }

        m_my_info.account = res->account;
        m_my_info.nickname = res->nickname;
        m_my_info.signature = res->signature;
        m_my_info.avatar = res->avatar;
        m_avatar_by_user[m_my_info.uid] = m_my_info.avatar;
        ui->btnAvatar->setIcon(Avatar::icon(m_my_info.avatar, 48, m_my_info.nickname));
        if (m_store.isOpen())
            m_store.saveAccountInfo(m_my_info.uid, m_my_info.account, m_my_info.nickname,
                                    m_my_info.avatar, m_my_info.signature);
        QToolTip::showText(QCursor::pos(), QStringLiteral("资料已更新"), this, QRect(), 2500);
        break;
    }
    case Protocol::MessageType::Profile_updated:
    {
        auto p = Protocol::ProfileUpdated::fromJson(msg.data);
        if (!p)
            break;
        if (p->uid == m_my_info.uid)
            break;

        Protocol::FriendInfo info;
        const bool had = m_store.userProfile(p->uid, info);
        info.id = p->uid;
        info.account = p->account;
        info.nickname = p->nickname;
        info.signature = p->signature;
        info.avatar = p->avatar;
        info.remark = had ? info.remark : QString();
        info.muted = had ? info.muted : false;
        info.blocked = had ? info.blocked : false;
        if (m_store.isOpen())
            m_store.upsertUserProfiles({info});

        if (m_friends.contains(p->uid))
        {
            Protocol::FriendInfo &f = m_friends[p->uid];
            f.account = info.account;
            f.nickname = info.nickname;
            f.signature = info.signature;
            f.avatar = info.avatar;
            const QString shown = f.remark.isEmpty() ? (f.nickname.isEmpty() ? f.account : f.nickname)
                                                     : f.remark;
            updateContactName(ContactType::Friend, p->uid, shown);
            if (QListWidgetItem *conv = m_conversations.value(conversationKey(ContactType::Friend, p->uid)))
                if (auto *w = qobject_cast<ChatItem *>(ui->listChats->itemWidget(conv)))
                    w->setAvatar(f.avatar, shown);
            const ContactEntry old = m_friend_model->entryOf(static_cast<int>(ContactType::Friend), p->uid);
            if (old.id == p->uid)
            {
                ContactEntry updated = old;
                updated.name = shown;
                updated.avatar = f.avatar;
                updated.subtitle = QStringLiteral("%1 · %2")
                                       .arg(old.online ? QStringLiteral("在线") : QStringLiteral("离线"),
                                            f.signature.isEmpty() ? f.account : f.signature);
                m_friend_model->update(updated.type, updated.id, updated);
            }
        }
        refreshFriendBubbles(p->uid);
        break;
    }
    case Protocol::MessageType::Presence_update:
    {
        auto p = Protocol::PresenceUpdate::fromJson(msg.data);
        if (!p)
            break;
        updatePresence(p->uid, p->online);
        if (m_group_members.contains(p->uid))
        {
            m_group_members[p->uid].online = p->online;
            if (m_detail_group_id > 0 && m_group_detail)
                m_group_detail->setMemberPresence(p->uid, p->online);
        }
        break;
    }
    case Protocol::MessageType::Typing:
    {
        auto e = Protocol::TypingEvent::fromJson(msg.data);
        if (e)
            showTyping(e->from_id, e->peer_type, e->peer_id, e->typing);
        break;
    }
    case Protocol::MessageType::Friend_profile_result:
    {
        auto res = Protocol::FriendProfileResult::fromJson(msg.data);
        if (!res)
            break;

        m_friend_profile_requests.remove(res->uid);
        if (!res->ok)
        {
            qDebug() << "好友资料请求失败:" << res->err;
            break;
        }

        const qint64 uid = res->profile.id;
        m_friend_profile_requests.remove(uid);
        m_online_by_user[uid] = res->profile.online;
        m_avatar_by_user[uid] = res->profile.avatar;
        m_friends[uid] = res->profile;

        if (m_store.isOpen())
            m_store.upsertUserProfiles({res->profile});

        const QString shown = res->profile.remark.isEmpty()
                                  ? (res->profile.nickname.isEmpty() ? res->profile.account
                                                                     : res->profile.nickname)
                                  : res->profile.remark;
        updateContactName(ContactType::Friend, uid, shown);
        refreshFriendBubbles(uid);

        const ContactEntry old = m_friend_model->entryOf(static_cast<int>(ContactType::Friend), uid);
        if (old.id == uid)
        {
            ContactEntry updated = old;
            updated.name = shown;
            updated.avatar = res->profile.avatar;
            updated.online = res->profile.online;
            updated.subtitle = QStringLiteral("%1 · %2")
                                   .arg(updated.online ? QStringLiteral("在线") : QStringLiteral("离线"),
                                        res->profile.signature.isEmpty()
                                            ? res->profile.account
                                            : res->profile.signature);
            m_friend_model->update(updated.type, updated.id, updated);
        }

        if (m_current_peer_type == ContactType::Friend && m_current_peer_id == uid)
            updatePresence(uid, res->profile.online);

        if (m_detail_friend_id == uid && m_friend_detail)
        {
            m_friend_detail->setFriend(uid, res->profile.account, shown, res->profile.avatar);
            m_friend_detail->setProfileDetails(res->profile.signature, res->profile.remark,
                                               res->profile.muted, res->profile.blocked);
            if (m_detail_window)
                m_detail_window->reposition(ui->scrollMsgs);
        }
        break;
    }
    case Protocol::MessageType::Friend_settings_result:
    {
        auto res = Protocol::FriendSettingsResult::fromJson(msg.data);
        if (!res)
            break;
        if (!res->ok)
        {
            if (m_detail_friend_id == res->uid && m_friend_detail)
                m_friend_detail->showStatus(res->err, true);
            break;
        }

        if (m_friends.contains(res->uid))
        {
            Protocol::FriendInfo &f = m_friends[res->uid];
            f.remark = res->remark;
            f.muted = res->muted;
            f.blocked = res->blocked;
            const QString shown = f.remark.isEmpty() ? (f.nickname.isEmpty() ? f.account : f.nickname)
                                                     : f.remark;
            updateContactName(ContactType::Friend, res->uid, shown);
        }
        if (m_store.isOpen())
            m_store.updateFriendSettings(res->uid, res->remark, res->muted, res->blocked);
        if (m_detail_friend_id == res->uid && m_friend_detail)
            m_friend_detail->showStatus(QStringLiteral("好友设置已保存"));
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
        m_group_avatars.insert(res->group_id, res->avatar);

        m_sc->sendMessage(Protocol::MessageType::Group_list, {});
        openConversation(ContactType::Group, res->group_id, res->name);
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

        if (m_store.isOpen())
        {
            m_store.addSystemMessage(QStringLiteral("group_request"), push->from_id,
                                     QStringLiteral("群申请"),
                                     QStringLiteral("%1 申请加入群「%2」：%3")
                                         .arg(push->from_nickname.isEmpty() ? push->from_account
                                                                            : push->from_nickname,
                                              push->group_name, push->message),
                                     QDateTime::currentMSecsSinceEpoch());
            refreshSystemBadge();
        }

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
                                    res->members.size(), res->profile_version,
                                    res->group_avatar);

        if (res->group_id == m_detail_group_id)
        {
            m_group_members.clear();
            for (const auto &m : res->members)
                m_group_members.insert(m.user_id, m);

            m_group_avatars.insert(res->group_id, res->group_avatar);
            m_group_detail->setGroupInfo(res->group_name, res->owner_id, res->members.size(),
                                         res->group_avatar);
            m_group_detail->setMembers(res->members);
            m_group_detail->setMyNickname(m_my_group_nicknames.value(res->group_id,
                                                                     m_my_info.nickname));
            if (m_detail_window)
                m_detail_window->reposition(ui->scrollMsgs);
        }

        // 快照到达后刷新当前群已有气泡的昵称/头像
        refreshGroupBubbles(res->group_id);
        break;
    }
    case Protocol::MessageType::Group_remove_member_result:
    {
        auto res = Protocol::GroupRemoveMemberResult::fromJson(msg.data);
        if (!res)
            break;
        if (res->group_id == m_detail_group_id)
        {
            if (res->ok)
            {
                m_group_detail->showStatus(QStringLiteral("已移出群聊"));
                requestGroupDetail(res->group_id);
            }
            else
            {
                m_group_detail->showStatus(res->err, true);
            }
        }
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
        m_group_remarks.remove(res->group_id);
        m_group_member_counts.remove(res->group_id);
        m_group_profile_versions.remove(res->group_id);
        m_my_group_nicknames.remove(res->group_id);
        m_group_profile_requests.remove(res->group_id);
        m_group_members.clear();

        const QModelIndex removed =
            m_group_model->indexOf(static_cast<int>(ContactType::Group), res->group_id);
        if (removed.isValid())
            m_group_model->removeAt(removed.row());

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
                m_group_detail->setGroupInfo(m_group_names.value(res->group_id),
                                             m_group_owners.value(res->group_id),
                                             m_group_member_counts.value(res->group_id),
                                             m_group_avatars.value(res->group_id));
                m_group_detail->showStatus(res->err, true);
            }
            break;
        }

        m_group_names[res->group_id] = res->name;
        if (!res->avatar.isEmpty())
            m_group_avatars[res->group_id] = res->avatar;
        updateContactName(ContactType::Group, res->group_id, groupDisplayName(res->group_id));
        updateGroupListText(res->group_id);

        if (res->group_id == m_detail_group_id)
        {
            m_group_detail->setGroupInfo(res->name, m_group_owners.value(res->group_id),
                                         m_group_member_counts.value(res->group_id),
                                         m_group_avatars.value(res->group_id));
            m_group_detail->showStatus(QStringLiteral("群资料已更新"));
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
        if (m_upload_as_file)
            meta[QStringLiteral("as_file")] = true;

        const bool is_image = !m_upload_as_file
                              && (m_upload_name.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive)
                                  || m_upload_name.endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive)
                                  || m_upload_name.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)
                                  || m_upload_name.endsWith(QStringLiteral(".gif"), Qt::CaseInsensitive)
                                  || m_upload_name.endsWith(QStringLiteral(".webp"), Qt::CaseInsensitive));

        TextBubble *bubble = sendMessageBody(
            QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact)), 2);

        // 发送方直接用刚上传的本地字节渲染，避免先显示文件气泡再等下载
        if (bubble && is_image)
        {
            bubble->setImageBytes(m_upload_bytes);
            m_image_bubbles[m_upload_id] = bubble;
        }
        m_upload_bytes.clear();
        m_upload_as_file = false;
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
        const QString path = LocalStore::downloadFilePath(chunk->file_id, suggested);
        QDir().mkpath(QFileInfo(path).absolutePath());

        // 下载文件统一保存到数据目录下的 Download 文件夹，不再弹出保存位置选择。
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly)
            || f.write(all) != all.size()
            || !f.commit())
        {
            QMessageBox::warning(this, QStringLiteral("保存失败"),
                                 QStringLiteral("无法写入下载文件：%1\n%2").arg(path, f.errorString()));
            break;
        }

        if (m_store.isOpen())
            m_store.markFileDownloaded(chunk->file_id, path);
        if (TextBubble *b = m_file_bubbles.value(chunk->file_id, nullptr))
            b->setFileDownloaded();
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
    const int maxw = currentBubbleMaxWidth();

    auto *bubble = new TextBubble;
    bubble->setMessage(from, text, time, is_self, maxw, kind);
    bubble->setAvatar(avatar, from);
    bubble->setSenderId(sender_id);
    if (kind == 2 && !is_self && !bubble->fileId().isEmpty())
        m_file_bubbles.insert(bubble->fileId(), bubble);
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

void MainWindow::requestFriendProfile(qint64 uid)
{
    if (uid <= 0 || m_friend_profile_requests.contains(uid))
        return;

    Protocol::FriendProfileRequest req;
    req.uid = uid;
    if (m_sc->sendMessage(Protocol::MessageType::Friend_profile, req.toJson()).isEmpty())
        return;

    m_friend_profile_requests.insert(uid);

    // 超时不阻塞渲染：气泡已经用默认/内存头像显示，迟到响应仍会刷新
    QTimer::singleShot(ProfileTimeoutMs, this, [this, uid]()
    {
        if (m_friend_profile_requests.remove(uid))
            qDebug() << "好友资料请求超时，先使用默认头像 uid =" << uid;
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


void MainWindow::rebuildFriendList(const QList<Protocol::FriendInfo> &friends)
{
    if (m_store.isOpen())
    {
        m_store.upsertUserProfiles(friends);
        if (m_current_peer_type == ContactType::Friend && m_current_peer_id > 0)
            refreshFriendBubbles(m_current_peer_id);
    }

    m_friend_model->clear();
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
        m_online_by_user[f.id] = f.online;

        const QString shown = f.remark.isEmpty()
                                  ? (f.nickname.isEmpty() ? f.account : f.nickname)
                                  : f.remark;
        const QString subtitle = QStringLiteral("%1 · %2")
                                     .arg(f.online ? QStringLiteral("在线") : QStringLiteral("离线"),
                                          f.signature.isEmpty() ? f.account : f.signature);
        addContact(ContactType::Friend, f.id, shown, subtitle, f.avatar, f.online, f.muted);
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

    if (m_friend_model->count() <= 1)
    {
        addContact(ContactType::Friend, 0, QStringLiteral("还没有好友"), QString(),
                   QString(), false, false, 0, false, true);
    }
    else
    {
        for (int i = 1; i < m_friend_model->count(); ++i)
        {
            const ContactEntry e = m_friend_model->at(i);
            if (m_conversations.contains(conversationKey(ContactType::Friend, e.id)))
                updateContactName(ContactType::Friend, e.id, e.name);
        }
    }
}

void MainWindow::addContact(ContactType type, qint64 id,
                            const QString &display_name, const QString &subtitle,
                            const QString &avatar, bool online, bool muted, int badge,
                            bool request, bool empty)
{
    ContactEntry entry;
    entry.type = static_cast<int>(type);
    entry.id = id;
    entry.name = display_name;
    entry.subtitle = subtitle;
    entry.avatar = avatar;
    entry.online = online;
    entry.muted = muted;
    entry.badge = badge;
    entry.request = request;
    entry.empty = empty;

    ContactModel *model = (type == ContactType::Group) ? m_group_model : m_friend_model;
    if (model)
        model->add(entry);
}

QString MainWindow::contactDisplayName(ContactType type, qint64 id) const
{
    ContactModel *model = (type == ContactType::Group) ? m_group_model : m_friend_model;
    if (model)
    {
        const ContactEntry e = model->entryOf(static_cast<int>(type), id);
        if (e.id == id && !e.name.isEmpty())
            return e.name;
    }
    return QString::number(id);
}

void MainWindow::updateContactName(ContactType type, qint64 id, const QString &name)
{
    if (name.isEmpty())
        return;

    m_store.upsertConversation(static_cast<int>(type), id, name);

    ContactModel *model = (type == ContactType::Group) ? m_group_model : m_friend_model;
    if (model)
    {
        const ContactEntry old = model->entryOf(static_cast<int>(type), id);
        if (old.id == id && old.name != name)
        {
            ContactEntry updated = old;
            updated.name = name;
            model->update(static_cast<int>(type), id, updated);
        }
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

QString MainWindow::groupDisplayName(qint64 group_id) const
{
    const QString remark = m_group_remarks.value(group_id);
    return remark.isEmpty() ? m_group_names.value(group_id) : remark;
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
            display_title = p.remark.isEmpty()
                                ? (p.nickname.isEmpty() ? p.account : p.nickname)
                                : p.remark;
            avatar_name = p.avatar;
        }
    }
    else
    {
        Protocol::GroupInfo g;
        if (m_store.groupInfo(id, g) && !g.name.isEmpty())
            display_title = g.name;
        if (!g.avatar.isEmpty())
            avatar_name = g.avatar;
        else if (m_group_avatars.contains(id))
            avatar_name = m_group_avatars.value(id);
    }

    auto *item = new QListWidgetItem;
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
    return item;
}

void MainWindow::updateConversationPreview(const QString &key, const QString &text, const QString &time)
{
    QListWidgetItem *item = m_conversations.value(key, nullptr);
    if (!item || ui->listChats->row(item) < 0)
        return;

    if (auto *widget = qobject_cast<ChatItem *>(ui->listChats->itemWidget(item)))
        widget->updateInfo(item->data(RoleName).toString(), text, time);

    item->setToolTip(QString());
}

void MainWindow::setUnread(const QString &key, int count)
{
    // 免打扰好友不显示未读角标
    if (key.startsWith(QStringLiteral("F:")))
    {
        bool ok = false;
        const qint64 uid = key.mid(2).toLongLong(&ok);
        if (ok && m_friends.value(uid).muted)
            return;
    }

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

void MainWindow::openConversation(ContactType type, qint64 id, const QString &title,
                                  qint64 focus_local_id)
{
    hideSearchList();
    m_scroll_target_local_id = 0;
    if (m_bubble_scroll_settle_timer)
        m_bubble_scroll_settle_timer->stop();

    if (m_detail_window && m_detail_window->isVisible())
        closeDetailWindow();

    m_current_peer_id = id;
    m_current_conv_key = conversationKey(type, id);
    m_current_peer_type = type;
    m_current_session_type = (type == ContactType::Group)
                                 ? Protocol::MessageType::Group_chat
                                 : Protocol::MessageType::Single_chat;

    if (type == ContactType::Friend)
        updatePresence(id, m_online_by_user.value(id, false));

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
        if (!m_store.userProfile(id, cached_profile))
            requestFriendProfile(id);
    }

    // 群聊：本地缓存版本落后或没有缓存时拉一次成员快照
    if (type == ContactType::Group)
    {        Protocol::GroupMemberInfo self_profile;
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
        QList<LocalMessage> history = m_store.messages(static_cast<int>(type), id);

        // 从搜索结果跳转过来：目标消息不在最近窗口里时，改为加载包含它的前后一段历史
        if (focus_local_id > 0)
        {
            bool found = false;
            for (const LocalMessage &m : history)
            {
                if (m.local_id == focus_local_id)
                {
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                const QList<LocalMessage> around =
                    m_store.messagesAround(static_cast<int>(type), id, focus_local_id, 200);
                if (!around.isEmpty())
                    history = around;
            }
        }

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
            if (bubble)
                m_bubble_by_local.insert(m.local_id, bubble);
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
                const bool as_file = meta.value(QStringLiteral("as_file")).toBool();
                if (!fid.isEmpty() && !as_file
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

            // 重新登录后校验历史文件消息：缓存标记为已下载但文件不在了，
            // 就把状态清掉重新显示下载按钮；Download 目录下已有文件则直接恢复已下载状态。
            if (bubble && m.kind == 2 && !m.is_self)
            {
                const QJsonObject meta = QJsonDocument::fromJson(m.body.toUtf8()).object();
                const QString fname = meta.value(QStringLiteral("name")).toString();
                const QString fid = m.file_id.isEmpty()
                                        ? meta.value(QStringLiteral("id")).toString()
                                        : m.file_id;
                if (!fid.isEmpty())
                {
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
                            m_store.markFileDownloaded(fid, path);
                    }
                    else if (m.file_downloaded && m_store.isOpen())
                    {
                        m_store.clearFileDownloaded(fid);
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
    if (type == ContactType::Friend)
        updatePresence(id, m_online_by_user.value(id, false));
    ui->stackChat->setCurrentIndex(1);
    if (!m_list_width_customized)
        setListColumnWidth(ChatListWidth);   // 用户没拖过把手时，回到聊天页恢复默认窄宽度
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

void MainWindow::on_listFriends_clicked(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const ContactEntry entry = m_friend_model->at(index.row());
    if (entry.empty)
        return;

    if (entry.id == RequestEntryId)
    {
        ui->stackList->setCurrentIndex(3);      // page_requests
        refreshRequestList();
        m_sc->sendMessage(Protocol::MessageType::Friend_request_list, {});
        return;
    }

    openConversation(ContactType::Friend, entry.id, entry.name);
}


void MainWindow::ensureRequestEntry()
{
    if (m_friend_model->indexOf(static_cast<int>(ContactType::Friend), RequestEntryId).isValid())
        return;

    ContactEntry entry;
    entry.type = static_cast<int>(ContactType::Friend);
    entry.id = RequestEntryId;
    entry.name = QStringLiteral("好友申请");
    entry.request = true;
    m_friend_model->addFront(entry);
    updateRequestEntry();
}

void MainWindow::updateRequestEntry()
{
    const QModelIndex idx =
        m_friend_model->indexOf(static_cast<int>(ContactType::Friend), RequestEntryId);
    if (!idx.isValid())
        return;

    ContactEntry entry = m_friend_model->at(idx.row());
    const int n = m_pending_requests.size();
    entry.name = n > 0 ? QStringLiteral("好友申请（%1）").arg(n) : QStringLiteral("好友申请");
    entry.badge = n;
    entry.subtitle = n > 0 ? QStringLiteral("有 %1 条待处理").arg(n)
                           : QStringLiteral("暂无新的好友申请");
    m_friend_model->update(entry.type, entry.id, entry);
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
        if (nickname.isEmpty() || account.isEmpty())
            return;
        Protocol::ProfileUpdateRequest req;
        req.nickname = nickname;
        req.account = account;
        req.signature = signature;
        req.avatar = avatar;
        m_sc->sendMessage(Protocol::MessageType::Profile_update, req.toJson());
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
    m_online_by_user[uid] = online;

    const ContactEntry old = m_friend_model->entryOf(static_cast<int>(ContactType::Friend), uid);
    if (old.id == uid)
    {
        ContactEntry updated = old;
        updated.online = online;
        updated.subtitle = QStringLiteral("%1 · %2")
                               .arg(online ? QStringLiteral("在线") : QStringLiteral("离线"),
                                    updated.subtitle.section(QStringLiteral(" · "), 1));
        m_friend_model->update(updated.type, updated.id, updated);
    }

    if (m_current_peer_type == ContactType::Friend && m_current_peer_id == uid)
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
        if (m_current_peer_type == ContactType::Friend && m_current_peer_id == uid)
        {
            const QString name = contactDisplayName(ContactType::Friend, uid);
            ui->labelChatTitle->setText(QStringLiteral("%1（正在输入...）").arg(name));
        }
        QTimer::singleShot(2500, this, [this, uid]()
        {
            if (m_current_peer_type != ContactType::Friend || m_current_peer_id != uid)
                return;
            const QString name = contactDisplayName(ContactType::Friend, uid);
            const bool online = m_online_by_user.value(uid, false);
            ui->labelChatTitle->setText(QStringLiteral("%1（%2）")
                                            .arg(name, online ? QStringLiteral("在线")
                                                              : QStringLiteral("离线")));
        });
        return;
    }

    if (m_current_peer_type == ContactType::Group && m_current_peer_id == peer_id)
    {
        Protocol::GroupMemberInfo profile;
        QString name = QStringLiteral("有人");
        if (m_store.groupMemberProfile(peer_id, uid, profile))
            name = profile.group_nickname.isEmpty() ? profile.nickname : profile.group_nickname;
        ui->labelChatTitle->setText(QStringLiteral("%1（%2 正在输入...）")
                                        .arg(m_group_names.value(peer_id), name));

        QTimer::singleShot(2500, this, [this, peer_id]()
        {
            if (m_current_peer_type == ContactType::Group && m_current_peer_id == peer_id)
                ui->labelChatTitle->setText(m_group_names.value(peer_id));
        });
    }
}

// ---------------------------------------------------------------- 本地消息搜索

QString MainWindow::searchPeerName(ContactType type, qint64 id, const QString &fallback,
                                   QString *avatar) const
{
    QString name;
    QString avatar_name;

    if (type == ContactType::Group)
    {
        Protocol::GroupInfo g;
        if (m_store.groupInfo(id, g))
        {
            name = g.name;
            avatar_name = g.avatar;
        }
        if (name.isEmpty())
            name = m_group_names.value(id);
        if (avatar_name.isEmpty())
            avatar_name = m_group_avatars.value(id);
    }
    else
    {
        Protocol::FriendInfo p;
        if (m_store.userProfile(id, p))
        {
            name = p.remark.isEmpty()
                       ? (p.nickname.isEmpty() ? p.account : p.nickname)
                       : p.remark;
            avatar_name = p.avatar;
        }
        if (avatar_name.isEmpty())
            avatar_name = m_avatar_by_user.value(id);
    }

    if (name.isEmpty())
        name = fallback;
    if (name.isEmpty())
    {
        name = (type == ContactType::Group) ? QStringLiteral("群聊 #%1").arg(id)
                                            : QStringLiteral("用户 #%1").arg(id);
    }

    if (avatar)
        *avatar = avatar_name;
    return name;
}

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

    const QList<LocalSearchResult> results = m_store.searchMessages(keyword, 100);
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
        for (const LocalSearchResult &r : results)
        {
            const auto type = static_cast<ContactType>(r.peer_type);
            QString avatar;
            const QString name = searchPeerName(type, r.peer_id, r.peer_name, &avatar);

            QString summary = previewText(r.body, r.kind);
            summary.replace(QLatin1Char('\n'), QLatin1Char(' '));
            summary.replace(QLatin1Char('\r'), QLatin1Char(' '));

            auto *item = new QListWidgetItem;
            item->setData(RoleId, r.peer_id);
            item->setData(RoleType, r.peer_type);
            item->setData(RoleName, name);
            item->setData(RoleLocalId, r.local_id);
            item->setSizeHint(QSize(0, 64));

            auto *widget = new ChatItem;
            widget->updateInfo(name, summary, searchResultTime(r.ts));
            widget->setAvatar(avatar, name);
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

    const QString tab_style = QStringLiteral(
        "QPushButton { border:1px solid %1; border-radius:6px; padding:4px 10px;"
        " background:%2; color:%3; }"
        "QPushButton:checked { background:%4; border-color:%5; color:%6; font-weight:bold; }")
        .arg(t.css(t.borderColor()), t.css(t.panelBg()), t.css(t.textSecondary()),
             t.css(t.accent().lighter(185)), t.css(t.accent()),
             t.css(t.textPrimary()));
    ui->btnTabFriends->setStyleSheet(tab_style);
    ui->btnTabGroups->setStyleSheet(tab_style);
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
        ui->btnChat, ui->btnContacts, ui->btnSettings, m_btn_system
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
    set_nav_icon(m_btn_system, NavIcons::system(color, selected_color));
    refreshSystemBadge();
}

void MainWindow::refreshSystemBadge()
{    if (!m_btn_system || !m_store.isOpen())
        return;
    const int unread = m_store.unreadSystemMessageCount();
    m_btn_system->setText(QString());
    m_btn_system->setToolTip(unread > 0
                                 ? QStringLiteral("系统消息（%1）").arg(unread)
                                 : QStringLiteral("系统消息"));
    if (m_system_badge)
    {
        m_system_badge->setText(unread > 99 ? QStringLiteral("99+")
                                            : QString::number(unread));
        m_system_badge->setVisible(unread > 0);
        m_system_badge->move(30, 2);
        m_system_badge->raise();
    }
}

void MainWindow::openSystemCenter()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("系统消息"));
    dlg.resize(460, 520);

    auto *layout = new QVBoxLayout(&dlg);
    auto *list = new QListWidget(&dlg);
    list->setAlternatingRowColors(true);
    layout->addWidget(list, 1);

    const QList<LocalSystemMessage> messages = m_store.systemMessages(200);
    for (const LocalSystemMessage &m : messages)
    {
        const QString time = QDateTime::fromMSecsSinceEpoch(m.ts).toString(QStringLiteral("MM-dd HH:mm"));
        auto *item = new QListWidgetItem(QStringLiteral("[%1] %2\n%3").arg(time, m.title, m.body), list);
        item->setData(Qt::UserRole, m.id);
        if (!m.read)
        {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
    }
    if (messages.isEmpty())
    {
        auto *empty = new QListWidgetItem(QStringLiteral("暂无系统消息"), list);
        empty->setFlags(Qt::NoItemFlags);
        empty->setForeground(QColor(0x99, 0x99, 0x99));
    }

    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item)
    {
        const qint64 id = item ? item->data(Qt::UserRole).toLongLong() : 0;
        if (id > 0)
        {
            m_store.markSystemRead(id);
            item->setFont(font());
            refreshSystemBadge();
        }
    });

    auto *buttons = new QHBoxLayout;
    auto *mark_all = new QPushButton(QStringLiteral("全部已读"), &dlg);
    connect(mark_all, &QPushButton::clicked, &dlg, [this, list]()
    {
        m_store.markAllSystemRead();
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setFont(font());
        refreshSystemBadge();
    });
    auto *close = new QPushButton(QStringLiteral("关闭"), &dlg);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    buttons->addWidget(mark_all);
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    dlg.exec();
    refreshSystemBadge();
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
        on_btnCreateGroup_clicked();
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

TextBubble *MainWindow::sendMessageBody(const QString &body, int kind)
{
    if (m_current_peer_id <= 0)
        return nullptr;

    // 发送新消息时以最新消息为准，取消尚未完成的搜索跳转定位
    m_scroll_target_local_id = 0;
    if (m_bubble_scroll_settle_timer)
        m_bubble_scroll_settle_timer->stop();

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
        return bubble;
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
        TextBubble *self_bubble =
            addBubble(m_my_info.nickname, body, true, now, read_state, m_my_info.avatar, kind);

        // 接收方（左侧）：同一条消息作为"收到"的那一条
        m_store.saveMessage(peer_type, m_current_peer_id, false, body, ts, 0, QString(), kind);
        addBubble(m_my_info.nickname, body, false, now, StateNone, m_my_info.avatar, kind);

        updateConversationPreview(m_current_conv_key, previewText(body, kind), now.toString("HH:mm"));
        return self_bubble;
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
    return bubble;
}

QString MainWindow::previewText(const QString &body, int kind) const
{
    if (kind == 1)
        return QStringLiteral("[图片]");

    if (kind == 2)
    {
        const QJsonObject meta = QJsonDocument::fromJson(body.toUtf8()).object();
        const QString name = meta.value(QStringLiteral("name")).toString();
        if (meta.value(QStringLiteral("as_file")).toBool())
            return name.isEmpty() ? QStringLiteral("[文件]")
                                  : QStringLiteral("[文件] %1").arg(name);
        if (name.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive)
            || name.endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive)
            || name.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)
            || name.endsWith(QStringLiteral(".gif"), Qt::CaseInsensitive)
            || name.endsWith(QStringLiteral(".webp"), Qt::CaseInsensitive))
            return QStringLiteral("[图片]");
        return name.isEmpty() ? QStringLiteral("[文件]") : QStringLiteral("[文件] %1").arg(name);
    }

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

    // 尺寸超过上限的图片按文件发送，不进入实时图片渲染流程。
    if (img.width() > kMaxInlineImageEdge || img.height() > kMaxInlineImageEdge)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return;
        uploadFileBytes(QFileInfo(path).fileName(), f.readAll(), true);
        return;
    }

    sendImage(img);
}

void MainWindow::uploadFileBytes(const QString &name, const QByteArray &bytes, bool as_file)
{
    if (bytes.isEmpty() || bytes.size() > 50LL * 1024 * 1024)
    {
        QMessageBox::warning(this, QStringLiteral("发送文件"),
                             QStringLiteral("文件为空或超过 50MB"));
        return;
    }

    m_upload_bytes = bytes;
    m_upload_name = name;
    m_upload_as_file = as_file;

    Protocol::FileUploadBegin req;
    req.name = m_upload_name;
    req.size = m_upload_bytes.size();
    m_sc->sendMessage(Protocol::MessageType::File_upload_begin, req.toJson());
}

void MainWindow::sendImage(QImage img)
{
    if (img.isNull() || m_current_peer_id <= 0)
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
        uploadFileBytes(QStringLiteral("图片_%1.png")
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

    uploadFileBytes(QStringLiteral("图片_%1.jpg")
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
    if (m_current_peer_id <= 0)
    {
        return;
    }

    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("选择文件"));
    if (path.isEmpty())
        return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return;

    uploadFileBytes(QFileInfo(path).fileName(), f.readAll(), false);
}

void MainWindow::startDownload(const QString &file_id, const QString &name)
{
    if (file_id.isEmpty())
        return;

    // Download 目录下已经有该文件时直接复用，不发重复下载请求。
    const QString existing = LocalStore::downloadFilePath(file_id, name);
    if (QFile::exists(existing))
    {
        if (m_store.isOpen())
            m_store.markFileDownloaded(file_id, existing);
        if (TextBubble *b = m_file_bubbles.value(file_id, nullptr))
            b->setFileDownloaded();
        return;
    }

    m_download_names[file_id] = name;
    m_download_buffers[file_id].clear();
    m_download_kinds[file_id] = QStringLiteral("file");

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


void MainWindow::ensureGroupRequestEntry()
{
    if (m_group_model->indexOf(static_cast<int>(ContactType::Group), GroupRequestEntryId).isValid())
        return;

    ContactEntry entry;
    entry.type = static_cast<int>(ContactType::Group);
    entry.id = GroupRequestEntryId;
    entry.name = QStringLiteral("群组申请");
    entry.request = true;
    m_group_model->addFront(entry);
    updateGroupRequestEntry();
}

void MainWindow::updateGroupRequestEntry()
{
    const QModelIndex idx =
        m_group_model->indexOf(static_cast<int>(ContactType::Group), GroupRequestEntryId);
    if (!idx.isValid())
        return;

    ContactEntry entry = m_group_model->at(idx.row());
    const int n = m_pending_group_requests.size();
    entry.name = n > 0 ? QStringLiteral("群组申请（%1）").arg(n) : QStringLiteral("群组申请");
    entry.badge = n;
    entry.subtitle = n > 0 ? QStringLiteral("有 %1 条待处理").arg(n)
                           : QStringLiteral("暂无新的群组申请");
    m_group_model->update(entry.type, entry.id, entry);
}

void MainWindow::rebuildGroupColumn(const QList<Protocol::GroupInfo> &groups)
{
    m_group_model->clear();
    ensureGroupRequestEntry();

    for (const auto &g : groups)
    {
        m_group_names.insert(g.group_id, g.name);
        m_group_avatars.insert(g.group_id, g.avatar);
        m_group_owners[g.group_id] = g.owner_id;
        m_group_member_counts[g.group_id] = g.member_count;
        m_group_profile_versions[g.group_id] = g.profile_version;
        if (m_store.isOpen())
            m_group_remarks[g.group_id] = m_store.groupRemark(g.group_id);
        const QString display = groupDisplayName(g.group_id);
        if (m_detail_group_id == g.group_id && m_group_detail)
            m_group_detail->setGroupRemark(m_group_remarks.value(g.group_id));

        if (m_conversations.contains(conversationKey(ContactType::Group, g.group_id)))
            updateContactName(ContactType::Group, g.group_id, display);

        addContact(ContactType::Group, g.group_id, display,
                   QStringLiteral("%1 位成员").arg(g.member_count), g.avatar);
    }

    if (groups.isEmpty())
        addContact(ContactType::Group, 0, QStringLiteral("还没有群聊"), QString(),
                   QString(), false, false, 0, false, true);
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
    CreateGroupDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    Protocol::GroupCreateRequest req;
    req.name = dialog.groupName();
    req.avatar = dialog.avatarData();
    if (req.name.isEmpty() || req.avatar.isEmpty())
        return;
    m_sc->sendMessage(Protocol::MessageType::Group_create, req.toJson());
}

void MainWindow::on_listGroups_clicked(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const ContactEntry entry = m_group_model->at(index.row());
    if (entry.empty)
        return;

    if (entry.id == GroupRequestEntryId)
    {
        ui->stackList->setCurrentIndex(4);      // page_group_requests
        refreshGroupRequestList();
        m_sc->sendMessage(Protocol::MessageType::Group_request_list, {});
        return;
    }

    openConversation(ContactType::Group, entry.id, entry.name);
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
                                 m_group_member_counts.value(m_detail_group_id),
                                 m_group_avatars.value(m_detail_group_id));
    const QString remark = m_store.isOpen()
                               ? m_store.groupRemark(m_detail_group_id)
                               : m_group_remarks.value(m_detail_group_id);
    m_group_remarks[m_detail_group_id] = remark;
    m_group_detail->setGroupRemark(remark);
    m_group_detail->setMyNickname(m_my_group_nicknames.value(m_detail_group_id,
                                                             m_my_info.nickname));

    m_detail_window->setCurrentPage(m_group_detail);
    m_detail_window->showAt(ui->scrollMsgs);
    requestGroupDetail(m_detail_group_id);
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
        nickname = profile.remark.isEmpty() ? profile.nickname : profile.remark;
        avatar = profile.avatar;
    }
    else if (m_friends.contains(m_detail_friend_id))
    {
        const Protocol::FriendInfo &f = m_friends[m_detail_friend_id];
        account = f.account;
        nickname = f.remark.isEmpty() ? f.nickname : f.remark;
        avatar = f.avatar;
    }
    else
    {
        account = contactDisplayName(ContactType::Friend, m_detail_friend_id);
        nickname = account;
        avatar = m_avatar_by_user.value(m_detail_friend_id);
    }

    m_friend_detail->setFriend(m_detail_friend_id, account, nickname, avatar);
    Protocol::FriendInfo detail_profile;
    bool have_detail = m_store.userProfile(m_detail_friend_id, detail_profile);
    if (!have_detail && m_friends.contains(m_detail_friend_id))
    {
        detail_profile = m_friends.value(m_detail_friend_id);
        have_detail = true;
    }
    if (have_detail)
        m_friend_detail->setProfileDetails(detail_profile.signature, detail_profile.remark,
                                           detail_profile.muted, detail_profile.blocked);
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

    Protocol::FriendDeleteRequest req;
    req.to_id = uid;
    m_sc->sendMessage(Protocol::MessageType::Friend_delete, req.toJson());
}

void MainWindow::onLeaveGroup()
{
    if (m_current_peer_type != ContactType::Group || m_current_peer_id <= 0)
        return;

    ConfirmDialog confirm(QStringLiteral("退出群聊"),
                          QStringLiteral("确定退出该群聊吗？聊天记录不会删除。"),
                          QStringLiteral("退出"), this);
    if (confirm.exec() != QDialog::Accepted)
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

    const Protocol::GroupMemberInfo member = m_group_members.value(user_id);
    const qint64 group_id = m_detail_group_id;
    const qint64 owner_id = m_group_owners.value(group_id);
    const bool can_remove = owner_id == m_my_info.uid
                            && user_id != m_my_info.uid
                            && user_id != owner_id;

    MemberProfileDialog dlg(member, can_remove, this);
    if (dlg.exec() != QDialog::Accepted || !dlg.removeRequested())
        return;

    const QString shown = member.group_nickname.isEmpty() ? member.nickname
                                                          : member.group_nickname;
    ConfirmDialog confirm(QStringLiteral("移出群聊"),
                          QStringLiteral("确定将 %1 移出群聊吗？聊天记录不会删除。").arg(shown),
                          QStringLiteral("移出"), this);
    if (confirm.exec() != QDialog::Accepted)
        return;

    Protocol::GroupRemoveMemberRequest req;
    req.group_id = group_id;
    req.to_id = user_id;
    m_group_detail->showStatus(QStringLiteral("正在移出..."));
    m_sc->sendMessage(Protocol::MessageType::Group_remove_member, req.toJson());
}

void MainWindow::onGroupNameSubmitted(const QString &name)
{
    if (m_detail_group_id <= 0)
        return;

    const QString remark = name.trimmed();
    m_group_remarks[m_detail_group_id] = remark;
    if (m_store.isOpen())
        m_store.setGroupRemark(m_detail_group_id, remark);

    m_group_detail->setGroupRemark(remark);
    m_group_detail->endGroupNameEdit();
    m_group_detail->showStatus(remark.isEmpty()
                                   ? QStringLiteral("群备注已清除")
                                   : QStringLiteral("群备注已保存"));

    const QString display = groupDisplayName(m_detail_group_id);
    updateContactName(ContactType::Group, m_detail_group_id, display);
    updateGroupListText(m_detail_group_id);
    if (m_current_peer_type == ContactType::Group && m_current_peer_id == m_detail_group_id)
        ui->labelChatTitle->setText(display);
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

    // 好友全部展示；已经在群里的项在对话框中勾选并禁用。
    QList<Protocol::FriendInfo> candidates;
    for (auto it = m_friends.constBegin(); it != m_friends.constEnd(); ++it)
    {
        const Protocol::FriendInfo &f = it.value();
        if (f.id == m_my_info.uid)
            continue;
        candidates.append(f);
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const Protocol::FriendInfo &a, const Protocol::FriendInfo &b)
    {
        const QString an = a.nickname.isEmpty() ? a.account : a.nickname;
        const QString bn = b.nickname.isEmpty() ? b.account : b.nickname;
        return an.localeAwareCompare(bn) < 0;
    });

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

    int expected = 0;
    for (qint64 to_id : selected)
    {
        Protocol::GroupInviteRequest req;
        req.group_id = group_id;
        req.to_id = to_id;
        req.message = QStringLiteral("%1 邀请好友加入群聊").arg(m_my_info.nickname);

        if (!m_sc->sendMessage(Protocol::MessageType::Group_invite, req.toJson()).isEmpty())
            ++expected;
    }

    if (expected == 0)
    {
        if (m_detail_group_id > 0)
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
    const QString name = groupDisplayName(group_id);
    const int count = m_group_member_counts.value(group_id, 0);

    const ContactEntry old = m_group_model->entryOf(static_cast<int>(ContactType::Group), group_id);
    if (old.id == group_id)
    {
        ContactEntry updated = old;
        updated.name = name;
        updated.subtitle = QStringLiteral("%1 位成员").arg(count);
        m_group_model->update(updated.type, updated.id, updated);
    }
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
    if (m_current_peer_id <= 0)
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
