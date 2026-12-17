#include "conversationrepository.h"
#include "sqltransaction.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>

bool ConversationRepository::deleteConversation(int peer_type, qint64 peer_id)
{
    if (!isOpen())
        return false;

    QSqlDatabase db = m_database.connection();

    SqlTransaction transaction(db);
    if (!transaction.started())
        return false;

    QSqlQuery msg(db);
    msg.prepare("DELETE FROM messages WHERE peer_type = ? AND peer_id = ?;");
    msg.addBindValue(peer_type);
    msg.addBindValue(peer_id);

    QSqlQuery conv(db);
    conv.prepare("DELETE FROM conversations WHERE peer_type = ? AND peer_id = ?;");
    conv.addBindValue(peer_type);
    conv.addBindValue(peer_id);

    if (!msg.exec() || !conv.exec())
    {
        qDebug() << "删除本地会话失败:" << msg.lastError().text() << conv.lastError().text();
        return false;
    }

    return transaction.commit();
}

QList<LocalConversation> ConversationRepository::conversations(bool *ok) const
{
    if (ok) *ok = false;
    QList<LocalConversation> result;
    if (!isOpen())
        return result;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("SELECT peer_type, peer_id, peer_name, last_text, last_time, unread_count, last_read_local_id "
              "FROM conversations ORDER BY last_time DESC;");
    if (!q.exec())
    {
        qDebug() << "读取本地会话失败:" << q.lastError().text();
        return result;
    }

    while (q.next())
    {
        LocalConversation c;
        c.peer_type = q.value(0).toInt();
        c.peer_id   = q.value(1).toLongLong();
        c.peer_name = q.value(2).toString();
        c.last_text = q.value(3).toString();
        c.last_time = q.value(4).toLongLong();
        c.unread_count = q.value(5).toInt();
        c.last_read_local_id = q.value(6).toLongLong();
        result.append(c);
    }
    if (q.lastError().isValid())
        return {};
    if (ok) *ok = true;
    return result;
}

bool ConversationRepository::upsertConversation(int peer_type, qint64 peer_id, const QString &name)
{
    if (!isOpen())
        return false;

    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("INSERT INTO conversations(peer_type, peer_id, peer_name) VALUES (?, ?, ?) "
              "ON CONFLICT(peer_type, peer_id) DO UPDATE SET peer_name = excluded.peer_name;");
    q.addBindValue(peer_type);
    q.addBindValue(peer_id);
    q.addBindValue(name.isNull() ? QStringLiteral("") : name);

    if (!q.exec())
    {
        qDebug() << "保存会话名失败:" << q.lastError().text();
        return false;
    }
    return true;
}
