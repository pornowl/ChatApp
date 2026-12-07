#ifndef PASSWORDHASH_H
#define PASSWORDHASH_H

#include <QByteArray>
#include <QCryptographicHash>
#include <QString>

// 客户端在发请求前先算一遍密码哈希，服务端不接触明文密码。
// 服务端收到这个哈希后，还会用随机 salt + PBKDF2 再存一次，
// 所以数据库里同样没有明文。
namespace PasswordHash
{
inline QString clientHash(const QString &password)
{
    // 固定前缀相当于一层“应用 pepper”：避免直接用通用 SHA-256 彩虹表
    const QByteArray data = QByteArrayLiteral("MyChat/v1:") + password.toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}
}

#endif // PASSWORDHASH_H
