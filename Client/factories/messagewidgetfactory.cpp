#include "messagewidgetfactory.h"
#include "ui/chat/textbubble.h"

namespace MessageWidgetFactory {
TextBubble *create(const QString &body, int kind, const Options &options, QWidget *parent)
{
    auto *bubble = new TextBubble(parent);
    bubble->setHeader(options.sender, options.time, options.self);
    bubble->setAvatar(options.avatar, options.sender);
    bubble->setSenderId(options.senderId);
    if (!options.status.isEmpty())
        bubble->setStatus(options.status);

    Attachment file;
    const auto content = classify(body, kind, file);
    switch (content)
    {
    case Content::Text:
        bubble->setText(body, options.maxWidth);
        break;
    case Content::Base64Image:
        bubble->showImage(body, options.maxWidth);
        break;
    case Content::ImageFile:
    case Content::File:
        // 下载完成前保留文件卡片，解码失败时仍可手动下载。
        bubble->setAttachment(file.id, file.name, file.size, content == Content::ImageFile,
                              options.maxWidth);
        break;
    }
    return bubble;
}

} // namespace MessageWidgetFactory
