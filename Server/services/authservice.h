#pragma once

#include "sessiongateway.h"
#include "ratelimiter.h"
#include <QThreadPool>
#include <QAtomicInt>

class AuthService : public QObject
{
    Q_OBJECT
public:
    explicit AuthService(SessionGateway &gateway);
    ~AuthService() override;
    void prune() { m_rate_limiter.prune(qMax(120, m_auth_window_sec * 2)); }
    void handleRegisterMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleAccountCheckMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleLoginMsg(QTcpSocket *sc, const Protocol::MessageData &msg);

signals:
    void loggedIn(QTcpSocket *socket, qint64 userId);

private:
    QString clientIp(QTcpSocket *sc) const;
    bool allowAuthAttempt(QTcpSocket *sc, const QString &account,
                          bool check_account, QString &err);
    void sendRegisterResponse(QTcpSocket *sc, const QString &request_id,
                              const Protocol::RegisterResponse &res);
    void handleTokenLogin(QTcpSocket *sc, const Protocol::LoginRequest &req,
                          const QString &request_id);
    void sendLoginResponse(QTcpSocket *sc, const QString &request_id,
                           const Protocol::LoginResponse &res);
    void finishLogin(QTcpSocket *sc, const Protocol::LoginResponse &res,
                     const QString &request_id, const QString &account);

    SessionGateway &m_gateway;
    QThreadPool m_auth_pool;
    // 认证限流 / 队列
    RateLimiter m_rate_limiter;
    QAtomicInt m_auth_queue;
    int m_auth_queue_max = 64;
    int m_auth_account_limit = 5;
    int m_auth_ip_limit = 60;
    int m_auth_window_sec = 60;
};
