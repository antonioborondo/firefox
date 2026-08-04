/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "WindowsPushService.h"

#include "WindowsAppRuntime.h"
#include "WindowsPushNotificationsAbi.h"
#include "js/RootingAPI.h"
#include "mozilla/LazyIdleThread.h"
#include "mozilla/Logging.h"
#include "mozilla/StaticPrefs_dom.h"
#include "mozilla/dom/Promise.h"
#include "mozilla/glean/DomPushMetrics.h"
#include "mozilla/mscom/EnsureMTA.h"
#include "nsIGlobalObject.h"
#include "nsThreadUtils.h"
#include "xpcpublic.h"

extern mozilla::LazyLogModule gWindowsLog;

using mozilla::dom::Promise;

namespace mozilla::widget {

namespace {

// The App SDK calls here are quick; the thread exists to keep the synchronous
// EnsureMTA hop off the main thread, not to do long work
constexpr uint32_t kPushThreadTimeoutMs{30000};

// Obtains the process-wide PushNotificationManager. Must be called on the MTA
HRESULT GetPushManager(RefPtr<IPushNotificationManager>& aManager) {
  RefPtr<IPushNotificationManagerStatics> statics;
  HRESULT hr{GetAppRuntimeActivationFactory(
      kPushNotificationManagerClass, __uuidof(IPushNotificationManagerStatics),
      getter_AddRefs(statics))};
  if (FAILED(hr) || !statics) {
    return FAILED(hr) ? hr : E_NOINTERFACE;
  }

  boolean supported{false};
  hr = statics->IsSupported(&supported);
  if (FAILED(hr)) {
    return hr;
  }
  if (!supported) {
    return E_NOT_VALID_STATE;
  }

  RefPtr<IInspectable> inspectable;
  hr = statics->get_Default(getter_AddRefs(inspectable));
  if (FAILED(hr) || !inspectable) {
    return FAILED(hr) ? hr : E_NOINTERFACE;
  }

  return inspectable->QueryInterface(__uuidof(IPushNotificationManager),
                                     getter_AddRefs(aManager));
}

void RecordActivatorResult(const char* aName, HRESULT aHr) {
  glean::web_push::windows_activator_result
      .Get(SUCCEEDED(aHr) ? "ok"_ns : "failed"_ns)
      .Add(1);
  MOZ_LOG(gWindowsLog, SUCCEEDED(aHr) ? LogLevel::Info : LogLevel::Warning,
          ("WindowsPushService: %s hr=0x%08lX", aName, aHr));
}

}  // namespace

NS_IMPL_ISUPPORTS(WindowsPushService, nsIWindowsPushService)

WindowsPushService::WindowsPushService()
    : mIOThread{new LazyIdleThread(kPushThreadTimeoutMs, "WindowsPush")} {}

NS_IMETHODIMP
WindowsPushService::GetIsSupported(bool* aIsSupported) {
  NS_ENSURE_ARG_POINTER(aIsSupported);

  // Check the feature pref before anything else, so that with the feature off
  // we never join the package graph or touch the Windows App SDK
  if (!StaticPrefs::dom_push_windows_wns_enabled()) {
    *aIsSupported = false;
    return NS_OK;
  }

  *aIsSupported = IsWnsPushSupported();
  return NS_OK;
}

nsresult WindowsPushService::DispatchActivatorCall(
    JSContext* aCx, const char* aName,
    HRESULT (*aWork)(IPushNotificationManager*), Promise** aPromise) {
  MOZ_ASSERT(NS_IsMainThread());
  NS_ENSURE_ARG_POINTER(aPromise);

  ErrorResult result;
  RefPtr<Promise> promise{
      Promise::Create(xpc::CurrentNativeGlobal(aCx), result)};
  if (MOZ_UNLIKELY(result.Failed())) {
    return result.StealNSResult();
  }

  if (!StaticPrefs::dom_push_windows_wns_enabled()) {
    promise->MaybeReject(NS_ERROR_NOT_AVAILABLE);
    promise.forget(aPromise);
    return NS_OK;
  }

  nsMainThreadPtrHandle<Promise> promiseHolder{
      new nsMainThreadPtrHolder<Promise>("WindowsPushService", promise)};

  nsresult rv = mIOThread->Dispatch(
      NS_NewRunnableFunction(
          "WindowsPushService::DispatchActivatorCall",
          [promiseHolder, aName, aWork]() {
            HRESULT hr{E_UNEXPECTED};
            mscom::EnsureMTA([&]() {
              RefPtr<IPushNotificationManager> manager;
              hr = GetPushManager(manager);
              if (SUCCEEDED(hr) && manager) {
                hr = aWork(manager);
              }
            });
            RecordActivatorResult(aName, hr);

            NS_DispatchToMainThread(NS_NewRunnableFunction(
                "WindowsPushService::DispatchActivatorCall resolve",
                [promiseHolder, hr]() {
                  if (SUCCEEDED(hr)) {
                    promiseHolder->MaybeResolveWithUndefined();
                  } else {
                    promiseHolder->MaybeReject(NS_ERROR_NOT_AVAILABLE);
                  }
                }));
          }),
      NS_DISPATCH_NORMAL);
  if (NS_WARN_IF(NS_FAILED(rv))) {
    return rv;
  }

  promise.forget(aPromise);
  return NS_OK;
}

NS_IMETHODIMP
WindowsPushService::RegisterActivator(JSContext* aCx, Promise** aPromise) {
  return DispatchActivatorCall(
      aCx, "Register",
      [](IPushNotificationManager* aManager) { return aManager->Register(); },
      aPromise);
}

NS_IMETHODIMP
WindowsPushService::UnregisterActivator(JSContext* aCx, Promise** aPromise) {
  return DispatchActivatorCall(
      aCx, "Unregister",
      [](IPushNotificationManager* aManager) { return aManager->Unregister(); },
      aPromise);
}

}  // namespace mozilla::widget
