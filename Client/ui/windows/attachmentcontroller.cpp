#include "attachmentcontroller.h"
#include "chatpage.h"
#include "conversationcontroller.h"
#include "services/filetransferservice.h"
#include "store/localstore.h"
#include "ui/chat/chatcomposer.h"
#include "ui/chat/messagetimeline.h"

#include <QDragEnterEvent>
#include <QImage>
#include <QJsonDocument>
#include <QMimeData>
#include <QUrl>
#include <QWidget>

AttachmentController::AttachmentController(QWidget *window, ChatPage &page,
                                           ConversationController &conversations,
                                           FileTransferService &files, MessageRepository &messages)
    : QObject(window), m_page(page), m_conversations(conversations), m_files(files), m_messages(messages)
{
    window->setAcceptDrops(true);
    window->installEventFilter(this);

    connect(page.composer(), &ChatComposer::imageSubmitted, this, &AttachmentController::sendImage);
    connect(page.composer(), &ChatComposer::fileSelected, this, [this](const QString &path) {
        const auto key = m_conversations.currentKey();
        if (!key.isEmpty())
            m_files.uploadFile(key, path, false);
    });
    connect(page.timeline(), &MessageTimeline::downloadRequested, this,
            [this](const QString &id, const QString &name) {
        m_files.downloadFile(id, LocalStore::downloadFilePath(id, name));
    });

    connect(&files, &FileTransferService::failed, this, [this](const QString &reason) {
        emit warning(tr("文件传输"), reason);
    });
    connect(&files, &FileTransferService::uploaded, this, &AttachmentController::finishUpload);
    connect(&files, &FileTransferService::previewReady, page.timeline(), &MessageTimeline::showDownloadedImage);
    connect(&files, &FileTransferService::fileReady, this, &AttachmentController::finishDownload);
}

void AttachmentController::sendImage(const QImage &image, const QString &sourcePath)
{
    const auto key = m_conversations.currentKey();
    if (!key.isEmpty() && (!image.isNull() || !sourcePath.isEmpty()))
        m_files.uploadImage(key, image, sourcePath);
}

void AttachmentController::finishUpload(const QString &conversation, const QJsonObject &meta)
{
    if (conversation.isEmpty() || conversation != m_conversations.currentKey())
        return emit warning(tr("文件传输"), tr("会话已切换，文件未发送。请返回原会话重新发送。"));

    const auto body = QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact));
    m_conversations.send(body, 2);
}

void AttachmentController::finishDownload(const QString &id, const QString &path)
{
    if (!m_messages.markFileDownloaded(id, path))
        emit storageError(tr("文件已下载，本地下载记录保存失败"));
    m_page.timeline()->markDownloaded(id);
}

bool AttachmentController::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != parent() || (event->type() != QEvent::DragEnter && event->type() != QEvent::Drop))
        return false;
    if (!m_page.isCurrent() || m_conversations.currentKey().isEmpty())
        return false;

    auto *drop = static_cast<QDropEvent *>(event);
    if (!(drop->possibleActions() & Qt::CopyAction))
        return false;
    for (const auto &url : drop->mimeData()->urls())
    {
        const auto path = url.toLocalFile();
        if (path.isEmpty())
            continue;
        if (event->type() == QEvent::Drop)
            sendImage({}, path);
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        return true;
    }
    return false;
}
