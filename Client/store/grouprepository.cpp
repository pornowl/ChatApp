#include "grouprepository.h"
#include "sqltransaction.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QDateTime>

bool GroupRepository::upsertGroups(const QList<Protocol::GroupInfo> &groups)
{
    if (!isOpen())
        return false;

    QSqlDatabase db = m_database.connection();

    SqlTransaction transaction(db);
    if (!transaction.started())
        return false;

    return writeGroups(db, groups) && transaction.commit();
}

bool GroupRepository::writeGroups(QSqlDatabase &db, const QList<Protocol::GroupInfo> &groups)
{
    QSqlQuery q(db);
    q.prepare("INSERT INTO group_info(group_id, name, avatar, owner_id, member_count, profile_version, updated_at) "
              "VALUES (?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(group_id) DO UPDATE SET "
              "name = excluded.name, avatar = excluded.avatar, owner_id = excluded.owner_id, "
              "member_count = excluded.member_count, profile_version = excluded.profile_version, "
              "updated_at = excluded.updated_at;");

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const Protocol::GroupInfo &g : groups)
    {
        q.addBindValue(g.group_id);
        q.addBindValue(g.name.isNull() ? QStringLiteral("") : g.name);
        q.addBindValue(g.avatar.isNull() ? QStringLiteral("") : g.avatar);
        q.addBindValue(g.owner_id);
        q.addBindValue(g.member_count);
        q.addBindValue(g.profile_version);
        q.addBindValue(now);
        if (!q.exec())
        {
            qDebug() << "保存群资料失败:" << q.lastError().text();
            return false;
        }
        q.finish();
    }

    return true;
}

