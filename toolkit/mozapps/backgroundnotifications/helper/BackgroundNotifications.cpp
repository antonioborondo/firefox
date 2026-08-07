/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// Keeps a profile's push connection open while Firefox is closed, and starts
// Firefox when a message arrives.
//
// This process never sees a notification's contents. A push payload is not a
// notification: its title and body are produced by the website's own service
// worker, so only Firefox can turn one into something to show. All this
// process learns is that a message is waiting.
//
// It also never acknowledges a message. The push server keeps unacknowledged
// messages in storage and redelivers them, so Firefox still receives
// everything when it starts. Acknowledging here would lose the message.
//
// Firefox starts this process, so it usually begins while the profile is still
// in use. That is expected: it waits for the profile to be released before it
// connects, which also means it survives a Firefox crash.
//
// Usage:
//   background_notifications --profile <path>

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <string>

#include "ProfileInfo.h"
#include "PushConnection.h"

using namespace mozilla::backgroundnotifications;

namespace {

// Firefox's default when dom.push.serverURL is not set in the profile
constexpr const char* kDefaultServerUrl{"wss://push.services.mozilla.com/"};

// Matches dom.push.pingInterval, which Firefox defaults to 30 minutes
constexpr DWORD kDefaultKeepAliveMs{1800000};

// How often to look at the profile lock while Firefox has the profile
constexpr DWORD kProfilePollMs{5000};

// How long to wait before reconnecting, doubling up to the maximum
constexpr DWORD kInitialRetryMs{5000};
constexpr DWORD kMaxRetryMs{600000};

void Log(const char* aFormat, ...) {
  char message[1024];
  va_list args;
  va_start(args, aFormat);
  vsnprintf(message, sizeof(message), aFormat, args);
  va_end(args);

  printf("%s\n", message);
  fflush(stdout);
  ::OutputDebugStringA(message);
  ::OutputDebugStringA("\n");
}

// One helper per profile. Firefox starts one on every launch, so all but the
// first must stand down. The name must match the one the launcher in libxul
// looks for
HANDLE ClaimSingleInstance(const std::wstring& aProfileDir) {
  std::wstring name{L"Local\\BackgroundNotifications-"};
  for (wchar_t c : aProfileDir) {
    // Backslashes are not allowed past the namespace prefix
    name.push_back(c == L'\\' ? L'_' : c);
  }

  HANDLE mutex{::CreateMutexW(nullptr, FALSE, name.c_str())};
  if (mutex && ::GetLastError() == ERROR_ALREADY_EXISTS) {
    ::CloseHandle(mutex);
    return nullptr;
  }
  return mutex;
}

struct KeepAliveArgs {
  PushConnection* connection;
  DWORD intervalMs;
  HANDLE stopEvent;
};

DWORD WINAPI KeepAliveThread(LPVOID aParam) {
  auto* args{static_cast<KeepAliveArgs*>(aParam)};
  while (::WaitForSingleObject(args->stopEvent, args->intervalMs) ==
         WAIT_TIMEOUT) {
    if (!args->connection->SendKeepAlive()) {
      break;
    }
  }
  return 0;
}

// Blocks until no Firefox holds the profile. Connecting while one does would
// silently take the push connection away from it, because the server hands a
// profile to whichever connection said hello last
void WaitForProfileRelease(const std::wstring& aProfileDir) {
  if (GetProfileLockState(aProfileDir) != ProfileLockState::HeldByFirefox) {
    return;
  }

  Log("Firefox has the profile, waiting for it to close");
  while (GetProfileLockState(aProfileDir) == ProfileLockState::HeldByFirefox) {
    ::Sleep(kProfilePollMs);
  }
}

// Starts Firefox without a browser window. -silentmode is a supported flag
// that sets MOZ_APP_SILENT_START and MOZ_APP_ALLOW_WINDOWLESS, and it has to
// come first because nsBrowserApp only looks at argv[1].
//
// Deliberately not headless: MOZ_HEADLESS disables the remote client, so a
// second instance would miss the WM_COPYDATA handoff and put up the modal
// "Firefox is already running" dialog instead
bool StartFirefox(const std::wstring& aBinary,
                  const std::wstring& aProfileDir) {
  std::wstring commandLine{L"\"" + aBinary + L"\" -silentmode --profile \"" +
                           aProfileDir + L"\""};

  STARTUPINFOW startupInfo{};
  startupInfo.cb = sizeof(startupInfo);
  PROCESS_INFORMATION processInfo{};

  if (!::CreateProcessW(aBinary.c_str(), commandLine.data(), nullptr, nullptr,
                        FALSE, DETACHED_PROCESS | NORMAL_PRIORITY_CLASS,
                        nullptr, nullptr, &startupInfo, &processInfo)) {
    Log("Could not start Firefox, error %lu", ::GetLastError());
    return false;
  }

  ::CloseHandle(processInfo.hThread);
  ::CloseHandle(processInfo.hProcess);
  return true;
}

enum class SessionResult {
  // Either a message arrived and Firefox was started, or Firefox took the
  // profile over. Either way it owns the connection now, so go back to waiting
  FirefoxHasIt,
  // Worth trying again after a wait
  Retry,
};

SessionResult RunSession(const std::wstring& aProfileDir,
                         const std::wstring& aFirefoxBinary,
                         const std::string& aUaid,
                         const std::string& aServerUrl, DWORD aKeepAliveMs) {
  PushConnection connection;
  if (!connection.Connect(aServerUrl)) {
    Log("Could not connect to the push server");
    return SessionResult::Retry;
  }
  if (!connection.SendHello(aUaid)) {
    Log("Could not send the handshake");
    return SessionResult::Retry;
  }
  Log("Connected, waiting for messages");

  HANDLE stopEvent{::CreateEventW(nullptr, TRUE, FALSE, nullptr)};
  KeepAliveArgs keepAliveArgs{&connection, aKeepAliveMs, stopEvent};
  HANDLE keepAlive{
      ::CreateThread(nullptr, 0, KeepAliveThread, &keepAliveArgs, 0, nullptr)};

  SessionResult result{SessionResult::Retry};
  std::string message;
  for (;;) {
    PushConnection::Event event{connection.WaitForMessage(message)};

    if (event == PushConnection::Event::Notification) {
      // Firefox may have started while this process was waiting, in which case
      // it already owns the connection and there is nothing to wake
      if (GetProfileLockState(aProfileDir) == ProfileLockState::HeldByFirefox) {
        Log("A message is waiting, and Firefox is already running");
        result = SessionResult::FirefoxHasIt;
        break;
      }

      Log("A message is waiting, starting Firefox");
      result = StartFirefox(aFirefoxBinary, aProfileDir)
                   ? SessionResult::FirefoxHasIt
                   : SessionResult::Retry;
      break;
    }

    if (event == PushConnection::Event::Closed ||
        event == PushConnection::Event::Error) {
      // A close is expected once Firefox starts, because the server drops the
      // older connection when a second one claims the same profile
      result =
          GetProfileLockState(aProfileDir) == ProfileLockState::HeldByFirefox
              ? SessionResult::FirefoxHasIt
              : SessionResult::Retry;
      break;
    }
  }

  ::SetEvent(stopEvent);
  connection.Close();
  ::WaitForSingleObject(keepAlive, 5000);
  ::CloseHandle(keepAlive);
  ::CloseHandle(stopEvent);
  return result;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::wstring profileDir;
  for (int i = 1; i < argc; i++) {
    if (wcscmp(argv[i], L"--profile") == 0 && i + 1 < argc) {
      profileDir = argv[++i];
    }
  }

  if (profileDir.empty()) {
    Log("Usage: background_notifications --profile <path>");
    return 1;
  }

  HANDLE instance{ClaimSingleInstance(profileDir)};
  if (!instance) {
    Log("Another helper is already looking after this profile");
    return 0;
  }

  std::wstring firefoxBinary{FindFirefoxBinary(profileDir)};
  if (firefoxBinary.empty()) {
    Log("Could not work out which Firefox this profile belongs to");
    return 1;
  }

  DWORD retryMs{kInitialRetryMs};
  for (;;) {
    WaitForProfileRelease(profileDir);

    // Read these after the wait rather than once at startup. Firefox may have
    // been given a new identity, or subscribed for the first time, while this
    // process was waiting
    std::string uaid{ReadStringPref(profileDir, "dom.push.userAgentID")};
    if (uaid.empty()) {
      // Without subscriptions there is no identity to listen with, so nothing
      // would ever arrive. Wait for Firefox to run again and look afresh
      Log("This profile has no push identity yet");
      ::Sleep(kProfilePollMs);
      continue;
    }

    std::string serverUrl{ReadStringPref(profileDir, "dom.push.serverURL")};
    if (serverUrl.empty()) {
      serverUrl = kDefaultServerUrl;
    }

    if (RunSession(profileDir, firefoxBinary, uaid, serverUrl,
                   kDefaultKeepAliveMs) == SessionResult::FirefoxHasIt) {
      retryMs = kInitialRetryMs;
      continue;
    }

    Log("Retrying in %lu seconds", retryMs / 1000);
    ::Sleep(retryMs);
    retryMs = retryMs * 2 > kMaxRetryMs ? kMaxRetryMs : retryMs * 2;
  }
}
