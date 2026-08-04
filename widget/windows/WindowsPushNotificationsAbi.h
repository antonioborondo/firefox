/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_windows_WindowsPushNotificationsAbi_h
#define widget_windows_WindowsPushNotificationsAbi_h

// clang-format off
#include <windows.h>
#include <inspectable.h>
// clang-format on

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

}  // namespace mozilla::widget

#endif  // widget_windows_WindowsPushNotificationsAbi_h
