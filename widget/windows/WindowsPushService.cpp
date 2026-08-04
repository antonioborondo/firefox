/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "WindowsPushService.h"

#include "WindowsAppRuntime.h"
#include "mozilla/StaticPrefs_dom.h"

namespace mozilla::widget {

NS_IMPL_ISUPPORTS(WindowsPushService, nsIWindowsPushService)

NS_IMETHODIMP
WindowsPushService::GetIsSupported(bool* aIsSupported) {
  NS_ENSURE_ARG_POINTER(aIsSupported);

  // Check the feature pref before anything else, so that with the feature off
  // we never join the package graph or touch the Windows App SDK
  if (!StaticPrefs::dom_push_windows_wns_enabled()) {
    *aIsSupported = false;
    return NS_OK;
  }

  *aIsSupported = IsWnsPushSupported();
  return NS_OK;
}

}  // namespace mozilla::widget
