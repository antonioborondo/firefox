/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
/* eslint-disable no-console */

// firefox.exe --backgroundtask notifications --profile <path>
//
// FIDEDI-1860 prototype, phase 2: start the push service on the current profile,
// receive the web push messages that were queued while Firefox was closed (each
// message's service worker shows a toast), then exit as soon as the backlog is
// delivered instead of waiting a fixed time. Exiting promptly releases the
// profile lock, shrinking the window in which a toast click cannot relaunch
// Firefox. Phase 1 binds us to the real profile via --profile.

import { EXIT_CODE } from "resource://gre/modules/BackgroundTasksManager.sys.mjs";
import { clearTimeout, setTimeout } from "resource://gre/modules/Timer.sys.mjs";

// Fired for every push message delivered to this profile.
const OBSERVER_TOPIC_PUSH = "push-message";

// Wait this long for the WebSocket to connect and the server to flush queued
// messages before giving up when nothing arrives.
const NO_MESSAGE_MS = 10000;
// After the last message, stay alive past the push quota timer so the service
// worker can render the toast and delivery can settle, then exit.
const IDLE_GRACE_MS = 2000;
// Absolute ceiling on how long we stay alive (and hold the profile lock).
const MAX_ALIVE_MS = 30000;

export async function runBackgroundTask() {
  let profileDir = Services.dirsvc.get("ProfD", Ci.nsIFile).path;
  console.error(`notifications: running on profile ${profileDir}`);

  // Background tasks default push/notification permissions to memory-only; read
  // them from disk so the service worker is allowed to show the notification.
  Services.prefs.setBoolPref("permissions.memory_only", false);

  let quotaDelayMs = Services.prefs.getIntPref(
    "dom.push.quotaUpdateDelay",
    3000
  );

  let resolveDone;
  let done = new Promise(resolve => {
    resolveDone = resolve;
  });

  let idleTimer = null;
  let hardCap = setTimeout(() => resolveDone("max"), MAX_ALIVE_MS);

  let armIdle = ms => {
    if (idleTimer) {
      clearTimeout(idleTimer);
    }
    idleTimer = setTimeout(() => resolveDone("idle"), ms);
  };
  // Floor: wait for the connection and server flush before the first message.
  armIdle(NO_MESSAGE_MS);

  let count = 0;
  let observer = (subject, topic, data) => {
    count++;
    console.error(`notifications: received push #${count} for scope ${data}`);
    // A message arrived; stay alive past the quota timer, then exit.
    armIdle(quotaDelayMs + IDLE_GRACE_MS);
  };
  Services.obs.addObserver(observer, OBSERVER_TOPIC_PUSH);

  let { PushService } = ChromeUtils.importESModule(
    "resource://gre/modules/PushService.sys.mjs"
  );

  try {
    // Reconnects the WebSocket; the autopush server flushes queued messages.
    PushService.init();
    let reason = await done;
    console.error(
      `notifications: draining done (${reason}), ${count} message(s)`
    );
  } catch (e) {
    console.error(`notifications: failed to run push service: ${e}`);
    return EXIT_CODE.EXCEPTION;
  } finally {
    Services.obs.removeObserver(observer, OBSERVER_TOPIC_PUSH);
    if (idleTimer) {
      clearTimeout(idleTimer);
    }
    clearTimeout(hardCap);
    // Cleanly close the WebSocket so the queued ack reaches the server and it
    // does not re-deliver on the next run.
    try {
      await PushService.uninit();
    } catch (e) {
      console.error(`notifications: uninit failed: ${e}`);
    }
  }

  return EXIT_CODE.SUCCESS;
}
