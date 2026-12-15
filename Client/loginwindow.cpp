#include "loginwindow.h"
#include "ui_loginwindow.h"
#include "accountrules.h"
#include "passwordhash.h"
#include "windowtitlebar.h"
#include "theme.h"
#include "windoweffects.h"

#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QResizeEvent>
#include <QScreen>
#include <QTimer>


LoginWindow::LoginWindow(ChatClient *sc, QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::LoginWindow), m_sc(sc)
{
    ui->setupUi(this);
    ui->stackedWidget->setCurrentIndex(0);

    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowTitle(QStringLiteral("MyChat"));
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setMinimumSize(450, 380);
    setMaximumSize(450, 380);
    resize(450, 380);
    ui->verticalLayout_2->setContentsMargins(1, 37, 1, 1);

    m_title_bar = new WindowTitleBar(QStringLiteral("MyChat"), this);
    m_title_bar->setMaximizeVisible(false);
    m_title_bar->setDark(AppTheme::instance().isDark());
    m_title_bar->setGeometry(1, 1, width() - 2, 36);
    m_title_bar->raise();
    connect(m_title_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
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

    WindowEffects::apply(this, AppTheme::instance().isDark());

    if (QScreen *screen = QGuiApplication::primaryScreen())
    {
        const QRect avail = screen->availableGeometry();
        move(avail.center() - rect().center());
    }
    QTimer::singleShot(0, this, [this]()
    {
        if (QScreen *screen = QGuiApplication::primaryScreen())
        {
            const QRect avail = screen->availableGeometry();
            move(avail.center() - rect().center());
        }
    });

    // 密码框掩码显示，界面上也不再出现明文
    ui->passwdLineEdit->setEchoMode(QLineEdit::Password);
    ui->newPasswdLineEdit->setEchoMode(QLineEdit::Password);

    // 注册时的账号/昵称长度与个人资料修改保持一致
    ui->newAccLineEdit->setMaxLength(AccountRules::kAccountMaxLength);
    ui->newNameLineEdit->setMaxLength(AccountRules::kNicknameMaxLength);

    // 表单行内提示：登录页放在密码行下面，注册页放在昵称行下面。
    // 错误红字、成功绿字，不再用 QMessageBox。
    m_login_message = new QLabel(this);
    m_login_message->setWordWrap(true);
    m_login_message->setVisible(false);
    ui->verticalLayout_3->insertWidget(2, m_login_message);

    // 注册页账号栏的查重提示：缩进到输入框下面
    m_account_message = new QLabel(this);
    m_account_message->setWordWrap(true);
    m_account_message->setVisible(false);
    m_account_message->setIndent(ui->label_3->sizeHint().width() + 6);
    ui->verticalLayout->insertWidget(1, m_account_message);

    m_register_message = new QLabel(this);
    m_register_message->setWordWrap(true);
    m_register_message->setVisible(false);
    ui->verticalLayout->insertWidget(4, m_register_message);

    // 一开始输入就把上一次的提示收掉
    connect(ui->accountLineEdit, &QLineEdit::textEdited, this,
            [this]() { showLoginMessage(QString(), false); });
    connect(ui->passwdLineEdit, &QLineEdit::textEdited, this,
            [this]() { showLoginMessage(QString(), false); });
    connect(ui->newAccLineEdit, &QLineEdit::textEdited, this, [this]()
    {
        m_account_exists = false;
        m_last_checked_account.clear();
        showAccountMessage(QString(), HintKind::Info);
        showRegisterMessage(QString(), false);
    });
    connect(ui->newPasswdLineEdit, &QLineEdit::textEdited, this,
            [this]() { showRegisterMessage(QString(), false); });
    connect(ui->newNameLineEdit, &QLineEdit::textEdited, this,
            [this]() { showRegisterMessage(QString(), false); });

    // 账号输完、光标离开输入框时，先查一次是否已存在
    connect(ui->newAccLineEdit, &QLineEdit::editingFinished,
            this, &LoginWindow::checkAccountAvailability);

    // 表单里按回车等于点对应按钮
    connect(ui->accountLineEdit, &QLineEdit::returnPressed,
            this, &LoginWindow::on_loginPushButton_clicked);
    connect(ui->passwdLineEdit, &QLineEdit::returnPressed,
            this, &LoginWindow::on_loginPushButton_clicked);
    connect(ui->newAccLineEdit, &QLineEdit::returnPressed,
            this, &LoginWindow::on_registerNewAccPushButton_clicked);
    connect(ui->newPasswdLineEdit, &QLineEdit::returnPressed,
            this, &LoginWindow::on_registerNewAccPushButton_clicked);
    connect(ui->newNameLineEdit, &QLineEdit::returnPressed,
            this, &LoginWindow::on_registerNewAccPushButton_clicked);

    connect(m_sc, &ChatClient::messageReceived, this, &LoginWindow::onMessageReceived);
    connect(m_sc, &ChatClient::connectionError, this, [this](const QString &message)
    {
        showLoginMessage(message, true);
    });

    ui->accountLineEdit->setFocus();

    // 所有信号接好后再发起 TLS 连接，避免握手错误时 UI 还没准备好
    m_sc->connectToServer();
}

LoginWindow::~LoginWindow()
{
    delete ui;
}

void LoginWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_title_bar)
        m_title_bar->setGeometry(1, 1, qMax(0, width() - 2), 36);
}

