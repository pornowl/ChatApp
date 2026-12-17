#include "fileioworker.h"
#include "logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace
{
constexpr int ChunkBytes = PartialFile::ChunkBytes;
}

FileIoWorker::FileIoWorker(QObject *parent)
    : QObject(parent)
{
}

FileIoWorker::~FileIoWorker()
{
    qDeleteAll(m_uploads);
}

void FileIoWorker::prepareUpload(const QString &id, const QString &path, qint64 owner,
                                 qint64 size, const QString &digest)
{
    auto file = QSharedPointer<PartialFile>::create();
    const auto key = QString("%1:%2:%3").arg(owner).arg(size).arg(digest);
    if (!file->open(path, key, size))
        return emit uploadPrepared(id, -1);
    m_partial.insert(id, {file, digest});
    emit uploadPrepared(id, int(file->position() / ChunkBytes));
}

void FileIoWorker::writeUploadChunk(const QString &file_id, const QString &path,
                                    const QString &base64, bool last, int seq, qint64 expectedSize)
{
    const auto decoded = QByteArray::fromBase64Encoding(base64.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const auto &bytes = decoded.decoded;
    auto partial = m_partial.find(file_id);
    if (partial != m_partial.end())
    {
        const auto offset = partial->file->position();
        const auto length = qMin<qint64>(ChunkBytes, expectedSize - offset);
        if (!decoded || offset != qint64(seq) * ChunkBytes || bytes.size() != length
            || last != (offset + length == expectedSize) || !partial->file->append(bytes))
        {
            m_partial.erase(partial);
            return emit uploadFinished(file_id, false, tr("上传分片不完整或无法写入"));
        }
        if (last)
        {
            const bool ok = partial->file->commit(partial->digest);
            m_partial.erase(partial);
            emit uploadFinished(file_id, ok, ok ? QString() : tr("文件校验或保存失败，请重新上传"));
        }
        return;
    }

    auto *file = m_uploads.value(file_id);
    if (!file)
    {
        // 前面的分片写入失败后，队列中残留的后续分片不能重新创建文件。
        if (seq != 0)
            return;
        file = new QSaveFile(path);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file->open(QIODevice::WriteOnly))
        {
            delete file;
            return emit uploadFinished(file_id, false, tr("服务端打开临时文件失败"));
        }
        m_uploads.insert(file_id, file);
    }

    const auto next = file->pos() + bytes.size();
    if (!decoded || bytes.isEmpty() || bytes.size() > ChunkBytes
        || next > expectedSize || last != (next == expectedSize))
    {
        abortUpload(file_id);
        return emit uploadFinished(file_id, false, tr("上传分片无效或文件大小不符"));
    }
    if (file->write(bytes) != bytes.size())
    {
        abortUpload(file_id);
        return emit uploadFinished(file_id, false, tr("服务端写文件失败"));
    }
    if (!last)
        return;

    const bool saved = file->commit();
    delete m_uploads.take(file_id);
    emit uploadFinished(file_id, saved, saved ? QString() : tr("服务端保存文件失败"));
}

void FileIoWorker::abortUpload(const QString &file_id)
{
    m_partial.remove(file_id);
    delete m_uploads.take(file_id);
}

void FileIoWorker::readDownloadChunk(const QString &request_key, const QString &file_id,
                                     const QString &path, qint64 offset, int seq, int total, bool verify)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        emit downloadFailed(request_key, QStringLiteral("服务端打开文件失败"));
        return;
    }

    const qint64 size = file.size();
    QString digest;
    if (verify && total == 0)
    {
        digest = PartialFile::digest(file);
        if (digest.isEmpty())
            return emit downloadFailed(request_key, tr("服务端计算文件摘要失败"));
        if (offset >= size)
        {
            offset = 0;
            seq = 0;
        }
    }
    const int total_chunks = total > 0
                                 ? total
                                 : qMax(1, static_cast<int>((size + ChunkBytes - 1) / ChunkBytes));

    if (offset < 0 || offset > size || !file.seek(offset))
    {
        emit downloadFailed(request_key, QStringLiteral("服务端读取文件失败"));
        return;
    }

    const QByteArray data = file.read(ChunkBytes);
    if (data.isEmpty() || file.error() != QFile::NoError)
        return emit downloadFailed(request_key, tr("服务端读取文件失败"));
    const qint64 next_offset = offset + data.size();
    const bool last = next_offset >= size;

    emit downloadChunkReady(request_key, file_id, seq, total_chunks, last,
                            QString::fromLatin1(data.toBase64()), next_offset, digest);
}
