#include "friendrepository.h"
#include "sqltransaction.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QDateTime>

bool FriendRepository::upsertUserProfiles(const QList<Protocol::FriendInfo> &friends)
{
    if (!isOpen())
        return false;

    QSqlDatabase db = m_database.connection();

    SqlTransaction transaction(db);
    if (!transaction.started())
        return false;

    QSqlQuery q(db);
    q.prepare("INSERT INTO user_profiles(uid, account, nickname, avatar, signature, online, "
              "remark, muted, blocked, updated_at) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(uid) DO UPDATE SET "
              "account = excluded.account, nickname = excluded.nickname, "
              "avatar = excluded.avatar, signature = excluded.signature, "
              "online = excluded.online, remark = excluded.remark, "
              "muted = excluded.muted, blocked = excluded.blocked, "
              "updated_at = excluded.updated_at;");

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const Protocol::FriendInfo &f : friends)
    {
        q.addBindValue(f.id);
        q.addBindValue(f.account.isNull() ? QStringLiteral("") : f.account);
        q.addBindValue(f.nickname.isNull() ? QStringLiteral("") : f.nickname);
        q.addBindValue(f.avatar.isNull() ? QStringLiteral("") : f.avatar);
        q.addBindValue(f.signature.isNull() ? QStringLiteral("") : f.signature);
        q.addBindValue(f.online ? 1 : 0);
        q.addBindValue(f.remark.isNull() ? QStringLiteral("") : f.remark);
        q.addBindValue(f.muted ? 1 : 0);
        q.addBindValue(f.blocked ? 1 : 0);
        q.addBindValue(now);
        if (!q.exec())
        {
            qDebug() << "保存好友资料失败:" << q.lastError().text();
            return false;
        }
        q.finish();
    }

    return transaction.commit();
}

bool FriendRepository::userProfile(qint64 uid, Protocol::FriendInfo &out) const
{
    if (!isOpen() || uid <= 0)
        return false;

    QSqlDatabase db = m_database.connection();

    QSqlQuery q(db);
    q.prepare("SELECT account, nickname, avatar, signature, online, remark, muted, blocked "
              "FROM user_profiles WHERE uid = ?;");
    q.addBindValue(uid);
    if (!q.exec() || !q.next())
        return false;

    out.id = uid;
    out.account = q.value(0).toString();
    out.nickname = q.value(1).toString();
    out.avatar = q.value(2).toString();
    out.signature = q.value(3).toString();
    out.online = q.value(4).toInt() != 0;
    out.remark = q.value(5).toString();
    out.muted = q.value(6).toInt() != 0;
    out.blocked = q.value(7).toInt() != 0;
    return true;
}

bool FriendRepository::updateFriendSettings(qint64 uid, const QString &remark, bool muted, bool blocked)
{
    if (!isOpen() || uid <= 0)
        return false;

    QSqlDatabase db = m_database.connection();

    QSqlQuery q(db);
    q.prepare("UPDATE user_profiles SET remark = ?, muted = ?, blocked = ? WHERE uid = ?;");
    q.addBindValue(remark.isNull() ? QStringLiteral("") : remark);
    q.addBindValue(muted ? 1 : 0);
    q.addBindValue(blocked ? 1 : 0);
    q.addBindValue(uid);
    return q.exec() && q.numRowsAffected() == 1;
}
