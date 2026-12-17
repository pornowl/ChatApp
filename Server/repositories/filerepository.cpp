#include "filerepository.h"
#include "sqlhelpers.h"

namespace FileRepository {

bool create(const QString &id, qint64 owner, const QString &name, qint64 size, qint64 now)
{
    return Sql::run("INSERT INTO files(file_id,owner_id,name,size,created_at) VALUES(?,?,?,?,?)",
                    {id, owner, name, size, now}).isActive();
}

bool discardUpload(const QString &id)
{
    return Sql::run("DELETE FROM files WHERE file_id=?", {id}).isActive();
}

bool canDownload(const QString &fileId, qint64 userId)
{
    const QString pattern = "%" + fileId + "%";
    return Sql::run("SELECT 1 FROM files WHERE file_id=? AND owner_id=?", {fileId, userId}).next()
        || Sql::run("SELECT 1 FROM messages WHERE body LIKE ? AND (from_id=? OR to_id=?) LIMIT 1",
                    {pattern, userId, userId}).next()
        || Sql::run("SELECT 1 FROM group_messages gm JOIN group_members m ON m.group_id=gm.group_id "
                    "WHERE m.user_id=? AND gm.body LIKE ? LIMIT 1", {userId, pattern}).next();
}

} // namespace FileRepository
