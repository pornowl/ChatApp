#pragma once

#include <QSqlDatabase>

// 一个实例管理一个独立命名的 SQLite 连接，仓储只借用它。
class LocalDatabase
{
public:
    LocalDatabase() = default;
    ~LocalDatabase();
    Q_DISABLE_COPY_MOVE(LocalDatabase)

    bool open(const QString &path);
    void close();
    bool isOpen() const { return m_db.isOpen(); }
    QSqlDatabase connection() const { return m_db; }

private:
    QSqlDatabase m_db;
    QString m_name;
};
