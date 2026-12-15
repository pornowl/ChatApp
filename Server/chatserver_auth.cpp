// 认证：注册、登录、账号检查、PBKDF2 线程池。
#include "chatserver.h"
#include "logger.h"
#include "servermetrics.h"
#include "tokens.h"
#include "accountrules.h"

#include <QDateTime>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QStringList>

// 注册时随机挑一个初始头像。名字要和客户端 qrc 里的文件名一致。
static const QStringList kAvatarPool = []()
{
    QStringList names;
    names.reserve(20);
    for (int i = 1; i <= 20; ++i)
        names.append(QStringLiteral("%1.png").arg(i, 2, 10, QLatin1Char('0')));
    return names;
}();

static QString randomAvatar()
{
    return kAvatarPool.at(QRandomGenerator::global()->bounded(kAvatarPool.size()));
}

namespace
{
constexpr int kPasswordIterations = 120000;

QString randomSalt()
{
    QByteArray salt(16, '\0');
    for (int i = 0; i < salt.size(); ++i)
        salt[i] = static_cast<char>(QRandomGenerator::global()->bounded(256));
    return QString::fromLatin1(salt.toHex());
}

// client_hash：客户端发来的 SHA-256；salt：每个用户独立的随机盐
QString deriveStoredPassword(const QString &client_hash, const QString &salt, int iterations)
{
    const QByteArray key = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256,
        client_hash.toUtf8(),
        salt.toUtf8(),
        qMax(1000, iterations),
        32);
    return QString::fromLatin1(key.toHex());
}

bool constantTimeEquals(const QString &a, const QString &b)
{
    const QByteArray left = a.toUtf8();
    const QByteArray right = b.toUtf8();
    if (left.size() != right.size())
        return false;

    unsigned char diff = 0;
    for (int i = 0; i < left.size(); ++i)
        diff |= static_cast<unsigned char>(left[i] ^ right[i]);
    return diff == 0;
}
}


// 账号注册
QString ChatServer::clientIp(QTcpSocket *sc) const
{
    return sc ? sc->peerAddress().toString() : QStringLiteral("unknown");
}

bool ChatServer::allowAuthAttempt(QTcpSocket *sc, const QString &account,
                                  bool check_account, QString &err)
{
    const QString ip = clientIp(sc);

    const RateLimiter::Decision ip_decision =
        m_rate_limiter.checkIp(ip, m_auth_ip_limit, m_auth_window_sec);
    if (!ip_decision.allowed)
    {
        err = QStringLiteral("请求过于频繁，请 %1 秒后再试").arg(ip_decision.retry_after_sec);
        ServerMetrics::instance().recordRateLimited();
        LOG_WARNING() << "认证被 IP 限流 ip =" << ip
                      << " account =" << account
                      << " retry =" << ip_decision.retry_after_sec << "s";
        return false;
    }

    if (check_account && !account.isEmpty())
    {
        const RateLimiter::Decision account_decision =
            m_rate_limiter.checkAccount(account, m_auth_account_limit, m_auth_window_sec);
        if (!account_decision.allowed)
        {
            err = QStringLiteral("尝试次数过多，请 %1 秒后再试")
                      .arg(account_decision.retry_after_sec);
            ServerMetrics::instance().recordRateLimited();
            LOG_WARNING() << "认证被账号限流 account =" << account
                          << " ip =" << ip
                          << " retry =" << account_decision.retry_after_sec << "s";
            return false;
        }
    }

    return true;
}

