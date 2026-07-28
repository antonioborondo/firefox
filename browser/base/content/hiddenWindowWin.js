/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

/* import-globals-from /toolkit/content/globalOverlay.js */

const lazy = {};

ChromeUtils.defineESModuleGetters(lazy, {
  BrowserWindowTracker: "resource:///modules/BrowserWindowTracker.sys.mjs",
});

document.addEventListener(
  "DOMContentLoaded",
  () => {
    let systemTray = document.getElementById("background-mode-system-tray");
    let statusBar = Cc["@mozilla.org/widget/systemstatusbar;1"].getService(
      Ci.nsISystemStatusBar
    );
    statusBar.addItem(systemTray);

    window.addEventListener(
      "unload",
      () => {
        statusBar.removeItem(systemTray);
      },
      { once: true }
    );

    document
      .getElementById("background-mode-system-tray-new-window")
      .addEventListener("command", () => {
        lazy.BrowserWindowTracker.openWindow();
      });

    document
      .getElementById("background-mode-system-tray-quit")
      .addEventListener("command", event => {
        goQuitApplication(event);
      });
  },
  { once: true }
);
