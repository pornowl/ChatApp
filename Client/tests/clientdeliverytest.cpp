#include "services/messageservice.h"
#include "presenters/chatpresenter.h"
#include "ui/chat/messagetimeline.h"
#include "ui/chat/textbubble.h"
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtTest>

using Type = Protocol::MessageType;
using Peer = MessageService::ContactType;
using Status = Protocol::MessageStatus;

class ClientDeliveryTest : public QObject
{
    Q_OBJECT
    QTemporaryDir dir{"delivery-XXXXXX"};
    LocalStore store;

    static Protocol::MessageData direct(qint64 id, const QString &request = {})
    {
        Protocol::SingleChatPush push;
        push.from_id = request.isEmpty() ? 2 : 1;
        push.to_id = request.isEmpty() ? 1 : 2;
        push.msg_id = id;
        push.request_id = request;
        push.text = "hello";
        push.ts = 1000;
        return {Type::Single_chat, request, push.toJson()};
    }

    static int state(const QList<QVariant> &args)
    {
        auto receipt = Status::fromJson(args[1].toJsonObject());
        return receipt ? receipt->state : -1;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(dir.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(dir.path()).toUtf8()));
    }

    void cleanup() { store.close(); }

    void commitBeforeAckAndDeduplicate()
    {
        MessageService service(1, store);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy incoming(&service, &MessageService::received);
        QSignalSpy errors(&service, &MessageService::storageError);
        service.handleMessage(direct(10));
        QVERIFY(network.isEmpty() && incoming.isEmpty());
        QCOMPARE(errors.size(), 1);
        QVERIFY(store.open(1));
        service.handleMessage(direct(10));
        service.handleMessage(direct(10));
        QCOMPARE(incoming.size(), 1);
        QCOMPARE(network.size(), 2);
        QCOMPARE(state(network.last()), 2);
        service.reportState(10, Protocol::MessageState::Read);
        service.handleMessage(direct(10));
        QCOMPARE(state(network.last()), 3);
        QCOMPARE(store.messageRepo.pendingReads().size(), 1);
        store.close();
        QVERIFY(store.open(1));
        MessageService restored(1, store);
        QSignalSpy replay(&restored, &MessageService::sendRequested);
        restored.recover();
        QCOMPARE(replay.size(), 1);
        QCOMPARE(state(replay.first()), 3);
        restored.handleMessage({Type::Message_status, {}, Status{10, 3, 0, true}.toJson()});
        QVERIFY(store.messageRepo.pendingReads().isEmpty());
    }

    void groupAckIsolation()
    {
        QVERIFY(store.open(2));
        MessageService service(1, store);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy incoming(&service, &MessageService::received);
        service.handleMessage(direct(11));
        Protocol::GroupChatPush push;
        push.group_id = 9;
        push.msg_id = 11;
        push.from_id = 2;
        push.text = "team";
        push.ack_required = true;
        for (int i = 0; i < 2; ++i)
            service.handleMessage({Type::Group_chat, {}, push.toJson()});
        QCOMPARE(incoming.size(), 2);
        QCOMPARE(network.size(), 3);
        auto ack = Status::fromJson(network.last()[1].toJsonObject());
        QVERIFY(ack && ack->group_id == 9 && ack->msg_id == 11);
        QCOMPARE(store.messageRepo.unreadCounts().size(), 2);
    }

    void groupReplayCompletesPendingSend()
    {
        QVERIFY(store.open(5));
        QString request;
        {
            MessageService original(1, store);
            original.pause();
            original.send(Peer::Group, 9, "team", 0);
            const auto pending = store.messageRepo.pendingOutgoing();
            QCOMPARE(pending.size(), 1);
            request = pending.first().message.request_id;
        }
        store.close();
        QVERIFY(store.open(5));
        MessageService restored(1, store);
        QSignalSpy network(&restored, &MessageService::sendRequested);
        QSignalSpy sent(&restored, &MessageService::sent);
        restored.recover();
        QCOMPARE(network.size(), 1);
        QCOMPARE(network.first()[2].toString(), request);
        Protocol::GroupChatPush push;
        push.msg_id = 42;
        push.group_id = 9;
        push.from_id = 1;
        push.text = "team";
        push.request_id = request;
        push.ack_required = true;
        for (int i = 0; i < 2; ++i)
            restored.handleMessage({Type::Group_chat, {}, push.toJson()});
        QCOMPARE(sent.size(), 1);
        QCOMPARE(network.size(), 3);
        QVERIFY(store.messageRepo.pendingOutgoing().isEmpty());
        QCOMPARE(store.messages(int(Peer::Group), 9).size(), 1);
        QVERIFY(store.messageRepo.unreadCounts().isEmpty());
    }

    void restartAndReconnect()
    {
        QVERIFY(store.open(3));
        QString request;
        {
            MessageService original(1, store);
            QSignalSpy network(&original, &MessageService::sendRequested);
            original.send(Peer::Friend, 2, "hello", 0);
            QCOMPARE(network.size(), 1);
            request = network.first()[2].toString();
            QVERIFY(!request.isEmpty());
        }
        store.close();
        QVERIFY(store.open(3));
        MessageService service(1, store, 20);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy outgoing(&service, &MessageService::outgoingReady);
        service.recover();
        service.recover();
        QCOMPARE(network.size(), 1);
        QCOMPARE(network.first()[2].toString(), request);
        QVERIFY(outgoing.isEmpty());
        service.pause();
        QTest::qWait(90);
        QCOMPARE(network.size(), 1);
        service.recover();
        QCOMPARE(network.size(), 2);
        QCOMPARE(network.last()[2].toString(), request);
        service.handleMessage(direct(12, request));
        QVERIFY(store.messageRepo.pendingOutgoing().isEmpty());
        const auto rows = store.messages(0, 2);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().state, 1);
    }

    void timeoutThenLateSuccessAndReorderedStatus()
    {
        QVERIFY(store.open(4));
        MessageService service(1, store, 10);
        QSignalSpy network(&service, &MessageService::sendRequested);
        QSignalSpy failed(&service, &MessageService::failed);
        QSignalSpy changed(&service, &MessageService::stateChanged);
        QScrollArea area;
        auto *body = new QWidget;
        area.setWidget(body);
        MessageTimeline timeline(&area, new QVBoxLayout(body));
        connect(&service, &MessageService::failed, &timeline, &MessageTimeline::showFailure);
        connect(&service, &MessageService::sent, &timeline, [&](Peer, qint64, const LocalMessage &m) {
            timeline.showSent(m.request_id, m.server_id, m.state);
        });
        connect(&service, &MessageService::stateChanged, &timeline, &MessageTimeline::showState);
        service.send(Peer::Friend, 2, "hello", 0);
        QCOMPARE(network.size(), 1);
        const auto request = network.first()[2].toString();
        auto *bubble = timeline.addBubble("Me", "hello", true, QDateTime::currentDateTime(), 0);
        timeline.indexMessage(bubble, 1, 0, request);
        auto *label = bubble->findChild<QLabel *>("labelTime");
        QVERIFY(label);
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(store.messages(0, 2).first().state, -1);
        QVERIFY(label->text().contains(QStringLiteral("发送失败")));
        service.handleMessage({Type::Message_status, {}, Status{13, 3, 0, false, true}.toJson()});
        service.handleMessage(direct(13, request));
        service.handleMessage({Type::Message_status, {}, Status{13, 2}.toJson()});
        service.handleMessage(direct(13, request));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(store.messages(0, 2).first().state, 3);
        QVERIFY(label->text().contains(QStringLiteral("已读")));
        const auto sync = Status::fromJson(network.last()[1].toJsonObject());
        QVERIFY(sync && sync->confirm && !sync->sync);
    }
};

QTEST_MAIN(ClientDeliveryTest)
#include "clientdeliverytest.moc"
