#ifndef RATELIMITER_H
#define RATELIMITER_H

#include <QHash>
#include <QMutex>
#include <QString>

// 固定窗口计数器：按账号限制失败/尝试次数，按 IP 限制认证请求频率。
// 只在主线程使用，内部仍加锁以便将来移到线程池。
class RateLimiter
{
public:
    struct Decision
    {
        bool allowed = true;
        int retry_after_sec = 0;
    };

    Decision checkAccount(const QString &account, int limit, int window_sec);
    Decision checkIp(const QString &ip, int limit, int window_sec);
    void resetAccount(const QString &account);
    void prune(int older_than_sec = 600);

private:
    struct Bucket
    {
        qint64 start_ms = 0;
        int count = 0;
    };

    Decision hit(QHash<QString, Bucket> &table, const QString &key,
                 int limit, int window_sec);

private:
    QHash<QString, Bucket> m_accounts;
    QHash<QString, Bucket> m_ips;
    QMutex m_mutex;
};

#endif // RATELIMITER_H
