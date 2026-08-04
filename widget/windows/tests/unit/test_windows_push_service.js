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

add_task(async function test_activator_rejects_when_disabled() {
  Services.prefs.setBoolPref(PREF, false);
  registerCleanupFunction(() => Services.prefs.clearUserPref(PREF));

  await Assert.rejects(
    getService().registerActivator(),
    /NS_ERROR_NOT_AVAILABLE/,
    "registerActivator rejects rather than silently doing nothing"
  );
  await Assert.rejects(
    getService().unregisterActivator(),
    /NS_ERROR_NOT_AVAILABLE/,
    "and so does unregisterActivator"
  );
});

// Registering makes Windows launch this binary for pushes, so leave nothing
// behind: unregister whatever we managed to register.
add_task(async function test_activator_round_trip() {
  Services.prefs.setBoolPref(PREF, true);
  registerCleanupFunction(() => Services.prefs.clearUserPref(PREF));

  const service = getService();
  if (!service.isSupported) {
    info("no Windows App Runtime on this machine, skipping the round trip");
    return;
  }

  await service.registerActivator();
  Assert.ok(true, "registerActivator resolved");

  await service.unregisterActivator();
  Assert.ok(true, "unregisterActivator resolved");
});

add_task(async function test_create_channel_rejects_bad_object_id() {
  Services.prefs.setBoolPref(PREF, true);
  registerCleanupFunction(() => Services.prefs.clearUserPref(PREF));

  await Assert.rejects(
    getService().createChannel("not-a-guid"),
    /NS_ERROR_ILLEGAL_VALUE/,
    "a malformed Object ID is rejected before any WNS traffic"
  );
});

add_task(async function test_create_channel_rejects_when_disabled() {
  Services.prefs.setBoolPref(PREF, false);
  registerCleanupFunction(() => Services.prefs.clearUserPref(PREF));

  await Assert.rejects(
    getService().createChannel("{00000000-0000-0000-0000-000000000000}"),
    /NS_ERROR_NOT_AVAILABLE/,
    "createChannel rejects with the feature off"
  );
});

// There is deliberately no test here that obtains a real channel. Doing so
// requires network access, and WNS turns out to issue a channel for any
// well-formed Object ID -- an id that is not ours is only rejected later, when
// the server tries to send to the channel and gets a 403. So such a test would
// make real WNS traffic while proving very little. End-to-end coverage,
// including the send, lives in artifacts/pushprobe.
