package com.defold.appmetrica;

import android.app.Activity;
import android.util.Log;

import io.appmetrica.analytics.AdRevenue;
import io.appmetrica.analytics.AdType;
import io.appmetrica.analytics.AppMetrica;
import io.appmetrica.analytics.AppMetricaConfig;
import io.appmetrica.analytics.Revenue;

import org.json.JSONObject;
import org.json.JSONTokener;

import java.math.BigDecimal;
import java.util.Currency;
import java.util.HashMap;
import java.util.Iterator;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;

/**
 * Thin static bridge between the Defold native-extension JNI layer and the
 * AppMetrica Android SDK. Methods are called from the engine thread via JNI.
 * The AppMetrica public API is thread-safe and dispatches every call to its
 * own executor in call order, so no UI-thread hop is needed. Every method
 * catches Throwable and logs it so that AppMetrica can never crash the game.
 */
public class AppMetricaJNI {

    private static final String TAG = "AppMetricaJNI";

    private static volatile boolean sActivated = false;

    // ---------------------------------------------------------------------
    // Lifecycle
    // ---------------------------------------------------------------------

    /**
     * Activates AppMetrica from the Defold activity (the Application class is
     * not ours). AppMetrica.activate() registers session auto tracking, but the
     * activity is already resumed at this point, so the first session is
     * started manually with resumeSession(); later onPause/onResume are
     * tracked automatically and a repeated resume of the same activity is
     * de-duplicated by the SDK. The SDK watches deeplink opens only on the
     * activity CREATED event, which has already passed, so the launch intent
     * is reported with reportAppOpen(activity) (an intent without data is
     * ignored by the SDK). onNewIntent is not handled.
     *
     * AppMetrica.activate() validates the config synchronously on the calling
     * thread (empty or non-UUID key throws), so the result is known here.
     *
     * @param sessionTimeout seconds, values <= 0 keep the SDK default (10).
     * @param userProfileId  may be null.
     * @return true if AppMetrica is activated.
     */
    public static boolean activate(Activity activity, String apiKey, boolean logs, int sessionTimeout,
                                   boolean crashReporting, boolean dataSendingEnabled, String userProfileId) {
        if (sActivated) {
            Log.w(TAG, "activate: already activated, ignored");
            return true;
        }
        if (!isValidApiKey(apiKey)) {
            Log.e(TAG, "activate: invalid API key '" + apiKey + "', expected a UUID from the AppMetrica app settings");
            return false;
        }
        try {
            AppMetricaConfig.Builder builder = AppMetricaConfig.newConfigBuilder(apiKey)
                .withCrashReporting(crashReporting)
                .withDataSendingEnabled(dataSendingEnabled)
                // Purchases are reported manually via reportRevenue().
                .withRevenueAutoTrackingEnabled(false)
                .withSessionsAutoTrackingEnabled(true);
            if (logs) {
                builder.withLogs();
            }
            if (sessionTimeout > 0) {
                builder.withSessionTimeout(sessionTimeout);
            }
            if (userProfileId != null) {
                builder.withUserProfileID(userProfileId);
            }
            AppMetrica.activate(activity.getApplicationContext(), builder.build());
            sActivated = true;
        } catch (Throwable t) {
            Log.e(TAG, "activate failed", t);
            return false;
        }

        try {
            AppMetrica.resumeSession(activity);
        } catch (Throwable t) {
            Log.e(TAG, "resumeSession failed", t);
        }
        try {
            AppMetrica.reportAppOpen(activity);
        } catch (Throwable t) {
            Log.e(TAG, "reportAppOpen failed", t);
        }
        Log.i(TAG, "activate ok");
        return true;
    }

    // ---------------------------------------------------------------------
    // Events
    // ---------------------------------------------------------------------

    /** @param json JSON object string or null. */
    public static void reportEvent(String name, String json) {
        if (!checkActivated("reportEvent")) return;
        try {
            JSONObject params = parsePayload("reportEvent", json);
            if (params == null) {
                AppMetrica.reportEvent(name);
            } else {
                AppMetrica.reportEvent(name, params.toString());
            }
        } catch (Throwable t) {
            Log.e(TAG, "reportEvent failed", t);
        }
    }

    // ---------------------------------------------------------------------
    // Revenue
    // ---------------------------------------------------------------------

