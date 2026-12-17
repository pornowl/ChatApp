#include "filetransferservice.h"

#include <QFileInfo>
#include <utility>

using Type = Protocol::MessageType;
using Worker = FileTransferWorker;

namespace {
constexpr int IdleTimeoutMs = 120000;
constexpr int MaxDownloads = 3;
constexpr int MaxQueuedChunks = 4;
constexpr qint64 WriteHighWater = 1024 * 1024;

// Qt 6.4 也支持通过无参函数排队。参数按值保存，文件对象始终留在工作线程。
template<class Method, class... Args>
void post(Worker *worker, Method method, Args &&...args)
{
    QMetaObject::invokeMethod(worker, std::bind(method, worker, std::forward<Args>(args)...),
                              Qt::QueuedConnection);
}
}

FileTransferService::FileTransferService(Sender sender, QObject *parent)
    : QObject(parent), m_send(std::move(sender)), m_worker(new Worker)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &Worker::sourceReady, this, &FileTransferService::beginUpload);
    connect(m_worker, &Worker::imagePrepared, this,
            [this](quint64 token, const QString &name, const QByteArray &bytes, bool asFile) {
        if (token != m_upload.token)
            return;
        m_upload.name = name;
        m_upload.as_file = asFile;
        m_upload.bytes = bytes;
        if (bytes.isEmpty())
            post(m_worker, &Worker::openUpload, token, m_upload.path);
        else
            beginUpload(token, bytes.size());
    });
    connect(m_worker, &Worker::chunkReady, this, &FileTransferService::sendChunk);
    connect(m_worker, &Worker::uploadError, this, [this](quint64 token, const QString &error) {
        if (token == m_upload.token)
            failUpload(error);
    });
    connect(m_worker, &Worker::destinationReady, this, &FileTransferService::requestDownload);
    connect(m_worker, &Worker::chunkProcessed, this, &FileTransferService::chunkProcessed);
    connect(m_worker, &Worker::previewReady, this, &FileTransferService::previewReady);
    m_thread.setObjectName("FileTransferIO");
    m_thread.start();

    m_upload_timer.setSingleShot(true);
    connect(&m_upload_timer, &QTimer::timeout, this, [this] {
        failUpload(tr("上传超时，请重新发送"));
    });
    m_drainTimer.setSingleShot(true);
    connect(&m_drainTimer, &QTimer::timeout, this, &FileTransferService::pumpUpload);
}

FileTransferService::~FileTransferService()
{
    for (const auto &job : std::as_const(m_downloads))
        job.cancelled->store(true);
    if (m_queuedChunks >= MaxQueuedChunks)
        emit readPaused(false);
    m_thread.quit();
    m_thread.wait();
}

bool FileTransferService::reserveUpload(const QString &conversation)
{
    if (m_upload.token || m_suspendedUpload.token)
    {
        emit failed(tr("有文件正在上传，请稍后再发送"));
        return false;
    }
    m_upload.token = ++m_nextToken;
    m_upload.conversation = conversation;
    m_upload_timer.start(IdleTimeoutMs);
    return true;
}

void FileTransferService::uploadFile(const QString &conversation, const QString &path, bool as_file)
{
    if (!reserveUpload(conversation))
        return;
    m_upload.path = path;
    m_upload.name = QFileInfo(path).fileName();
    m_upload.as_file = as_file;
    post(m_worker, &Worker::openUpload, m_upload.token, path);
}

void FileTransferService::uploadImage(const QString &conversation, const QImage &image, const QString &path)
{
    if (!reserveUpload(conversation))
        return;
    m_upload.path = path;
    post(m_worker, &Worker::prepareImage, m_upload.token, image, path);
}

void FileTransferService::uploadBytes(const QString &conversation, const QString &name,
                                      const QByteArray &bytes, bool as_file)
{
    if (!reserveUpload(conversation))
        return;
    m_upload.name = name;
    m_upload.as_file = as_file;
    m_upload.bytes = bytes;
    beginUpload(m_upload.token, bytes.size());
}

void FileTransferService::beginUpload(quint64 token, qint64 size, const QString &digest)
{
    if (token != m_upload.token)
        return;
    if (size <= 0 || size > Worker::MaxBytes)
        return failUpload(tr("文件为空或超过 50MB"));
    if (m_upload.retried && digest != m_upload.digest)
        return failUpload(tr("原文件已变化，已停止续传，请重新选择文件"));
    m_upload.size = size;
    m_upload.digest = digest;
    const Protocol::FileUploadBegin req{m_upload.name, size, digest};
    const auto request = m_send(Type::File_upload_begin, req.toJson());
    if (token != m_upload.token)
        return;
    if (request.isEmpty())
        return failUpload(tr("无法发起上传，请检查连接"));
    m_upload.request_id = request;
    m_upload_timer.start();
}

