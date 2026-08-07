/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_backgroundnotifications_PushConnection_h
#define mozilla_backgroundnotifications_PushConnection_h

#include <windows.h>
#include <winhttp.h>

#include <string>

namespace mozilla::backgroundnotifications {

// A WebSocket to the push server, spoken well enough to learn that a message
// is waiting and nothing more.
//
// WinHTTP is used rather than a bundled client so that this process needs no
// TLS stack of its own, and so that it inherits the system proxy configuration
// and the Windows certificate store.
//
// This class deliberately cannot acknowledge a message. Acknowledging would
// consume it, and the whole design depends on the message staying in the push
// server's storage until Firefox itself collects it
class PushConnection final {
 public:
  PushConnection() = default;
  ~PushConnection();

  PushConnection(const PushConnection&) = delete;
  PushConnection& operator=(const PushConnection&) = delete;

  // Accepts ws:// and wss:// URLs. WinHttpCrackUrl does not know those
  // schemes, so they are parsed here
  bool Connect(const std::string& aServerUrl);

  // Identifies this connection as the profile named by aUaid. The push server
  // hands the connection to whoever says hello last, so the caller must be
  // sure Firefox is not running first
  bool SendHello(const std::string& aUaid);

  enum class Event {
    // A push message is waiting for Firefox
    Notification,
    // Anything else the server said, including the hello reply
    Other,
    // The server closed the connection, which is what happens when Firefox
    // takes the profile over
    Closed,
    Error,
  };

  // Blocks until the server says something. aMessage receives the raw JSON
  Event WaitForMessage(std::string& aMessage);

  // The keepalive Firefox sends, an empty JSON object
  bool SendKeepAlive();

  void Close();

 private:
  bool Send(const std::string& aMessage);

  HINTERNET mSession{nullptr};
  HINTERNET mConnection{nullptr};
  HINTERNET mWebSocket{nullptr};
};

}  // namespace mozilla::backgroundnotifications

#endif  // mozilla_backgroundnotifications_PushConnection_h
