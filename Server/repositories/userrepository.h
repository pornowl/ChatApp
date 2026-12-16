#pragma once

#include <QString>
#include <QList>
#include <optional>

namespace UserRepository {
struct Profile {
    QString account, nickname, avatar, signature;
};

struct LoginRecord {
    qint64 id = 0;
    QString nickname, avatar, stored, salt;
    int iterations = 0;
    QString signature;
};

enum class CreateResult { Created, Duplicate, Failed };

std::optional<bool> accountExists(const QString &account);
CreateResult create(const QString &account, const QString &stored, const QString &nickname,
                    const QString &avatar, const QString &salt, int iterations);
// 查询失败返回 nullopt，账号不存在时记录的 id 为 0。
std::optional<LoginRecord> loginRecord(const QString &account);
std::optional<Profile> profile(qint64 userId);
std::optional<QString> account(qint64 userId);
bool accountTaken(const QString &account, qint64 exceptUser);
bool updateProfile(qint64 userId, const Profile &profile);
QList<qint64> relatedUserIds(qint64 user_id);
}
