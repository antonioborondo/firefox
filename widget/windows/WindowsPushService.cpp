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
#include "mozilla/TimeStamp.h"
#include "mozilla/UniquePtr.h"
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

// A channel request usually completes in about a second, but the App SDK will
// retry internally on transient WNS failures
constexpr double kChannelRequestTimeoutSeconds{60.0};
constexpr uint32_t kChannelPollIntervalMs{100};

// True when aObject reports the runtime class name we expect. The async
// operation's IID is a parameterised generic taken from a runtime observation
// rather than from metadata, so before trusting the vtable it returned we check
// that the object on the other side really is what we think it is. A silent
// mismatch would otherwise mean calling through a wrong vtable
bool HasRuntimeClassName(IInspectable* aObject, const wchar_t* aExpected) {
  HSTRING name{nullptr};
  if (FAILED(aObject->GetRuntimeClassName(&name)) || !name) {
    return false;
  }
  UINT32 length{0};
  const wchar_t* raw{::WindowsGetStringRawBuffer(name, &length)};
  const bool matches{raw && ::wcscmp(raw, aExpected) == 0};
  if (!matches) {
    MOZ_LOG(gWindowsLog, LogLevel::Error,
            ("WindowsPushService: expected %S but got %S -- the hand-declared "
             "push ABI is out of date",
             aExpected, raw ? raw : L"<null>"));
  }
  ::WindowsDeleteString(name);
  return matches;
}

// Walks a completed operation to the channel URI. Must be called on the MTA
HRESULT GetChannelUri(IChannelOperation* aOperation, nsAString& aUri) {
  RefPtr<IInspectable> resultInspectable;
  HRESULT hr{aOperation->GetResults(getter_AddRefs(resultInspectable))};
  if (FAILED(hr) || !resultInspectable) {
    return FAILED(hr) ? hr : E_FAIL;
  }
  if (!HasRuntimeClassName(resultInspectable, kPushCreateChannelResultClass)) {
    return E_NOINTERFACE;
  }

  RefPtr<IPushNotificationCreateChannelResult> result;
  hr = resultInspectable->QueryInterface(
      __uuidof(IPushNotificationCreateChannelResult), getter_AddRefs(result));
  if (FAILED(hr)) {
    return hr;
  }

  ChannelStatus status{ChannelStatus::InProgress};
  hr = result->get_Status(&status);
  if (FAILED(hr)) {
    return hr;
  }
  if (status != ChannelStatus::CompletedSuccess) {
    HRESULT extended{S_OK};
    result->get_ExtendedError(&extended);
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsPushService: channel status=%d extendedError=0x%08lX",
             int(status), extended));
    return FAILED(extended) ? extended : E_FAIL;
  }

  RefPtr<IInspectable> channelInspectable;
  hr = result->get_Channel(getter_AddRefs(channelInspectable));
  if (FAILED(hr) || !channelInspectable) {
    return FAILED(hr) ? hr : E_FAIL;
  }

  RefPtr<IPushNotificationChannel> channel;
  hr = channelInspectable->QueryInterface(__uuidof(IPushNotificationChannel),
                                          getter_AddRefs(channel));
  if (FAILED(hr)) {
    return hr;
  }

  RefPtr<IInspectable> uriInspectable;
  hr = channel->get_Uri(getter_AddRefs(uriInspectable));
  if (FAILED(hr) || !uriInspectable) {
    return FAILED(hr) ? hr : E_FAIL;
  }

  RefPtr<IUriRuntimeClass> uri;
  hr = uriInspectable->QueryInterface(__uuidof(IUriRuntimeClass),
                                      getter_AddRefs(uri));
  if (FAILED(hr)) {
    return hr;
  }

  HSTRING absolute{nullptr};
  hr = uri->get_AbsoluteUri(&absolute);
  if (FAILED(hr) || !absolute) {
    return FAILED(hr) ? hr : E_FAIL;
  }
  UINT32 length{0};
  const wchar_t* raw{::WindowsGetStringRawBuffer(absolute, &length)};
  aUri.Assign(raw, length);
  ::WindowsDeleteString(absolute);
  return S_OK;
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

