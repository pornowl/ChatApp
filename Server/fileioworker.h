#ifndef FILEIOWORKER_H
#define FILEIOWORKER_H

#include <QObject>
#include <QHash>
#include <QString>

class QFile;

// 文件读写专用工作线程：上传写盘、下载读盘都在这里做，
// 主线程只负责协议解析和 socket 发送。
class FileIoWorker : public QObject
{
    Q_OBJECT

public:
    explicit FileIoWorker(QObject *parent = nullptr);
    ~FileIoWorker() override;

public slots:
    void writeUploadChunk(const QString &file_id, const QString &path,
                          const QString &base64, bool last);
    void abortUpload(const QString &file_id);
    void readDownloadChunk(const QString &request_key, const QString &file_id,
                           const QString &path, qint64 offset, int seq, int total);

signals:
    void uploadFinished(const QString &file_id, bool ok, const QString &err);
    void downloadChunkReady(const QString &request_key, const QString &file_id,
                            int seq, int total, bool last,
                            const QString &base64, qint64 next_offset);
    void downloadFailed(const QString &request_key, const QString &err);

private:
    void failUpload(const QString &file_id, const QString &path, const QString &err_msg);

private:
    QHash<QString, QFile *> m_uploads;   // file_id -> 打开中的 .part 文件
};

#endif // FILEIOWORKER_H
