/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "mozilla/BackgroundNotificationsLauncher.h"

#include "mozilla/StaticPrefs_dom.h"
#include "nsAppDirectoryServiceDefs.h"
#include "nsCOMPtr.h"
#include "nsDirectoryServiceDefs.h"
#include "nsDirectoryServiceUtils.h"
#include "nsIFile.h"
#include "nsString.h"
#include "nsXULAppAPI.h"

#ifdef XP_WIN
#  include <windows.h>
#endif

namespace mozilla {

#ifdef XP_WIN

namespace {

constexpr const char16_t* kHelperName{u"background_notifications.exe"};

// The helper holds a mutex naming its profile for as long as it runs, so
// looking for that mutex says whether one is already in place. The helper
// makes the same check itself and stands down if it loses, so this is only an
// optimisation to avoid starting a process that would immediately exit.
//
// The name must match ClaimSingleInstance in the helper
bool HelperAlreadyRunning(const nsAString& aProfilePath) {
  nsAutoString name;
  name.AssignLiteral(u"Local\\BackgroundNotifications-");

  // Backslashes are not allowed in a mutex name past the namespace prefix
  nsAutoString profile{aProfilePath};
  profile.ReplaceChar(u'\\', u'_');
  name.Append(profile);

  HANDLE mutex{
      ::OpenMutexW(SYNCHRONIZE, FALSE, char16ptr_t(name.BeginReading()))};
  if (!mutex) {
    return false;
  }
  ::CloseHandle(mutex);
  return true;
}

}  // namespace

#endif  // XP_WIN

void LaunchBackgroundNotificationsHelper() {
#ifdef XP_WIN
  if (!StaticPrefs::dom_push_backgroundNotifications_enabled_AtStartup()) {
    return;
  }

  nsCOMPtr<nsIFile> profileDir;
  if (NS_FAILED(NS_GetSpecialDirectory(NS_APP_USER_PROFILE_50_DIR,
                                       getter_AddRefs(profileDir)))) {
    return;
  }

  nsAutoString profilePath;
  if (NS_FAILED(profileDir->GetPath(profilePath))) {
    return;
  }

  // The helper outlives this process, so one from an earlier run is probably
  // still waiting for the profile. Leave it be
  if (HelperAlreadyRunning(profilePath)) {
    return;
  }

  nsCOMPtr<nsIFile> helper;
  if (NS_FAILED(NS_GetSpecialDirectory(XRE_EXECUTABLE_FILE,
                                       getter_AddRefs(helper))) ||
      NS_FAILED(helper->SetLeafName(nsDependentString(kHelperName)))) {
    return;
  }

  bool exists{false};
  if (NS_FAILED(helper->Exists(&exists)) || !exists) {
    return;
  }

  nsAutoString helperPath;
  if (NS_FAILED(helper->GetPath(helperPath))) {
    return;
  }

  nsAutoString commandLine;
  commandLine.AppendLiteral(u"\"");
  commandLine.Append(helperPath);
  commandLine.AppendLiteral(u"\" --profile \"");
  commandLine.Append(profilePath);
  commandLine.AppendLiteral(u"\"");

  STARTUPINFOW startupInfo{};
  startupInfo.cb = sizeof(startupInfo);
  PROCESS_INFORMATION processInfo{};

  if (::CreateProcessW(char16ptr_t(helperPath.get()),
                       char16ptr_t(commandLine.BeginWriting()), nullptr,
                       nullptr, FALSE,
                       DETACHED_PROCESS | CREATE_NO_WINDOW |
                           NORMAL_PRIORITY_CLASS,
                       nullptr, nullptr, &startupInfo, &processInfo)) {
    ::CloseHandle(processInfo.hThread);
    ::CloseHandle(processInfo.hProcess);
  }
#endif  // XP_WIN
}

}  // namespace mozilla
