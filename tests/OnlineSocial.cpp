#include "online/FriendsService.h"
#include "online/OnlineClient.h"
#include "platform/CredentialStore.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

void Check(bool ok, const char *msg) {
  if (!ok) {
    throw std::runtime_error(msg);
  }
}

void TestOfflineValidation() {
  using namespace Online;
  OnlineConfig cfg; // Unconfigured offline mode
  auto cred = std::make_unique<Platform::MemoryCredentialStore>();
  OnlineClient client(cfg, std::move(cred));

  bool shortRejected = false;
  client.Friends().SearchHandles("a", [&](bool ok, std::vector<FriendEntry>, OnlineNotice n) {
    shortRejected = !ok && n.errorCode == "invalid_query";
  });
  Check(shortRejected, "Rejects < 2 char handle search");

  bool shortHandleRejected = false;
  client.Friends().SendRequest("@", [&](bool ok, std::string, OnlineNotice n) {
    shortHandleRejected = !ok && n.errorCode == "invalid_handle";
  });
  Check(shortHandleRejected, "Rejects invalid handle");

  bool unconfiguredList = false;
  client.Friends().ListFriends([&](bool ok, FriendsSnapshot, OnlineNotice n) {
    unconfiguredList = !ok && n.errorCode == "not_configured";
  });
  Check(unconfiguredList, "Unconfigured ListFriends fails gracefully offline");
}

void TestLiveSocialRoundTrip(const std::string &baseUrl) {
  using namespace Online;
  auto makeClient = [&] {
    OnlineConfig cfg;
    cfg.baseUrl = baseUrl;
    cfg.allowInsecureLoopbackHttp = true;
    return std::make_unique<OnlineClient>(
        cfg, std::make_unique<Platform::MemoryCredentialStore>());
  };

  auto c1 = makeClient();
  auto c2 = makeClient();

  auto waitUntil = [&](auto pred, int timeoutMs = 8000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < end) {
      c1->DrainCallbacks();
      c2->DrainCallbacks();
      if (pred()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  };

  bool g1 = false, g2 = false;
  c1->Auth().SignInGuest("AliceSoc", "soc-dev-1",
                         [&](bool ok, std::optional<AuthSession>, OnlineNotice) { g1 = ok; });
  c2->Auth().SignInGuest("BobSoc", "soc-dev-2",
                         [&](bool ok, std::optional<AuthSession>, OnlineNotice) { g2 = ok; });
  Check(waitUntil([&] { return g1 && g2; }), "Guests signed in");

  const std::string h2 = c2->CurrentUser()->handle;
  const std::string id1 = c1->CurrentUser()->id;
  const std::string id2 = c2->CurrentUser()->id;

  bool sent = false;
  c1->Friends().SendRequest(h2, [&](bool ok, std::string st, OnlineNotice) {
    sent = ok && st == "pending";
  });
  Check(waitUntil([&] { return sent; }), "Sent friend request");

  FriendsSnapshot snap2;
  bool listed2 = false;
  c2->Friends().ListFriends([&](bool ok, FriendsSnapshot s, OnlineNotice) {
    listed2 = ok;
    snap2 = std::move(s);
  });
  Check(waitUntil([&] { return listed2; }), "Bob listed incoming requests");
  Check(!snap2.incoming.empty() && snap2.incoming[0].userId == id1,
        "Incoming request matches Alice");

  bool accepted = false;
  c2->Friends().AcceptRequest(id1, [&](bool ok, std::string st, OnlineNotice) {
    accepted = ok && st == "accepted";
  });
  Check(waitUntil([&] { return accepted; }), "Bob accepted Alice");

  FriendsSnapshot snap1;
  bool listed1 = false;
  c1->Friends().ListFriends([&](bool ok, FriendsSnapshot s, OnlineNotice) {
    listed1 = ok;
    snap1 = std::move(s);
  });
  Check(waitUntil([&] { return listed1; }), "Alice listed friends");
  Check(snap1.friends.size() == 1 && snap1.friends[0].userId == id2,
        "Friend list contains Bob");

  bool removed = false;
  c1->Friends().RemoveFriend(id2, [&](bool ok, std::string, OnlineNotice) { removed = ok; });
  Check(waitUntil([&] { return removed; }), "Alice removed Bob");

  bool d1 = false, d2 = false;
  c1->Auth().DeleteAccount([&](bool ok, OnlineNotice) { d1 = ok; });
  c2->Auth().DeleteAccount([&](bool ok, OnlineNotice) { d2 = ok; });
  Check(waitUntil([&] { return d1 && d2; }), "Cleaned up social test guests");
  std::cout << "LIVE_SOCIAL_E2E_OK\n";
}

} // namespace

int main() {
  try {
    TestOfflineValidation();
    if (const char *live = std::getenv("TETRIS_LIVE_SOCIAL_URL"); live && live[0] != '\0') {
      TestLiveSocialRoundTrip(live);
    }
    std::cout << "online_social_tests passed\n";
    return 0;
  } catch (const std::exception &ex) {
    std::cerr << "online_social_tests FAILED: " << ex.what() << "\n";
    return 1;
  }
}
