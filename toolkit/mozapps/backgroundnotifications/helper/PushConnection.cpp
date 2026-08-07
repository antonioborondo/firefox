/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "PushConnection.h"

#include <vector>

namespace mozilla::backgroundnotifications {

namespace {

struct ParsedUrl {
  std::wstring host;
  INTERNET_PORT port{INTERNET_DEFAULT_HTTPS_PORT};
  std::wstring path{L"/"};
  bool secure{true};
};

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

bool ParseUrl(const std::string& aUrl, ParsedUrl& aOut) {
  std::string rest{aUrl};
  if (rest.rfind("wss://", 0) == 0) {
    rest = rest.substr(6);
  } else if (rest.rfind("ws://", 0) == 0) {
    rest = rest.substr(5);
    aOut.secure = false;
    aOut.port = INTERNET_DEFAULT_HTTP_PORT;
  } else {
    return false;
  }

  size_t slash{rest.find('/')};
  std::string authority{slash == std::string::npos ? rest
                                                   : rest.substr(0, slash)};
  if (slash != std::string::npos) {
    aOut.path = Widen(rest.substr(slash));
  }

  size_t colon{authority.find(':')};
  if (colon != std::string::npos) {
    aOut.port = (INTERNET_PORT)atoi(authority.c_str() + colon + 1);
    authority = authority.substr(0, colon);
  }

  aOut.host = Widen(authority);
  return !aOut.host.empty();
}

}  // namespace

PushConnection::~PushConnection() { Close(); }

bool PushConnection::Connect(const std::string& aServerUrl) {
  ParsedUrl url{};
  if (!ParseUrl(aServerUrl, url)) {
    return false;
  }

  mSession = ::WinHttpOpen(L"" MOZ_APP_NAME L" background notifications",
                           WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                           WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!mSession) {
    return false;
  }

  mConnection = ::WinHttpConnect(mSession, url.host.c_str(), url.port, 0);
  if (!mConnection) {
    return false;
  }

  HINTERNET request{::WinHttpOpenRequest(
      mConnection, L"GET", url.path.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, url.secure ? WINHTTP_FLAG_SECURE : 0)};
  if (!request) {
    return false;
  }

  bool upgraded{false};
  if (::WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr,
                         0) &&
      ::WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      ::WinHttpReceiveResponse(request, nullptr)) {
    mWebSocket = ::WinHttpWebSocketCompleteUpgrade(request, 0);
    upgraded = mWebSocket != nullptr;
  }

  ::WinHttpCloseHandle(request);
  return upgraded;
}

bool PushConnection::Send(const std::string& aMessage) {
  if (!mWebSocket) {
    return false;
  }
  return ::WinHttpWebSocketSend(
             mWebSocket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
             (PVOID)aMessage.data(), (DWORD)aMessage.size()) == NO_ERROR;
}

bool PushConnection::SendHello(const std::string& aUaid) {
  // Matches the handshake in PushServiceWebSocket.sys.mjs
  std::string hello{
      "{\"messageType\":\"hello\",\"broadcasts\":{},\"use_webpush\":true,"
      "\"uaid\":\""};
  hello += aUaid;
  hello += "\"}";
  return Send(hello);
}

bool PushConnection::SendKeepAlive() { return Send("{}"); }

PushConnection::Event PushConnection::WaitForMessage(std::string& aMessage) {
  aMessage.clear();
  if (!mWebSocket) {
    return Event::Error;
  }

  std::vector<char> buffer(8192);
  for (;;) {
    DWORD read{0};
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
    if (::WinHttpWebSocketReceive(mWebSocket, buffer.data(),
                                  (DWORD)buffer.size(), &read,
                                  &type) != NO_ERROR) {
      return Event::Error;
    }

    if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
      return Event::Closed;
    }

    aMessage.append(buffer.data(), read);

    // Keep reading while the server is still sending fragments
    if (type != WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE &&
        type != WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
      continue;
    }

    return aMessage.find("\"messageType\":\"notification\"") !=
                   std::string::npos
               ? Event::Notification
               : Event::Other;
  }
}

void PushConnection::Close() {
  if (mWebSocket) {
    ::WinHttpWebSocketClose(mWebSocket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS,
                            nullptr, 0);
    ::WinHttpCloseHandle(mWebSocket);
    mWebSocket = nullptr;
  }
  if (mConnection) {
    ::WinHttpCloseHandle(mConnection);
    mConnection = nullptr;
  }
  if (mSession) {
    ::WinHttpCloseHandle(mSession);
    mSession = nullptr;
  }
}

}  // namespace mozilla::backgroundnotifications
