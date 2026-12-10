# defold-appmetrica

A [Defold](https://defold.com) native extension that wraps the [AppMetrica (Yandex) Android SDK](https://appmetrica.yandex.com/docs/en/sdk/android/analytics/quick-start) and exposes it as a Lua module named `appmetrica`.

- **Android only** (arm64-v8a, armeabi-v7a). On every other platform the extension builds, but the Lua module is not registered: `appmetrica == nil`. Guard calls with `if appmetrica then ... end`. iOS support may be added later behind the same API.
- AppMetrica SDK: `io.appmetrica.analytics:analytics:8.6.0`.
- Native C++ glue (`appmetrica.cpp`, `appmetrica_android.cpp`) + a thin Java bridge (`com.defold.appmetrica.AppMetricaJNI`) called via JNI.

## Installation

Add the archive of this repository to **Project → Dependencies** in `game.project`, for example:

```
https://github.com/<owner>/defold-appmetrica/archive/refs/tags/<version>.zip
```

The first Android build downloads AppMetrica and its dependencies on the Defold build server.

## Quick start

```lua
if appmetrica then
	appmetrica.activate("YOUR-API-KEY", { logs = sys.get_engine_info().is_debug })
	appmetrica.report_event("level_start", { level = 3 })
end
```

The API key is shown in the AppMetrica app settings. It is a client key, not a secret.

## Lua API

Argument errors raise a Lua error (`luaL_error`). Errors inside the SDK are caught and logged to logcat (tag `AppMetricaJNI`) and never crash the game. Every call except `activate` is ignored with a warning until AppMetrica is activated.

### appmetrica.activate(api_key, [options])

Activates AppMetrica. Call once, as early as possible. Repeated calls are ignored.

| Option | Type | Default | SDK |
|---|---|---|---|
| `logs` | boolean | `false` | `withLogs()` |
| `session_timeout` | integer, seconds | SDK default (10) | `withSessionTimeout()`; minimum 10 |
| `crash_reporting` | boolean | `true` | `withCrashReporting()` |
| `location_tracking` | boolean | `false` | `withLocationTracking()` |
| `data_sending_enabled` | boolean | `true` | `withDataSendingEnabled()` |
| `user_profile_id` | string | `nil` | `withUserProfileID()` |

Activation runs from the Defold activity because the `Application` class is not ours: `AppMetrica.activate(activity.getApplicationContext(), config)`. Session auto tracking is enabled, but the activity is already resumed at that moment, so the extension also calls `AppMetrica.resumeSession(activity)` to start the first session. Further pause/resume is tracked automatically. Automatic purchase tracking is disabled (`withRevenueAutoTrackingEnabled(false)`).

### appmetrica.report_event(name, [params])

Custom event. `params` is a Lua table (nested tables allowed, up to 5 levels), a ready JSON string, or `nil`.

```lua
appmetrica.report_event("level_complete", { level = 3, result = { stars = 2, win = true } })
```

### appmetrica.report_revenue(revenue)

In-app purchase (`AppMetrica.reportRevenue`).

| Field | Type | Required | Notes |
|---|---|---|---|
| `price_micros` | integer | yes | price × 1 000 000 |
| `currency` | string | yes | ISO 4217, e.g. `"RUB"` |
| `product_id` | string | | |
| `quantity` | integer | | default 1 |
| `receipt_data` | string | | Google Play: purchase original JSON |
| `receipt_signature` | string | | Google Play: purchase signature |
| `payload` | table or JSON string | | e.g. `{ OrderID = "..." }`; `OrderID` groups duplicates |

```lua
appmetrica.report_revenue({
	product_id = "gems_100",
	currency = "RUB",
	price_micros = 99000000,
	quantity = 1,
	receipt_data = transaction.original_json,   -- Google Play only
	receipt_signature = transaction.signature,  -- Google Play only
	payload = { OrderID = transaction.transaction_id },
})
```

### appmetrica.report_ad_revenue(ad_revenue)

Impression-level ad revenue (`AppMetrica.reportAdRevenue`).

| Field | Type | Required | Notes |
|---|---|---|---|
| `amount` | number or decimal string | yes | in `currency` units, not micros; sent as `BigDecimal` |
| `currency` | string | yes | ISO 4217 |
| `ad_type` | string | | `"interstitial"`, `"rewarded"`, `"banner"`, `"native"`, `"app_open"`, `"mrec"`, `"other"` → `AdType` |
| `ad_network` | string | | network that served the ad |
| `ad_unit_id`, `ad_unit_name` | string | | |
| `ad_placement_id`, `ad_placement_name` | string | | |
| `precision` | string | | e.g. `"estimated"` |
| `payload` | table or JSON object string | | values are converted to strings (`Map<String, String>`) |

```lua
appmetrica.report_ad_revenue({
	amount = value_micros / 1000000,
	currency = "USD",
	ad_type = "rewarded",
	ad_network = "admob",
	ad_unit_id = ad_unit_id,
	precision = "estimated",
	payload = { response_id = response_id },
})
```

Yandex Mobile Ads SDK 7.6.0+ reports its own ad revenue to AppMetrica when "Sync with Ads SDK" is enabled in the AppMetrica dashboard. Do not report Yandex ads manually in that case, or revenue is counted twice.

### appmetrica.set_user_profile_id(id)

Sets the user profile ID. `nil` resets it.

### appmetrica.set_data_sending_enabled(enabled)

Enables or disables sending statistics (e.g. on user consent).

### appmetrica.send_events_buffer()

Sends buffered events right away. Use sparingly, after important checkpoints.

## Dependencies and excluded modules

AppMetrica core pulls optional modules as runtime dependencies. The extension excludes the ones that would collect data automatically and duplicate manual reports:

| Excluded | Why |
|---|---|
| `analytics-billing`, `-billing-interface`, `-billing-v6`, `-billing-v8` | automatic Google Play Billing purchase tracking; purchases are reported with `report_revenue` |
| `analytics-ad-revenue`, `-ad-revenue-admob-v23`, `-applovin-v12`, `-applovin-v12-auto`, `-fyber-v3`, `-ironsource-v7`, `-ironsource-v9`, `-other` | automatic ad revenue collection for mediation SDKs; ad revenue is reported with `report_ad_revenue` or by Yandex Mobile Ads |
| `analytics-location`, `analytics-gpllibrary` | location tracking is not used |

Kept: `identifiers` (GAID via `play-services-ads-identifier`, adds `AD_ID` permission), `appsetid`, `screenshot`, `remote-permissions`, `reporter-extension`, `product-flow`, Install Referrer (`com.android.installreferrer:installreferrer:2.2`, used for Google Play / RuStore / Huawei attribution).

The exclusions are written inside the `dependencies` block of `manifests/android/build.gradle`: the Defold build server copies only the `repositories` and `dependencies` blocks of extension Gradle files, so a top-level `configurations.configureEach` would be dropped. They apply to the whole app, so they also cover AppMetrica pulled by other SDKs.

### Compatibility

- **Yandex Mobile Ads** `com.yandex.android:mobileads:8.3.0` depends on `io.appmetrica.analytics:analytics:[8.3.0,9.0.0)`. AppMetrica 8.6.0 is inside that range, so Gradle resolves a single AppMetrica version.
- **AdMob** (`extension-admob`, Google Mobile Ads next-gen SDK) and **extension-iap** have no AppMetrica dependency. `play-services-ads-identifier` and `play-services-appset` resolve to a single version.

## Example

The project in this repository is an example app: `example/example.gui_script` has a button for every API function. Put your API key into `APPMETRICA_API_KEY` and build for Android:

```sh
java -cp defold.jar com.dynamo.bob.Bob --platform armv7-android \
  --architectures armv7-android,arm64-android --archive \
  --build-server https://build.defold.com --bundle-output dist \
  --bundle-format apk --variant debug resolve build bundle
```

With `logs = true` AppMetrica writes its log to logcat with the `AppMetrica` tag:

```sh
adb logcat | grep -i appmetrica
```
