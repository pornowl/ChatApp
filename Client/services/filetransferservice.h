#pragma once

#include "filetransferworker.h"
#include "protocol.h"
#include <QQueue>
#include <QThread>
#include <QTimer>
#include <functional>

class FileTransferService : public QObject
{
    Q_OBJECT

public:
    using Sender = std::function<QString(Protocol::MessageType, const QJsonObject &)>;
    explicit FileTransferService(Sender sender, QObject *parent = nullptr);
    ~FileTransferService() override;

    void setPendingBytes(std::function<qint64()> pending) { m_pendingBytes = std::move(pending); }
    void uploadFile(const QString &conversation, const QString &path, bool as_file);
    void uploadBytes(const QString &conversation, const QString &name,
                     const QByteArray &bytes, bool as_file);
    void uploadImage(const QString &conversation, const QImage &image, const QString &path);
    void downloadImage(const QString &id);
    void downloadFile(const QString &id, const QString &path);
    void handleMessage(const Protocol::MessageData &msg);
    void cancelAll();
    void suspendTransfers();
    void resumeTransfers();

signals:
    void uploaded(const QString &conversation, const QJsonObject &meta, const QByteArray &bytes);
    void imageReady(const QString &id, const QByteArray &bytes);
    void previewReady(const QString &id, const QImage &image);
    void fileReady(const QString &id, const QString &path);
    void failed(const QString &reason);
    void readPaused(bool paused);
    void uploadProgress(qint64 sent, qint64 total);

private:
    struct Upload {
        quint64 token = 0;
        QString conversation, path, name, request_id, file_id, digest;
        QByteArray bytes;
        bool as_file = false;
        bool retried = false;
        qint64 size = 0, offset = 0;
        int seq = 0;
    };
    struct Download {
        QString id, path, request_id;
        int next_seq = 0, total = 0;
        bool retried = false;
        QTimer *timer = nullptr;
        FileTransferWorker::CancelFlag cancelled;
    };

    bool reserveUpload(const QString &conversation);
    void beginUpload(quint64 token, qint64 size, const QString &digest = {});
    void pumpUpload();
    void sendChunk(quint64 token, const QString &data, int length);
    void finishUpload(const QJsonObject &data);
    void failUpload(const QString &reason);
    void startDownload(const QString &id, const QString &path, bool retried = false);
    void pumpDownloads();
    void requestDownload(quint64 token, bool cached, const QString &error, int seq);
    void receiveChunk(const Protocol::MessageData &msg);
    void chunkProcessed(quint64 token, bool last, const QByteArray &image, const QString &error);
    void finishDownload(quint64 token, const QByteArray &image = {}, const QString &error = {});
    void discardDownload(quint64 token);
    void cancelActive();

    Sender m_send;
    std::function<qint64()> m_pendingBytes;
    QThread m_thread;
    FileTransferWorker *m_worker;
    quint64 m_nextToken = 0;
    QTimer m_upload_timer, m_drainTimer;
    Upload m_upload;
    Upload m_suspendedUpload;
    QHash<QString, QString> m_suspendedDownloads;
    QQueue<quint64> m_waiting;
    QHash<QString, quint64> m_tokens;
    QHash<quint64, Download> m_downloads;
    int m_active = 0;
    int m_queuedChunks = 0;
};
