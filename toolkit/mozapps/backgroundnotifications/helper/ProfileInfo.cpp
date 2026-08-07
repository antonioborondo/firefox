/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "ProfileInfo.h"

#include <windows.h>

#include <cstring>

namespace mozilla::backgroundnotifications {

namespace {

// nsProfileLock.cpp names this file on Windows
constexpr const wchar_t* kLockFileName{L"parent.lock"};

std::string ReadWholeFile(const std::wstring& aPath) {
  HANDLE file{::CreateFileW(aPath.c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_EXISTING, 0, nullptr)};
  if (file == INVALID_HANDLE_VALUE) {
    return {};
  }

  std::string contents;
  char buffer[8192];
  DWORD read{0};
  while (::ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
    contents.append(buffer, read);
  }

  ::CloseHandle(file);
  return contents;
}

std::wstring Widen(const std::string& aStr) {
  if (aStr.empty()) {
    return {};
  }
  int length{::MultiByteToWideChar(CP_UTF8, 0, aStr.data(), (int)aStr.size(),
                                   nullptr, 0)};
  std::wstring out(length, L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, aStr.data(), (int)aStr.size(), out.data(),
                        length);
  return out;
}

}  // namespace

ProfileLockState GetProfileLockState(const std::wstring& aProfileDir) {
  std::wstring lockPath{aProfileDir + L"\\" + kLockFileName};

  // Every sharing mode is requested, and the handle closed at once, so that
  // this check cannot itself block a Firefox that is starting
  HANDLE lock{
      ::CreateFileW(lockPath.c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, 0, nullptr)};
  if (lock != INVALID_HANDLE_VALUE) {
    ::CloseHandle(lock);
    return ProfileLockState::Free;
  }

  return (::GetLastError() == ERROR_FILE_NOT_FOUND)
             ? ProfileLockState::NeverStarted
             : ProfileLockState::HeldByFirefox;
}

std::string ReadStringPref(const std::wstring& aProfileDir,
                           const char* aPrefName) {
  std::string prefs{ReadWholeFile(aProfileDir + L"\\prefs.js")};
  if (prefs.empty()) {
    return {};
  }

  // Each line looks like:
  //   user_pref("dom.push.userAgentID", "3f2a...");
  std::string needle{"user_pref(\""};
  needle += aPrefName;
  needle += "\", \"";

  size_t at{prefs.find(needle)};
  if (at == std::string::npos) {
    return {};
  }

  size_t start{at + needle.size()};
  size_t end{prefs.find('"', start)};
  if (end == std::string::npos) {
    return {};
  }

  return prefs.substr(start, end - start);
}

std::wstring FindFirefoxBinary(const std::wstring& aProfileDir) {
  std::string ini{ReadWholeFile(aProfileDir + L"\\compatibility.ini")};
  if (ini.empty()) {
    return {};
  }

  constexpr const char* kKey{"LastPlatformDir="};
  size_t at{ini.find(kKey)};
  if (at == std::string::npos) {
    return {};
  }

  size_t start{at + strlen(kKey)};
  size_t end{ini.find_first_of("\r\n", start)};
  std::string dir{ini.substr(start, end - start)};
  while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L' ')) {
    dir.pop_back();
  }
  if (dir.empty()) {
    return {};
  }

  std::wstring binary{Widen(dir) + L"\\" MOZ_APP_NAME L".exe"};
  if (::GetFileAttributesW(binary.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return {};
  }
  return binary;
}

}  // namespace mozilla::backgroundnotifications