void FileTransferService::handleMessage(const Protocol::MessageData &msg)
{
    if (msg.type == Type::File_upload_begin_result)
    {
        if (msg.request_id.isEmpty() || msg.request_id != m_upload.request_id || !m_upload.file_id.isEmpty())
            return;
        const auto res = Protocol::FileUploadBeginResult::fromJson(msg.data);
        if (!res || !res->ok || res->file_id.isEmpty())
            return failUpload(res ? res->err : QString());
        const auto offset = qint64(res->nextSeq) * Worker::ChunkBytes;
        if (offset < 0 || offset >= m_upload.size || (offset && m_upload.digest.isEmpty()))
            return failUpload(tr("服务端返回了无效的续传位置"));
        m_upload.seq = res->nextSeq;
        m_upload.offset = offset;
        m_upload.file_id = res->file_id;
        m_upload_timer.start();
        pumpUpload();
    }
    else if (msg.type == Type::File_upload_result)
        finishUpload(msg.data);
    else if (msg.type == Type::File_download_chunk)
        receiveChunk(msg);
    else if (msg.type == Type::Operation_result && !msg.request_id.isEmpty())
    {
        const auto result = Protocol::OperationResult::fromJson(msg.data);
        if (!result || result->ok)
            return;
        for (auto it = m_downloads.cbegin(); it != m_downloads.cend(); ++it)
        {
            if (it->request_id == msg.request_id)
                return finishDownload(it.key(), {}, result->message.isEmpty() ? tr("下载失败") : result->message);
        }
    }
}

void FileTransferService::pumpUpload()
{
    if (!m_upload.token || m_upload.offset >= m_upload.size)
        return;
    if (m_pendingBytes && m_pendingBytes() >= WriteHighWater)
        return m_drainTimer.start(15);
    post(m_worker, &Worker::readChunk, m_upload.token, m_upload.offset, m_upload.size, m_upload.bytes);
}

void FileTransferService::sendChunk(quint64 token, const QString &data, int length)
{
    if (token != m_upload.token)
        return;
    const bool last = m_upload.offset + length == m_upload.size;
    Protocol::FileUploadChunk chunk;
    chunk.file_id = m_upload.file_id;
    chunk.seq = m_upload.seq++;
    chunk.data = data;
    chunk.last = last;
    const auto request = m_send(Type::File_upload_chunk, chunk.toJson());
    if (token != m_upload.token)
        return;
    if (request.isEmpty())
        return failUpload(tr("上传中断"));
    m_upload.offset += length;
    m_upload_timer.start();
    emit uploadProgress(m_upload.offset, m_upload.size);
    if (!last && token == m_upload.token)
        pumpUpload();
}

void FileTransferService::finishUpload(const QJsonObject &data)
{
    const auto res = Protocol::FileUploadResult::fromJson(data);
    if (m_upload.file_id.isEmpty() || !res || res->file_id != m_upload.file_id)
        return;
    if (!res->ok)
        return failUpload(res->err);
    if (m_upload.offset != m_upload.size)
        return;

    m_upload_timer.stop();
    const Upload upload = std::exchange(m_upload, Upload{});
    QJsonObject meta{{"id", upload.file_id}, {"name", upload.name}, {"size", upload.size}};
    if (upload.as_file)
        meta["as_file"] = true;
    emit uploaded(upload.conversation, meta, upload.bytes);

    static const QStringList images{"jpg", "jpeg", "png", "gif", "webp"};
    if (!upload.as_file && images.contains(QFileInfo(upload.name).suffix(), Qt::CaseInsensitive))
        post(m_worker, &Worker::preview, upload.file_id, upload.bytes,
             upload.bytes.isEmpty() ? upload.path : QString());
}

void FileTransferService::failUpload(const QString &reason)
{
    m_upload_timer.stop();
    m_drainTimer.stop();
    post(m_worker, &Worker::closeUpload, m_upload.token);
    m_upload = {};
    emit failed(reason.isEmpty() ? tr("上传失败") : reason);
}

void FileTransferService::downloadImage(const QString &id)
{
    startDownload(id, {});
}

void FileTransferService::downloadFile(const QString &id, const QString &path)
{
    if (!path.isEmpty())
        startDownload(id, path);
}

void FileTransferService::startDownload(const QString &id, const QString &path, bool retried)
{
    if (id.isEmpty() || m_tokens.contains(id) || m_suspendedDownloads.contains(id))
        return;
    const auto token = ++m_nextToken;
    Download job;
    job.id = id;
    job.retried = retried;
    job.path = path;
    job.cancelled = std::make_shared<std::atomic_bool>(false);
    m_tokens.insert(id, token);
    m_downloads.insert(token, job);
    m_waiting.enqueue(token);
    pumpDownloads();
}

void FileTransferService::pumpDownloads()
{
    while (m_active < MaxDownloads && !m_waiting.isEmpty())
    {
        const auto token = m_waiting.dequeue();
        auto &job = m_downloads[token];
        ++m_active;
        job.timer = new QTimer(this);
        job.timer->setSingleShot(true);
        connect(job.timer, &QTimer::timeout, this, [this, token] {
            finishDownload(token, {}, tr("下载超时，请重新下载"));
        });
        job.timer->start(IdleTimeoutMs);
        post(m_worker, &Worker::openDownload, token, job.path, job.id);
    }
}

