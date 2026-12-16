#pragma once

#include "protocol.h"
#include <QHash>
#include <QTimer>
#include <functional>

class FileTransferService : public QObject
{
    Q_OBJECT

public:
    // 返回网络层实际使用的 request_id，空字符串表示未发送。
    using Sender = std::function<QString(Protocol::MessageType, const QJsonObject &)>;
    explicit FileTransferService(Sender sender, QObject *parent = nullptr);

    void uploadFile(const QString &conversation, const QString &path, bool as_file);
    void uploadBytes(const QString &conversation, const QString &name,
                     const QByteArray &bytes, bool as_file);
    void downloadImage(const QString &id);
    void downloadFile(const QString &id, const QString &path);
    void handleMessage(const Protocol::MessageData &msg);
    void cancelAll();

signals:
    void uploaded(const QString &conversation, const QJsonObject &meta, const QByteArray &bytes);
    void imageReady(const QString &id, const QByteArray &bytes);
    void fileReady(const QString &id, const QString &path);
    void failed(const QString &reason);

private:
    struct Upload {
        QString conversation, name, request_id, file_id;
        QByteArray bytes;
        bool as_file = false;
    };
    struct Download {
        QString request_id, path; // 图片只在内存中显示，路径为空
        QByteArray bytes;
        int next_seq = 0;
        QTimer *timer = nullptr;
    };

    void sendChunks(const Protocol::MessageData &msg);
    void finishUpload(const QJsonObject &data);
    void failUpload(const QString &reason);
    void startDownload(const QString &id, const QString &path);
    void receiveChunk(const Protocol::MessageData &msg);
    Download takeDownload(const QString &id);

    Sender m_send;
    QTimer m_upload_timer;
    Upload m_upload;
    QHash<QString, Download> m_downloads;
};
