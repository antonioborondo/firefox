/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef widget_windows_WindowsAppRuntime_h
#define widget_windows_WindowsAppRuntime_h

#include <windows.h>

#include <cstdint>

namespace mozilla::widget {

// Outcome of joining the Windows App Runtime framework package to this
// process's package graph
enum class AppRuntimeJoin : uint8_t {
  Ok,
  Disabled,
  ApiUnavailable,
  CreateDependencyFailed,
  AddDependencyFailed,
  RuntimeLoadFailed,
};

// Joins the Windows App Runtime framework package to this process's package
// graph so that its runtime classes can be activated by name.
//
// This is not the same as the loose Windows App SDK DLLs we ship beside
// firefox.exe and load by path for the Mica titlebar (see
// InitializeWindowsAppSDKStatics in WindowsUIUtils.cpp). Loading by path makes
// the App SDK treat the process as "self contained", which some of its
// components refuse to run in. Joining the package graph makes us an ordinary
// framework-dependent consumer instead.
//
// Idempotent, thread safe, and evaluated at most once per process. The
// dependency is taken for the lifetime of the process and never removed.
AppRuntimeJoin EnsureWindowsAppRuntimePackageGraph();

// Whether the Windows App SDK reports that WNS push notifications are usable
// in this process. Implies EnsureWindowsAppRuntimePackageGraph()
bool IsWnsPushSupported();

// Activation factory for a Windows App SDK runtime class, joining the package
// graph first. Fails without touching aFactory when the App Runtime is not
// available. Must be called on a thread in the multithreaded apartment
HRESULT GetAppRuntimeActivationFactory(const wchar_t* aClassName, REFIID aIid,
                                       void** aFactory);

#ifdef ENABLE_TESTS
// Forgets the cached outcome so the next call re-evaluates. Only useful for
// exercising both the enabled and disabled paths in one process; the package
// dependency itself is never released
void ResetWindowsAppRuntimeCacheForTesting();
#endif

}  // namespace mozilla::widget

#endif  // widget_windows_WindowsAppRuntime_h
