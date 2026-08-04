/* Any copyright is dedicated to the Public Domain.
 * http://creativecommons.org/publicdomain/zero/1.0/ */

"use strict";

const PREF = "dom.push.windows.wns.enabled";

function getService() {
  return Cc["@mozilla.org/push/WindowsPushService;1"].getService(
    Ci.nsIWindowsPushService
  );
}

add_task(function test_component_is_registered() {
  const service = getService();
  Assert.ok(service, "the Windows push service can be instantiated");
  Assert.equal(
    typeof service.isSupported,
    "boolean",
    "isSupported always answers, whatever the machine looks like"
  );
});

add_task(function test_disabled_by_pref() {
  Services.prefs.setBoolPref(PREF, false);
  registerCleanupFunction(() => Services.prefs.clearUserPref(PREF));

  Assert.equal(
    getService().isSupported,
    false,
    "with the feature pref off, nothing is supported and the Windows App " +
      "SDK is never touched"
  );
});

// Whether this is true depends on the machine having the Windows App Runtime
// framework package registered, which CI does not guarantee. So only assert
// that asking is safe and gives a stable answer.
add_task(function test_enabled_answers_consistently() {
  Services.prefs.setBoolPref(PREF, true);
  registerCleanupFunction(() => Services.prefs.clearUserPref(PREF));

  const service = getService();
  const first = service.isSupported;
  Assert.equal(
    typeof first,
    "boolean",
    "isSupported returns a boolean with the pref on"
  );
  Assert.equal(service.isSupported, first, "and the same one on re-query");
});
