#include "servermetrics.h"
#include "logger.h"

#include <QDateTime>
#include <QList>
#include <QMutexLocker>
#include <QPair>
#include <QStringList>
#include <QTimer>

#include <algorithm>

namespace
{
constexpr int kMaxSamples = 50000;
}

ServerMetrics &ServerMetrics::instance()
{
    static ServerMetrics metrics;
    return metrics;
}

ServerMetrics::ServerMetrics(QObject *parent)
    : QObject(parent)
{
}

void ServerMetrics::start()
{
    if (m_started)
        return;

    m_started = true;
    m_lag_clock.start();

    m_lag_timer = new QTimer(this);
    m_lag_timer->setInterval(1000);
    connect(m_lag_timer, &QTimer::timeout, this, &ServerMetrics::tickEventLoop);
    m_lag_timer->start();

    m_report_timer = new QTimer(this);
    bool interval_ok = false;
    const int interval_sec = qEnvironmentVariableIntValue("MYCHAT_METRICS_INTERVAL_SEC", &interval_ok);
    m_report_timer->setInterval(interval_ok && interval_sec > 0 ? interval_sec * 1000 : 60000);
    connect(m_report_timer, &QTimer::timeout, this, &ServerMetrics::report);
    m_report_timer->start();
}

void ServerMetrics::stop()
{
    if (!m_started)
        return;

    m_started = false;

    if (m_lag_timer)
        m_lag_timer->stop();
    if (m_report_timer)
        m_report_timer->stop();
}

void ServerMetrics::setActiveConnections(int count)
{
    QMutexLocker locker(&m_mutex);
    m_active_connections = count;
}

void ServerMetrics::setAuthPending(int count)
{
    QMutexLocker locker(&m_mutex);
    m_auth_pending = count;
}

void ServerMetrics::recordMessage(const QString &type, qint64 elapsed_us)
{
    QMutexLocker locker(&m_mutex);

    ++m_message_count;
    if (type == QStringLiteral("group_chat"))
        ++m_group_message_count;

    if (m_message_samples.size() < kMaxSamples)
        m_message_samples.append(elapsed_us);
}

void ServerMetrics::recordSql(const QString &tag, qint64 elapsed_us)
{
    QMutexLocker locker(&m_mutex);

    if (m_sql_samples.size() < kMaxSamples)
        m_sql_samples.append(elapsed_us);

    m_sql_total_us[tag] += elapsed_us;
    ++m_sql_count[tag];
}

void ServerMetrics::recordAuthRejected()
{
    QMutexLocker locker(&m_mutex);
    ++m_auth_rejected;
}

void ServerMetrics::recordRateLimited()
{
    QMutexLocker locker(&m_mutex);
    ++m_rate_limited;
}

void ServerMetrics::recordSlowClient()
{
    QMutexLocker locker(&m_mutex);
    ++m_slow_clients;
}

void ServerMetrics::recordBufferedBytes(qint64 bytes)
{
    QMutexLocker locker(&m_mutex);
    if (bytes > m_max_buffered)
        m_max_buffered = bytes;
}

void ServerMetrics::recordEventLoopLag(qint64 lag_ms)
{
    QMutexLocker locker(&m_mutex);

    ++m_lag_ticks;
    m_lag_sum += lag_ms;
    if (lag_ms > m_lag_max)
        m_lag_max = lag_ms;
}

void ServerMetrics::tickEventLoop()
{
    const qint64 elapsed = m_lag_clock.restart();
    const qint64 lag = qMax<qint64>(0, elapsed - 1000);

    recordEventLoopLag(lag);

    if (lag >= 500)
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_last_lag_warn_ms >= 5000)
        {
            m_last_lag_warn_ms = now;
            LOG_WARNING() << "事件循环延迟" << lag << "ms";
        }
    }
}

qint64 ServerMetrics::percentile(QVector<qint64> values, double p)
{
    if (values.isEmpty())
        return 0;

    std::sort(values.begin(), values.end());
    const int index = qBound(0, static_cast<int>(values.size() * p), values.size() - 1);
    return values.at(index);
}

