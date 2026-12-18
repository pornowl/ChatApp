#pragma once

#include <QString>
#include <QList>

namespace FileRepository {

bool create(const QString &id, qint64 owner, const QString &name, qint64 size, qint64 now,
            const QString &sha256 = {});
bool discardUpload(const QString &id);
bool canDownload(const QString &fileId, qint64 userId, QString *sha256 = nullptr);
}
