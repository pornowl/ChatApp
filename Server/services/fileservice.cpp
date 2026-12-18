// 文件服务：上传/下载会话、文件流控、断线清理。
#include "fileservice.h"
#include "messagewriteerror.h"
#include "repositories/filerepository.h"
#include "logger.h"
#include "servermetrics.h"
#include "fileioworker.h"

#include <QDateTime>
#include <QSslSocket>
#include <QThread>
#include <QTimer>
#include <QUuid>

FileService::~FileService()
{
    if (m_file_thread)
    {
        m_file_thread->quit();
        m_file_thread->wait();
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

    connect(this, &FileService::prepareUpload, m_file_worker, &FileIoWorker::prepareUpload);
    connect(m_file_worker, &FileIoWorker::uploadPrepared, this, &FileService::onUploadPrepared);
    connect(m_file_thread, &QThread::started, m_file_worker, [dir = filesDir()] { PartialFile::prune(dir); });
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

    if (!req || me <= 0 || (!req->sha256.isEmpty() && !PartialFile::validDigest(req->sha256)))
    {
        res.ok = false;
        res.err = QStringLiteral("请求格式非法");
    }
    else if (req->size <= 0 || req->size > PartialFile::MaxBytes)
    {
        res.ok = false;
        res.err = QStringLiteral("文件大小不合法（上限 50MB）");
    }
    else
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);

        if (!FileRepository::create(id, me, req->name, req->size, QDateTime::currentMSecsSinceEpoch(), req->sha256))
        {
            res.ok = false;
            res.err = QStringLiteral("服务端保存失败");
        }
        else
        {
            UploadSession session;
            session.user_id = me;
            session.socket = sc;
            session.file_id = id;
            session.path = filesDir() + QStringLiteral("/") + id;
            session.expectedSize = req->size;
            session.timer = new QTimer(this);
            session.timer->setSingleShot(true);
            connect(session.timer, &QTimer::timeout, this, [this, id] {
                onUploadFinished(id, false, tr("上传超时"));
            });
            session.timer->start(120000);
            session.requestId = msg.request_id;
            if (!req->sha256.isEmpty())
                session.nextSeq = -1;
            m_uploads.insert(id, session);
            if (session.nextSeq < 0)
            {
                emit prepareUpload(id, session.path, me, req->size, req->sha256);
                return;
            }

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

void FileService::onUploadPrepared(const QString &id, int seq)
{
    auto it = m_uploads.find(id);
    if (it == m_uploads.end())
        return;
    auto *socket = it->socket;
    const auto request = it->requestId;
    it->nextSeq = seq;
    Protocol::FileUploadBeginResult res;
    if (seq < 0)
    {
        it->timer->stop();
        it->timer->deleteLater();
        m_uploads.erase(it);
        FileRepository::discardUpload(id);
        res.err = tr("无法打开续传文件，请稍后重试");
    }
    else
    {
        res.ok = true;
        res.file_id = id;
        res.nextSeq = seq;
    }
    m_gateway.sendMessage(socket, {Protocol::MessageType::File_upload_begin_result, request, res.toJson()});
}

void FileService::handleFileUploadChunkMsg(QTcpSocket *sc, const Protocol::MessageData &msg)
{
    auto chunk = Protocol::FileUploadChunk::fromJson(msg.data);
    if (!chunk)
        return;

    auto it = m_uploads.find(chunk->file_id);
    if (it == m_uploads.end() || it->socket != sc || it->last_received)
        return;

    if (it->nextSeq < 0 || chunk->seq != it->nextSeq)
        return onUploadFinished(chunk->file_id, false, tr("上传分片顺序错误"));
    ++it->nextSeq;
    it->last_received = chunk->last;
    if (chunk->last)
        it->timer->stop();
    else
        it->timer->start();
    emit requestWriteUploadChunk(chunk->file_id, it->path, chunk->data, chunk->last,
                                 chunk->seq, it->expectedSize);
}

void FileService::onUploadFinished(const QString &file_id, bool ok, const QString &err)
{
    auto it = m_uploads.find(file_id);
    if (it == m_uploads.end())
        return;

    QTcpSocket *socket = it->socket;
    const qint64 owner_id = it->user_id;
    it->timer->stop();
    it->timer->deleteLater();
    m_uploads.erase(it);
    if (!ok)
    {
        emit requestAbortUpload(file_id);
        FileRepository::discardUpload(file_id);
    }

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

    // 读盘交给工作线程，拒绝请求时及时通知客户端释放下载名额。
    DownloadSession session;
    if (QUuid(req->file_id).isNull() || !FileRepository::canDownload(req->file_id, me, &session.expectedDigest))
        return reportOperationError(m_gateway, sc, msg.request_id, tr("文件不可用或无权下载"));

    const QString path = filesDir() + QStringLiteral("/") + req->file_id;
    if (req->startSeq < 0 || req->startSeq > PartialFile::MaxBytes / PartialFile::ChunkBytes
        || (req->startSeq && !req->verify))
        return reportOperationError(m_gateway, sc, msg.request_id, tr("下载起点无效"));
    session.seq = req->startSeq;
    session.offset = qint64(req->startSeq) * PartialFile::ChunkBytes;
    session.verify = req->verify || !session.expectedDigest.isEmpty();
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
    const auto *tls = qobject_cast<QSslSocket *>(it->socket);
    if (it->socket->bytesToWrite() + (tls ? tls->encryptedBytesToWrite() : 0) > 1024 * 1024)
    {
        QTimer::singleShot(20, this, [this, request_key]() { pumpDownload(request_key); });
        return;
    }

    it->in_flight = true;
    emit requestReadDownloadChunk(request_key, it->file_id, it->path,
                                  it->offset, it->seq, it->total, it->verify);
}

void FileService::onDownloadChunkReady(const QString &request_key, const QString &file_id,
                                      int seq, int total, bool last,
                                      const QString &base64, qint64 next_offset, const QString &digest)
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

    // 先在文件线程计算磁盘摘要，校验通过后才能下发首片（包括续传）。
    if (!it->total && !it->expectedDigest.isEmpty() && digest != it->expectedDigest)
    {
        const auto job = m_downloads.take(request_key);
        return reportOperationError(m_gateway, job.socket, job.request_id, tr("服务端文件校验失败，请重新上传"));
    }

    Protocol::FileDownloadChunk chunk;
    chunk.file_id = file_id;
    chunk.seq = seq;
    chunk.total = total;
    chunk.last = last;
    chunk.data = base64;
    chunk.sha256 = digest;

    Protocol::MessageData out;
    out.type = Protocol::MessageType::File_download_chunk;
    out.request_id = it->request_id;
    out.data = chunk.toJson();
    auto *socket = it->socket;
    it->offset = next_offset;
    it->seq = seq + 1;
    it->total = total;

    if (last)
        m_downloads.erase(it);
    // 写入可能同步断开连接并清理会话，之后不能再访问迭代器。
    m_gateway.sendMessage(socket, out);
    if (!last)
        pumpDownload(request_key);
}

void FileService::onDownloadFailed(const QString &request_key, const QString &err)
{
    LOG_DEBUG() << "文件下载失败:" << request_key << err;
    const auto job = m_downloads.take(request_key);
    if (job.socket && m_gateway.connected(job.socket)
        && m_gateway.session(job.socket).m_user_id == job.user_id)
        reportOperationError(m_gateway, job.socket, job.request_id, tr("服务端读取文件失败"));
}

void FileService::cleanupFileSessionsForSocket(QTcpSocket *sc)
{
    for (auto it = m_uploads.begin(); it != m_uploads.end();)
    {
        if (it->socket == sc)
        {
            it->timer->stop();
            it->timer->deleteLater();
            emit requestAbortUpload(it.key());
            if (!it->last_received)
                FileRepository::discardUpload(it.key());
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