void ChatServer::handleRegisterMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::RegisterRequest::fromJson(msg.data);
    const QString request_id = msg.request_id;

    Protocol::RegisterResponse res;
    if (!req)
    {
        res.ok = false;
        res.err = "消息格式非法";
        sendRegisterResponse(sc, request_id, res);
        return;
    }

    ClientInfo &client = m_clients[sc];
    if (client.m_auth_pending)
    {
        res.ok = false;
        res.err = "正在处理上一个请求，请稍候";
        sendRegisterResponse(sc, request_id, res);
        return;
    }

    const AccountRules::CheckResult account_check = AccountRules::checkAccount(req->account);
    const AccountRules::CheckResult nickname_check = AccountRules::checkNickname(req->nickname);
    const AccountRules::CheckResult password_check = AccountRules::checkPassword(req->password);

    if (!account_check.ok)
    {
        res.ok = false;
        res.err = account_check.error;
        sendRegisterResponse(sc, request_id, res);
        return;
    }
    if (!nickname_check.ok)
    {
        res.ok = false;
        res.err = nickname_check.error;
        sendRegisterResponse(sc, request_id, res);
        return;
    }
    if (!password_check.ok)
    {
        res.ok = false;
        res.err = password_check.error;
        sendRegisterResponse(sc, request_id, res);
        return;
    }

    const QString account = account_check.value;

    QString limit_err;
    if (!allowAuthAttempt(sc, account, false, limit_err))
    {
        res.ok = false;
        res.err = limit_err;
        sendRegisterResponse(sc, request_id, res);
        return;
    }

    if (m_auth_queue.loadAcquire() >= m_auth_queue_max)
    {
        res.ok = false;
        res.err = "服务器繁忙，请稍后重试";
        ServerMetrics::instance().recordAuthRejected();
        LOG_WARNING() << "认证队列已满，拒绝注册请求 ip =" << clientIp(sc);
        sendRegisterResponse(sc, request_id, res);
        return;
    }

    // 先查重：重复账号直接返回，不用白算一次 120k PBKDF2
    SqlScope sql_scope(QStringLiteral("auth.register.check"));

    QSqlQuery exists;
    exists.prepare("SELECT 1 FROM users WHERE account = ? LIMIT 1;");
    exists.addBindValue(account);
    if (!exists.exec())
    {
        res.ok = false;
        res.err = "服务端故障，请稍后重试";
        sendRegisterResponse(sc, request_id, res);
        return;
    }
    if (exists.next())
    {
        res.ok = false;
        res.err = "账号已存在";
        sendRegisterResponse(sc, request_id, res);
        return;
    }

    client.m_auth_pending = true;
    m_auth_queue.ref();
    ServerMetrics::instance().setAuthPending(m_auth_queue.loadAcquire());

    const QString nickname = nickname_check.value;
    const QString client_hash = req->password;
    const QString salt = randomSalt();
    const QString avatar = randomAvatar();

    m_auth_pool.start([this, sc, request_id, account, nickname, client_hash, salt, avatar]()
    {
        // 纯 CPU：放在线程池里算，主事件循环继续收发消息
        const QString stored = deriveStoredPassword(client_hash, salt, kPasswordIterations);

        m_auth_queue.deref();
        ServerMetrics::instance().setAuthPending(m_auth_queue.loadAcquire());

        QMetaObject::invokeMethod(this, [this, sc, request_id, account, nickname,
                                         stored, salt, avatar]()
        {
            if (m_clients.contains(sc))
                m_clients[sc].m_auth_pending = false;

            Protocol::RegisterResponse res;
            SqlScope sql_insert(QStringLiteral("auth.register.insert"));

            QSqlDatabase db = QSqlDatabase::database();
            db.transaction();

            QSqlQuery q(db);
            q.prepare("INSERT INTO users (account, password, nickname, avatar) VALUES (?, ?, ?, ?);");
            q.addBindValue(account);
            q.addBindValue(stored);
            q.addBindValue(nickname);
            q.addBindValue(avatar);

            if (!q.exec())
            {
                LOG_DEBUG() << q.lastError().text();
                db.rollback();
                res.ok = false;
                res.err = "账号已存在";
            }
            else
            {
                const qint64 new_id = q.lastInsertId().toLongLong();

                QSqlQuery s(db);
                s.prepare("INSERT INTO user_password_salts(user_id, salt, iterations) VALUES (?, ?, ?);");
                s.addBindValue(new_id);
                s.addBindValue(salt);
                s.addBindValue(kPasswordIterations);

                if (new_id <= 0 || !s.exec())
                {
                    LOG_DEBUG() << "保存密码盐失败:" << s.lastError().text();
                    db.rollback();
                    res.ok = false;
                    res.err = "服务端保存失败，请重试";
                }
                else
                {
                    db.commit();

                    QSqlQuery self_friend(db);
                    self_friend.prepare("INSERT INTO friends (user_id, friend_id) VALUES (?, ?);");
                    self_friend.addBindValue(new_id);
                    self_friend.addBindValue(new_id);
                    if (!self_friend.exec())
                        LOG_DEBUG() << "账号: " << account << " 添加自己为好友失败: "
                                 << self_friend.lastError().text();

                    res.ok = true;
                    res.err = "";
                }
            }

            if (m_clients.contains(sc))
                sendRegisterResponse(sc, request_id, res);
        }, Qt::QueuedConnection);
    });
}

