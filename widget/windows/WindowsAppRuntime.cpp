/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "WindowsAppRuntime.h"

// clang-format off
// windows.h must come first: the headers below depend on its basic types
#include <windows.h>
#include <appmodel.h>
#include <inspectable.h>
#include <roapi.h>
#include <winstring.h>
// clang-format on

#include "mozilla/Logging.h"
#include "mozilla/Maybe.h"
#include "mozilla/RefPtr.h"
#include "mozilla/StaticMutex.h"
#include "mozilla/StaticPrefs_widget.h"
#include "mozilla/glean/WidgetWindowsMetrics.h"
#include "nsString.h"

extern mozilla::LazyLogModule gWindowsLog;

namespace mozilla::widget {

namespace {

// Package family name of the Windows App Runtime 2.x framework package. This
// is the redistributable a user has installed, not the loose DLLs we ship
constexpr const wchar_t* kAppRuntimeFamilyName{
    L"Microsoft.WindowsAppRuntime.2_8wekyb3d8bbwe"};

constexpr const wchar_t* kAppRuntimePushManagerClass{
    L"Microsoft.Windows.PushNotifications.PushNotificationManager"};

// Values from the Dynamic Dependency API. These are inbox on Windows 11 but
// absent on older builds, so we resolve the entry points at runtime rather
// than link against them
enum class AppRuntimeArch : uint32_t {
  X86 = 0x2,
  X64 = 0x4,
  Arm64 = 0x10,
};

#if defined(_M_X64) || defined(__x86_64__)
constexpr AppRuntimeArch kAppRuntimeTargetArch{AppRuntimeArch::X64};
#elif defined(_M_IX86) || defined(__i386__)
constexpr AppRuntimeArch kAppRuntimeTargetArch{AppRuntimeArch::X86};
#elif defined(_M_ARM64) || defined(__aarch64__)
constexpr AppRuntimeArch kAppRuntimeTargetArch{AppRuntimeArch::Arm64};
#else
#  error "Unsupported architecture for the Windows App Runtime"
#endif

constexpr uint32_t kAppRuntimeLifetimeProcess{0};
constexpr uint32_t kAppRuntimeNoOptions{0};

using TryCreatePackageDependencyFn = HRESULT(WINAPI*)(PSID, PCWSTR,
                                                      PACKAGE_VERSION, uint32_t,
                                                      uint32_t, PCWSTR,
                                                      uint32_t, PWSTR*);
using AddPackageDependencyFn = HRESULT(WINAPI*)(PCWSTR, int32_t, uint32_t,
                                                void**, PWSTR*);
using AppRuntimeGetActivationFactoryFn = HRESULT(WINAPI*)(HSTRING,
                                                          IActivationFactory**);

// Microsoft.Windows.PushNotifications.IPushNotificationManagerStatics.
// Hand-declared rather than generated, matching how WindowsUIUtils.cpp binds
// Microsoft.UI.Windowing: the App SDK ships only .winmd metadata, and the
// generated C++/WinRT projection requires exceptions, which we do not build
// with
MIDL_INTERFACE("71329470-1b55-58dc-a00c-68c26f2d8bd9")
IPushNotificationManagerStatics : public IInspectable {
 public:
  virtual HRESULT STDMETHODCALLTYPE IsSupported(boolean * aResult) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Default(IInspectable * *aValue) = 0;
};

StaticMutex sAppRuntimeMutex;
Maybe<AppRuntimeJoin> sAppRuntimeJoin MOZ_GUARDED_BY(sAppRuntimeMutex);

nsLiteralCString AppRuntimeJoinLabel(AppRuntimeJoin aJoin) {
  switch (aJoin) {
    case AppRuntimeJoin::Ok:
      return "ok"_ns;
    case AppRuntimeJoin::Disabled:
      return "disabled"_ns;
    case AppRuntimeJoin::ApiUnavailable:
      return "api_unavailable"_ns;
    case AppRuntimeJoin::CreateDependencyFailed:
      return "create_dependency_failed"_ns;
    case AppRuntimeJoin::AddDependencyFailed:
      return "add_dependency_failed"_ns;
    case AppRuntimeJoin::RuntimeLoadFailed:
      break;
  }
  return "runtime_load_failed"_ns;
}

AppRuntimeJoin JoinAppRuntimePackageGraph() {
  if (!StaticPrefs::widget_windows_appRuntime_packageGraph_enabled()) {
    MOZ_LOG(gWindowsLog, LogLevel::Info,
            ("WindowsAppRuntime: disabled by pref"));
    return AppRuntimeJoin::Disabled;
  }

  HMODULE kernelBase{::LoadLibraryW(L"kernelbase.dll")};
  if (!kernelBase) {
    MOZ_LOG(gWindowsLog, LogLevel::Error,
            ("WindowsAppRuntime: could not load kernelbase.dll, error=%lu",
             ::GetLastError()));
    return AppRuntimeJoin::ApiUnavailable;
  }

  auto tryCreateDependency{reinterpret_cast<TryCreatePackageDependencyFn>(
      ::GetProcAddress(kernelBase, "TryCreatePackageDependency"))};
  auto addDependency{reinterpret_cast<AddPackageDependencyFn>(
      ::GetProcAddress(kernelBase, "AddPackageDependency"))};
  if (!tryCreateDependency || !addDependency) {
    MOZ_LOG(gWindowsLog, LogLevel::Info,
            ("WindowsAppRuntime: Dynamic Dependency API not present on this "
             "version of Windows"));
    return AppRuntimeJoin::ApiUnavailable;
  }

  // An all-zero minimum accepts whichever 2.x framework package is registered
  PACKAGE_VERSION minVersion{};
  PWSTR dependencyId{nullptr};
  HRESULT hr{tryCreateDependency(nullptr, kAppRuntimeFamilyName, minVersion,
                                 static_cast<uint32_t>(kAppRuntimeTargetArch),
                                 kAppRuntimeLifetimeProcess, nullptr,
                                 kAppRuntimeNoOptions, &dependencyId)};
  if (FAILED(hr)) {
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsAppRuntime: TryCreatePackageDependency failed, "
             "hr=0x%08lX (the framework package is probably not installed)",
             hr));
    return AppRuntimeJoin::CreateDependencyFailed;
  }

