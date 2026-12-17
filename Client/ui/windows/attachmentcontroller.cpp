#include "attachmentcontroller.h"
#include "chatpage.h"
#include "conversationcontroller.h"
#include "services/filetransferservice.h"
#include "store/localstore.h"
#include "ui/chat/chatcomposer.h"
#include "ui/chat/messagetimeline.h"

#include <QBuffer>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QImage>
#include <QJsonDocument>
#include <QMimeData>
#include <QUrl>
#include <QWidget>

namespace {
constexpr int MaxInlineEdge = 1280;
constexpr int TargetBytes = 600 * 1024;
constexpr int MaxInlineBytes = 700 * 1024;

QByteArray encodeImage(const QImage &image, const char *format, int quality = -1)
{
    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, format, quality))
        return {};
    return buffer.data();
}
}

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
    connect(&files, &FileTransferService::imageReady, page.timeline(), &MessageTimeline::showDownloadedImage);
    connect(&files, &FileTransferService::fileReady, this, &AttachmentController::finishDownload);
}

void AttachmentController::sendImage(const QImage &image, const QString &sourcePath)
{
    const auto key = m_conversations.currentKey();
    if (image.isNull() || key.isEmpty())
        return;

    const bool asFile = image.width() > MaxInlineEdge || image.height() > MaxInlineEdge;
    if (asFile && !sourcePath.isEmpty())
    {
        m_files.uploadFile(key, sourcePath, true);
        return;
    }

    // 沿用原有规则，剪贴板和拖放的大图编码为 PNG 附件。
    auto bytes = asFile ? encodeImage(image, "PNG") : encodeImage(image, "JPEG", 80);
    for (int quality = 70; !asFile && bytes.size() > TargetBytes && quality >= 30; quality -= 10)
        bytes = encodeImage(image, "JPEG", quality);

    if (bytes.isEmpty())
        return emit warning(tr("发送图片"), tr("无法保存这张图片"));
    if (!asFile && bytes.size() > MaxInlineBytes)
        return emit warning(tr("发送图片"), tr("压缩后还是太大，换一张小一点的吧"));

    const auto name = QStringLiteral("图片_%1.%2").arg(
        QDateTime::currentDateTime().toString("HHmmss"), asFile ? QStringLiteral("png") : QStringLiteral("jpg"));
    m_files.uploadBytes(key, name, bytes, asFile);
}

void AttachmentController::finishUpload(const QString &conversation, const QJsonObject &meta,
                                        const QByteArray &bytes)
{
    if (conversation.isEmpty() || conversation != m_conversations.currentKey())
        return emit warning(tr("文件传输"), tr("会话已切换，文件未发送。请返回原会话重新发送。"));

    const auto body = QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact));
    m_conversations.send(body, 2);
    m_page.timeline()->showDownloadedImage(meta["id"].toString(), bytes);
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
        {
            const QImage image(path);
            if (image.isNull())
                continue;
            sendImage(image, {});
        }
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        return true;
    }
    return false;
}