void LoginWindow::showLoginMessage(const QString &text, bool error)
{
    if (text.isEmpty())
    {
        m_login_message->clear();
        m_login_message->setVisible(false);
        return;
    }

    m_login_message->setText(text);
    m_login_message->setStyleSheet(error
        ? QStringLiteral("color:#d93025; font-size:12px;")
        : QStringLiteral("color:#1a7f37; font-size:12px;"));
    m_login_message->setVisible(true);
}

void LoginWindow::showRegisterMessage(const QString &text, bool error)
{
    if (text.isEmpty())
    {
        m_register_message->clear();
        m_register_message->setVisible(false);
        return;
    }

    m_register_message->setText(text);
    m_register_message->setStyleSheet(error
        ? QStringLiteral("color:#d93025; font-size:12px;")
        : QStringLiteral("color:#1a7f37; font-size:12px;"));
    m_register_message->setVisible(true);
}

void LoginWindow::showAccountMessage(const QString &text, HintKind kind)
{
    if (text.isEmpty())
    {
        m_account_message->clear();
        m_account_message->setVisible(false);
        return;
    }

    QString color;
    switch (kind)
    {
    case HintKind::Error:
        color = QStringLiteral("#d93025");
        break;
    case HintKind::Success:
        color = QStringLiteral("#1a7f37");
        break;
    case HintKind::Info:
    default:
        color = QStringLiteral("#999999");
        break;
    }

    m_account_message->setText(text);
    m_account_message->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(color));
    m_account_message->setVisible(true);
}

void LoginWindow::checkAccountAvailability()
{
    const QString account = ui->newAccLineEdit->text().trimmed();

    if (account.isEmpty())
    {
        m_account_exists = false;
        m_last_checked_account.clear();
        showAccountMessage(QString(), HintKind::Info);
        return;
    }

    // 同一个账号已经查过（比如只是切换了焦点）就不重复发请求
    if (account == m_last_checked_account)
        return;

    m_account_exists = false;
    m_last_checked_account = account;
    showAccountMessage(QStringLiteral("正在检查账号…"), HintKind::Info);

    Protocol::AccountCheckRequest req{account};
    if (m_sc->sendMessage(Protocol::MessageType::Account_check, req.toJson()).isEmpty())
    {
        m_last_checked_account.clear();
        showAccountMessage(QStringLiteral("未连接服务器，暂时无法检查账号"), HintKind::Info);
    }
}

void LoginWindow::onMessageReceived(const Protocol::MessageData &msg)
{
    switch (msg.type)
    {
    case Protocol::MessageType::Account_check_result:
    {
        auto res = Protocol::AccountCheckResult::fromJson(msg.data);
        if (!res)
            break;

        // 用户已经继续修改了账号：旧请求的结果直接丢弃
        if (res->account != ui->newAccLineEdit->text().trimmed())
            break;

        if (!res->ok)
        {
            m_last_checked_account.clear();
            showAccountMessage(QStringLiteral("暂时无法检查账号，请稍后重试"), HintKind::Info);
            break;
        }

        m_account_exists = res->exists;
        showAccountMessage(res->exists ? QStringLiteral("账号已存在")
                                       : QStringLiteral("账号可用"),
                           res->exists ? HintKind::Error : HintKind::Success);
        break;
    }
    case Protocol::MessageType::Register:
    {
        auto res = Protocol::RegisterResponse::fromJson(msg.data);
        if (!res)
        {
            showRegisterMessage(QStringLiteral("服务端返回异常，请稍后重试"), true);
            break;
        }

        if (!res->ok)
        {
            const QString err = res->err.isEmpty() ? QStringLiteral("注册失败，请稍后重试")
                                                   : res->err;

            if (err.contains(QStringLiteral("账号已存在")))
            {
                // 账号问题只显示在账号栏下面
                m_account_exists = true;
                m_last_checked_account = ui->newAccLineEdit->text().trimmed();
                showAccountMessage(err, HintKind::Error);
                ui->newAccLineEdit->setFocus();
                ui->newAccLineEdit->selectAll();
            }
            else
            {
                showRegisterMessage(err, true);
            }
            break;
        }

        // 注册成功：回到登录页，账号预填好，给一条绿色行内提示
        const QString account = ui->newAccLineEdit->text().trimmed();
        ui->newAccLineEdit->clear();
        ui->newPasswdLineEdit->clear();
        ui->newNameLineEdit->clear();

        m_account_exists = false;
        m_last_checked_account.clear();
        showAccountMessage(QString(), HintKind::Info);
        showRegisterMessage(QString(), false);

        ui->stackedWidget->setCurrentIndex(0);
        ui->accountLineEdit->setText(account);
        ui->passwdLineEdit->clear();
        showLoginMessage(QStringLiteral("注册成功，请用新账号登录"), false);
        ui->passwdLineEdit->setFocus();
        break;
    }
    case Protocol::MessageType::Login:
    {
        auto res = Protocol::LoginResponse::fromJson(msg.data);
        if (!res)
        {
            showLoginMessage(QStringLiteral("服务端返回异常，请稍后重试"), true);
            break;
        }

        if (res->ok)
        {
            // 保存 token 供断线重连；密码本身不留在客户端
            m_sc->setSession(ui->accountLineEdit->text().trimmed(), res->token);

            // 只报告“登录成功”，主窗口由 main 里的控制器创建
            SelfInfo self_info;
            self_info.uid      = res->uid;
            self_info.account  = ui->accountLineEdit->text().trimmed();
            self_info.nickname = res->nickname;
            self_info.avatar   = res->avatar;
            self_info.signature = res->signature;

            emit loginSucceeded(self_info);
            this->close();   // 配合 WA_DeleteOnClose 走 deleteLater，不在槽函数里销毁自己
            break;
        }

        // 账号或密码错误：显示在登录表单下面，选中密码方便直接重输
        showLoginMessage(res->err.isEmpty() ? QStringLiteral("账号或密码错误") : res->err, true);
        ui->passwdLineEdit->setFocus();
        ui->passwdLineEdit->selectAll();
        break;
    }
    default:
        break;   // 登录窗口只关心这两类，其他消息安静忽略
    }
}


