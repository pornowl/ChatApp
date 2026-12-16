#pragma once

#include <QtTest>
#include "contactpresenter.h"
#include "grouppresenter.h"

using Type = Protocol::MessageType;

struct PresenterFixture
{
    QTemporaryDir dir{"directory-test-XXXXXX"};
    LocalStore store;
    QList<Protocol::MessageData> sent;
    bool connected = true;
    RequestSender sender = [this](Type type, const QJsonObject &data) {
        if (!connected)
            return QString();
        const auto id = QString::number(sent.size() + 1);
        sent.append(Protocol::MessageData{type, id, data});
        return id;
    };
    ContactPresenter contacts{store, 1, sender};
    GroupPresenter groups{store, 1, sender};

    bool open()
    {
        return dir.isValid()
            && qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(dir.path()).toUtf8())
            && store.open(1);
    }
};
