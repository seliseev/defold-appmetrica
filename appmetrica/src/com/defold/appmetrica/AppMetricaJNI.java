package com.defold.appmetrica;

import android.app.Activity;
import android.util.Log;

import io.appmetrica.analytics.AdRevenue;
import io.appmetrica.analytics.AdType;
import io.appmetrica.analytics.AppMetrica;
import io.appmetrica.analytics.AppMetricaConfig;
import io.appmetrica.analytics.Revenue;

import org.json.JSONObject;

import java.math.BigDecimal;
import java.util.Currency;
import java.util.HashMap;
import java.util.Iterator;
import java.util.Locale;
import java.util.Map;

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
     * not ours). Session auto tracking is registered by activate(), but the
     * activity is already resumed at this point, so the first session is
     * started manually with resumeSession(). Later onPause/onResume are
     * tracked automatically; repeated resumes of the same activity are
     * de-duplicated by the SDK.
     *
     * @param sessionTimeout seconds, values <= 0 keep the SDK default (10).
     * @param userProfileId  may be null.
     */
    public static void activate(Activity activity, String apiKey, boolean logs, int sessionTimeout,
                                boolean crashReporting, boolean locationTracking,
                                boolean dataSendingEnabled, String userProfileId) {
        if (sActivated) {
            Log.w(TAG, "activate: already activated, ignored");
            return;
        }
        try {
            AppMetricaConfig.Builder builder = AppMetricaConfig.newConfigBuilder(apiKey)
                .withCrashReporting(crashReporting)
                .withLocationTracking(locationTracking)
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
            AppMetrica.resumeSession(activity);
            sActivated = true;
            Log.d(TAG, "activate ok");
        } catch (Throwable t) {
            Log.e(TAG, "activate failed", t);
        }
    }

    // ---------------------------------------------------------------------
    // Events
    // ---------------------------------------------------------------------

    /** @param json JSON object string or null. */
    public static void reportEvent(String name, String json) {
        if (!checkActivated("reportEvent")) return;
        try {
            if (isEmptyJson(json)) {
                AppMetrica.reportEvent(name);
            } else {
                AppMetrica.reportEvent(name, json);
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
    public static void reportRevenue(String productId, String currency, long priceMicros, int quantity,
                                     String receiptData, String receiptSignature, String payload) {
        if (!checkActivated("reportRevenue")) return;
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
            if (!isEmptyJson(payload)) {
                builder.withPayload(payload);
            }
            AppMetrica.reportRevenue(builder.build());
        } catch (Throwable t) {
            Log.e(TAG, "reportRevenue failed", t);
        }
    }

    /**
     * @param amount  decimal string in currency units (not micros).
     * @param adType  "interstitial"|"rewarded"|"banner"|"native"|"app_open"|"mrec"|"other" or null.
     * @param payload JSON object string (values become strings) or null.
     */
    public static void reportAdRevenue(String amount, String currency, String adType, String adNetwork,
                                       String adUnitId, String adUnitName, String adPlacementId,
                                       String adPlacementName, String precision, String payload) {
        if (!checkActivated("reportAdRevenue")) return;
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
            Map<String, String> map = jsonToStringMap(payload);
            if (map != null) {
                builder.withPayload(map);
            }
            AppMetrica.reportAdRevenue(builder.build());
        } catch (Throwable t) {
            Log.e(TAG, "reportAdRevenue failed", t);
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

    private static Map<String, String> jsonToStringMap(String json) throws Exception {
        if (isEmptyJson(json)) return null;
        JSONObject obj = new JSONObject(json);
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
