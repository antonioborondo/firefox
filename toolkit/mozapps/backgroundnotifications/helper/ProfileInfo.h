/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_backgroundnotifications_ProfileInfo_h
#define mozilla_backgroundnotifications_ProfileInfo_h

#include <string>

namespace mozilla::backgroundnotifications {

enum class ProfileLockState {
  // No Firefox holds the profile
  Free,
  // A Firefox has the profile open
  HeldByFirefox,
  // The profile has never been started
  NeverStarted,
};

// Firefox holds parent.lock with a share mode of 0 for as long as it owns the
// profile, so trying to open it is enough to tell whether one is running.
// The handle is released immediately so this can never keep Firefox from
// starting
ProfileLockState GetProfileLockState(const std::wstring& aProfileDir);

// Reads a string preference straight out of prefs.js. Only the values this
// process needs are read, and only ones Firefox stores as strings.
// Returns an empty string when the preference is absent
std::string ReadStringPref(const std::wstring& aProfileDir,
                           const char* aPrefName);

// The profile records the binary that last used it in compatibility.ini, which
// is how this process finds the Firefox it belongs to without being told
std::wstring FindFirefoxBinary(const std::wstring& aProfileDir);

}  // namespace mozilla::backgroundnotifications

#endif  // mozilla_backgroundnotifications_ProfileInfo_h
