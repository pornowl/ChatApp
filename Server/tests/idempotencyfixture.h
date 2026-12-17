#pragma once

#include "serverdatabase.h"
#include "sessiongateway.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

namespace IdempotencyTest {
using Type = Protocol::MessageType;

inline bool open(const QTemporaryDir &dir)
{
    if (!dir.isValid())
        return false;
    auto db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(QDir::current().relativeFilePath(dir.filePath("test.db")));
    return db.open() && ServerDatabase::initializeSchema();
}

inline void close()
{
    QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
}

inline bool seed()
{
    QSqlQuery q;
    return q.exec("INSERT INTO users(user_id,account,password,nickname) VALUES "
                  "(1,'alice01','test','Alice'),(2,'bobby02','test','Bob'),(3,'carol03','test','Carol')")
        && q.exec("INSERT INTO friends(user_id,friend_id) VALUES(1,2),(2,1),(1,3),(3,1)")
        && q.exec("INSERT INTO groups(group_id,name,owner_id,created_at) VALUES "
                  "(9,'Team',1,0),(10,'Other',1,0)")
        && q.exec("INSERT INTO group_members(group_id,user_id,joined_at) VALUES(9,1,0),(9,2,0),(10,1,0)");
}

inline QVariant scalar(const QString &statement)
{
    QSqlQuery query;
    return query.exec(statement) && query.next() ? query.value(0) : QVariant();
}

class Gateway : public SessionGateway
{
public:
    QTcpSocket alice, bob;
    QList<Protocol::MessageData> replies;
    QList<QTcpSocket *> recipients;

    Gateway()
    {
        m_clients[&alice].m_user_id = 1;
        m_clients[&bob].m_user_id = 2;
        bindUser(1, &alice);
        bindUser(2, &bob);
    }

    void sendMessage(QTcpSocket *socket, const Protocol::MessageData &message) override
    {
        recipients.append(socket);
        replies.append(message);
    }

    bool sendFrame(QTcpSocket *socket, const QByteArray &frame, bool) override
    {
        MessageStream stream;
        stream.append(frame);
        Protocol::MessageData msg;
        if (stream.next(msg) != Protocol::MsgReadResult::Complete)
            return false;
        sendMessage(socket, msg);
        return true;
    }
};
}
