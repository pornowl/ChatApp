#pragma once

#include "messagecontent.h"

#include <QDateTime>
#include <QString>

class TextBubble;
class QWidget;

namespace MessageWidgetFactory {

struct Options
{
    QString sender;
    QString avatar;
    qint64 senderId = 0;
    QDateTime time;
    bool self = false;
    QString status;
    int maxWidth = 280;
};

TextBubble *create(const QString &body, int kind, const Options &options, QWidget *parent);
} // namespace MessageWidgetFactory
