#include "loginwindow.h"
#include "ui_loginwindow.h"
#include "accountrules.h"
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
    , ui(new Ui::LoginWindow)
    , m_login([sc](Protocol::MessageType type, const QJsonObject &data) {
        return sc->sendMessage(type, data);
    })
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
        m_login.resetCheck();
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

    connect(sc, &ChatClient::messageReceived, &m_login, &LoginPresenter::handleMessage);
    connect(&m_login, &LoginPresenter::loginHint, this, &LoginWindow::showLoginMessage);
    connect(&m_login, &LoginPresenter::registerHint, this, &LoginWindow::showRegisterMessage);
    connect(&m_login, &LoginPresenter::accountHint, this, &LoginWindow::showAccountMessage);
    connect(&m_login, &LoginPresenter::focus, this, [this](LoginPresenter::Field field) {
        using Field = LoginPresenter::Field;
        QLineEdit *edit = nullptr;
        switch (field)
        {
        case Field::Account: edit = ui->accountLineEdit; break;
        case Field::Password: edit = ui->passwdLineEdit; break;
        case Field::NewAccount: edit = ui->newAccLineEdit; break;
        case Field::NewPassword: edit = ui->newPasswdLineEdit; break;
        case Field::Nickname: edit = ui->newNameLineEdit; break;
        case Field::None: return;
        }
        edit->setFocus();
        edit->selectAll();
    });
    connect(&m_login, &LoginPresenter::registered, this, [this](const QString &account) {
        on_returnPushButton_clicked();
        ui->accountLineEdit->setText(account);
        ui->passwdLineEdit->clear();
        showLoginMessage(tr("注册成功，请用新账号登录"), false);
        ui->passwdLineEdit->setFocus();
    });
    connect(&m_login, &LoginPresenter::authenticated, this,
            [this, sc](const SelfInfo &info, const QString &token) {
        sc->setSession(info.account, token);
        emit loginSucceeded(info);
        close();
    });
    connect(sc, &ChatClient::connectionError, this, [this](const QString &message)
    {
        showLoginMessage(message, true);
    });

    ui->accountLineEdit->setFocus();

    // 所有信号接好后再发起 TLS 连接，避免握手错误时 UI 还没准备好
    sc->connectToServer();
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
    m_login.checkAccount(ui->newAccLineEdit->text());
}

void LoginWindow::on_registerPushButton_clicked()
{
    showLoginMessage(QString(), false);
    showRegisterMessage(QString(), false);
    m_login.resetCheck();
    ui->stackedWidget->setCurrentIndex(1);
    ui->newAccLineEdit->setFocus();
}


void LoginWindow::on_returnPushButton_clicked()
{
    ui->newAccLineEdit->clear();
    ui->newPasswdLineEdit->clear();
    ui->newNameLineEdit->clear();
    showRegisterMessage(QString(), false);
    m_login.resetCheck();
    ui->stackedWidget->setCurrentIndex(0);
    ui->accountLineEdit->setFocus();
}

void LoginWindow::on_registerNewAccPushButton_clicked()
{
    m_login.registerAccount(ui->newAccLineEdit->text(), ui->newPasswdLineEdit->text(),
                            ui->newNameLineEdit->text());
}

void LoginWindow::on_loginPushButton_clicked()
{
    m_login.login(ui->accountLineEdit->text(), ui->passwdLineEdit->text());
}
