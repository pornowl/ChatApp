#include "userrepository.h"
#include "sqlhelpers.h"
#include <QSet>

namespace UserRepository {

std::optional<bool> accountExists(const QString &account)
{
    auto q = Sql::run("SELECT 1 FROM users WHERE account = ?", {account});
    if (!q.isActive())
        return std::nullopt;
    return q.next();
}

CreateResult create(const QString &account, const QString &stored, const QString &nickname,
                    const QString &avatar, const QString &salt, int iterations)
{
    const bool ok = Sql::transaction([&] {
        auto user = Sql::run("INSERT INTO users(account,password,nickname,avatar) VALUES(?,?,?,?)",
                             {account, stored, nickname, avatar});
        const qint64 id = user.lastInsertId().toLongLong();
        return id > 0 && Sql::run("INSERT INTO user_password_salts(user_id,salt,iterations) VALUES(?,?,?)",
                                  {id, salt, iterations}).isActive()
            && Sql::run("INSERT INTO friends(user_id,friend_id) VALUES(?,?)", {id, id}).isActive();
    });
    if (ok)
        return CreateResult::Created;
    return accountExists(account).value_or(false) ? CreateResult::Duplicate : CreateResult::Failed;
}

std::optional<LoginRecord> loginRecord(const QString &account)
{
    auto q = Sql::run("SELECT u.user_id,u.nickname,u.avatar,u.password,s.salt,s.iterations,u.signature "
                      "FROM users u LEFT JOIN user_password_salts s ON s.user_id=u.user_id "
                      "WHERE u.account=?", {account});
    if (!q.isActive())
        return std::nullopt;
    if (!q.next())
        return LoginRecord{};
    return LoginRecord{q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString(),
                       q.value(3).toString(), q.value(4).toString(), q.value(5).toInt(),
                       q.value(6).toString()};
}

std::optional<Profile> profile(qint64 userId)
{
    auto q = Sql::run("SELECT account,nickname,avatar,signature FROM users WHERE user_id=?", {userId});
    if (!q.next())
        return std::nullopt;
    return Profile{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()};
}

std::optional<QString> account(qint64 userId)
{
    auto q = Sql::run("SELECT account FROM users WHERE user_id=?", {userId});
    if (!q.next())
        return std::nullopt;
    return q.value(0).toString();
}

bool accountTaken(const QString &account, qint64 exceptUser)
{
    return Sql::run("SELECT 1 FROM users WHERE account=? AND user_id!=?", {account, exceptUser}).next();
}

bool updateProfile(qint64 userId, const Profile &profile)
{
    return Sql::run("UPDATE users SET account=?,nickname=?,avatar=?,signature=? WHERE user_id=?",
                    {profile.account, profile.nickname, profile.avatar, profile.signature, userId})
        .numRowsAffected() > 0;
}

QList<qint64> relatedUserIds(qint64 user_id)
{
    QSet<qint64> ids;

    QSqlQuery friends;
    friends.prepare("SELECT friend_id FROM friends WHERE user_id = ?;");
    friends.addBindValue(user_id);
    if (friends.exec())
        while (friends.next())
            ids.insert(friends.value(0).toLongLong());

    // 同群成员也能看到资料/在线状态
    QSqlQuery groups;
    groups.prepare("SELECT DISTINCT m2.user_id "
                   "FROM group_members m1 "
                   "JOIN group_members m2 ON m2.group_id = m1.group_id "
                   "WHERE m1.user_id = ? AND m2.user_id <> ?;");
    groups.addBindValue(user_id);
    groups.addBindValue(user_id);
    if (groups.exec())
        while (groups.next())
            ids.insert(groups.value(0).toLongLong());

    ids.remove(user_id);
    return ids.values();
}

} // namespace UserRepository
