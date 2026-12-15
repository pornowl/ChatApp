#ifndef ACCOUNTRULES_H
#define ACCOUNTRULES_H

#include <QString>

// 注册账号与修改个人资料共用的约束，避免两处规则不一致。
namespace AccountRules
{
inline constexpr int kAccountMaxLength = 32;
inline constexpr int kNicknameMaxLength = 32;

struct CheckResult
{
    bool ok = true;
    QString value;      // 去除首尾空白后的值
    QString error;
};

inline CheckResult checkAccount(const QString &raw)
{
    const QString value = raw.trimmed();
    if (value.isEmpty())
        return {false, value, QStringLiteral("账号不能为空")};
    if (value.size() > kAccountMaxLength)
        return {false, value, QStringLiteral("账号最多 32 个字符")};
    return {true, value, QString()};
}

inline CheckResult checkNickname(const QString &raw)
{
    const QString value = raw.trimmed();
    if (value.isEmpty())
        return {false, value, QStringLiteral("昵称不能为空")};
    if (value.size() > kNicknameMaxLength)
        return {false, value, QStringLiteral("昵称最多 32 个字符")};
    return {true, value, QString()};
}

inline CheckResult checkPassword(const QString &password)
{
    if (password.isEmpty())
        return {false, password, QStringLiteral("密码不能为空")};
    return {true, password, QString()};
}
}   // namespace AccountRules

#endif // ACCOUNTRULES_H
