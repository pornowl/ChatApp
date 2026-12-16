#pragma once

#include <QString>

struct ContactGroupItem
{
    qint64 id = 0;
    QString name;       // 备注名优先
    QString avatar;
};

struct ContactFriendRequestItem
{
    qint64 from_id = 0;
    QString account;
    QString nickname;
    QString message;
    QString avatar;
};

struct ContactGroupRequestItem
{
    qint64 group_id = 0;
    qint64 from_id = 0;
    QString group_name;
    QString account;
    QString nickname;
    QString message;
    QString avatar;
};

