#pragma once

#include "AuthService.h"
#include "HttpClient.h"
#include "OnlineTypes.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Online {

struct FriendEntry {
  std::string userId;
  std::string handle;
  std::string displayName;
  int64_t updatedAtMs = 0;
};

struct FriendsSnapshot {
  std::vector<FriendEntry> friends;
  std::vector<FriendEntry> incoming;
  std::vector<FriendEntry> outgoing;
  std::vector<FriendEntry> blocked;
};

class FriendsService {
public:
  using ListCallback =
      std::function<void(bool ok, FriendsSnapshot snapshot, OnlineNotice notice)>;
  using SearchCallback =
      std::function<void(bool ok, std::vector<FriendEntry> results,
                         OnlineNotice notice)>;
  using ActionCallback =
      std::function<void(bool ok, std::string status, OnlineNotice notice)>;

  FriendsService(HttpClient &http, AuthService &auth, OnlineConfig config);
  ~FriendsService();

  FriendsService(const FriendsService &) = delete;
  FriendsService &operator=(const FriendsService &) = delete;

  void UpdateConfig(OnlineConfig config);
  void Shutdown();

  void ListFriends(ListCallback callback);
  void SearchHandles(std::string_view prefix, SearchCallback callback);
  void SendRequest(std::string_view handle, ActionCallback callback);
  void AcceptRequest(std::string_view userId, ActionCallback callback);
  void RejectRequest(std::string_view userId, ActionCallback callback);
  void RemoveFriend(std::string_view userId, ActionCallback callback);
  void BlockUser(std::string_view userId, ActionCallback callback);
  void UnblockUser(std::string_view userId, ActionCallback callback);

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
