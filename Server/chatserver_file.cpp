// 文件服务：上传/下载会话、文件流控、断线清理。
#include "chatserver.h"
#include "logger.h"
#include "servermetrics.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <QUuid>

QString ChatServer::filesDir() const
{
    return m_data_dir + QStringLiteral("/files");
}

void ChatServer::handleFileUploadBeginMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FileUploadBegin::fromJson(msg.data);
    const qint64 me = m_clients[sc].m_user_id;

    Protocol::FileUploadBeginResult res;

    constexpr qint64 kMaxFileSize = 50LL * 1024 * 1024;   // 50MB

    if (!req || me <= 0)
    {
        res.ok = false;
        res.err = QStringLiteral("请求格式非法");
    }
    else if (req->size <= 0 || req->size > kMaxFileSize)
    {
        res.ok = false;
        res.err = QStringLiteral("文件大小不合法（上限 50MB）");
    }
    else
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);

        QSqlQuery q;
        q.prepare("INSERT INTO files(file_id, owner_id, name, size, created_at) VALUES (?, ?, ?, ?, ?);");
        q.addBindValue(id);
        q.addBindValue(me);
        q.addBindValue(req->name);
        q.addBindValue(req->size);
        q.addBindValue(QDateTime::currentMSecsSinceEpoch());

        if (!q.exec())
        {
            LOG_DEBUG() << "文件元数据入库失败:" << q.lastError().text();
            res.ok = false;
            res.err = QStringLiteral("服务端保存失败");
        }
        else
        {
            QDir().mkpath(filesDir());

            UploadSession session;
            session.user_id = me;
            session.socket = sc;
            session.file_id = id;
            session.path = filesDir() + QStringLiteral("/") + id;
            m_uploads.insert(id, session);

            res.ok = true;
            res.file_id = id;
        }
    }

    Protocol::MessageData out;
    out.type = Protocol::MessageType::File_upload_begin_result;
    out.request_id = msg.request_id;
    out.data = res.toJson();
    sendMessage(sc, out);
}

void ChatServer::handleFileUploadChunkMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto chunk = Protocol::FileUploadChunk::fromJson(msg.data);
    if (!chunk)
        return;

    auto it = m_uploads.find(chunk->file_id);
    if (it == m_uploads.end() || it->socket != sc || it->last_received)
        return;

    // 同一文件的分片按到达顺序转给文件线程；最后由它 rename 并回报结果
    if (chunk->last)
        it->last_received = true;

    emit requestWriteUploadChunk(chunk->file_id, it->path, chunk->data, chunk->last);
}

void ChatServer::onUploadFinished(const QString &file_id, bool ok, const QString &err)
{
    auto it = m_uploads.find(file_id);
    if (it == m_uploads.end())
        return;

    QTcpSocket *socket = it->socket;
    const qint64 owner_id = it->user_id;
    m_uploads.erase(it);

    if (!socket || !m_clients.contains(socket))
        return;

    if (m_clients.value(socket).m_user_id != owner_id)
        return;

    Protocol::FileUploadResult res;
    res.ok = ok;
    res.file_id = file_id;
    res.err = err;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::File_upload_result;
    out.data = res.toJson();
    sendMessage(socket, out);
}

