/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "WindowsFocusAssist.h"

#include <windows.h>
#include <winternl.h>

#include "mozilla/DynamicallyLinkedFunctionPtr.h"

namespace mozilla::widget {

namespace {
// Windows Notification Facility (WNF) state name for the active Quiet Hours /
// Focus Assist profile. The state carries a single DWORD profile mode:
// 0 = off, 1 = priority only, 2 = alarms only.
struct WnfStateName {
  ULONG Data[2];
};
using WnfChangeStamp = ULONG;
using NtQueryWnfStateDataFn = NTSTATUS(NTAPI*)(
    const WnfStateName*, const void* /*TypeId*/, const void* /*ExplicitScope*/,
    WnfChangeStamp* /*out*/, void* /*Buffer*/, ULONG* /*BufferSize in/out*/);
}  // namespace

bool IsFocusAssistActive() {
  static StaticDynamicallyLinkedFunctionPtr<NtQueryWnfStateDataFn> sQuery(
      L"ntdll.dll", "NtQueryWnfStateData");
  if (!sQuery) {
    return false;
  }
  static constexpr WnfStateName kQuietHoursActiveProfile{
      {0xA3BF1C75, 0x0D83063E}};
  WnfChangeStamp stamp{0};
  DWORD profile{0};
  ULONG size = sizeof(profile);
  NTSTATUS status = sQuery(&kQuietHoursActiveProfile, nullptr, nullptr, &stamp,
                           &profile, &size);
  if (!NT_SUCCESS(status) || size != sizeof(profile)) {
    return false;
  }
  return profile != 0;
}

}  // namespace mozilla::widget
