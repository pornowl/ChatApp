#ifndef SELFINFO_H
#define SELFINFO_H

#include <QString>
#include <QtGlobal>

struct SelfInfo
{
    qint64 user_id = 0;      // users.user_id：唯一身份，改名不变
    QString account;         // 账号：登录用，可变
    QString nickname;        // 昵称：展示用，可变
    QString avatar;          // 头像文件名（qrc 里的资源名），可变

    // 头像等
};

#endif // SELFINFO_H
