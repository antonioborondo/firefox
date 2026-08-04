/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_windows_WindowsPushNotificationsAbi_h
#define widget_windows_WindowsPushNotificationsAbi_h

// clang-format off
#include <windows.h>
#include <inspectable.h>
#include <winstring.h>
// clang-format on

#include <stdint.h>

// Hand-declared ABI for Microsoft.Windows.PushNotifications.
//
// The Windows App SDK ships only .winmd metadata; the C++/WinRT projection it
// is normally consumed through is generated at build time and requires C++
// exceptions, which Firefox does not build with. Declaring the vtables here
// mirrors what widget/windows/WindowsUIUtils.cpp already does for
// Microsoft.UI.Windowing.
//
// Method order is the vtable order and must match the metadata exactly. If the
// App SDK redist pin in taskcluster/kinds/fetch/toolchains.yml is bumped, these
// need re-checking against the new Microsoft.Windows.PushNotifications.winmd.

namespace mozilla::widget {

inline constexpr const wchar_t* kPushNotificationManagerClass{
    L"Microsoft.Windows.PushNotifications.PushNotificationManager"};

MIDL_INTERFACE("71329470-1b55-58dc-a00c-68c26f2d8bd9")
IPushNotificationManagerStatics : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE IsSupported(boolean * aResult) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Default(IInspectable * *aValue) = 0;
};

MIDL_INTERFACE("902f4aba-ff63-5dfe-a88f-15cc6bed55ff")
IPushNotificationManager : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE Register() = 0;
  virtual HRESULT STDMETHODCALLTYPE Unregister() = 0;
  virtual HRESULT STDMETHODCALLTYPE UnregisterAll() = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateChannelAsync(
      GUID aRemoteId, IInspectable * *aOperation) = 0;
};

enum class AsyncStatus : int32_t {
  Started = 0,
  Completed = 1,
  Canceled = 2,
  Error = 3,
};

// Windows.Foundation.IAsyncInfo. Declared here rather than pulled from
// windows.foundation.h so that everything this file needs stays in one place
MIDL_INTERFACE("00000036-0000-0000-C000-000000000046")
IAsyncInfo : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE get_Id(uint32_t* aId) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Status(AsyncStatus * aStatus) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT * aError) = 0;
  virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};

// IAsyncOperationWithProgress<PushNotificationCreateChannelResult,
//                             PushNotificationCreateChannelStatus>
//
// The IID of a parameterised interface is derived from a hash of its type
// arguments, so it cannot be read off the metadata the way the others can. This
// value was observed at runtime via IInspectable::GetIids on the object
// CreateChannelAsync actually returns. That makes it the most fragile constant
// in this file: if the App SDK ever changes either type argument it will
// change, and QueryInterface will simply start failing. GetChannelUri guards
// against a subtler failure by checking the result's runtime class name before
// trusting the vtable.
MIDL_INTERFACE("F9B84A9D-7D59-5445-9CF1-33A6C4518241")
IChannelOperation : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE put_Progress(void* aHandler) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Progress(void** aHandler) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_Completed(void* aHandler) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Completed(void** aHandler) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetResults(IInspectable * *aResult) = 0;
};

inline constexpr const wchar_t* kPushCreateChannelResultClass{
    L"Microsoft.Windows.PushNotifications.PushNotificationCreateChannelResult"};

// PushNotificationChannelStatus
enum class ChannelStatus : int32_t {
  InProgress = 0,
  InProgressRetry = 1,
  CompletedSuccess = 2,
  CompletedFailure = 3,
};

MIDL_INTERFACE("4DF3717F-5D33-56E9-B381-1B350C95722E")
IPushNotificationCreateChannelResult : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE get_Channel(IInspectable * *aChannel) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ExtendedError(HRESULT * aError) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Status(ChannelStatus * aStatus) = 0;
};

MIDL_INTERFACE("DA28BBCB-7695-5D38-AF82-F30B72FEF1F6")
IPushNotificationChannel : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE get_Uri(IInspectable * *aUri) = 0;
};

// Windows.Foundation.IUriRuntimeClass
MIDL_INTERFACE("9E365E57-48B2-4160-956F-C7385120BBFC")
IUriRuntimeClass : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE get_AbsoluteUri(HSTRING * aValue) = 0;
};

}  // namespace mozilla::widget

#endif  // widget_windows_WindowsPushNotificationsAbi_h
