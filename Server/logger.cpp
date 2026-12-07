#include "logger.h"

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <QWaitCondition>

#include <cstdio>
#include <utility>

namespace
{
using Logger::Level;

constexpr int kMaxQueueSize = 20000;
constexpr qint64 kMaxFileSize = 20LL * 1024 * 1024;

struct Entry
{
    QDateTime time;
    Level level = Level::Info;
    quintptr thread = 0;
    QString file;
    int line = 0;
    QString message;
};

struct State
{
    QMutex mutex;
    QWaitCondition condition;
    QList<Entry> queue;
    QFile file;
    QDate file_date;
    qint64 file_size = 0;
    QString dir;
    bool console = true;
    bool stopping = false;
    int dropped = 0;
    QThread *thread = nullptr;
    QAtomicInt min_level{static_cast<int>(Level::Info)};
    QAtomicInt running{0};
};

State &state()
{
    static State s;
    return s;
}

QString levelName(Level level)
{
    switch (level)
    {
    case Level::Debug:    return QStringLiteral("DEBUG");
    case Level::Info:     return QStringLiteral("INFO ");
    case Level::Warning:  return QStringLiteral("WARN ");
    case Level::Error:    return QStringLiteral("ERROR");
    case Level::Critical: return QStringLiteral("CRIT ");
    }
    return QStringLiteral("INFO ");
}

QString sourceName(const char *file, int line)
{
    if (!file || !*file)
        return QString();

    const QString name = QFileInfo(QString::fromUtf8(file)).fileName();
    if (name.isEmpty())
        return QString();

    return name + QLatin1Char(':') + QString::number(line);
}

QString defaultDataDir()
{
    QString dir = qEnvironmentVariable("MYCHAT_DATA_DIR");
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QCoreApplication::applicationDirPath();
    return dir;
}

Level parseLevel(const QString &text, Level fallback)
{
    const QString value = text.trimmed().toLower();
    if (value == QStringLiteral("debug"))    return Level::Debug;
    if (value == QStringLiteral("info"))     return Level::Info;
    if (value == QStringLiteral("warn") ||
        value == QStringLiteral("warning"))  return Level::Warning;
    if (value == QStringLiteral("error"))    return Level::Error;
    if (value == QStringLiteral("critical") ||
        value == QStringLiteral("fatal"))    return Level::Critical;
    return fallback;
}

// writer 线程独有：文件打开/轮转
bool ensureFile(const QDate &date)
{
    State &s = state();
    const QString path = s.dir + QStringLiteral("/server-")
                         + date.toString(QStringLiteral("yyyyMMdd"))
                         + QStringLiteral(".log");

    if (s.file.isOpen() && s.file_date == date && s.file_size < kMaxFileSize)
        return true;

    if (s.file.isOpen())
        s.file.close();

    if (QFileInfo::exists(path) && QFileInfo(path).size() >= kMaxFileSize)
    {
        const QString rotated = path + QStringLiteral(".1");
        QFile::remove(rotated);
        QFile::rename(path, rotated);
    }

    s.file.setFileName(path);
    if (!s.file.open(QIODevice::WriteOnly | QIODevice::Append))
    {
        std::fprintf(stderr, "[logger] cannot open log file: %s\n",
                     path.toUtf8().constData());
        return false;
    }

    s.file_date = date;
    s.file_size = s.file.size();
    return true;
}

void writeEntry(const Entry &entry)
{
    State &s = state();

    const QString prefix = entry.time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                           + QStringLiteral(" [") + levelName(entry.level) + QStringLiteral("] [")
                           + QStringLiteral("0x")
                           + QString::number(entry.thread, 16)
                           + QStringLiteral("] ")
                           + sourceName(entry.file.toUtf8().constData(), entry.line);

    QStringList lines = entry.message.split(QLatin1Char('\n'));
    if (lines.isEmpty())
        lines.append(QString());

    for (int i = 0; i < lines.size(); ++i)
    {
        const QString text = (i == 0)
                                 ? prefix + QStringLiteral("  ") + lines.at(i) + QLatin1Char('\n')
                                 : QStringLiteral("    ") + lines.at(i) + QLatin1Char('\n');

        const QByteArray bytes = text.toUtf8();

        if (s.console)
        {
            FILE *out = (entry.level >= Level::Warning) ? stderr : stdout;
            std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), out);
            std::fflush(out);
        }

        if (ensureFile(entry.time.date()))
        {
            if (s.file.write(bytes) != bytes.size())
            {
                std::fprintf(stderr, "[logger] write log failed\n");
                s.file.close();
            }
            else
            {
                s.file_size += bytes.size();
            }
        }
    }
}