void ServerMetrics::report()
{
    QVector<qint64> message_samples;
    QVector<qint64> sql_samples;
    QHash<QString, qint64> sql_total;
    QHash<QString, int> sql_count;
    qint64 message_count = 0;
    qint64 group_count = 0;
    qint64 active_connections = 0;
    qint64 auth_pending = 0;
    qint64 auth_rejected = 0;
    qint64 rate_limited = 0;
    qint64 slow_clients = 0;
    qint64 max_buffered = 0;
    qint64 lag_max = 0;
    qint64 lag_sum = 0;
    int lag_ticks = 0;

    {
        QMutexLocker locker(&m_mutex);

        message_samples.swap(m_message_samples);
        sql_samples.swap(m_sql_samples);
        sql_total.swap(m_sql_total_us);
        sql_count.swap(m_sql_count);

        message_count = m_message_count;
        group_count = m_group_message_count;
        m_message_count = 0;
        m_group_message_count = 0;

        active_connections = m_active_connections;
        auth_pending = m_auth_pending;
        auth_rejected = m_auth_rejected;
        rate_limited = m_rate_limited;
        slow_clients = m_slow_clients;
        max_buffered = m_max_buffered;
        m_max_buffered = 0;

        lag_max = m_lag_max;
        lag_sum = m_lag_sum;
        lag_ticks = m_lag_ticks;
        m_lag_max = 0;
        m_lag_sum = 0;
        m_lag_ticks = 0;
    }

    const qint64 msg_p50 = percentile(message_samples, 0.50);
    const qint64 msg_p95 = percentile(message_samples, 0.95);
    const qint64 msg_max = percentile(message_samples, 1.0);
    const qint64 sql_p50 = percentile(sql_samples, 0.50);
    const qint64 sql_p95 = percentile(sql_samples, 0.95);
    const qint64 sql_max = percentile(sql_samples, 1.0);
    const qint64 lag_avg = lag_ticks > 0 ? lag_sum / lag_ticks : 0;

    // 找耗时总和最高的 3 个 SQL 标签
    QStringList top_sql;
    {
        QList<QPair<qint64, QString>> ranked;
        for (auto it = sql_total.constBegin(); it != sql_total.constEnd(); ++it)
            ranked.append({it.value(), it.key()});

        std::sort(ranked.begin(), ranked.end(),
                  [](const QPair<qint64, QString> &a, const QPair<qint64, QString> &b)
                  {
                      return a.first > b.first;
                  });

        for (int i = 0; i < qMin(3, ranked.size()); ++i)
        {
            const int count = sql_count.value(ranked.at(i).second, 0);
            top_sql.append(QStringLiteral("%1:%2次/%3ms")
                               .arg(ranked.at(i).second)
                               .arg(count)
                               .arg(ranked.at(i).first / 1000.0, 0, 'f', 1));
        }
    }

    LOG_INFO() << "metrics: msgs=" << message_count
               << "group=" << group_count
               << "msg_p50=" << (msg_p50 / 1000.0) << "ms"
               << "p95=" << (msg_p95 / 1000.0) << "ms"
               << "max=" << (msg_max / 1000.0) << "ms"
               << "sql_p50=" << (sql_p50 / 1000.0) << "ms"
               << "sql_p95=" << (sql_p95 / 1000.0) << "ms"
               << "sql_max=" << (sql_max / 1000.0) << "ms"
               << "loop_lag_max=" << lag_max << "ms"
               << "avg=" << lag_avg << "ms"
               << "conns=" << active_connections
               << "auth_pending=" << auth_pending
               << "rate_limited=" << rate_limited
               << "auth_rejected=" << auth_rejected
               << "slow_clients=" << slow_clients
               << "max_buffer=" << max_buffered
               << "top_sql=" << top_sql.join(QLatin1Char(' '));
}

MessageScope::MessageScope(const QString &type)
    : m_type(type)
{
    m_timer.start();
}

MessageScope::~MessageScope()
{
    ServerMetrics::instance().recordMessage(m_type, m_timer.nsecsElapsed() / 1000);
}

SqlScope::SqlScope(const QString &tag)
    : m_tag(tag)
{
    m_timer.start();
}

SqlScope::~SqlScope()
{
    ServerMetrics::instance().recordSql(m_tag, m_timer.nsecsElapsed() / 1000);
}
