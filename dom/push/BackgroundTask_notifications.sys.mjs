/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
/* eslint-disable no-console */

// firefox.exe --backgroundtask notifications --profile <path>
//
// FIDEDI-1860 prototype: connect the push service on the current profile, wait
// for a web push queued while Firefox was closed (its service worker shows a
// toast), then exit so the profile lock is released quickly and a toast click
// can open Firefox.

import { EXIT_CODE } from "resource://gre/modules/BackgroundTasksManager.sys.mjs";
import { clearTimeout, setTimeout } from "resource://gre/modules/Timer.sys.mjs";

// How long to wait for a push (socket connect + server flush) before giving up.
const WAIT_FOR_PUSH_MS = 10000;
// After the last push, wait this long before exiting -- long enough for its
// service worker to render the toast and for any further queued push to arrive.
const RENDER_GRACE_MS = 500;

export async function runBackgroundTask() {
  console.error(
    `notifications: profile ${Services.dirsvc.get("ProfD", Ci.nsIFile).path}`
  );

  // Background tasks default push/notification permissions to memory-only; read
  // them from disk so the service worker may show the notification.
  Services.prefs.setBoolPref("permissions.memory_only", false);

  let { PushService } = ChromeUtils.importESModule(
    "resource://gre/modules/PushService.sys.mjs"
  );

  let finish;
  let done = new Promise(resolve => {
    finish = resolve;
  });

  // Give up if no push arrives; once one does, exit after its toast renders.
  let timer = setTimeout(finish, WAIT_FOR_PUSH_MS);
  let observer = {
    observe(subject, topic, scope) {
      console.error(`notifications: received push for ${scope}`);
      clearTimeout(timer);
      timer = setTimeout(finish, RENDER_GRACE_MS);
    },
  };
  Services.obs.addObserver(observer, "push-message");

  // Connecting flushes any push queued while we were offline.
  PushService.init();
  await done;

  clearTimeout(timer);
  Services.obs.removeObserver(observer, "push-message");
  // Clean close so the queued ack reaches the server (no re-delivery next run).
  await PushService.uninit();

  return EXIT_CODE.SUCCESS;
}
