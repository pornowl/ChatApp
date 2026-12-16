#pragma once

#include "protocol.h"
#include <optional>

namespace FriendRepository {

QList<Protocol::FriendRequestPush> pendingRequests(qint64 userId);
std::optional<QList<Protocol::FriendInfo>> list(qint64 userId);
std::optional<Protocol::FriendInfo> profile(qint64 userId, qint64 friendId);
std::optional<bool> blocked(qint64 userId, qint64 friendId);
bool areFriends(qint64 userId, qint64 friendId);
bool hasPendingRequest(qint64 from, qint64 to);
QList<Protocol::FriendCandidate> search(qint64 userId, const QString &keyword);
bool createRequest(qint64 from, qint64 to, qint64 now, const QString &message);
bool reply(qint64 from, qint64 to, bool accept);
bool remove(qint64 userId, qint64 peerId);
bool updateSettings(qint64 userId, const Protocol::FriendSettingsRequest &settings);
}