/* static */
HRESULT WindowsPushService::RequestChannel(const GUID& aRemoteId,
                                           nsAString& aUri) {
  MOZ_ASSERT(!NS_IsMainThread());

  // Held only while inside EnsureMTA. Everything COM-related is created,
  // used and released on the persistent MTA thread; this struct exists so the
  // pointers survive between hops without being touched off that thread
  struct Request {
    RefPtr<IChannelOperation> mOperation;
    RefPtr<IAsyncInfo> mInfo;
  };
  auto request = MakeUnique<Request>();

  HRESULT hr{E_UNEXPECTED};
  mscom::EnsureMTA([&]() {
    RefPtr<IPushNotificationManager> manager;
    hr = GetPushManager(manager);
    if (FAILED(hr) || !manager) {
      return;
    }

    RefPtr<IInspectable> operation;
    hr = manager->CreateChannelAsync(aRemoteId, getter_AddRefs(operation));
    if (FAILED(hr) || !operation) {
      hr = FAILED(hr) ? hr : E_FAIL;
      return;
    }

    hr = operation->QueryInterface(__uuidof(IChannelOperation),
                                   getter_AddRefs(request->mOperation));
    if (FAILED(hr)) {
      return;
    }
    hr = operation->QueryInterface(__uuidof(IAsyncInfo),
                                   getter_AddRefs(request->mInfo));
  });
  if (FAILED(hr)) {
    return hr;
  }

  // Poll rather than using put_Completed. The completion handler for this
  // operation is IAsyncOperationWithProgressCompletedHandler<T, P>, a
  // parameterised generic whose IID is a hash of its type arguments; with no
  // generated projection for the App SDK types there is nothing to pass to
  // __uuidof. The in-tree WRL Callback pattern (see Windows11TaskbarPinning)
  // only works because its type argument is a plain bool declared in the
  // Windows SDK.
  //
  // The wait happens on this thread, not on the shared persistent MTA thread:
  // each status check is a short EnsureMTA hop.
  AsyncStatus status{AsyncStatus::Started};
  const TimeStamp start{TimeStamp::Now()};
  while (true) {
    mscom::EnsureMTA([&]() { hr = request->mInfo->get_Status(&status); });
    if (FAILED(hr)) {
      break;
    }
    if (status != AsyncStatus::Started) {
      break;
    }
    if ((TimeStamp::Now() - start).ToSeconds() >
        kChannelRequestTimeoutSeconds) {
      MOZ_LOG(gWindowsLog, LogLevel::Warning,
              ("WindowsPushService: channel request timed out"));
      mscom::EnsureMTA([&]() {
        request->mInfo->Cancel();
        request->mInfo = nullptr;
        request->mOperation = nullptr;
      });
      return E_ABORT;
    }
    ::Sleep(kChannelPollIntervalMs);
  }

  if (SUCCEEDED(hr) && status != AsyncStatus::Completed) {
    HRESULT errorCode{S_OK};
    mscom::EnsureMTA([&]() { request->mInfo->get_ErrorCode(&errorCode); });
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsPushService: channel request ended with status=%d "
             "errorCode=0x%08lX",
             int(status), errorCode));
    hr = FAILED(errorCode) ? errorCode : E_FAIL;
  }

  if (SUCCEEDED(hr)) {
    mscom::EnsureMTA([&]() { hr = GetChannelUri(request->mOperation, aUri); });
  }

  // Release the COM pointers on the apartment that created them
  mscom::EnsureMTA([&]() {
    request->mInfo = nullptr;
    request->mOperation = nullptr;
  });
  return hr;
}

NS_IMETHODIMP
WindowsPushService::CreateChannel(const nsAString& aRemoteObjectId,
                                  JSContext* aCx, Promise** aPromise) {
  MOZ_ASSERT(NS_IsMainThread());
  NS_ENSURE_ARG_POINTER(aPromise);

  ErrorResult result;
  RefPtr<Promise> promise{
      Promise::Create(xpc::CurrentNativeGlobal(aCx), result)};
  if (MOZ_UNLIKELY(result.Failed())) {
    return result.StealNSResult();
  }

  GUID remoteId{};
  if (!StaticPrefs::dom_push_windows_wns_enabled()) {
    promise->MaybeReject(NS_ERROR_NOT_AVAILABLE);
    promise.forget(aPromise);
    return NS_OK;
  }
  if (FAILED(::IIDFromString(PromiseFlatString(aRemoteObjectId).get(),
                             &remoteId))) {
    promise->MaybeReject(NS_ERROR_ILLEGAL_VALUE);
    promise.forget(aPromise);
    return NS_OK;
  }

  nsMainThreadPtrHandle<Promise> promiseHolder{
      new nsMainThreadPtrHolder<Promise>("WindowsPushService", promise)};

  nsresult rv = mIOThread->Dispatch(
      NS_NewRunnableFunction(
          "WindowsPushService::CreateChannel",
          [promiseHolder, remoteId]() {
            nsAutoString uri;
            const TimeStamp start{TimeStamp::Now()};
            HRESULT hr{RequestChannel(remoteId, uri)};
            const TimeDuration elapsed{TimeStamp::Now() - start};

            glean::web_push::windows_channel_result
                .Get(SUCCEEDED(hr) ? "ok"_ns : "failed"_ns)
                .Add(1);
            if (SUCCEEDED(hr)) {
              glean::web_push::windows_channel_latency.AccumulateRawDuration(
                  elapsed);
            }
            MOZ_LOG(gWindowsLog,
                    SUCCEEDED(hr) ? LogLevel::Info : LogLevel::Warning,
                    ("WindowsPushService: CreateChannel hr=0x%08lX in %.0fms",
                     hr, elapsed.ToMilliseconds()));

            NS_DispatchToMainThread(NS_NewRunnableFunction(
                "WindowsPushService::CreateChannel resolve",
                [promiseHolder, hr, uri]() {
                  if (SUCCEEDED(hr)) {
                    promiseHolder->MaybeResolve(uri);
                  } else {
                    promiseHolder->MaybeReject(NS_ERROR_FAILURE);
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

}  // namespace mozilla::widget
