/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

import { AppConstants } from "resource://gre/modules/AppConstants.sys.mjs";
import { XPCOMUtils } from "resource://gre/modules/XPCOMUtils.sys.mjs";

const lazy = {};

ChromeUtils.defineLazyGetter(lazy, "log", () => {
  return console.createInstance({
    maxLogLevelPref: "dom.push.backgroundtask.loglevel",
    prefix: "NotificationsTaskScheduler",
  });
});

XPCOMUtils.defineLazyServiceGetters(lazy, {
  WinTaskSvc: [
    "@mozilla.org/win-task-scheduler-service;1",
    Ci.nsIWinTaskSchedulerService,
  ],
});

const ENABLED_PREF = "dom.push.backgroundtask.enabled";
const TASK_NAME = "Notifications BackgroundTask";
const INTERVAL = "PT1M";

function xmlEscape(str) {
  return str.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

export var NotificationsTaskScheduler = {
  get _folderName() {
    return `\\${Services.appinfo.vendor}`;
  },

  _taskDefinitionXML() {
    let exe = Services.dirsvc.get("XREExeF", Ci.nsIFile).path;
    // Bind the task to the profile that is registering it (the current one).
    // "--profile" is honored before the background-task profile logic, so the
    // task runs against the real profile instead of a throwaway one. It can
    // only take the profile lock when Firefox is closed, which is exactly when
    // we want it to run.
    let profileDir = Services.dirsvc.get("ProfD", Ci.nsIFile).path;
    let args = `--backgroundtask notifications --profile "${profileDir}"`;
    // The first run starts one interval from now, then repeats indefinitely.
    let start = new Date(Date.now() + 60 * 1000).toISOString();

    return `<Task xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo>
    <Author>${xmlEscape(Services.appinfo.vendor)}</Author>
    <Description>FIDEDI-1860 prototype: run the notifications background task every minute.</Description>
  </RegistrationInfo>
  <Triggers>
    <TimeTrigger>
      <StartBoundary>${start}</StartBoundary>
      <Repetition>
        <Interval>${INTERVAL}</Interval>
      </Repetition>
    </TimeTrigger>
  </Triggers>
  <Actions>
    <Exec>
      <Command>${xmlEscape(exe)}</Command>
      <Arguments>${xmlEscape(args)}</Arguments>
    </Exec>
  </Actions>
  <Settings>
    <StartWhenAvailable>true</StartWhenAvailable>
    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>
    <ExecutionTimeLimit>PT1M</ExecutionTimeLimit>
  </Settings>
</Task>`;
  },

  register() {
    // The vendor folder may not exist yet.
    try {
      lazy.WinTaskSvc.createFolder("\\", Services.appinfo.vendor);
    } catch (e) {
      if (e.result != Cr.NS_ERROR_FILE_ALREADY_EXISTS) {
        throw e;
      }
    }

    lazy.WinTaskSvc.registerTask(
      this._folderName,
      TASK_NAME,
      this._taskDefinitionXML(),
      /* aUpdateExisting */ true
    );
    lazy.log.info(
      `Registered scheduled task "${TASK_NAME}" in folder ${this._folderName}`
    );
  },

  unregister() {
    try {
      lazy.WinTaskSvc.deleteTask(this._folderName, TASK_NAME);
      lazy.log.info(`Unregistered scheduled task "${TASK_NAME}"`);
    } catch (e) {
      if (e.result != Cr.NS_ERROR_FILE_NOT_FOUND) {
        throw e;
      }
    }
  },

  /**
   * Register the task if the feature pref is enabled, otherwise remove it.
   * Safe to call on every startup: registration uses update-if-exists.
   */
  maybeScheduleNotificationsTask() {
    if (AppConstants.platform != "win") {
      return;
    }

    let enabled = Services.prefs.getBoolPref(ENABLED_PREF, true);
    try {
      if (enabled) {
        this.register();
      } else {
        this.unregister();
      }
    } catch (e) {
      lazy.log.error(
        `Failed to ${enabled ? "register" : "unregister"} task`,
        e
      );
    }
  },
};