  void* context{nullptr};
  PWSTR resolvedFullName{nullptr};
  hr = addDependency(dependencyId, 0, kAppRuntimeNoOptions, &context,
                     &resolvedFullName);
  if (FAILED(hr)) {
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsAppRuntime: AddPackageDependency failed, hr=0x%08lX", hr));
    ::HeapFree(::GetProcessHeap(), 0, dependencyId);
    return AppRuntimeJoin::AddDependencyFailed;
  }

  // Which framework version we bound to matters: we also ship older App SDK
  // DLLs loose beside firefox.exe for the Mica titlebar, and whichever copy
  // reaches the loader first wins for the whole process
  MOZ_LOG(gWindowsLog, LogLevel::Info,
          ("WindowsAppRuntime: joined package graph, resolved=%S",
           resolvedFullName ? resolvedFullName : L"<unknown>"));

  ::HeapFree(::GetProcessHeap(), 0, dependencyId);
  ::HeapFree(::GetProcessHeap(), 0, resolvedFullName);

  // Load by name, never by path: a path load is what makes the App SDK treat
  // this process as self contained
  if (!::LoadLibraryW(L"Microsoft.WindowsAppRuntime.dll")) {
    MOZ_LOG(gWindowsLog, LogLevel::Error,
            ("WindowsAppRuntime: joined the package graph but could not load "
             "Microsoft.WindowsAppRuntime.dll by name, error=%lu",
             ::GetLastError()));
    return AppRuntimeJoin::RuntimeLoadFailed;
  }

  return AppRuntimeJoin::Ok;
}

}  // namespace

AppRuntimeJoin EnsureWindowsAppRuntimePackageGraph() {
  StaticMutexAutoLock lock(sAppRuntimeMutex);
  if (sAppRuntimeJoin.isNothing()) {
    sAppRuntimeJoin = Some(JoinAppRuntimePackageGraph());
    glean::widget::app_runtime_package_graph
        .Get(AppRuntimeJoinLabel(*sAppRuntimeJoin))
        .Add(1);
  }
  return *sAppRuntimeJoin;
}

#ifdef ENABLE_TESTS
void ResetWindowsAppRuntimeCacheForTesting() {
  StaticMutexAutoLock lock(sAppRuntimeMutex);
  sAppRuntimeJoin = Nothing();
}
#endif

bool IsWnsPushSupported() {
  if (EnsureWindowsAppRuntimePackageGraph() != AppRuntimeJoin::Ok) {
    return false;
  }

  HMODULE runtime{::GetModuleHandleW(L"Microsoft.WindowsAppRuntime.dll")};
  if (!runtime) {
    return false;
  }

  auto getActivationFactory{reinterpret_cast<AppRuntimeGetActivationFactoryFn>(
      ::GetProcAddress(runtime, "DllGetActivationFactory"))};
  if (!getActivationFactory) {
    MOZ_LOG(gWindowsLog, LogLevel::Error,
            ("WindowsAppRuntime: no DllGetActivationFactory export"));
    return false;
  }

  HSTRING className{nullptr};
  HSTRING_HEADER classNameHeader;
  HRESULT hr{::WindowsCreateStringReference(
      kAppRuntimePushManagerClass, ::wcslen(kAppRuntimePushManagerClass),
      &classNameHeader, &className)};
  if (FAILED(hr)) {
    return false;
  }

  RefPtr<IActivationFactory> factory;
  hr = getActivationFactory(className, getter_AddRefs(factory));
  if (FAILED(hr) || !factory) {
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsAppRuntime: could not activate PushNotificationManager, "
             "hr=0x%08lX",
             hr));
    return false;
  }

  RefPtr<IPushNotificationManagerStatics> statics;
  hr = factory->QueryInterface(__uuidof(IPushNotificationManagerStatics),
                               getter_AddRefs(statics));
  if (FAILED(hr) || !statics) {
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsAppRuntime: no IPushNotificationManagerStatics, "
             "hr=0x%08lX",
             hr));
    return false;
  }

  boolean supported{false};
  hr = statics->IsSupported(&supported);
  if (FAILED(hr)) {
    MOZ_LOG(gWindowsLog, LogLevel::Warning,
            ("WindowsAppRuntime: IsSupported failed, hr=0x%08lX", hr));
    return false;
  }

  MOZ_LOG(gWindowsLog, LogLevel::Info,
          ("WindowsAppRuntime: IsSupported=%d", int(supported)));
  if (!supported) {
    glean::widget::app_runtime_package_graph.Get("not_supported"_ns).Add(1);
  }
  return supported;
}

}  // namespace mozilla::widget
