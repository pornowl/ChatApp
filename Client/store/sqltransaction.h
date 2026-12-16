#pragma once

#include <QSqlDatabase>

// 开始失败时不接管已有事务。提前返回或提交失败时撤销本次写入。
class SqlTransaction
{
public:
    explicit SqlTransaction(QSqlDatabase &db) : m_db(db), m_active(db.transaction()) {}
    Q_DISABLE_COPY_MOVE(SqlTransaction)
    ~SqlTransaction()
    {
        if (m_active)
            m_db.rollback();
    }

    bool started() const { return m_active; }
    bool commit()
    {
        if (!m_active || !m_db.commit())
            return false;
        m_active = false;
        return true;
    }

private:
    QSqlDatabase &m_db;
    bool m_active;
};