void LoginWindow::on_registerPushButton_clicked()
{
    showLoginMessage(QString(), false);
    showRegisterMessage(QString(), false);
    m_account_exists = false;
    m_last_checked_account.clear();
    showAccountMessage(QString(), HintKind::Info);
    ui->stackedWidget->setCurrentIndex(1);
    ui->newAccLineEdit->setFocus();
}


void LoginWindow::on_returnPushButton_clicked()
{
    ui->newAccLineEdit->clear();
    ui->newPasswdLineEdit->clear();
    ui->newNameLineEdit->clear();
    showRegisterMessage(QString(), false);
    m_account_exists = false;
    m_last_checked_account.clear();
    showAccountMessage(QString(), HintKind::Info);
    ui->stackedWidget->setCurrentIndex(0);
    ui->accountLineEdit->setFocus();
}

void LoginWindow::on_registerNewAccPushButton_clicked()
{
    const QString account = ui->newAccLineEdit->text().trimmed();
    const QString passwd  = ui->newPasswdLineEdit->text();
    const QString name    = ui->newNameLineEdit->text().trimmed();

    if (account.isEmpty())
    {
        showRegisterMessage(QStringLiteral("请输入账号"), true);
        ui->newAccLineEdit->setFocus();
        return;
    }
    if (passwd.isEmpty())
    {
        showRegisterMessage(QStringLiteral("请输入密码"), true);
        ui->newPasswdLineEdit->setFocus();
        return;
    }
    if (name.isEmpty())
    {
        showRegisterMessage(QStringLiteral("请输入昵称"), true);
        ui->newNameLineEdit->setFocus();
        return;
    }

    // 失焦查重已经确认账号被占用：不用再发注册请求
    if (m_account_exists)
    {
        showAccountMessage(QStringLiteral("账号已存在"), HintKind::Error);
        ui->newAccLineEdit->setFocus();
        ui->newAccLineEdit->selectAll();
        return;
    }

    showRegisterMessage(QString(), false);

    // 密码在这里先做 SHA-256，网络上传的不是明文；服务端再加盐 PBKDF2 存储
    Protocol::RegisterRequest req{account, PasswordHash::clientHash(passwd), name};
    if (m_sc->sendMessage(Protocol::MessageType::Register, req.toJson()).isEmpty())
        showRegisterMessage(QStringLiteral("未连接服务器，请稍后重试"), true);
}

void LoginWindow::on_loginPushButton_clicked()
{
    const QString account = ui->accountLineEdit->text().trimmed();
    const QString passwd  = ui->passwdLineEdit->text();

    if (account.isEmpty())
    {
        showLoginMessage(QStringLiteral("请输入账号"), true);
        ui->accountLineEdit->setFocus();
        return;
    }
    if (passwd.isEmpty())
    {
        showLoginMessage(QStringLiteral("请输入密码"), true);
        ui->passwdLineEdit->setFocus();
        return;
    }

    showLoginMessage(QString(), false);

    // 只把密码的 SHA-256 发出去，登录请求里没有明文
    Protocol::LoginRequest req{account, PasswordHash::clientHash(passwd)};
    if (m_sc->sendMessage(Protocol::MessageType::Login, req.toJson()).isEmpty())
        showLoginMessage(QStringLiteral("未连接服务器，请稍后重试"), true);
}
