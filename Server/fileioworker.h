#ifndef FILEIOWORKER_H
#define FILEIOWORKER_H

#include <QObject>
#include <QHash>
#include <QString>
#include <QSharedPointer>
#include "partialfile.h"

class QSaveFile;

// 文件读写专用工作线程：上传写盘、下载读盘都在这里做，
// 主线程只负责协议解析和 socket 发送。
class FileIoWorker : public QObject
{
    Q_OBJECT

public:
    explicit FileIoWorker(QObject *parent = nullptr);
    ~FileIoWorker() override;

public slots:
    void prepareUpload(const QString &id, const QString &path, qint64 owner, qint64 size, const QString &digest);
    void writeUploadChunk(const QString &file_id, const QString &path,
                          const QString &base64, bool last, int seq, qint64 expectedSize);
    void abortUpload(const QString &file_id);
    void readDownloadChunk(const QString &request_key, const QString &file_id,
                           const QString &path, qint64 offset, int seq, int total, bool verify);

signals:
    void uploadPrepared(const QString &id, int seq);
    void uploadFinished(const QString &file_id, bool ok, const QString &err);
    void downloadChunkReady(const QString &request_key, const QString &file_id,
                            int seq, int total, bool last,
                            const QString &base64, qint64 next_offset, const QString &digest);
    void downloadFailed(const QString &request_key, const QString &err);

private:
    struct Resumable {
        QSharedPointer<PartialFile> file;
        QString digest;
    };
    QHash<QString, Resumable> m_partial;
    QHash<QString, QSaveFile *> m_uploads;
};

#endif // FILEIOWORKER_H
