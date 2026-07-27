/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
/* eslint-disable no-console */

// firefox.exe --backgroundtask notifications

import { EXIT_CODE } from "resource://gre/modules/BackgroundTasksManager.sys.mjs";

export function runBackgroundTask() {
  return EXIT_CODE.SUCCESS;
}
