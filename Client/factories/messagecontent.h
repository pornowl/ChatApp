#pragma once

#include <QString>

namespace MessageWidgetFactory {
enum class Content { Text, Base64Image, ImageFile, File };

struct Attachment
{
    QString id;
    QString name;
    qint64 size = 0;
};

Content classify(const QString &body, int kind, Attachment &file);
QString previewText(const QString &body, int kind);
QString storedPreview(const QString &body);
}
