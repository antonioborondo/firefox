/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_widget_WindowsFocusAssist_h
#define mozilla_widget_WindowsFocusAssist_h

namespace mozilla::widget {

// Returns true if Windows 10/11 Focus Assist or "Do Not Disturb" is currently
// suppressing notifications. Uses the undocumented Windows Notification
// Facility (WNF) because no public Win32 API exposes this state. Returns
// false on any failure so callers fall through to normal behavior.
bool IsFocusAssistActive();

}  // namespace mozilla::widget

#endif  // mozilla_widget_WindowsFocusAssist_h
