#include "messagecontent.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace MessageWidgetFactory {
Content classify(const QString &body, int kind, Attachment &file)
{
    if (kind == 1)
        return Content::Base64Image;
    if (kind != 2)
        return Content::Text;

    const auto meta = QJsonDocument::fromJson(body.toUtf8()).object();
    file.id = meta["id"].toString();
    file.name = meta["name"].toString();
    file.size = meta["size"].toInteger();
    static const QStringList images{"jpg", "jpeg", "png", "gif", "webp"};
    if (!file.id.isEmpty() && !meta["as_file"].toBool()
        && images.contains(QFileInfo(file.name).suffix(), Qt::CaseInsensitive))
        return Content::ImageFile;
    return Content::File;
}

static QString summary(Content content, const Attachment &file, const QString &body)
{
    if (content == Content::Text)
        return body;
    if (content == Content::File)
        return file.name.isEmpty() ? QStringLiteral("[文件]") : QStringLiteral("[文件] %1").arg(file.name);
    return QStringLiteral("[图片]");
}

QString previewText(const QString &body, int kind)
{
    Attachment file;
    const auto content = classify(body, kind, file);
    return summary(content, file, body);
}

QString storedPreview(const QString &body)
{
    // 旧会话摘要只有正文，没有 kind。
    if (!body.startsWith('{'))
        return body;
    Attachment file;
    const auto content = classify(body, 2, file);
    return file.id.isEmpty() || file.name.isEmpty() ? body : summary(content, file, body);
}
} // namespace MessageWidgetFactory
