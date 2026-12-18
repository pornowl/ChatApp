#include "filetransferworker.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>

namespace {
QByteArray encodeImage(const QImage &image, const char *format, int quality = -1)
{
    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, format, quality))
        return {};
    return buffer.data();
}
}

void FileTransferWorker::openUpload(quint64 token, const QString &path)
{
    m_sourceToken = token;
    m_source = std::make_unique<QFile>(path);
    if (!m_source->open(QIODevice::ReadOnly))
        return emit uploadError(token, m_source->errorString());
    const auto size = m_source->size();
    if (size <= 0 || size > MaxBytes)
        return emit uploadError(token, tr("文件为空或超过 50MB"));
    const auto digest = PartialFile::digest(*m_source);
    if (digest.isEmpty() || !m_source->seek(0))
        return emit uploadError(token, tr("无法计算文件摘要"));
    emit sourceReady(token, size, digest);
}

void FileTransferWorker::prepareImage(quint64 token, QImage image, const QString &path)
{
    constexpr int MaxInlineEdge = 1280;
    if (!path.isEmpty())
    {
        QImageReader reader(path);
        const auto size = reader.size();
        if (size.width() > MaxInlineEdge || size.height() > MaxInlineEdge)
            return emit imagePrepared(token, QFileInfo(path).fileName(), {}, true);
        image = reader.read();
    }
    if (image.isNull())
        return emit uploadError(token, tr("无法读取这张图片"));

    const bool asFile = image.width() > MaxInlineEdge || image.height() > MaxInlineEdge;
    auto bytes = asFile ? encodeImage(image, "PNG") : encodeImage(image, "JPEG", 80);
    for (int quality = 70; !asFile && bytes.size() > 600 * 1024 && quality >= 30; quality -= 10)
        bytes = encodeImage(image, "JPEG", quality);
    if (bytes.isEmpty() || (!asFile && bytes.size() > 700 * 1024))
        return emit uploadError(token, tr("图片编码失败或压缩后仍然过大"));
    const auto name = QStringLiteral("图片_%1.%2").arg(
        QDateTime::currentDateTime().toString("HHmmss"), asFile ? QStringLiteral("png") : QStringLiteral("jpg"));
    emit imagePrepared(token, name, bytes, asFile);
}

void FileTransferWorker::readChunk(quint64 token, qint64 offset, qint64 size, const QByteArray &bytes)
{
    const auto length = qMin<qint64>(ChunkBytes, size - offset);
    QByteArray part;
    if (!bytes.isEmpty())
        part = bytes.mid(offset, length);
    else
    {
        if (m_sourceToken != token || !m_source || m_source->size() != size
            || (m_source->pos() != offset && !m_source->seek(offset)))
            return emit uploadError(token, tr("上传文件已变化，请重新选择"));
        part = m_source->read(length);
        if (offset + length == size)
            closeUpload(token);
    }
    if (length <= 0 || part.size() != length)
        return emit uploadError(token, tr("文件读取不完整，上传已停止"));
    emit chunkReady(token, QString::fromLatin1(part.toBase64()), part.size());
}

void FileTransferWorker::closeUpload(quint64 token)
{
    if (token == m_sourceToken)
        m_source.reset();
}

void FileTransferWorker::openDownload(quint64 token, const QString &path, const QString &id)
{
    Destination destination;
    if (!path.isEmpty())
    {
        const QFileInfo info(path);
        destination.id = id;
        if (info.isFile())
        {
            const auto size = info.size();
            if (size <= 0 || size > MaxBytes)
                return emit destinationReady(token, false, tr("目标文件已存在，请移走后重新下载"));
            if (const auto *expected = m_verifiedDigests.object(id))
            {
                QFile existing(path);
                if (existing.open(QIODevice::ReadOnly) && PartialFile::digest(existing) == *expected)
                    return emit destinationReady(token, true, {});
                return emit destinationReady(token, false, tr("本地文件与附件不符，请移走后重新下载"));
            }
            // 重启后本地没有可信摘要。利用续传首片携带的整文件摘要核对已有文件。
            destination.existingPath = path;
            m_downloads.insert(token, destination);
            return emit destinationReady(token, false, {}, int((size - 1) / ChunkBytes));
        }
        if (info.isDir())
            return emit destinationReady(token, false, tr("下载路径为目录"));
        if (!m_pruned.contains(info.absolutePath()))
        {
            PartialFile::prune(info.absolutePath());
            m_pruned.insert(info.absolutePath());
        }
        destination.file = QSharedPointer<PartialFile>::create();
        if (!destination.file->open(path, id + ":" + info.fileName()))
            return emit destinationReady(token, false, tr("无法打开下载文件：%1").arg(path));
        destination.received = destination.file->position();
    }
    m_downloads.insert(token, destination);
    emit destinationReady(token, false, {}, int(destination.received / ChunkBytes));
}

void FileTransferWorker::append(quint64 token, const QString &encoded, bool last, const CancelFlag &cancelled,
                                const QString &digest, bool restart)
{
    // 每个排队的分片都必须回报完成，包括过期任务，以便网络层恢复读取。
    auto it = m_downloads.find(token);
    if (it == m_downloads.end() || cancelled->load())
        return emit chunkProcessed(token, false, {}, {});

    if (!it->existingPath.isEmpty())
    {
        QFile existing(it->existingPath);
        const bool valid = PartialFile::validDigest(digest) && existing.open(QIODevice::ReadOnly)
                           && PartialFile::digest(existing) == digest;
        if (valid)
            m_verifiedDigests.insert(it->id, new QString(digest));
        m_downloads.erase(it);
        return emit chunkProcessed(token, true, {}, valid ? QString()
            : tr("本地文件与附件不符，请移走后重新下载"));
    }

    const auto decoded = QByteArray::fromBase64Encoding(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const auto &bytes = decoded.decoded;
    QString error;
    if (!digest.isEmpty())
        it->digest = digest;
    if (restart && it->file)
    {
        if (!it->file->restart())
            return emit chunkProcessed(token, false, {}, tr("无法重置下载进度"));
        it->received = 0;
    }
    if (!decoded || bytes.isEmpty() || bytes.size() > ChunkBytes || it->received + bytes.size() > MaxBytes)
        error = tr("下载分片无效，请重新下载");
    else if (it->file)
    {
        if (!it->file->append(bytes))
            error = tr("下载写入失败，请检查磁盘空间");
        else if (last && !cancelled->load() && !it->file->commit(it->digest))
            error = tr("文件校验或保存失败，请重新下载");
    }
    else
        it->image.append(bytes);
    it->received += bytes.size();

    QByteArray image;
    if (last || !error.isEmpty())
    {
        if (last && error.isEmpty())
        {
            if (it->file)
                m_verifiedDigests.insert(it->id, new QString(it->digest));
            image = std::move(it->image);
        }
        m_downloads.erase(it);
    }
    emit chunkProcessed(token, last, image, error);
}

void FileTransferWorker::preview(const QString &id, const QByteArray &bytes, const QString &path)
{
    QBuffer buffer;
    QImageReader reader;
    if (path.isEmpty())
    {
        buffer.setData(bytes);
        buffer.open(QIODevice::ReadOnly);
        reader.setDevice(&buffer);
    }
    else
        reader.setFileName(path);
    const auto size = reader.size();
    if (size.width() > 1280 || size.height() > 1280)
        reader.setScaledSize(size.scaled(1280, 1280, Qt::KeepAspectRatio));
    const auto image = reader.read();
    if (!image.isNull())
        emit previewReady(id, image);
}
