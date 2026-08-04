/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_windows_WindowsPushService_h
#define widget_windows_WindowsPushService_h

#include "WindowsPushNotificationsAbi.h"
#include "mozilla/LazyIdleThread.h"
#include "nsCOMPtr.h"
#include "nsIWindowsPushService.h"
#include "nsThreadUtils.h"

namespace mozilla::widget {

// Bridges dom/push to the Windows App SDK's PushNotificationManager.
//
// Every App SDK call runs inside mscom::EnsureMTA, because the Gecko main
// thread is a single-threaded apartment and the WinRT activation these APIs do
// requires the multithreaded one. EnsureMTA is synchronous, so callers reach it
// via mIOThread rather than blocking the main thread on a network round trip.
class WindowsPushService final : public nsIWindowsPushService {
 public:
  NS_DECL_ISUPPORTS
  NS_DECL_NSIWINDOWSPUSHSERVICE

  WindowsPushService();

 private:
  ~WindowsPushService() = default;

  // Runs aWork on the MTA and resolves aPromise with the resulting HRESULT
  // back on the main thread. Rejects with NS_ERROR_NOT_AVAILABLE when the
  // feature is off or the App Runtime is missing
  nsresult DispatchActivatorCall(JSContext* aCx, const char* aName,
                                 HRESULT (*aWork)(IPushNotificationManager*),
                                 dom::Promise** aPromise);

  // Runs on mIOThread. Enters the MTA in short hops rather than holding it for
  // the whole request, which can take seconds
  static HRESULT RequestChannel(const GUID& aRemoteId, nsAString& aUri);

  RefPtr<LazyIdleThread> mIOThread;
};

}  // namespace mozilla::widget

#endif  // widget_windows_WindowsPushService_h