    /**
     * @param quantity         values <= 0 are not sent (SDK default is 1).
     * @param receiptData      Google Play purchase original JSON or null.
     * @param receiptSignature Google Play purchase signature or null.
     * @param payload          JSON string or null.
     */
    public static boolean reportRevenue(String productId, String currency, long priceMicros, int quantity,
                                        String receiptData, String receiptSignature, String payload) {
        if (!checkActivated("reportRevenue")) return false;
        try {
            Revenue.Builder builder = Revenue.newBuilder(priceMicros, Currency.getInstance(currency));
            if (productId != null) {
                builder.withProductID(productId);
            }
            if (quantity > 0) {
                builder.withQuantity(quantity);
            }
            if (receiptData != null || receiptSignature != null) {
                builder.withReceipt(Revenue.Receipt.newBuilder()
                    .withData(receiptData)
                    .withSignature(receiptSignature)
                    .build());
            }
            JSONObject payloadObject = parsePayload("reportRevenue", payload);
            if (payloadObject != null) {
                builder.withPayload(payloadObject.toString());
            }
            AppMetrica.reportRevenue(builder.build());
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "reportRevenue failed", t);
            return false;
        }
    }

    /**
     * @param amount  decimal string in currency units (not micros).
     * @param adType  "interstitial"|"rewarded"|"banner"|"native"|"app_open"|"mrec"|"other" or null.
     * @param payload JSON object string (values become strings) or null.
     */
    public static boolean reportAdRevenue(String amount, String currency, String adType, String adNetwork,
                                          String adUnitId, String adUnitName, String adPlacementId,
                                          String adPlacementName, String precision, String payload) {
        if (!checkActivated("reportAdRevenue")) return false;
        try {
            AdRevenue.Builder builder = AdRevenue.newBuilder(new BigDecimal(amount), Currency.getInstance(currency))
                .withAdNetwork(adNetwork)
                .withAdUnitId(adUnitId)
                .withAdUnitName(adUnitName)
                .withAdPlacementId(adPlacementId)
                .withAdPlacementName(adPlacementName)
                .withPrecision(precision);
            AdType type = toAdType(adType);
            if (type != null) {
                builder.withAdType(type);
            }
            Map<String, String> map = toStringMap(parsePayload("reportAdRevenue", payload));
            if (map != null) {
                builder.withPayload(map);
            }
            AppMetrica.reportAdRevenue(builder.build());
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "reportAdRevenue failed", t);
            return false;
        }
    }

    // ---------------------------------------------------------------------
    // Settings
    // ---------------------------------------------------------------------

    /** @param userProfileId null resets the profile id. */
    public static void setUserProfileId(String userProfileId) {
        if (!checkActivated("setUserProfileId")) return;
        try {
            AppMetrica.setUserProfileID(userProfileId);
        } catch (Throwable t) {
            Log.e(TAG, "setUserProfileId failed", t);
        }
    }

    public static void setDataSendingEnabled(boolean enabled) {
        if (!checkActivated("setDataSendingEnabled")) return;
        try {
            AppMetrica.setDataSendingEnabled(enabled);
        } catch (Throwable t) {
            Log.e(TAG, "setDataSendingEnabled failed", t);
        }
    }

    public static void sendEventsBuffer() {
        if (!checkActivated("sendEventsBuffer")) return;
        try {
            AppMetrica.sendEventsBuffer();
        } catch (Throwable t) {
            Log.e(TAG, "sendEventsBuffer failed", t);
        }
    }

    // ---------------------------------------------------------------------
    // Helpers
    // ---------------------------------------------------------------------

    private static boolean checkActivated(String method) {
        if (!sActivated) {
            Log.w(TAG, method + ": AppMetrica is not activated, call appmetrica.activate() first");
            return false;
        }
        return true;
    }

    // Lua's json.encode() turns an empty table into "[]" or "{}".
    private static boolean isEmptyJson(String json) {
        if (json == null) return true;
        String s = json.trim();
        return s.isEmpty() || s.equals("{}") || s.equals("[]");
    }

    private static AdType toAdType(String adType) {
        if (adType == null) return null;
        switch (adType.toLowerCase(Locale.US)) {
            case "interstitial": return AdType.INTERSTITIAL;
            case "rewarded":     return AdType.REWARDED;
            case "banner":       return AdType.BANNER;
            case "native":       return AdType.NATIVE;
            case "app_open":     return AdType.APP_OPEN;
            case "mrec":         return AdType.MREC;
            case "other":        return AdType.OTHER;
            default:
                Log.w(TAG, "unknown ad type '" + adType + "', using OTHER");
                return AdType.OTHER;
        }
    }

    private static boolean isValidApiKey(String apiKey) {
        // Same check as the SDK's ApiKeyValidator: non-empty and a UUID.
        if (apiKey == null || apiKey.isEmpty()) return false;
        try {
            UUID.fromString(apiKey);
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    // Returns the JSON object, or null if the payload is empty or not a JSON
    // object; in the latter case the report is sent without it.
    private static JSONObject parsePayload(String method, String json) {
        if (isEmptyJson(json)) return null;
        try {
            Object value = new JSONTokener(json).nextValue();
            if (value instanceof JSONObject) {
                return (JSONObject) value;
            }
        } catch (Throwable t) {
            // fall through
        }
        Log.w(TAG, method + ": params/payload is not a JSON object, sending without it: " + json);
        return null;
    }

    private static Map<String, String> toStringMap(JSONObject obj) {
        if (obj == null) return null;
        Map<String, String> map = new HashMap<String, String>();
        Iterator<String> keys = obj.keys();
        while (keys.hasNext()) {
            String key = keys.next();
            Object value = obj.opt(key);
            if (value != null && value != JSONObject.NULL) {
                map.put(key, value.toString());
            }
        }
        return map;
    }
}
