/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_BackgroundNotificationsLauncher_h
#define mozilla_BackgroundNotificationsLauncher_h

namespace mozilla {

// Starts background_notifications.exe for the profile this process is using,
// when dom.push.backgroundNotifications.enabled is set.
//
// Called during startup rather than shutdown on purpose. The helper waits for
// the profile to be released before it does anything, so starting it here
// means it is already in place whenever this process goes away, including
// after a crash. Starting it at shutdown would race the release of the
// profile lock and would not survive a crash at all.
//
// Does nothing when the preference is off, when the helper is missing, or on
// platforms other than Windows
void LaunchBackgroundNotificationsHelper();

}  // namespace mozilla

#endif  // mozilla_BackgroundNotificationsLauncher_h
