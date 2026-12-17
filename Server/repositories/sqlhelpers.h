#pragma once

#include "logger.h"
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace Sql {
// 仓储内部共用当前线程的默认连接。仅记录数据库错误，不输出绑定参数。
inline QSqlQuery run(const QString &statement, const QVariantList &values = {})
{
    QSqlQuery query;
    if (!query.prepare(statement)) {
        LOG_WARNING() << query.lastError().text();
        return query;
    }
    for (const auto &value : values)
        query.addBindValue(value);
    if (!query.exec())
        LOG_WARNING() << query.lastError().text();
    return query;
}

template<class Operation>
bool transaction(Operation operation)
{
    auto db = QSqlDatabase::database();
    if (!db.transaction()) {
        LOG_WARNING() << db.lastError().text();
        return false;
    }
    if (operation()) {
        if (db.commit())
            return true;
        LOG_WARNING() << "数据库事务提交失败" << db.lastError().text();
    }

    db.rollback();
    return false;
}
}