bool GroupRepository::groupInfo(qint64 group_id, Protocol::GroupInfo &out) const
{
    if (!isOpen() || group_id <= 0)
        return false;

    QSqlDatabase db = m_database.connection();

    QSqlQuery q(db);
    q.prepare("SELECT name, owner_id, member_count, profile_version, avatar "
              "FROM group_info WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (!q.exec() || !q.next())
        return false;

    out.group_id = group_id;
    out.name = q.value(0).toString();
    out.owner_id = q.value(1).toLongLong();
    out.member_count = q.value(2).toInt();
    out.profile_version = q.value(3).toInt();
    out.avatar = q.value(4).toString();
    return true;
}

QString GroupRepository::groupRemark(qint64 group_id) const
{
    if (!isOpen() || group_id <= 0)
        return QString();
    QSqlDatabase db = m_database.connection();
    if (!db.isOpen())
        return QString();
    QSqlQuery q(db);
    q.prepare("SELECT remark FROM group_info WHERE group_id = ?;");
    q.addBindValue(group_id);
    return (q.exec() && q.next()) ? q.value(0).toString() : QString();
}

bool GroupRepository::setGroupRemark(qint64 group_id, const QString &remark)
{
    if (!isOpen() || group_id <= 0)
        return false;
    QSqlDatabase db = m_database.connection();
    QSqlQuery q(db);
    q.prepare("UPDATE group_info SET remark = ?, updated_at = ? WHERE group_id = ?;");
    q.addBindValue(remark.isNull() ? QStringLiteral("") : remark);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.addBindValue(group_id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool GroupRepository::updateGroupInfo(qint64 group_id, const QString &name, qint64 owner_id,
                                 int member_count, int profile_version, const QString &avatar)
{
    Protocol::GroupInfo info;
    info.group_id = group_id;
    info.name = name;
    info.avatar = avatar;
    info.owner_id = owner_id;
    info.member_count = member_count;
    info.profile_version = profile_version;
    return upsertGroups({info});
}

bool GroupRepository::replaceGroupProfiles(qint64 group_id, int version,
                                           const QList<Protocol::GroupMemberInfo> &members)
{
    return replaceSnapshot(group_id, version, members, nullptr);
}

bool GroupRepository::saveSnapshot(const Protocol::GroupInfo &info,
                                   const QList<Protocol::GroupMemberInfo> &members)
{
    return replaceSnapshot(info.group_id, info.profile_version, members, &info);
}

bool GroupRepository::replaceSnapshot(qint64 group_id, int version,
                                      const QList<Protocol::GroupMemberInfo> &members,
                                      const Protocol::GroupInfo *info)
{
    if (!isOpen() || group_id <= 0)
        return false;

    QSqlDatabase db = m_database.connection();

    SqlTransaction snapshot(db);
    if (!snapshot.started())
        return false;
    {
        QSqlQuery current(db);
        current.prepare("SELECT version FROM group_profile_meta WHERE group_id = ?;");
        current.addBindValue(group_id);
        if (!current.exec())
            return false;
        if (current.next() && current.value(0).toInt() > version)
            return true;   // 旧快照，保留已有记录
    }

    // 先标记非活跃，再 UPSERT 本次快照成员；退群成员保留供历史消息使用
    QSqlQuery deactivate(db);
    deactivate.prepare("UPDATE group_member_profiles SET active = 0 WHERE group_id = ?;");
    deactivate.addBindValue(group_id);
    if (!deactivate.exec())
    {
        return false;
    }

    QSqlQuery upsert(db);
    upsert.prepare(
        "INSERT INTO group_member_profiles"
        "(group_id, user_id, account, nickname, avatar, signature, online, group_nickname, is_owner, active) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 1) "
        "ON CONFLICT(group_id, user_id) DO UPDATE SET "
        "account = excluded.account, nickname = excluded.nickname, avatar = excluded.avatar, "
        "signature = excluded.signature, online = excluded.online, "
        "group_nickname = excluded.group_nickname, is_owner = excluded.is_owner, active = 1;");

    for (const Protocol::GroupMemberInfo &m : members)
    {
        upsert.addBindValue(group_id);
        upsert.addBindValue(m.user_id);
        upsert.addBindValue(m.account.isNull() ? QStringLiteral("") : m.account);
        upsert.addBindValue(m.nickname.isNull() ? QStringLiteral("") : m.nickname);
        upsert.addBindValue(m.avatar.isNull() ? QStringLiteral("") : m.avatar);
        upsert.addBindValue(m.signature.isNull() ? QStringLiteral("") : m.signature);
        upsert.addBindValue(m.online ? 1 : 0);
        upsert.addBindValue(m.group_nickname.isNull() ? QStringLiteral("") : m.group_nickname);
        upsert.addBindValue(m.is_owner ? 1 : 0);
        if (!upsert.exec())
        {
            qDebug() << "保存群成员资料失败:" << upsert.lastError().text();
            return false;
        }
        upsert.finish();
    }

    QSqlQuery meta(db);
    meta.prepare("INSERT INTO group_profile_meta(group_id, version) VALUES (?, ?) "
                 "ON CONFLICT(group_id) DO UPDATE SET version = excluded.version;");
    meta.addBindValue(group_id);
    meta.addBindValue(version);
    if (!meta.exec())
    {
        qDebug() << "保存群资料版本失败:" << meta.lastError().text();
        return false;
    }

    // 资料、成员与版本必须一起提交，避免重连时把半份缓存当作最新版本。
    return (!info || writeGroups(db, {*info})) && snapshot.commit();
}

bool GroupRepository::groupMemberProfile(qint64 group_id, qint64 user_id,
                                    Protocol::GroupMemberInfo &out) const
{
    if (!isOpen() || group_id <= 0 || user_id <= 0)
        return false;

    QSqlDatabase db = m_database.connection();

    QSqlQuery q(db);
    q.prepare("SELECT account, nickname, avatar, signature, online, group_nickname, is_owner "
              "FROM group_member_profiles WHERE group_id = ? AND user_id = ?;");
    q.addBindValue(group_id);
    q.addBindValue(user_id);
    if (!q.exec() || !q.next())
        return false;

    out.user_id = user_id;
    out.account = q.value(0).toString();
    out.nickname = q.value(1).toString();
    out.avatar = q.value(2).toString();
    out.signature = q.value(3).toString();
    out.online = q.value(4).toInt() != 0;
    out.group_nickname = q.value(5).toString();
    out.is_owner = q.value(6).toInt() != 0;
    return true;
}

int GroupRepository::groupProfileVersion(qint64 group_id) const
{
    if (!isOpen() || group_id <= 0)
        return 0;

    QSqlDatabase db = m_database.connection();
    if (!db.isOpen())
        return 0;

    QSqlQuery q(db);
    q.prepare("SELECT version FROM group_profile_meta WHERE group_id = ?;");
    q.addBindValue(group_id);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}
