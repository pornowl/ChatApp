#include "filetransferservice.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <utility>

namespace {
constexpr int MaxBytes = 50 * 1024 * 1024;
constexpr int ChunkBytes = 400 * 1024;
constexpr int IdleTimeoutMs = 120000;
}

FileTransferService::FileTransferService(Sender sender, QObject *parent)
    : QObject(parent), m_send(std::move(sender))
{
    m_upload_timer.setSingleShot(true);
    connect(&m_upload_timer, &QTimer::timeout, this, [this] {
        failUpload(tr("上传超时，请重新发送"));
    });
}

void FileTransferService::uploadFile(const QString &conversation, const QString &path, bool as_file)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return emit failed(file.errorString());
    if (file.size() > MaxBytes)
        return emit failed(tr("文件超过 50MB"));
    const auto bytes = file.read(MaxBytes + 1);
    if (file.error() != QFile::NoError)
        return emit failed(file.errorString());
    uploadBytes(conversation, QFileInfo(path).fileName(), bytes, as_file);
}

void FileTransferService::uploadBytes(const QString &conversation, const QString &name,
                                      const QByteArray &bytes, bool as_file)
{
    if (!m_upload.request_id.isEmpty())
        return emit failed(tr("有文件正在上传，请稍后再发送"));
    if (bytes.isEmpty() || bytes.size() > MaxBytes)
        return emit failed(tr("文件为空或超过 50MB"));

    const Protocol::FileUploadBegin req{name, bytes.size()};
    const QString request = m_send(Protocol::MessageType::File_upload_begin, req.toJson());
    if (request.isEmpty())
        return emit failed(tr("无法发起上传，请检查连接"));
    m_upload = {conversation, name, request, {}, bytes, as_file};
    m_upload_timer.start(IdleTimeoutMs);
}

void FileTransferService::handleMessage(const Protocol::MessageData &msg)
{
    switch (msg.type)
    {
    case Protocol::MessageType::File_upload_begin_result:
        sendChunks(msg);
        break;
    case Protocol::MessageType::File_upload_result:
        finishUpload(msg.data);
        break;
    case Protocol::MessageType::File_download_chunk:
        receiveChunk(msg);
        break;
    default:
        break;
    }
}

void FileTransferService::sendChunks(const Protocol::MessageData &msg)
{
    if (msg.request_id.isEmpty() || msg.request_id != m_upload.request_id || !m_upload.file_id.isEmpty())
        return;
    const auto res = Protocol::FileUploadBeginResult::fromJson(msg.data);
    if (!res || !res->ok || res->file_id.isEmpty())
        return failUpload(res ? res->err : QString());

    m_upload.file_id = res->file_id;
    m_upload_timer.start();
    for (int offset = 0; offset < m_upload.bytes.size(); offset += ChunkBytes)
    {
        Protocol::FileUploadChunk chunk;
        chunk.file_id = m_upload.file_id;
        chunk.seq = offset / ChunkBytes;
        chunk.data = QString::fromLatin1(m_upload.bytes.mid(offset, ChunkBytes).toBase64());
        chunk.last = offset + ChunkBytes >= m_upload.bytes.size();
        if (m_send(Protocol::MessageType::File_upload_chunk, chunk.toJson()).isEmpty())
            return failUpload(tr("上传中断"));
    }
}

void FileTransferService::finishUpload(const QJsonObject &data)
{
    // 最终回执只携带 file_id，不携带上传申请的 request_id。
    const auto res = Protocol::FileUploadResult::fromJson(data);
    if (m_upload.file_id.isEmpty() || !res || res->file_id != m_upload.file_id)
        return;
    if (!res->ok)
        return failUpload(res->err);

    m_upload_timer.stop();
    const Upload upload = std::exchange(m_upload, Upload{});
    QJsonObject meta{{"id", upload.file_id}, {"name", upload.name}, {"size", upload.bytes.size()}};
    if (upload.as_file)
        meta["as_file"] = true;
    emit uploaded(upload.conversation, meta, upload.bytes);
}

void FileTransferService::failUpload(const QString &reason)
{
    m_upload_timer.stop();
    m_upload = {};
    emit failed(reason.isEmpty() ? tr("上传失败") : reason);
}

void FileTransferService::downloadImage(const QString &id)
{
    startDownload(id, {});
}

void FileTransferService::downloadFile(const QString &id, const QString &path)
{
    if (id.isEmpty() || path.isEmpty())
        return;
    if (QFileInfo(path).isFile())
        return emit fileReady(id, path);
    startDownload(id, path);
}

void FileTransferService::startDownload(const QString &id, const QString &path)
{
    if (id.isEmpty() || m_downloads.contains(id))
        return;
    const auto request = m_send(Protocol::MessageType::File_download, Protocol::FileDownload{id}.toJson());
    if (request.isEmpty())
    {
        if (!path.isEmpty())
            emit failed(tr("无法发起下载，请检查连接"));
        return;
    }

    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, id] {
        if (!takeDownload(id).path.isEmpty())
            emit failed(tr("下载超时，请重新下载"));
    });
    m_downloads.insert(id, Download{request, path, {}, 0, timer});
    timer->start(IdleTimeoutMs);
}

FileTransferService::Download FileTransferService::takeDownload(const QString &id)
{
    Download download = m_downloads.take(id);
    download.timer->stop();
    download.timer->deleteLater();
    return download;
}

void FileTransferService::receiveChunk(const Protocol::MessageData &msg)
{
    const auto chunk = Protocol::FileDownloadChunk::fromJson(msg.data);
    if (!chunk)
        return;
    const QString id = chunk->file_id;
    auto it = m_downloads.find(id);
    if (it == m_downloads.end() || it->request_id != msg.request_id)
        return;

    const auto decoded = QByteArray::fromBase64Encoding(chunk->data.toLatin1(),
                                                        QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || chunk->seq != it->next_seq || it->bytes.size() + decoded.decoded.size() > MaxBytes)
    {
        takeDownload(id);
        return emit failed(tr("下载分片无效，请重新下载"));
    }
    ++it->next_seq;
    it->bytes.append(decoded.decoded);
    it->timer->start();
    if (!chunk->last)
        return;

    const auto download = takeDownload(id);
    if (download.path.isEmpty())
        return emit imageReady(id, download.bytes);

    QDir().mkpath(QFileInfo(download.path).absolutePath());
    QSaveFile file(download.path);
    if (!file.open(QIODevice::WriteOnly) || file.write(download.bytes) != download.bytes.size()
        || !file.commit())
        return emit failed(tr("无法写入下载文件：%1\n%2").arg(download.path, file.errorString()));
    emit fileReady(id, download.path);
}

void FileTransferService::cancelAll()
{
    for (const auto &id : m_downloads.keys())
        takeDownload(id);
    if (!m_upload.request_id.isEmpty())
        failUpload(tr("连接中断，文件未发送"));
}
