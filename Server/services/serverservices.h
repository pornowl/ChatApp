#pragma once

#include "groupservice.h"
#include "profileservice.h"
#include "friendservice.h"
#include "messageservice.h"
#include "fileservice.h"
#include "filechannelservice.h"
#include "authservice.h"

struct ServerServices
{
    explicit ServerServices(SessionGateway &gateway)
        : groups(gateway), profile(gateway, groups), friends(gateway),
          messages(gateway), files(gateway), channels(gateway), auth(gateway) {}

    GroupService groups;
    ProfileService profile;
    FriendService friends;
    MessageService messages;
    FileService files;
    FileChannelService channels;
    AuthService auth;
};
