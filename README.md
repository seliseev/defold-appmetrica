# defold-appmetrica

A [Defold](https://defold.com) native extension that wraps the [AppMetrica (Yandex) Android SDK](https://appmetrica.yandex.com/docs/en/sdk/android/analytics/quick-start) and exposes it as a Lua module named `appmetrica`.

- **Android only** (arm64-v8a, armeabi-v7a). On every other platform the extension builds, but the Lua module is not registered: `appmetrica == nil`. Guard calls with `if appmetrica then ... end`. iOS support may be added later behind the same API.
- AppMetrica SDK: `io.appmetrica.analytics:analytics:8.6.0`.
- Native C++ glue (`appmetrica.cpp`, `appmetrica_android.cpp`) + a thin Java bridge (`com.defold.appmetrica.AppMetricaJNI`) called via JNI.

## Installation

Add the archive of this repository to **Project → Dependencies** in `game.project`, for example:

```
https://github.com/seliseev/defold-appmetrica/archive/refs/tags/1.0.1.zip
```

The first Android build downloads AppMetrica and its dependencies on the Defold build server.

## Quick start

```lua
if appmetrica then
	local ok = appmetrica.activate("YOUR-API-KEY", { logs = sys.get_engine_info().is_debug })
	appmetrica.report_event("level_start", { level = 3 })
end
```

The API key is shown in the AppMetrica app settings. It is a client key, not a secret.

## Lua API

Argument errors raise a Lua error (`luaL_error`):

- strings must be valid UTF-8 without NUL bytes (the error names the field);
- `currency` must be 3 Latin letters, it is upper-cased (`"rub"` → `"RUB"`);
- integers (`price_micros`, `quantity`, `session_timeout`) are range-checked before conversion;
- `amount` must be a finite number or a decimal string (`"0.0123"`, `"1e-3"`).

An invalid `payload` (not a table or JSON object string, or failing to encode) does not drop the report: it is sent without the payload and a warning is logged. The same applies to `params` of `report_event` that is not a JSON object (e.g. an array).

Errors inside the SDK are caught and logged to logcat (tag `AppMetricaJNI`) and never crash the game. Every call except `activate` is ignored with a warning until AppMetrica is activated.

### appmetrica.activate(api_key, [options]) → boolean

Activates AppMetrica. Call once, as early as possible. Returns `true` on success and `false` if activation failed: an empty or invalid API key (AppMetrica keys are UUIDs; the SDK checks this with `UUID.fromString` in `ApiKeyValidator`) or an SDK exception (logged to logcat). Activation runs synchronously on the calling thread, so the result is final. Repeated calls after a successful activation are ignored and return `true`. Unknown option keys are ignored.

| Option | Type | Default | SDK |
|---|---|---|---|
| `logs` | boolean | `false` | `withLogs()` |
| `session_timeout` | integer, seconds | SDK default (10) | `withSessionTimeout()`; values below 10 become 10 (SDK Javadoc) |
| `crash_reporting` | boolean | `true` | `withCrashReporting()`; Java crashes only, see below |
| `data_sending_enabled` | boolean | `true` | `withDataSendingEnabled()` |
| `user_profile_id` | string | `nil` | `withUserProfileID()` |

Activation runs from the Defold activity because the `Application` class is not ours: `AppMetrica.activate(activity.getApplicationContext(), config)`. Session auto tracking is enabled, but the activity is already resumed at that moment, so the extension also calls `AppMetrica.resumeSession(activity)` to start the first session. Further pause/resume is tracked automatically. Automatic purchase tracking is disabled (`withRevenueAutoTrackingEnabled(false)`).

Deeplinks: the SDK tracks app opens on the activity `CREATED` event, which has already passed when Lua runs, so after activation the extension calls `AppMetrica.reportAppOpen(activity)` to report the deeplink the game was launched with (an intent without data is ignored by the SDK). See [Tracking app opens using deeplinks](https://appmetrica.yandex.com/docs/en/sdk/android/analytics/android-operations).

Limitations:

- **`onNewIntent` is not handled.** A deeplink that opens the game while it is already running is not reported.
- **`crash_reporting` covers Java crashes only.** The native crash module (`analytics-ndkcrashes`) is not included, so crashes in the engine and other native code are not sent to AppMetrica.
- **No location tracking.** The `analytics-location` module is excluded, so there is no `location_tracking` option; AppMetrica's own default is off.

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
| `currency` | string | yes | ISO 4217, 3 letters, upper-cased, e.g. `"RUB"` |
| `product_id` | string | | |
| `quantity` | integer | | default 1, range 1…2³¹−1 |
| `receipt_data` | string | | Google Play: purchase original JSON |
| `receipt_signature` | string | | Google Play: purchase signature |
| `payload` | table or JSON object string | | e.g. `{ OrderID = "..." }`; sent as a JSON string (`withPayload`) |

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
| `currency` | string | yes | ISO 4217, 3 letters, upper-cased |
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

Yandex Mobile Ads: according to [Integration with Yandex Ads SDK](https://appmetrica.yandex.com/docs/en/common/ads-sdk-integration.md), Yandex Mobile Ads SDK 7.6.0 or higher sends ad events to AppMetrica by itself once the integration is turned on under **Settings → Syncing the Ads SDK** in the AppMetrica dashboard (same Yandex ID, app ownership verified in Yandex Mobile Ads). Ad revenue comes with the `ad_impression` event (`ad_revenue`, `currency`, `precision`). It can be turned off with `setAppAdAnalyticsReporting` of the Ads SDK. If the sync is on, do not report Yandex ads with `report_ad_revenue`, or revenue is counted twice.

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

Kept: `identifiers` (GAID via `play-services-ads-identifier`), `appsetid` (App Set ID via `play-services-appset`), `screenshot`, `remote-permissions`, `reporter-extension`, `product-flow`, Install Referrer (`com.android.installreferrer:installreferrer:2.2`, used for Google Play / RuStore / Huawei attribution).

Note that the extension therefore brings Google Play services libraries `play-services-ads-identifier` and `play-services-appset` (with `play-services-basement`/`-base`/`-tasks`) and the `com.google.android.gms.permission.AD_ID` permission into every build, including builds for stores without Google Play (e.g. RuStore).

The exclusions are written inside the `dependencies` block of `manifests/android/build.gradle`: the Defold build server copies only the `repositories` and `dependencies` blocks of extension Gradle files, so a top-level `configurations.configureEach` would be dropped. They apply to the whole app, so they also cover AppMetrica pulled by other SDKs.

### R8

The Defold build server runs R8 only when `game.project` sets `[android] r8_keep_rules`; otherwise release builds are dexed with `d8` without shrinking. The extension ships its rules in `manifests/android/appmetrica.keep` (the build server picks up only `*.keep` files from extensions): it keeps the JNI bridge and adds `-dontwarn androidx.annotation.**`, because AppMetrica references the compile-only `androidx.annotation.ChecksSdkIntAtLeast` and R8 fails with "Missing class" without it. The example was built in the `release` variant with `r8_keep_rules = /builtins/manifests/android/dmengine.keep`.

### Compatibility

- **Yandex Mobile Ads** `com.yandex.android:mobileads:8.3.0` depends on `io.appmetrica.analytics:analytics:[8.3.0,9.0.0)`. AppMetrica 8.6.0 is inside that range, so Gradle resolves a single AppMetrica version.
- **AdMob** (`extension-admob`, Google Mobile Ads next-gen SDK) and **extension-iap** have no AppMetrica dependency. `play-services-ads-identifier` and `play-services-appset` resolve to a single version.

## Example

The project in this repository is an example app: `example/example.gui_script` has a button for every API function, plus buttons that check an invalid API key and invalid arguments. Put your API key into `APPMETRICA_API_KEY` and build for Android:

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
