#ifndef LOGGER_H
#define LOGGER_H

#include <QDebug>
#include <QString>

// 服务端日志：线程安全、异步写文件 + 控制台，按天分文件并做 20MB 轮转。
// 用法：
//   LOG_INFO() << "用户登录" << user_id;
//   LOG_WARNING() << "数据库慢查询:" << ms;
//
// 级别由环境变量控制：MYCHAT_LOG_LEVEL=debug|info|warning|error|critical
// 控制台开关：MYCHAT_LOG_CONSOLE=0
// 日志目录：MYCHAT_LOG_DIR=<path>
namespace Logger
{
enum class Level
{
    Debug = 0,
    Info,
    Warning,
    Error,
    Critical
};

void init();
void shutdown();
bool isEnabled(Level level);
void write(Level level, const QString &message, const char *file, int line);

// 临时对象：析构时把一条日志入队。禁用级别下不分配 QDebug。
class Line
{
public:
    Line(Level level, const char *file, int line);
    ~Line();

    Line(const Line &) = delete;
    Line &operator=(const Line &) = delete;

    template <typename T>
    Line &operator<<(const T &value)
    {
        if (m_debug)
            *m_debug << value;
        return *this;
    }

private:
    QDebug *m_debug = nullptr;
    QString m_buffer;
    Level m_level;
    const char *m_file = nullptr;
    int m_line = 0;
};

Line debug(const char *file, int line);
Line info(const char *file, int line);
Line warning(const char *file, int line);
Line error(const char *file, int line);
Line critical(const char *file, int line);

}   // namespace Logger

#define LOG_DEBUG()    ::Logger::debug(__FILE__, __LINE__)
#define LOG_INFO()     ::Logger::info(__FILE__, __LINE__)
#define LOG_WARNING()  ::Logger::warning(__FILE__, __LINE__)
#define LOG_ERROR()    ::Logger::error(__FILE__, __LINE__)
#define LOG_CRITICAL() ::Logger::critical(__FILE__, __LINE__)

#endif // LOGGER_H
