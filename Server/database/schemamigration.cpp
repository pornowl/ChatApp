#include "schemamigration.h"
#include "repositories/sqlhelpers.h"
#include <QSet>

namespace {
bool migrateMessages(const QString &table)
{
    QSet<QString> columns;
    auto schema = Sql::run(QStringLiteral("PRAGMA table_info(%1)").arg(table));
    if (!schema.isActive())
        return false;
    while (schema.next())
        columns.insert(schema.value(1).toString());
    if (schema.lastError().isValid() || columns.isEmpty())
        return false;
    schema.finish();

    // 旧消息缺少原始请求 ID，保留 NULL，不为它们编造去重键。
    const QStringList additions = {
        QStringLiteral("request_id TEXT"),
        QStringLiteral("file_name TEXT"),
        QStringLiteral("file_size INTEGER NOT NULL DEFAULT 0")
    };
    for (const auto &definition : additions)
    {
        if (!columns.contains(definition.section(' ', 0, 0))
            && !Sql::run(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2")
                             .arg(table, definition)).isActive())
            return false;
    }

    return Sql::run(QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_%1_sender_request "
                                   "ON %1(from_id, request_id)").arg(table)).isActive();
}
}

bool SchemaMigration::ensureMessageRequests()
{
    return Sql::transaction([] {
        return migrateMessages(QStringLiteral("messages"))
            && migrateMessages(QStringLiteral("group_messages"));
    });
}
