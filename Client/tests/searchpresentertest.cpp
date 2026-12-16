#include "presenterfixture.h"
#include "searchpresenter.h"

class SearchPresenterTest : public QObject
{
    Q_OBJECT
private slots:
    void namesAndNavigation()
    {
        PresenterFixture f;
        QVERIFY(f.open());
        SearchPresenter search(f.store, f.contacts, f.groups);
        Protocol::FriendInfo info{2, "alice", "Alice", "a.png", {}, false, "Friend"};
        f.contacts.handleMessage({Type::Friend_list, {}, Protocol::FriendListResponse{{info}}.toJson()});
        f.groups.setRemark(2, "Team");
        QVERIFY(f.store.saveMessage(0, 2, false, "hello\nworld", 1000, 1, "Alice"));
        QVERIFY(f.store.saveMessage(1, 2, false, "hello group", 2000, 1, "Bob"));
        const auto hits = search.search(" hello ");
        QCOMPARE(hits.size(), 2);
        QCOMPARE(hits.first().name, QString("Team"));
        QCOMPARE(hits.first().peer_type, 1);
        QCOMPARE(hits.last().name, QString("Friend"));
        QCOMPARE(hits.last().avatar, QString("a.png"));
        QCOMPARE(hits.last().summary, QString("hello world"));
        QCOMPARE(hits.last().local_id, f.store.messages(0, 2).value(0).local_id);
        QVERIFY(!hits.first().time.isEmpty());
    }

    void blankAndLiteralWildcards()
    {
        PresenterFixture f;
        QVERIFY(f.open());
        SearchPresenter search(f.store, f.contacts, f.groups);
        QVERIFY(f.store.saveMessage(0, 7, false, "50%_!", 1000, 1, "A"));
        QVERIFY(f.store.saveMessage(0, 7, false, "other", 1001, 2, "A"));
        QVERIFY(search.search("  ").isEmpty());
        QCOMPARE(search.search("%_!").size(), 1);
        QVERIFY(search.search("none").isEmpty());
    }
};

QTEST_GUILESS_MAIN(SearchPresenterTest)
#include "searchpresentertest.moc"
