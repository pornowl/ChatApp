#pragma once

#include "requestsender.h"
#include "../selfinfo.h"
#include <QObject>

class LoginPresenter : public QObject
{
    Q_OBJECT
public:
    enum class HintKind { Info, Error, Success };
    enum class Field { None, Account, Password, NewAccount, NewPassword, Nickname };
    explicit LoginPresenter(RequestSender send);
    void resetCheck();
    void checkAccount(QString account);
    void registerAccount(QString account, const QString &password, QString nickname);
    void login(QString account, const QString &password);
    void handleMessage(const Protocol::MessageData &msg);

signals:
    void accountHint(const QString &text, HintKind kind);
    void loginHint(const QString &text, bool error);
    void registerHint(const QString &text, bool error);
    void focus(Field field);
    void registered(const QString &account);
    void authenticated(const SelfInfo &info, const QString &token);

private:
    RequestSender m_send;
    QString m_checked, m_checkId;
    bool m_exists = false;
    QString m_loginId, m_loginAccount;
    QString m_registerId, m_registerAccount;
};
