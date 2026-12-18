#pragma once

#include <QCache>
#include <QFile>
#include <QHash>
#include <QImage>
#include "partialfile.h"
#include <QSet>
#include <QSharedPointer>
#include <atomic>
#include <memory>

// 工作线程独占文件句柄。每次开始传输都创建新标记，取消后同名任务也不会复用旧结果。
class FileTransferWorker final : public QObject
{
    Q_OBJECT
public:
    static constexpr int ChunkBytes = PartialFile::ChunkBytes;
    static constexpr int MaxBytes = PartialFile::MaxBytes;
    using CancelFlag = std::shared_ptr<std::atomic_bool>;

    void openUpload(quint64 token, const QString &path);
    void prepareImage(quint64 token, QImage image, const QString &path);
    void readChunk(quint64 token, qint64 offset, qint64 size, const QByteArray &bytes);
    void closeUpload(quint64 token);
    void openDownload(quint64 token, const QString &path, const QString &id);
    void append(quint64 token, const QString &encoded, bool last, const CancelFlag &cancelled,
                const QString &digest, bool restart);
    void discard(quint64 token) { m_downloads.remove(token); }
    void preview(const QString &id, const QByteArray &bytes, const QString &path = {});

signals:
    void sourceReady(quint64 token, qint64 size, const QString &digest);
    void imagePrepared(quint64 token, const QString &name, const QByteArray &bytes, bool asFile);
    void chunkReady(quint64 token, const QString &data, int length);
    void uploadError(quint64 token, const QString &reason);
    void destinationReady(quint64 token, bool cached, const QString &error, int seq = 0);
    void chunkProcessed(quint64 token, bool last, const QByteArray &image, const QString &error);
    void previewReady(const QString &id, const QImage &image);

private:
    struct Destination {
        QSharedPointer<PartialFile> file;
        QString id;
        QString existingPath;
        QString digest;
        QByteArray image;
        qint64 received = 0;
    };

    QCache<QString, QString> m_verifiedDigests;
    QSet<QString> m_pruned;
    quint64 m_sourceToken = 0;
    std::unique_ptr<QFile> m_source;
    QHash<quint64, Destination> m_downloads;
};
