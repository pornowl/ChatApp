#include "loginpresenter.h"
#include <QtTest>

using Type = Protocol::MessageType;

class LoginPresenterTest : public QObject
{
    Q_OBJECT
private slots:
    void staleAccountCheck()
    {
        int requests = 0;
        LoginPresenter login([&](Type, const QJsonObject &) { return QString::number(++requests); });
        QSignalSpy hints(&login, &LoginPresenter::accountHint);
        login.checkAccount("first");
        login.checkAccount("first");
        login.resetCheck();
        login.checkAccount("second");
        QCOMPARE(requests, 2);
        hints.clear();
        Protocol::AccountCheckResult result{true, {}, "first", true};
        login.handleMessage({Type::Account_check_result, "1", result.toJson()});
        QVERIFY(hints.isEmpty());
        result.account = "second";
        login.handleMessage({Type::Account_check_result, "2", result.toJson()});
        QCOMPARE(hints.size(), 1);
        login.registerAccount("second", "sample", "name");
        QCOMPARE(requests, 2);
    }

    void formsAndResponses()
    {
        QList<Type> requests;
        LoginPresenter login([&](Type type, const QJsonObject &) {
            requests.append(type);
            return QString::number(requests.size());
        });
        QSignalSpy registered(&login, &LoginPresenter::registered);
        QSignalSpy authenticated(&login, &LoginPresenter::authenticated);
        login.login(" ", "sample");
        login.registerAccount("account", "sample", " ");
        QVERIFY(requests.isEmpty());
        login.registerAccount(" account ", "sample", "name");
        login.handleMessage({Type::Register, "1", Protocol::RegisterResponse{true, {}}.toJson()});
        QCOMPARE(registered.size(), 1);
        QCOMPARE(registered.first()[0].toString(), QString("account"));
        login.login(" account ", "sample");
        Protocol::LoginResponse result{true, {}, 7, "name", "avatar", "signature", "test"};
        login.handleMessage({Type::Login, "old", result.toJson()});
        QVERIFY(authenticated.isEmpty());
        login.handleMessage({Type::Login, "2", result.toJson()});
        QCOMPARE(authenticated.size(), 1);
        QCOMPARE(authenticated.first()[0].value<SelfInfo>().account, QString("account"));
        QCOMPARE(authenticated.first()[0].value<SelfInfo>().uid, 7);
    }

    void editedAccountIgnoresOldRegistration()
    {
        LoginPresenter login([](Type, const QJsonObject &) { return QString("request"); });
        QSignalSpy registered(&login, &LoginPresenter::registered);
        login.registerAccount("old", "sample", "name");
        login.resetCheck();
        login.handleMessage({Type::Register, "request", Protocol::RegisterResponse{true, {}}.toJson()});
        QVERIFY(registered.isEmpty());
    }

    void offlineRetry()
    {
        int attempts = 0;
        LoginPresenter login([&](Type, const QJsonObject &) { ++attempts; return QString(); });
        QSignalSpy errors(&login, &LoginPresenter::loginHint);
        login.checkAccount("account");
        login.checkAccount("account");
        login.login("account", "sample");
        QCOMPARE(attempts, 3);
        QVERIFY(errors.last()[1].toBool());
    }
};

QTEST_GUILESS_MAIN(LoginPresenterTest)
#include "loginpresentertest.moc"