void writerLoop()
{
    State &s = state();

    for (;;)
    {
        QList<Entry> batch;
        {
            QMutexLocker locker(&s.mutex);
            while (!s.stopping && s.queue.isEmpty())
                s.condition.wait(&s.mutex);

            if (s.queue.isEmpty() && s.stopping)
                break;

            batch.swap(s.queue);
        }

        for (const Entry &entry : batch)
            writeEntry(entry);

        if (s.file.isOpen())
            s.file.flush();
    }

    if (s.file.isOpen())
    {
        s.file.flush();
        s.file.close();
    }
}

void qtMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    Level level = Level::Debug;
    switch (type)
    {
    case QtDebugMsg:    level = Level::Debug; break;
    case QtInfoMsg:     level = Level::Info; break;
    case QtWarningMsg:  level = Level::Warning; break;
    case QtCriticalMsg: level = Level::Critical; break;
    case QtFatalMsg:    level = Level::Critical; break;
    }

    Logger::write(level, message, context.file, context.line);

    if (type == QtFatalMsg)
        std::abort();
}
}   // namespace

namespace Logger
{
void init()
{
    State &s = state();
    if (s.running.loadAcquire())
        return;

    const Level level = parseLevel(qEnvironmentVariable("MYCHAT_LOG_LEVEL"), Level::Info);
    s.min_level.storeRelease(static_cast<int>(level));

    const QString console = qEnvironmentVariable("MYCHAT_LOG_CONSOLE").trimmed().toLower();
    s.console = !(console == QStringLiteral("0") || console == QStringLiteral("false")
                  || console == QStringLiteral("off"));

    QString dir = qEnvironmentVariable("MYCHAT_LOG_DIR").trimmed();
    if (dir.isEmpty())
        dir = defaultDataDir() + QStringLiteral("/logs");
    QDir().mkpath(dir);
    s.dir = dir;

    s.stopping = false;
    s.running.storeRelease(1);
    s.thread = QThread::create(writerLoop);
    s.thread->setObjectName(QStringLiteral("ChatLogWriter"));
    s.thread->start();

    qInstallMessageHandler(qtMessageHandler);

    LOG_INFO() << "日志系统启动，目录:" << s.dir
               << "，级别:" << levelName(level)
               << "，控制台:" << (s.console ? "on" : "off");
}

void shutdown()
{
    State &s = state();
    if (!s.running.loadAcquire())
        return;

    qInstallMessageHandler(nullptr);

    LOG_INFO() << "日志系统关闭";

    {
        QMutexLocker locker(&s.mutex);
        s.stopping = true;

        if (s.dropped > 0)
        {
            Entry dropped;
            dropped.time = QDateTime::currentDateTime();
            dropped.level = Level::Warning;
            dropped.thread = reinterpret_cast<quintptr>(QThread::currentThread());
            dropped.file = QStringLiteral("logger.cpp");
            dropped.line = 0;
            dropped.message = QStringLiteral("日志队列溢出，丢弃 %1 条日志").arg(s.dropped);
            s.queue.append(dropped);
            s.dropped = 0;
        }

        s.condition.wakeAll();
    }

    if (s.thread)
    {
        s.thread->wait();
        delete s.thread;
        s.thread = nullptr;
    }

    s.running.storeRelease(0);
}

bool isEnabled(Level level)
{
    return state().running.loadAcquire() != 0
           && static_cast<int>(level) >= state().min_level.loadAcquire();
}

void write(Level level, const QString &message, const char *file, int line)
{
    State &s = state();
    if (!s.running.loadAcquire() || static_cast<int>(level) < s.min_level.loadAcquire())
        return;

    Entry entry;
    entry.time = QDateTime::currentDateTime();
    entry.level = level;
    entry.thread = reinterpret_cast<quintptr>(QThread::currentThread());
    entry.file = QString::fromUtf8(file ? file : "");
    entry.line = line;
    entry.message = message;

    QMutexLocker locker(&s.mutex);
    if (s.queue.size() >= kMaxQueueSize)
    {
        ++s.dropped;
        return;
    }

    s.queue.append(entry);
    s.condition.wakeOne();
}

Line::Line(Level level, const char *file, int line)
    : m_level(level), m_file(file), m_line(line)
{
    if (!isEnabled(level))
        return;

    m_debug = new QDebug(&m_buffer);
    m_debug->noquote();
}

Line::~Line()
{
    if (!m_debug)
        return;

    delete m_debug;
    m_debug = nullptr;

    write(m_level, m_buffer.trimmed(), m_file, m_line);
}

Line debug(const char *file, int line)    { return Line(Level::Debug, file, line); }
Line info(const char *file, int line)     { return Line(Level::Info, file, line); }
Line warning(const char *file, int line)  { return Line(Level::Warning, file, line); }
Line error(const char *file, int line)    { return Line(Level::Error, file, line); }
Line critical(const char *file, int line) { return Line(Level::Critical, file, line); }

}   // namespace Logger
