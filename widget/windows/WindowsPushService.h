/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_windows_WindowsPushService_h
#define widget_windows_WindowsPushService_h

#include "nsIWindowsPushService.h"

namespace mozilla::widget {

// Bridges dom/push to the Windows App SDK's PushNotificationManager. At this
// point it only answers the capability question; registration and channel
// creation follow
class WindowsPushService final : public nsIWindowsPushService {
 public:
  NS_DECL_ISUPPORTS
  NS_DECL_NSIWINDOWSPUSHSERVICE

  WindowsPushService() = default;

 private:
  ~WindowsPushService() = default;
};

}  // namespace mozilla::widget

#endif  // widget_windows_WindowsPushService_h
