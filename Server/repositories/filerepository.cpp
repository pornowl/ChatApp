#include "filerepository.h"
#include "sqlhelpers.h"

namespace FileRepository {

bool create(const QString &id, qint64 owner, const QString &name, qint64 size, qint64 now,
            const QString &sha256)
{
    return Sql::run("INSERT INTO files(file_id,owner_id,name,size,created_at,sha256) VALUES(?,?,?,?,?,?)",
                    {id, owner, name, size, now, sha256}).isActive();
}

bool discardUpload(const QString &id)
{
    return Sql::run("DELETE FROM files WHERE file_id=?", {id}).isActive();
}

bool canDownload(const QString &fileId, qint64 userId, QString *sha256)
{
    const QString pattern = "%" + fileId + "%";
    auto q = Sql::run("SELECT sha256 FROM files WHERE file_id=? AND (owner_id=? "
                      "OR EXISTS(SELECT 1 FROM messages WHERE body LIKE ? AND (from_id=? OR to_id=?)) "
                      "OR EXISTS(SELECT 1 FROM group_messages gm JOIN group_members m ON m.group_id=gm.group_id "
                      "WHERE m.user_id=? AND gm.body LIKE ?))",
                      {fileId, userId, pattern, userId, userId, userId, pattern});
    if (!q.next())
        return false;
    if (sha256)
        *sha256 = q.value(0).toString();
    return true;
}

} // namespace FileRepository