void FileTransferService::requestDownload(quint64 token, bool cached, const QString &error, int seq)
{
    if (!m_downloads.contains(token))
        return;
    if (cached || !error.isEmpty())
        return finishDownload(token, {}, error);
    auto &job = m_downloads[token];
    job.next_seq = seq;
    const Protocol::FileDownload req{job.id, seq, !job.path.isEmpty()};
    const auto request = m_send(Type::File_download, req.toJson());
    if (!m_downloads.contains(token))
        return;
    if (request.isEmpty())
        return finishDownload(token, {}, tr("无法发起下载，请检查连接"));
    m_downloads[token].request_id = request;
}

void FileTransferService::receiveChunk(const Protocol::MessageData &msg)
{
    const auto part = Protocol::FileDownloadChunk::fromJson(msg.data);
    if (!part || msg.request_id.isEmpty())
        return;
    const auto token = m_tokens.value(part->file_id);
    auto it = m_downloads.find(token);
    if (it == m_downloads.end() || it->request_id != msg.request_id)
        return;
    const bool first = !it->total;
    const bool restart = first && it->next_seq > 0 && part->seq == 0;
    if (restart)
        it->next_seq = 0;
    if ((first && !it->path.isEmpty() && !PartialFile::validDigest(part->sha256))
        || part->seq != it->next_seq || part->total <= 0 || part->seq >= part->total
        || (it->total && part->total != it->total) || part->last != (part->seq + 1 == part->total)
        || part->data.size() > 4 * ((Worker::ChunkBytes + 2) / 3))
    {
        const bool image = it->path.isEmpty();
        finishDownload(token, {}, tr("下载分片无效，请重新下载"));
        if (image)
            emit failed(tr("下载分片无效，请重新下载"));
        return;
    }

    ++it->next_seq;
    it->total = part->total;
    it->timer->start();
    post(m_worker, &Worker::append, token, part->data, part->last, it->cancelled,
         first ? part->sha256 : QString(), restart);
    if (++m_queuedChunks == MaxQueuedChunks)
        emit readPaused(true);
}

void FileTransferService::chunkProcessed(quint64 token, bool last, const QByteArray &image,
                                         const QString &error)
{
    if (m_queuedChunks-- == MaxQueuedChunks)
        emit readPaused(false);
    if (last || !error.isEmpty())
        finishDownload(token, image, error);
}

void FileTransferService::discardDownload(quint64 token)
{
    const auto job = m_downloads.take(token);
    m_tokens.remove(job.id);
    job.cancelled->store(true);
    if (job.timer)
    {
        --m_active;
        job.timer->stop();
        job.timer->deleteLater();
        post(m_worker, &Worker::discard, token);
    }
}

void FileTransferService::finishDownload(quint64 token, const QByteArray &image, const QString &error)
{
    if (!m_downloads.contains(token))
        return;
    const auto job = m_downloads.value(token);
    discardDownload(token);
    pumpDownloads();
    if (!error.isEmpty())
    {
        // 历史图片自动加载失败时避免弹出成批对话框。
        if (!job.path.isEmpty())
            emit failed(error);
        return;
    }
    if (!job.path.isEmpty())
        return emit fileReady(job.id, job.path);
    post(m_worker, &Worker::preview, job.id, image, QString());
    emit imageReady(job.id, image);
}

void FileTransferService::suspendTransfers()
{
    // 每个磁盘任务只自动恢复一次。旧回调通过 token 丢弃，重试时重新协商落盘位置。
    m_waiting.clear();
    for (const auto token : m_downloads.keys())
    {
        const auto job = m_downloads.value(token);
        if (!job.path.isEmpty() && !job.retried)
        {
            m_suspendedDownloads.insert(job.id, job.path);
            discardDownload(token);
        }
    }
    if (m_upload.token && !m_upload.digest.isEmpty() && !m_upload.retried)
    {
        m_upload_timer.stop();
        m_drainTimer.stop();
        post(m_worker, &Worker::closeUpload, m_upload.token);
        m_suspendedUpload = std::exchange(m_upload, Upload{});
    }
    cancelActive();
}

void FileTransferService::resumeTransfers()
{
    if (m_suspendedUpload.token)
    {
        const auto previous = std::exchange(m_suspendedUpload, Upload{});
        uploadFile(previous.conversation, previous.path, previous.as_file);
        m_upload.retried = true;
        m_upload.digest = previous.digest;
    }
    const auto downloads = std::exchange(m_suspendedDownloads, {});
    for (auto it = downloads.cbegin(); it != downloads.cend(); ++it)
        startDownload(it.key(), it.value(), true);
}

void FileTransferService::cancelAll()
{
    m_suspendedUpload = {};
    m_suspendedDownloads.clear();
    cancelActive();
}

void FileTransferService::cancelActive()
{
    m_waiting.clear();
    bool downloading = false;
    for (const auto token : m_downloads.keys())
    {
        downloading |= !m_downloads.value(token).path.isEmpty();
        discardDownload(token);
    }
    if (m_upload.token)
        failUpload(tr("文件连接中断，上传未完成，请重新发送"));
    else if (downloading)
        emit failed(tr("文件连接中断，请重新下载"));
}
