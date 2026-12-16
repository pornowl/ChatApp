#include "localstore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QRegularExpression>
#include <QStandardPaths>

// %APPDATA%\MyChat\ChatClient：安装目录不可写时也能存消息
// 设了 MYCHAT_DATA_DIR 就用它（便携模式 / 测试用）
static QString dataDir()
{
    QString dir = qEnvironmentVariable("MYCHAT_DATA_DIR");

    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QCoreApplication::applicationDirPath();

    QDir().mkpath(dir);
    return dir;
}

static QString safePathPart(const QString &value)
{
    QString part = value;
    part.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")),
                 QStringLiteral("_"));
    part.remove(QStringLiteral(".."));
    part = part.trimmed();
    return part;
}

QString LocalStore::downloadDirectory()
{
    const QString dir = dataDir() + QStringLiteral("/Download");
    QDir().mkpath(dir);
    return dir;
}

QString LocalStore::downloadFilePath(const QString &file_id, const QString &file_name)
{
    QString name = safePathPart(QFileInfo(file_name).fileName());
    if (name.isEmpty())
        name = QStringLiteral("download.bin");

    const QString id = safePathPart(file_id);
    const QString prefix = id.isEmpty() ? QString() : id + QStringLiteral("_");
    return downloadDirectory() + QStringLiteral("/") + prefix + name;
}

bool LocalStore::open(qint64 uid)
{
    close();
    if (uid <= 0)
        return false;
    const QString dir = dataDir() + QStringLiteral("/accounts/%1").arg(uid);
    if (!QDir().mkpath(dir))
        return false;
    downloadDirectory();
    return m_database.open(dir + QStringLiteral("/account.db"));
}

bool LocalStore::saveAccountInfo(qint64 uid, const QString &account,
                                 const QString &nickname, const QString &avatar,
                                 const QString &signature)
{
    if (uid <= 0)
        return false;

    const QString dir = dataDir() + QStringLiteral("/accounts/%1").arg(uid);
    QDir().mkpath(dir);

    QJsonObject obj;
    obj[QStringLiteral("schema_version")] = 1;
    obj[QStringLiteral("uid")] = static_cast<double>(uid);
    obj[QStringLiteral("account")] = account;
    obj[QStringLiteral("nickname")] = nickname;
    obj[QStringLiteral("avatar")] = avatar;
    obj[QStringLiteral("signature")] = signature;
    obj[QStringLiteral("updated_at")] = static_cast<double>(QDateTime::currentMSecsSinceEpoch());

    QSaveFile file(dir + QStringLiteral("/account.json"));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return file.write(bytes) == bytes.size() && file.commit();
}