void ChatServer::handleFileDownloadMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    SqlScope sql_scope(QStringLiteral("file.permission"));

    auto req = Protocol::FileDownload::fromJson(msg.data);
    const qint64 me = m_clients[sc].m_user_id;
    if (!req || me <= 0)
        return;

    // 权限：上传者自己，或者这条 file_id 出现在我能看到的会话消息里
    bool allowed = false;

    QSqlQuery owner_q;
    owner_q.prepare("SELECT owner_id FROM files WHERE file_id = ?;");
    owner_q.addBindValue(req->file_id);
    if (owner_q.exec() && owner_q.next() && owner_q.value(0).toLongLong() == me)
        allowed = true;

    if (!allowed)
    {
        QSqlQuery single;
        single.prepare("SELECT 1 FROM messages WHERE body LIKE ? AND (from_id = ? OR to_id = ?) LIMIT 1;");
        single.addBindValue(QStringLiteral("%") + req->file_id + QStringLiteral("%"));
        single.addBindValue(me);
        single.addBindValue(me);
        allowed = single.exec() && single.next();
    }

    if (!allowed)
    {
        QSqlQuery group;
        group.prepare("SELECT 1 FROM group_messages gm "
                      "JOIN group_members m ON m.group_id = gm.group_id AND m.user_id = ? "
                      "WHERE gm.body LIKE ? LIMIT 1;");
        group.addBindValue(me);
        group.addBindValue(QStringLiteral("%") + req->file_id + QStringLiteral("%"));
        allowed = group.exec() && group.next();
    }

    if (QUuid(req->file_id).isNull())
    {
        LOG_DEBUG() << "非法 file_id:" << req->file_id;
        return;
    }

    const QString path = filesDir() + QStringLiteral("/") + req->file_id;
    if (!allowed || !QFileInfo::exists(path))
    {
        LOG_DEBUG() << "拒绝下载:" << req->file_id << " user" << me;
        return;
    }

    DownloadSession session;
    session.user_id = me;
    session.socket = sc;
    session.request_id = msg.request_id;
    session.file_id = req->file_id;
    session.path = path;

    const QString key = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_downloads.insert(key, session);

    // 读盘在文件线程；主线程每次只发一个分片，并根据写缓冲决定什么时候要下一片
    pumpDownload(key);
}

void ChatServer::pumpDownload(const QString &request_key)
{
    auto it = m_downloads.find(request_key);
    if (it == m_downloads.end())
        return;

    if (!m_clients.contains(it->socket))
    {
        m_downloads.erase(it);
        return;
    }

    if (m_clients.value(it->socket).m_user_id != it->user_id)
    {
        m_downloads.erase(it);
        return;
    }

    if (it->in_flight)
        return;

    // 慢客户端：等 Qt 把写缓冲排空，避免内存无限增长
    if (it->socket->bytesToWrite() > 1024 * 1024)
    {
        QTimer::singleShot(20, this, [this, request_key]() { pumpDownload(request_key); });
        return;
    }

    it->in_flight = true;
    emit requestReadDownloadChunk(request_key, it->file_id, it->path,
                                  it->offset, it->seq, it->total);
}

void ChatServer::onDownloadChunkReady(const QString &request_key, const QString &file_id,
                                      int seq, int total, bool last,
                                      const QString &base64, qint64 next_offset)
{
    auto it = m_downloads.find(request_key);
    if (it == m_downloads.end())
        return;

    it->in_flight = false;

    if (!m_clients.contains(it->socket))
    {
        m_downloads.erase(it);
        return;
    }

    if (m_clients.value(it->socket).m_user_id != it->user_id)
    {
        m_downloads.erase(it);
        return;
    }

    Protocol::FileDownloadChunk chunk;
    chunk.file_id = file_id;
    chunk.seq = seq;
    chunk.total = total;
    chunk.last = last;
    chunk.data = base64;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::File_download_chunk;
    out.request_id = it->request_id;
    out.data = chunk.toJson();
    sendMessage(it->socket, out);

    it->offset = next_offset;
    it->seq = seq + 1;
    it->total = total;

    if (last)
    {
        m_downloads.erase(it);
        return;
    }

    pumpDownload(request_key);
}

void ChatServer::onDownloadFailed(const QString &request_key, const QString &err)
{
    LOG_DEBUG() << "文件下载失败:" << request_key << err;
    m_downloads.remove(request_key);
}

void ChatServer::cleanupFileSessionsForSocket(QTcpSocket *sc)
{
    for (auto it = m_uploads.begin(); it != m_uploads.end();)
    {
        if (it->socket == sc)
        {
            emit requestAbortUpload(it.key());
            it = m_uploads.erase(it);
        }
        else
        {
            ++it;
        }
    }

    for (auto it = m_downloads.begin(); it != m_downloads.end();)
    {
        if (it->socket == sc)
            it = m_downloads.erase(it);
        else
            ++it;
    }
}
