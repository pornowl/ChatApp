#include "tokens.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QRandomGenerator>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace
{
constexpr int kTokenBytes = 32;

int tokenTtlSeconds()
{
    bool ok = false;
    const int configured = qEnvironmentVariableIntValue("MYCHAT_TOKEN_TTL_SEC", &ok);
    if (!ok || configured <= 0)
        return 7 * 24 * 3600;
    return qBound(1, configured, 30 * 24 * 3600);
}

QString generateToken()
{
    QByteArray bytes(kTokenBytes, '\0');
    QRandomGenerator *rng = QRandomGenerator::system();
    for (int i = 0; i < bytes.size(); i += 4)
    {
        const quint32 value = rng->generate();
        const int remain = qMin(4, bytes.size() - i);
        for (int j = 0; j < remain; ++j)
            bytes[i + j] = static_cast<char>((value >> (8 * j)) & 0xff);
    }
    return QString::fromLatin1(bytes.toHex());
}

QString sqlError(const QSqlQuery &q)
{
    return q.lastError().text();
}
}   // namespace

namespace TokenStore
{
QString hash(const QString &token)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(token.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool ensureSchema(QString &err)
{
    QSqlDatabase db = QSqlDatabase::database();

    QSqlQuery q(db);
    if (!q.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS auth_tokens("
            "token_hash TEXT PRIMARY KEY,"
            "user_id INTEGER NOT NULL UNIQUE,"
            "created_at INTEGER NOT NULL,"
            "expires_at INTEGER NOT NULL,"
            "FOREIGN KEY(user_id) REFERENCES users(user_id) ON DELETE CASCADE);")))
    {
        err = sqlError(q);
        return false;
    }

    if (!q.exec(QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_auth_tokens_expires ON auth_tokens(expires_at);")))
    {
        err = sqlError(q);
        return false;
    }

    return true;
}

void cleanupExpired()
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM auth_tokens WHERE expires_at <= ?;"));
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.exec();
}

bool issue(qint64 user_id, QString &token, QString &err)
{
    if (user_id <= 0)
    {
        err = QStringLiteral("invalid user id");
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database();
    const QString plain = generateToken();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 expires = now + static_cast<qint64>(tokenTtlSeconds()) * 1000;

    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO auth_tokens(token_hash, user_id, created_at, expires_at) "
        "VALUES (?, ?, ?, ?);"));
    q.addBindValue(hash(plain));
    q.addBindValue(user_id);
    q.addBindValue(now);
    q.addBindValue(expires);

    if (!q.exec())
    {
        err = sqlError(q);
        return false;
    }

    token = plain;
    return true;
}

bool rotate(const QString &old_token, qint64 &user_id, QString &new_token, QString &err)
{
    if (old_token.isEmpty())
    {
        err = QStringLiteral("会话已过期，请重新登录");
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction())
    {
        err = db.lastError().text();
        return false;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    QSqlQuery find(db);
    find.prepare(QStringLiteral("SELECT user_id, expires_at FROM auth_tokens WHERE token_hash = ?;"));
    find.addBindValue(hash(old_token));

    if (!find.exec())
    {
        err = sqlError(find);
        db.rollback();
        return false;
    }

    if (!find.next())
    {
        db.rollback();
        err = QStringLiteral("会话已过期，请重新登录");
        return false;
    }

    const qint64 found_user_id = find.value(0).toLongLong();
    const qint64 expires_at = find.value(1).toLongLong();
    find.finish();

    if (expires_at <= now)
    {
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM auth_tokens WHERE token_hash = ?;"));
        del.addBindValue(hash(old_token));
        del.exec();
        db.commit();
        err = QStringLiteral("会话已过期，请重新登录");
        return false;
    }

    const QString plain = generateToken();
    const qint64 new_expires = now + static_cast<qint64>(tokenTtlSeconds()) * 1000;

    // 每个用户只保留一个 token：删旧 + 插新在同一事务内完成
    QSqlQuery del(db);
    del.prepare(QStringLiteral("DELETE FROM auth_tokens WHERE user_id = ?;"));
    del.addBindValue(found_user_id);
    if (!del.exec())
    {
        err = sqlError(del);
        db.rollback();
        return false;
    }

    QSqlQuery ins(db);
    ins.prepare(QStringLiteral(
        "INSERT INTO auth_tokens(token_hash, user_id, created_at, expires_at) VALUES (?, ?, ?, ?);"));
    ins.addBindValue(hash(plain));
    ins.addBindValue(found_user_id);
    ins.addBindValue(now);
    ins.addBindValue(new_expires);

    if (!ins.exec())
    {
        err = sqlError(ins);
        db.rollback();
        return false;
    }

    if (!db.commit())
    {
        err = db.lastError().text();
        db.rollback();
        return false;
    }

    user_id = found_user_id;
    new_token = plain;
    return true;
}
}   // namespace TokenStore
