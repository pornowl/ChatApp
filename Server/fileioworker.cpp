#include "fileioworker.h"
#include "logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDebug>

namespace
{
constexpr int kDownloadChunkSize = 400 * 1024;
}

FileIoWorker::FileIoWorker(QObject *parent)
    : QObject(parent)
{
}

FileIoWorker::~FileIoWorker()
{
    for (QFile *file : m_uploads)
    {
        file->close();
        file->remove();
        delete file;
    }
    m_uploads.clear();
}

void FileIoWorker::writeUploadChunk(const QString &file_id, const QString &path,
                                    const QString &base64, bool last)
{
    QFile *file = m_uploads.value(file_id, nullptr);

    if (!file)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());

        file = new QFile(path + QStringLiteral(".part"));
        if (!file->open(QIODevice::WriteOnly | QIODevice::Append))
        {
            const QString err = QStringLiteral("服务端打开临时文件失败");
            delete file;
            emit uploadFinished(file_id, false, err);
            return;
        }
        m_uploads.insert(file_id, file);
    }

    const QByteArray bytes = QByteArray::fromBase64(base64.toLatin1());
    if (!bytes.isEmpty() && file->write(bytes) != bytes.size())
    {
        failUpload(file_id, path, QStringLiteral("服务端写文件失败"));
        return;
    }

    if (!last)
        return;

    file->close();
    delete file;
    m_uploads.remove(file_id);

    const QString part = path + QStringLiteral(".part");
    QFile::remove(path);
    if (!QFile::rename(part, path))
    {
        QFile::remove(part);
        emit uploadFinished(file_id, false, QStringLiteral("服务端落盘失败"));
        return;
    }

    LOG_DEBUG() << "文件上传完成:" << path << QFileInfo(path).size() << "字节";
    emit uploadFinished(file_id, true, QString());
}

void FileIoWorker::abortUpload(const QString &file_id)
{
    QFile *file = m_uploads.take(file_id);
    if (!file)
        return;

    const QString name = file->fileName();
    file->close();
    file->remove();
    delete file;

    QFile::remove(name);
}

void FileIoWorker::readDownloadChunk(const QString &request_key, const QString &file_id,
                                     const QString &path, qint64 offset, int seq, int total)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        emit downloadFailed(request_key, QStringLiteral("服务端打开文件失败"));
        return;
    }

    const qint64 size = file.size();
    const int total_chunks = total > 0
                                 ? total
                                 : qMax(1, static_cast<int>((size + kDownloadChunkSize - 1) / kDownloadChunkSize));

    if (offset < 0 || offset > size || !file.seek(offset))
    {
        emit downloadFailed(request_key, QStringLiteral("服务端读取文件失败"));
        return;
    }

    const QByteArray data = file.read(kDownloadChunkSize);
    const qint64 next_offset = offset + data.size();
    const bool last = next_offset >= size;

    emit downloadChunkReady(request_key, file_id, seq, total_chunks, last,
                            QString::fromLatin1(data.toBase64()), next_offset);
}

void FileIoWorker::failUpload(const QString &file_id, const QString &path, const QString &err_msg)
{
    QFile *file = m_uploads.take(file_id);
    if (file)
    {
        const QString name = file->fileName();
        file->close();
        file->remove();
        delete file;
        QFile::remove(name);
    }

    QFile::remove(path + QStringLiteral(".part"));
    emit uploadFinished(file_id, false, err_msg);
}