void ChatServer::sendRegisterResponse(QTcpSocket *sc, const QString &request_id,
                                      const Protocol::RegisterResponse &res)
{
    Protocol::MessageData out;
    out.type = Protocol::MessageType::Register;
    out.request_id = request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleAccountCheckMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::AccountCheckRequest::fromJson(msg.data);
    Protocol::AccountCheckResult res;

    if (!req)
    {
        res.ok = false;
        res.err = QStringLiteral("消息格式非法");
    }
    else
    {
        SqlScope sql_scope(QStringLiteral("auth.account_check"));
        res.account = req->account.trimmed();

        QSqlQuery q;
        q.prepare("SELECT 1 FROM users WHERE account = ? LIMIT 1;");
        q.addBindValue(res.account);

        if (!q.exec())
        {
            LOG_DEBUG() << "查询账号是否存在失败:" << q.lastError().text();
            res.ok = false;
            res.err = QStringLiteral("服务端查询失败");
        }
        else
        {
            res.ok = true;
            res.exists = q.next();
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::Account_check_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleLoginMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::LoginRequest::fromJson(msg.data);
    const QString request_id = msg.request_id;
    Protocol::LoginResponse res;

    if (!req)
    {
        res.ok = false;
        res.err = "消息格式非法";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    ClientInfo &client = m_clients[sc];
    if (client.m_auth_pending)
    {
        res.ok = false;
        res.err = "正在处理上一个请求，请稍候";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    const QString account = req->account.trimmed();

    if (!req->token.isEmpty())
    {
        handleTokenLogin(sc, *req, request_id);
        return;
    }

    if (req->password.isEmpty())
    {
        res.ok = false;
        res.err = "消息格式非法";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    QString limit_err;
    if (!allowAuthAttempt(sc, account, true, limit_err))
    {
        res.ok = false;
        res.err = limit_err;
        sendLoginResponse(sc, request_id, res);
        return;
    }

    SqlScope sql_scope(QStringLiteral("auth.login.lookup"));

    QSqlQuery q;
    q.prepare("SELECT u.user_id, u.nickname, u.avatar, u.password, s.salt, s.iterations, u.signature "
              "FROM users u LEFT JOIN user_password_salts s ON s.user_id = u.user_id "
              "WHERE u.account = ?;");
    q.addBindValue(account);

    if (!q.exec())
    {
        LOG_DEBUG() << "数据库错误：" << q.lastError().text();
        res.ok = false;
        res.err = "服务端故障，请稍后重试";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    if (!q.next())
    {
        res.ok = false;
        res.err = "账号或密码错误，请确认后重试";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    const qint64 user_id = q.value(0).toLongLong();
    const QString nickname = q.value(1).toString();
    const QString avatar = q.value(2).toString();
    const QString stored = q.value(3).toString();
    const QString salt = q.value(4).toString();
    const int iterations = q.value(5).toInt();
    const QString signature = q.value(6).toString();

    if (salt.isEmpty())
    {
        res.ok = false;
        res.err = "账号数据已失效，请重新注册";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    if (m_auth_queue.loadAcquire() >= m_auth_queue_max)
    {
        res.ok = false;
        res.err = "服务器繁忙，请稍后重试";
        ServerMetrics::instance().recordAuthRejected();
        LOG_WARNING() << "认证队列已满，拒绝登录请求 account =" << account;
        sendLoginResponse(sc, request_id, res);
        return;
    }

    client.m_auth_pending = true;
    m_auth_queue.ref();
    ServerMetrics::instance().setAuthPending(m_auth_queue.loadAcquire());

    const QString client_hash = req->password;

    m_auth_pool.start([this, sc, request_id, account, user_id, nickname, avatar, signature,
                       stored, salt, iterations, client_hash]()
    {
        // 纯 CPU：PBKDF2 在线程池里跑，主事件循环不被阻塞
        const QString derived = deriveStoredPassword(client_hash, salt, iterations);
        const bool password_ok = constantTimeEquals(derived, stored);

        m_auth_queue.deref();
        ServerMetrics::instance().setAuthPending(m_auth_queue.loadAcquire());

        QMetaObject::invokeMethod(this, [this, sc, request_id, account, user_id,
                                         nickname, avatar, signature, password_ok]()
        {
            if (!m_clients.contains(sc))
                return;

            m_clients[sc].m_auth_pending = false;

            Protocol::LoginResponse res;
            if (!password_ok)
            {
                res.ok = false;
                res.err = "账号或密码错误，请确认后重试";
                sendLoginResponse(sc, request_id, res);
                return;
            }

            QString token;
            QString token_err;
            if (!TokenStore::issue(user_id, token, token_err))
            {
                LOG_WARNING() << "创建登录 token 失败 user_id =" << user_id << token_err;
                res.ok = false;
                res.err = "服务端会话创建失败，请重试";
                sendLoginResponse(sc, request_id, res);
                return;
            }

            m_rate_limiter.resetAccount(account);
            res.ok = true;
            res.uid = user_id;
            res.nickname = nickname;
            res.avatar = avatar;
            res.signature = signature;
            res.token = token;
            finishLogin(sc, res, request_id, account);
        }, Qt::QueuedConnection);
    });
}

void ChatServer::handleTokenLogin(QTcpSocket *sc, const Protocol::LoginRequest &req,
                                  const QString &request_id)
{
    Protocol::LoginResponse res;
    SqlScope sql_scope(QStringLiteral("auth.token_login"));

    QString limit_err;
    if (!allowAuthAttempt(sc, req.account.trimmed(), false, limit_err))
    {
        res.ok = false;
        res.err = limit_err;
        sendLoginResponse(sc, request_id, res);
        return;
    }

    qint64 user_id = 0;
    QString new_token;
    QString token_err;

    if (!TokenStore::rotate(req.token, user_id, new_token, token_err))
    {
        res.ok = false;
        res.err = token_err.isEmpty() ? QStringLiteral("会话已过期，请重新登录") : token_err;
        sendLoginResponse(sc, request_id, res);
        return;
    }

    QSqlQuery q;
    q.prepare("SELECT account, nickname, avatar, signature FROM users WHERE user_id = ?;");
    q.addBindValue(user_id);

    if (!q.exec() || !q.next())
    {
        LOG_WARNING() << "token 对应用户不存在 user_id =" << user_id;
        res.ok = false;
        res.err = "账号数据不存在，请重新登录";
        sendLoginResponse(sc, request_id, res);
        return;
    }

    const QString account = q.value(0).toString();

    res.ok = true;
    res.uid = user_id;
    res.nickname = q.value(1).toString();
    res.avatar = q.value(2).toString();
    res.signature = q.value(3).toString();
    res.token = new_token;

    LOG_DEBUG() << "token 登录成功 user_id =" << user_id;
    finishLogin(sc, res, request_id, account);
}

void ChatServer::sendLoginResponse(QTcpSocket *sc, const QString &request_id,
                                   const Protocol::LoginResponse &res)
{
    Protocol::MessageData out;
    out.type = Protocol::MessageType::Login;
    out.request_id = request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::finishLogin(QTcpSocket *sc, const Protocol::LoginResponse &res,
                             const QString &request_id, const QString &account)
{
    ClientInfo &client = m_clients[sc];
    client.m_user_id = res.uid;
    client.m_account = account;
    client.m_nickname = res.nickname;
    client.m_auth_pending = false;

    // 同一账号重复登录：踢掉旧连接（单端登录策略）
    if (QTcpSocket *old = m_socket_by_user.value(res.uid, nullptr))
    {
        if (old != sc)
        {
            LOG_DEBUG() << "账号" << account << "重复登录，断开旧连接";
            old->disconnectFromHost();
        }
    }
    m_socket_by_user[res.uid] = sc;

    // 登录响应先发，再补发离线消息：客户端收到登录响应后才会建主窗口
    sendLoginResponse(sc, request_id, res);

    if (res.ok && res.uid > 0)
    {
        broadcastPresence(res.uid, true);
        deliverOfflineMessages(sc, res.uid);
        deliverOfflineGroupMessages(sc, res.uid);
        deliverPendingFriendRequests(sc, res.uid);
        deliverPendingGroupRequests(sc, res.uid);
    }
}
