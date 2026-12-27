#include "CredentialStore.h"
#include "PlatformCrypto.h"

#include <array>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

  bool VerifyStoreContract(Platform::ICredentialStore &store,
                           const std::string &prefix,
                           const char *label) {
    if (store.SaveSecret("", "val") || store.LoadSecret("").has_value() ||
        store.DeleteSecret("")) {
      std::cerr << label << ": empty key should be rejected\n";
      return false;
    }

    const std::string k1 = prefix + "session";
    const std::string k2 = prefix + "refresh";
    const std::string other = prefix + "other_keep";

    if (!store.SaveSecret(k1, R"({"access":"tok1","refresh":"ref1"})")) {
      std::cerr << label << ": SaveSecret k1 failed\n";
      return false;
    }
    const auto loaded1 = store.LoadSecret(k1);
    if (!loaded1 || *loaded1 != R"({"access":"tok1","refresh":"ref1"})") {
      std::cerr << label << ": LoadSecret k1 mismatch\n";
      return false;
    }

    // Overwrite existing key.
    if (!store.SaveSecret(k1, R"({"access":"tok2","refresh":"ref2"})")) {
      std::cerr << label << ": SaveSecret overwrite failed\n";
      return false;
    }
    const auto loaded2 = store.LoadSecret(k1);
    if (!loaded2 || *loaded2 != R"({"access":"tok2","refresh":"ref2"})") {
      std::cerr << label << ": overwritten LoadSecret mismatch\n";
      return false;
    }

    if (!store.SaveSecret(k2, "secret-two") ||
        !store.SaveSecret(other, "keep-me")) {
      std::cerr << label << ": SaveSecret k2/other failed\n";
      return false;
    }

    if (!store.DeleteSecret(k1)) {
      std::cerr << label << ": DeleteSecret k1 failed\n";
      return false;
    }
    if (store.LoadSecret(k1).has_value()) {
      std::cerr << label << ": deleted key still present\n";
      return false;
    }

    const std::string subPrefix = prefix + "re";
    if (!store.ClearPrefix(subPrefix)) {
      std::cerr << label << ": ClearPrefix failed\n";
      return false;
    }
    if (store.LoadSecret(k2).has_value()) {
      std::cerr << label << ": ClearPrefix did not remove matching key\n";
      return false;
    }
    const auto kept = store.LoadSecret(other);
    if (!kept || *kept != "keep-me") {
      std::cerr << label << ": ClearPrefix removed non-matching key\n";
      return false;
    }

    if (!store.ClearPrefix(prefix)) {
      std::cerr << label << ": final ClearPrefix cleanup failed\n";
      return false;
    }
    if (store.LoadSecret(other).has_value()) {
      std::cerr << label << ": final ClearPrefix left key behind\n";
      return false;
    }

    return true;
  }

} // namespace

int main() {
  {
    Platform::MemoryCredentialStore mem;
    if (mem.IsReducedSecurityFallback()) {
      std::cerr << "MemoryCredentialStore reported reduced security fallback\n";
      return 1;
    }
    if (!VerifyStoreContract(mem, "mem/", "MemoryCredentialStore")) {
      return 1;
    }
  }

  std::array<uint8_t, 8> rnd{};
  if (!Platform::RandomBytes(rnd)) {
    std::cerr << "RandomBytes failed for test prefix\n";
    return 1;
  }
  const std::string runId = Platform::Base64UrlEncode(rnd);
  const std::filesystem::path fallbackDir =
    std::filesystem::temp_directory_path() / ("tetris_cred_test_" + runId);

  std::error_code ec;
  std::filesystem::remove_all(fallbackDir, ec);

  {
    auto platformStore = Platform::CreatePlatformCredentialStore(fallbackDir);
    if (!platformStore) {
      std::cerr << "CreatePlatformCredentialStore returned null\n";
      return 1;
    }
    const std::string testPrefix = "ctest_" + runId + "/";
    if (!VerifyStoreContract(*platformStore, testPrefix,
                             "PlatformCredentialStore")) {
      (void)platformStore->ClearPrefix(testPrefix);
      std::filesystem::remove_all(fallbackDir, ec);
      return 1;
    }
    // Simulate restarting after an update without touching the player's key.
    const auto session = testPrefix + "session.v1";
    if (!platformStore->SaveSecret(session, "test-session")) {
      std::cerr << "Failed to store temporary session\n";
      return 1;
    }
    platformStore.reset();
    platformStore = Platform::CreatePlatformCredentialStore(fallbackDir);
    const auto restored = platformStore->LoadSecret(session);
    if (!platformStore->DeleteSecret(session) || restored != "test-session") {
      std::cerr << "Could not recover the session across store instances\n";
      return 1;
    }
    std::cout << "PlatformCredentialStore passed (reducedSecurityFallback="
              << (platformStore->IsReducedSecurityFallback() ? "true" : "false")
              << ")\n";
  }

  std::filesystem::remove_all(fallbackDir, ec);
  return 0;
}
