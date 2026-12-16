#include "ui/chat/messagerenderer.h"
#include "ui/chat/messagetimeline.h"
#include "ui/chat/textbubble.h"
#include "ui/common/theme.h"
#include "presenters/contactpresenter.h"
#include "presenters/grouppresenter.h"
#include "selfinfo.h"

#include <QScrollArea>
#include <QVBoxLayout>
#include <QtTest>

using Type = MessageRenderer::ContactType;

struct Scene
{
    SelfInfo self{101, "tester", "Tester", {}, {}};
    LocalStore store;
    ContactPresenter contacts{store, self.uid, {}};
    GroupPresenter groups{store, self.uid, {}};
    QScrollArea area;
    QWidget *body = new QWidget;
    MessageTimeline timeline{&area, new QVBoxLayout(body)};
    MessageRenderer renderer{timeline, self, store, contacts, groups};

    Scene() { area.setWidget(body); }

    QString label(int index, const char *name) const
    {
        auto *bubble = timeline.bubbles().value(index);
        auto *label = bubble ? bubble->findChild<QLabel *>(name) : nullptr;
        return label ? label->text() : QString();
    }
};

class MessageRendererTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data{"renderer-XXXXXX"};

private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QVERIFY(qputenv("MYCHAT_DATA_DIR", QDir::current().relativeFilePath(data.path()).toUtf8()));
        AppTheme::instance().initialize(qApp);
    }

    void senderProfiles()
    {
        Scene scene;
        QVERIFY(scene.store.open(101));
        Protocol::GroupMemberInfo member{7, "account", "Alice"};
        member.group_nickname = "Group Alice";
        QVERIFY(scene.store.groupRepo.replaceGroupProfiles(8, 1, {member}));
        LocalMessage m;
        m.sender_id = 7;
        m.sender_name = "old";
        m.body = "hello";
        scene.renderer.renderHistory(Type::Group, 8, "Team", {m, m});
        QCOMPARE(scene.label(0, "labelName"), QString("Group Alice"));
        member.group_nickname.clear();
        QVERIFY(scene.store.groupRepo.replaceGroupProfiles(8, 2, {member}));
        scene.renderer.refreshProfiles(Type::Group, 8);
        QCOMPARE(scene.label(0, "labelName"), QString("Alice"));
        QCOMPARE(scene.label(1, "labelName"), QString("Alice"));

        scene.timeline.clear();
        scene.renderer.renderIncoming(Type::Friend, 7, m);
        QCOMPARE(scene.label(0, "labelName"), QString("old"));
        Protocol::FriendInfo user;
        user.id = 7;
        user.account = "alice";
        user.nickname = "New Alice";
        QVERIFY(scene.store.friendRepo.upsertUserProfiles({user}));
        scene.renderer.refreshProfiles(Type::Friend, 7);
        QCOMPARE(scene.label(0, "labelName"), QString("New Alice"));
    }

    void retryAndReceipts()
    {
        Scene scene;
        QVERIFY(scene.store.open(102));
        auto &repo = scene.store.messageRepo;
        QVERIFY(repo.saveOutgoing(0, 7, "hello", 1000, "req"));
        scene.renderer.renderHistory(Type::Friend, 7, "Alice", repo.messages(0, 7));
        QCOMPARE(scene.timeline.bubbles().size(), 1);
        QCOMPARE(scene.timeline.bubbles().first()->senderId(), scene.self.uid);
        scene.timeline.showSent("req", 22, 1);
        scene.timeline.showState(22, 3);
        QVERIFY(scene.label(0, "labelTime").contains(QStringLiteral("已读")));

        scene.timeline.clear();
        LocalMessage m;
        m.is_self = true;
        m.server_id = 22;
        m.state = 3;
        m.body = "group";
        scene.renderer.renderHistory(Type::Group, 7, "Team", {m});
        scene.timeline.showState(22, 3);
        QVERIFY(scene.label(0, "labelTime").contains(QStringLiteral("已发送")));
        m.server_id = 0;
        m.state = 0;
        m.request_id = "req2";
        scene.renderer.renderOutgoing(Type::Group, 7, m);
        scene.timeline.showFailure("req2", "timeout");
        QVERIFY(scene.label(1, "labelTime").contains("timeout"));
    }

    void imagesAndLoopback()
    {
        Scene scene;
        QSignalSpy requests(&scene.renderer, &MessageRenderer::imageRequested);
        LocalMessage m;
        m.kind = 2;
        m.body = R"({"id":"photo","name":"pic.png","size":123})";
        m.is_self = true;
        m.sender_id = scene.self.uid;
        scene.renderer.renderOutgoing(Type::Friend, scene.self.uid, m);
        m.is_self = false;
        scene.renderer.renderIncoming(Type::Friend, scene.self.uid, m);
        QCOMPARE(scene.timeline.bubbles().size(), 2);
        QCOMPARE(scene.label(1, "labelName"), scene.self.nickname);
        QCOMPARE(requests.size(), 0);
        m.sender_id = 7;
        scene.renderer.renderIncoming(Type::Friend, 7, m);
        QCOMPARE(requests.size(), 1);
        QCOMPARE(requests.first().first().toString(), QString("photo"));
    }

    void restoreDownloads()
    {
        Scene scene;
        QVERIFY(scene.store.open(103));
        auto &repo = scene.store.messageRepo;
        const QString body = R"({"id":"doc","name":"notes.txt","size":4})";
        QVERIFY(repo.saveMessage(0, 7, false, body, 1000, 12, "Alice", 2, 0, 7));
        QFile file(LocalStore::downloadFilePath("doc", "notes.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("test"), 4);
        file.close();
        scene.renderer.renderHistory(Type::Friend, 7, "Alice", repo.messages(0, 7));
        auto saved = repo.messages(0, 7);
        QCOMPARE(saved.size(), 1);
        QVERIFY(saved.first().file_downloaded);
        QCOMPARE(saved.first().file_path, file.fileName());
        QVERIFY(file.remove());
        scene.timeline.clear();
        scene.renderer.renderHistory(Type::Friend, 7, "Alice", saved);
        const auto restored = repo.messages(0, 7);
        QCOMPARE(restored.size(), 1);
        QVERIFY(!restored.first().file_downloaded);
        QVERIFY(restored.first().file_path.isEmpty());
    }
};

QTEST_MAIN(MessageRendererTest)
#include "messagerenderertest.moc"
