// 文件服务：上传/下载会话、文件流控、断线清理。
#include "fileservice.h"
#include "repositories/filerepository.h"
#include "logger.h"
#include "servermetrics.h"
#include "fileioworker.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QTimer>
#include <QUuid>

FileService::~FileService()
{
    if (m_file_thread)
    {
        m_file_thread->quit();
        if (!m_file_thread->wait(5000))
        {
            m_file_thread->terminate();
            m_file_thread->wait();
        }
    }

    // worker 由 QThread::finished -> deleteLater 负责释放
    m_file_worker = nullptr;

    delete m_file_thread;
    m_file_thread = nullptr;
}

void FileService::start(const QString &directory)
{
    if (m_file_thread)
        return;
    m_data_dir = directory;
    m_file_thread = new QThread;
    m_file_worker = new FileIoWorker;
    m_file_worker->moveToThread(m_file_thread);

    connect(m_file_thread, &QThread::finished,
            m_file_worker, &QObject::deleteLater);

    connect(this, &FileService::requestWriteUploadChunk,
            m_file_worker, &FileIoWorker::writeUploadChunk, Qt::QueuedConnection);
    connect(this, &FileService::requestAbortUpload,
            m_file_worker, &FileIoWorker::abortUpload, Qt::QueuedConnection);
    connect(this, &FileService::requestReadDownloadChunk,
            m_file_worker, &FileIoWorker::readDownloadChunk, Qt::QueuedConnection);

    connect(m_file_worker, &FileIoWorker::uploadFinished,
            this, &FileService::onUploadFinished, Qt::QueuedConnection);
    connect(m_file_worker, &FileIoWorker::downloadChunkReady,
            this, &FileService::onDownloadChunkReady, Qt::QueuedConnection);
    connect(m_file_worker, &FileIoWorker::downloadFailed,
            this, &FileService::onDownloadFailed, Qt::QueuedConnection);

    m_file_thread->start();
}

QString FileService::filesDir() const
{
    return m_data_dir + QStringLiteral("/files");
}

void FileService::handleFileUploadBeginMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto req = Protocol::FileUploadBegin::fromJson(msg.data);
    const qint64 me = m_gateway.session(sc).m_user_id;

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

        if (!FileRepository::create(id, me, req->name, req->size, QDateTime::currentMSecsSinceEpoch()))
        {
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
    m_gateway.sendMessage(sc, out);
}

void FileService::handleFileUploadChunkMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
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

void FileService::onUploadFinished(const QString &file_id, bool ok, const QString &err)
{
    auto it = m_uploads.find(file_id);
    if (it == m_uploads.end())
        return;

    QTcpSocket *socket = it->socket;
    const qint64 owner_id = it->user_id;
    m_uploads.erase(it);

    if (!socket || !m_gateway.connected(socket))
        return;

    if (m_gateway.session(socket).m_user_id != owner_id)
        return;

    Protocol::FileUploadResult res;
    res.ok = ok;
    res.file_id = file_id;
    res.err = err;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::File_upload_result;
    out.data = res.toJson();
    m_gateway.sendMessage(socket, out);
}

void FileService::handleFileDownloadMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    SqlScope sql_scope(QStringLiteral("file.permission"));

    auto req = Protocol::FileDownload::fromJson(msg.data);
    const qint64 me = m_gateway.session(sc).m_user_id;
    if (!req || me <= 0)
        return;

    // 权限：上传者自己，或者这条 file_id 出现在我能看到的会话消息里
    const bool allowed = FileRepository::canDownload(req->file_id, me);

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

void FileService::pumpDownload(const QString &request_key)
{
    auto it = m_downloads.find(request_key);
    if (it == m_downloads.end())
        return;

    if (!m_gateway.connected(it->socket))
    {
        m_downloads.erase(it);
        return;
    }

    if (m_gateway.session(it->socket).m_user_id != it->user_id)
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

void FileService::onDownloadChunkReady(const QString &request_key, const QString &file_id,
                                      int seq, int total, bool last,
                                      const QString &base64, qint64 next_offset)
{
    auto it = m_downloads.find(request_key);
    if (it == m_downloads.end())
        return;

    it->in_flight = false;

    if (!m_gateway.connected(it->socket))
    {
        m_downloads.erase(it);
        return;
    }

    if (m_gateway.session(it->socket).m_user_id != it->user_id)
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
    m_gateway.sendMessage(it->socket, out);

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

void FileService::onDownloadFailed(const QString &request_key, const QString &err)
{
    LOG_DEBUG() << "文件下载失败:" << request_key << err;
    m_downloads.remove(request_key);
}

void FileService::cleanupFileSessionsForSocket(QTcpSocket *sc)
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
