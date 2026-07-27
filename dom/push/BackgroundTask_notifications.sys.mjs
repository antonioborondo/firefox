/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
/* eslint-disable no-console */

// firefox.exe --backgroundtask notifications --profile <path>
//
// FIDEDI-1860 prototype, phase 2: start the push service on the current profile
// and stay alive long enough to receive web push messages that were queued
// while Firefox was closed. Each delivered message is dispatched to its service
// worker, which shows the notification. Phase 1 binds us to the real profile
// via --profile, so the real push subscriptions and service workers are present.

import { EXIT_CODE } from "resource://gre/modules/BackgroundTasksManager.sys.mjs";
import { setTimeout } from "resource://gre/modules/Timer.sys.mjs";

// Fired for every push message delivered to this profile.
const OBSERVER_TOPIC_PUSH = "push-message";

// Time to stay alive so the WebSocket can connect, the server can flush queued
// messages, service workers can run, and the post-delivery quota timer (~3s)
// can clear. Keep this under the task's ExecutionTimeLimit (1 minute).
const ALIVE_SECONDS = 30;

export async function runBackgroundTask() {
  let profileDir = Services.dirsvc.get("ProfD", Ci.nsIFile).path;
  console.error(`notifications: running on profile ${profileDir}`);

  // Background tasks default notification/push permissions to memory-only, which
  // hides the origin's stored push permission. Read them from disk so the
  // service worker is allowed to show the notification.
  Services.prefs.setBoolPref("permissions.memory_only", false);

  let count = 0;
  let observer = (subject, topic, data) => {
    count++;
    console.error(`notifications: received push #${count} for scope ${data}`);
  };
  Services.obs.addObserver(observer, OBSERVER_TOPIC_PUSH);

  try {
    // Starting the push service reconnects the WebSocket to the autopush
    // server, which flushes any messages queued while we were offline.
    let { PushService } = ChromeUtils.importESModule(
      "resource://gre/modules/PushService.sys.mjs"
    );
    PushService.init();

    console.error(`notifications: waiting ${ALIVE_SECONDS}s for pending push`);
    await new Promise(resolve => setTimeout(resolve, ALIVE_SECONDS * 1000));
  } catch (e) {
    console.error(`notifications: failed to start push service: ${e}`);
    return EXIT_CODE.EXCEPTION;
  } finally {
    Services.obs.removeObserver(observer, OBSERVER_TOPIC_PUSH);
  }

  console.error(`notifications: done, received ${count} push message(s)`);
  return EXIT_CODE.SUCCESS;
}
