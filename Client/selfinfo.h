#ifndef SELFINFO_H
#define SELFINFO_H

#include <QString>
#include <QtGlobal>

struct SelfInfo
{
    qint64 uid = 0;          // 客户端唯一身份（当前等于 users.user_id）
    QString account;         // 账号：登录用，可变
    QString nickname;        // 昵称：展示用，可变
    QString avatar;          // 头像文件名（qrc 里的资源名），可变
    QString signature;       // 个性签名

    // 头像等
};

#endif // SELFINFO_H
