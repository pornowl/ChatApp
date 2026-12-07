#ifndef SERVERMETRICS_H
#define SERVERMETRICS_H

#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QVector>

class QTimer;

// 轻量运行指标：消息处理耗时、关键 SQL 耗时、事件循环延迟、连接/队列/背压计数。
// 每 60 秒汇总一条 INFO 日志；事件循环明显卡顿时额外记 WARN。
class ServerMetrics : public QObject
{
    Q_OBJECT

public:
    static ServerMetrics &instance();

    void start();
    void stop();

    void setActiveConnections(int count);
    void setAuthPending(int count);
    void recordMessage(const QString &type, qint64 elapsed_us);
    void recordSql(const QString &tag, qint64 elapsed_us);
    void recordAuthRejected();
    void recordRateLimited();
    void recordSlowClient();
    void recordBufferedBytes(qint64 bytes);
    void recordEventLoopLag(qint64 lag_ms);

private:
    explicit ServerMetrics(QObject *parent = nullptr);

    void tickEventLoop();
    void report();

    static qint64 percentile(QVector<qint64> values, double p);

private:
    QTimer *m_lag_timer = nullptr;
    QTimer *m_report_timer = nullptr;
    QElapsedTimer m_lag_clock;

    mutable QMutex m_mutex;
    QVector<qint64> m_message_samples;   // microseconds
    QVector<qint64> m_sql_samples;       // microseconds
    QHash<QString, qint64> m_sql_total_us;
    QHash<QString, int> m_sql_count;

    qint64 m_message_count = 0;
    qint64 m_group_message_count = 0;
    qint64 m_active_connections = 0;
    qint64 m_auth_pending = 0;
    qint64 m_auth_rejected = 0;
    qint64 m_rate_limited = 0;
    qint64 m_slow_clients = 0;
    qint64 m_max_buffered = 0;
    qint64 m_lag_max = 0;
    qint64 m_lag_sum = 0;
    int    m_lag_ticks = 0;
    qint64 m_last_lag_warn_ms = 0;

    bool m_started = false;
};

// RAII：记录一次 handleMessage 的总耗时
class MessageScope
{
public:
    explicit MessageScope(const QString &type);
    ~MessageScope();

private:
    QString m_type;
    QElapsedTimer m_timer;
};

// RAII：记录一段关键 SQL 操作的耗时
class SqlScope
{
public:
    explicit SqlScope(const QString &tag);
    ~SqlScope();

private:
    QString m_tag;
    QElapsedTimer m_timer;
};

#endif // SERVERMETRICS_H
