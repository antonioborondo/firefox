/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
/* eslint-disable no-console */

// firefox.exe --backgroundtask notifications --profile <path>
//
// FIDEDI-1860 prototype, phase 1: run against the user's current profile.
//
// The scheduled task launches us with "--profile <current profile>", so this
// process runs on the real profile (with its push subscriptions and service
// workers), not a throwaway background-task profile. Startup takes the profile
// lock, so this only runs when Firefox is closed; if Firefox is open the launch
// fails to lock the profile and we never get here.

import { EXIT_CODE } from "resource://gre/modules/BackgroundTasksManager.sys.mjs";

export function runBackgroundTask() {
  let profileDir = Services.dirsvc.get("ProfD", Ci.nsIFile).path;
  console.error(`notifications: running on profile ${profileDir}`);
  return EXIT_CODE.SUCCESS;
}
