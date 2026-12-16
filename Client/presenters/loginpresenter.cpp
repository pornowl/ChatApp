#include "loginpresenter.h"
#include "passwordhash.h"
#include <utility>

using Protocol::MessageType;

LoginPresenter::LoginPresenter(RequestSender send) : m_send(std::move(send)) {}

void LoginPresenter::resetCheck()
{
    m_registerId.clear();
    m_checked.clear();
    m_checkId.clear();
    m_exists = false;
    emit accountHint({}, HintKind::Info);
}

void LoginPresenter::checkAccount(QString account)
{
    account = account.trimmed();
    if (account.isEmpty())
        return resetCheck();
    if (account == m_checked)
        return;
    m_exists = false;
    m_checked = account;
    m_checkId = m_send(MessageType::Account_check, Protocol::AccountCheckRequest{account}.toJson());
    if (m_checkId.isEmpty())
    {
        m_checked.clear();
        emit accountHint(tr("未连接服务器，暂时无法检查账号"), HintKind::Info);
    }
    else
        emit accountHint(tr("正在检查账号…"), HintKind::Info);
}

void LoginPresenter::registerAccount(QString account, const QString &password, QString nickname)
{
    account = account.trimmed();
    nickname = nickname.trimmed();
    if (account.isEmpty() || password.isEmpty() || nickname.isEmpty())
    {
        emit registerHint(account.isEmpty() ? tr("请输入账号") :
                          password.isEmpty() ? tr("请输入密码") : tr("请输入昵称"), true);
        emit focus(account.isEmpty() ? Field::NewAccount :
                   password.isEmpty() ? Field::NewPassword : Field::Nickname);
        return;
    }
    if (m_exists && account == m_checked)
    {
        emit accountHint(tr("账号已存在"), HintKind::Error);
        emit focus(Field::NewAccount);
        return;
    }
    emit registerHint({}, false);
    m_registerAccount = account;
    Protocol::RegisterRequest req{account, PasswordHash::clientHash(password), nickname};
    m_registerId = m_send(MessageType::Register, req.toJson());
    if (m_registerId.isEmpty())
        emit registerHint(tr("未连接服务器，请稍后重试"), true);
}

void LoginPresenter::login(QString account, const QString &password)
{
    account = account.trimmed();
    if (account.isEmpty() || password.isEmpty())
    {
        emit loginHint(account.isEmpty() ? tr("请输入账号") : tr("请输入密码"), true);
        emit focus(account.isEmpty() ? Field::Account : Field::Password);
        return;
    }
    emit loginHint({}, false);
    m_loginAccount = account;
    Protocol::LoginRequest req{account, PasswordHash::clientHash(password)};
    m_loginId = m_send(MessageType::Login, req.toJson());
    if (m_loginId.isEmpty())
        emit loginHint(tr("未连接服务器，请稍后重试"), true);
}

void LoginPresenter::handleMessage(const Protocol::MessageData &msg)
{
    if (msg.request_id.isEmpty())
        return;
    if (msg.type == MessageType::Account_check_result && msg.request_id == m_checkId)
    {
        m_checkId.clear();
        const auto res = Protocol::AccountCheckResult::fromJson(msg.data);
        if (!res || !res->ok || res->account != m_checked)
        {
            m_checked.clear();
            emit accountHint(tr("暂时无法检查账号，请稍后重试"), HintKind::Info);
            return;
        }
        m_exists = res->exists;
        emit accountHint(m_exists ? tr("账号已存在") : tr("账号可用"),
                         m_exists ? HintKind::Error : HintKind::Success);
    }
    else if (msg.type == MessageType::Register && msg.request_id == m_registerId)
    {
        m_registerId.clear();
        const auto res = Protocol::RegisterResponse::fromJson(msg.data);
        if (!res)
            emit registerHint(tr("服务端返回异常，请稍后重试"), true);
        else if (res->ok)
        {
            resetCheck();
            emit registered(m_registerAccount);
        }
        else if (res->err.contains(tr("账号已存在")) && m_registerAccount == m_checked)
        {
            m_checkId.clear();
            m_exists = true;
            emit accountHint(res->err, HintKind::Error);
            emit focus(Field::NewAccount);
        }
        else
            emit registerHint(res->err.isEmpty() ? tr("注册失败，请稍后重试") : res->err, true);
    }
    else if (msg.type == MessageType::Login && msg.request_id == m_loginId)
    {
        m_loginId.clear();
        const auto res = Protocol::LoginResponse::fromJson(msg.data);
        if (!res)
            emit loginHint(tr("服务端返回异常，请稍后重试"), true);
        else if (!res->ok)
        {
            emit loginHint(res->err.isEmpty() ? tr("账号或密码错误") : res->err, true);
            emit focus(Field::Password);
        }
        else
        {
            SelfInfo info{res->uid, m_loginAccount, res->nickname, res->avatar, res->signature};
            emit authenticated(info, res->token);
        }
    }
}
