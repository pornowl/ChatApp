#include "ratelimiter.h"

#include <QDateTime>
#include <QMutexLocker>

RateLimiter::Decision RateLimiter::hit(QHash<QString, Bucket> &table, const QString &key,
                                       int limit, int window_sec)
{
    Decision result;

    if (key.isEmpty() || limit <= 0 || window_sec <= 0)
        return result;

    QMutexLocker locker(&m_mutex);

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 window_ms = static_cast<qint64>(window_sec) * 1000;

    Bucket &bucket = table[key];
    if (bucket.start_ms == 0 || now - bucket.start_ms >= window_ms)
    {
        bucket.start_ms = now;
        bucket.count = 0;
    }

    if (bucket.count >= limit)
    {
        const qint64 remain = window_ms - (now - bucket.start_ms);
        result.allowed = false;
        result.retry_after_sec = static_cast<int>((qMax<qint64>(0, remain) + 999) / 1000);
        return result;
    }

    ++bucket.count;
    return result;
}

RateLimiter::Decision RateLimiter::checkAccount(const QString &account, int limit, int window_sec)
{
    return hit(m_accounts, account, limit, window_sec);
}

RateLimiter::Decision RateLimiter::checkIp(const QString &ip, int limit, int window_sec)
{
    return hit(m_ips, ip, limit, window_sec);
}

void RateLimiter::resetAccount(const QString &account)
{
    if (account.isEmpty())
        return;

    QMutexLocker locker(&m_mutex);
    m_accounts.remove(account);
}

void RateLimiter::prune(int older_than_sec)
{
    QMutexLocker locker(&m_mutex);

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 age_ms = static_cast<qint64>(qMax(60, older_than_sec)) * 1000;

    for (auto it = m_accounts.begin(); it != m_accounts.end();)
    {
        if (now - it->start_ms > age_ms)
            it = m_accounts.erase(it);
        else
            ++it;
    }

    for (auto it = m_ips.begin(); it != m_ips.end();)
    {
        if (now - it->start_ms > age_ms)
            it = m_ips.erase(it);
        else
            ++it;
    }
}
