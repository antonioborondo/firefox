/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "gtest/gtest.h"
#include "mozilla/Preferences.h"
#include "mozilla/widget/WindowsAppRuntime.h"

using namespace mozilla;
using namespace mozilla::widget;

namespace {

constexpr const char* kPackageGraphPref{
    "widget.windows.appRuntime.packageGraph.enabled"};

// Restores the pref and the cached outcome, so these tests can run in any
// order and leave nothing behind for the rest of the gtest binary
class AutoAppRuntimePref {
 public:
  explicit AutoAppRuntimePref(bool aEnabled)
      : mWas{Preferences::GetBool(kPackageGraphPref, false)} {
    Preferences::SetBool(kPackageGraphPref, aEnabled);
    ResetWindowsAppRuntimeCacheForTesting();
  }
  ~AutoAppRuntimePref() {
    Preferences::SetBool(kPackageGraphPref, mWas);
    ResetWindowsAppRuntimeCacheForTesting();
  }

 private:
  const bool mWas;
};

}  // namespace

TEST(WindowsAppRuntime, DisabledByPref)
{
  AutoAppRuntimePref pref{false};
  EXPECT_EQ(EnsureWindowsAppRuntimePackageGraph(), AppRuntimeJoin::Disabled);
  EXPECT_FALSE(IsWnsPushSupported());
}

TEST(WindowsAppRuntime, JoinIsIdempotent)
{
  AutoAppRuntimePref pref{true};
  AppRuntimeJoin first{EnsureWindowsAppRuntimePackageGraph()};
  AppRuntimeJoin second{EnsureWindowsAppRuntimePackageGraph()};
  EXPECT_EQ(first, second);
}

// Whether the join succeeds depends on the machine: it needs the Windows App
// Runtime framework package to be registered, which CI workers do not
// guarantee. So assert only the implication, never the outcome
TEST(WindowsAppRuntime, PushSupportImpliesJoin)
{
  AutoAppRuntimePref pref{true};
  if (IsWnsPushSupported()) {
    EXPECT_EQ(EnsureWindowsAppRuntimePackageGraph(), AppRuntimeJoin::Ok);
  } else {
    EXPECT_NE(EnsureWindowsAppRuntimePackageGraph(), AppRuntimeJoin::Disabled);
  }
}
