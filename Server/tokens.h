#ifndef TOKENS_H
#define TOKENS_H

#include <QString>

// 登录令牌：服务端只存 SHA-256 哈希，客户端持有原文。
// 每个 user_id 只保留一个有效 token；登录/重连都会轮换。
namespace TokenStore
{
bool ensureSchema(QString &err);
bool issue(qint64 user_id, QString &token, QString &err);
bool rotate(const QString &old_token, qint64 &user_id, QString &new_token, QString &err);
void cleanupExpired();
QString generateToken();
QString hash(const QString &token);
}

#endif // TOKENS_H
