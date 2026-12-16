#pragma once

#include "sessiongateway.h"
class FileIoWorker;
class QThread;

class FileService : public QObject
{
    Q_OBJECT
public:
    explicit FileService(SessionGateway &gateway) : m_gateway(gateway) {}
    ~FileService() override;
    void start(const QString &directory);
    QString filesDir() const;
    void handleFileUploadBeginMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFileUploadChunkMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void handleFileDownloadMsg(QTcpSocket *sc, const Protocol::MessageData &msg);
    void cleanupFileSessionsForSocket(QTcpSocket *sc);

signals:
    // 主线程 -> 文件工作线程
    void requestWriteUploadChunk(const QString &file_id, const QString &path,
                                 const QString &base64, bool last);
    void requestAbortUpload(const QString &file_id);
    void requestReadDownloadChunk(const QString &request_key, const QString &file_id,
                                  const QString &path, qint64 offset, int seq, int total);

private:
    void onUploadFinished(const QString &file_id, bool ok, const QString &err);
    void pumpDownload(const QString &request_key);
    void onDownloadChunkReady(const QString &request_key, const QString &file_id,
                              int seq, int total, bool last,
                              const QString &base64, qint64 next_offset);
    void onDownloadFailed(const QString &request_key, const QString &err);

    SessionGateway &m_gateway;
    // 文件会话（主线程持有）
    struct UploadSession
    {
        qint64 user_id = 0;
        QTcpSocket *socket = nullptr;
        QString file_id;
        QString path;
        bool last_received = false;
    };

    struct DownloadSession
    {
        qint64 user_id = 0;
        QTcpSocket *socket = nullptr;
        QString request_id;
        QString file_id;
        QString path;
        qint64 offset = 0;
        int seq = 0;
        int total = 0;
        bool in_flight = false;
    };

    QHash<QString, UploadSession> m_uploads;     // file_id -> 上传会话
    QHash<QString, DownloadSession> m_downloads; // request_key -> 下载会话

    QThread *m_file_thread = nullptr;
    FileIoWorker *m_file_worker = nullptr;

    QString m_data_dir;      // %APPDATA%\MyChat\ChatServer（文件存在它的 files/ 下）
};
