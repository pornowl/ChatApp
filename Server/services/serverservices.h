#pragma once

#include "groupservice.h"
#include "profileservice.h"
#include "friendservice.h"
#include "messageservice.h"
#include "fileservice.h"
#include "authservice.h"

struct ServerServices
{
    explicit ServerServices(SessionGateway &gateway)
        : groups(gateway), profile(gateway, groups), friends(gateway),
          messages(gateway), files(gateway), auth(gateway) {}

    GroupService groups;
    ProfileService profile;
    FriendService friends;
    MessageService messages;
    FileService files;
    AuthService auth;
};
