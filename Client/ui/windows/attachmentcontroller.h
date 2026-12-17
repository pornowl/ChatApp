#pragma once

#include <QObject>

class ChatPage;
class ConversationController;
class FileTransferService;
class MessageRepository;
class QImage;
class QJsonObject;

class AttachmentController : public QObject
{
    Q_OBJECT
public:
    AttachmentController(QWidget *window, ChatPage &page, ConversationController &conversations,
                         FileTransferService &files, MessageRepository &messages);

signals:
    void storageError(const QString &reason);
    void warning(const QString &title, const QString &reason);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void sendImage(const QImage &image, const QString &sourcePath);
    void finishUpload(const QString &conversation, const QJsonObject &meta, const QByteArray &bytes);
    void finishDownload(const QString &id, const QString &path);

    ChatPage &m_page;
    ConversationController &m_conversations;
    FileTransferService &m_files;
    MessageRepository &m_messages;
};
