#if defined(DM_PLATFORM_ANDROID)

#include <jni.h>

#include <dmsdk/sdk.h>
#include <dmsdk/dlib/android.h>

#include "appmetrica_private.h"

// JNI bridge to com/defold/appmetrica/AppMetricaJNI.
//
// The helper class stays loaded as long as the application classloader
// does, so we cache a global reference the first time we need it.

namespace dmAppMetrica
{
    static const char* APPMETRICA_JNI_CLASS = "com.defold.appmetrica.AppMetricaJNI";

    static jclass g_AppMetricaJNIClass = 0;

    static jclass GetAppMetricaClass(JNIEnv* env)
    {
        if (g_AppMetricaJNIClass == 0)
        {
            jclass local = dmAndroid::LoadClass(env, APPMETRICA_JNI_CLASS);
            if (local == 0)
            {
                dmLogError("appmetrica: failed to load %s - is AppMetricaJNI.java compiled into the apk?", APPMETRICA_JNI_CLASS);
                env->ExceptionClear();
                return 0;
            }
            g_AppMetricaJNIClass = (jclass) env->NewGlobalRef(local);
            env->DeleteLocalRef(local);
        }
        return g_AppMetricaJNIClass;
    }

    static jmethodID GetStaticMethod(JNIEnv* env, jclass cls, const char* name, const char* sig)
    {
        jmethodID mid = env->GetStaticMethodID(cls, name, sig);
        if (mid == 0)
        {
            dmLogError("appmetrica: method %s%s not found on %s", name, sig, APPMETRICA_JNI_CLASS);
            env->ExceptionClear();
        }
        return mid;
    }

    // Null C string -> null Java string.
    static jstring NewJString(JNIEnv* env, const char* s)
    {
        return s ? env->NewStringUTF(s) : 0;
    }

    static void DeleteLocalRef(JNIEnv* env, jobject obj)
    {
        if (obj) env->DeleteLocalRef(obj);
    }

    // The Java side catches Throwable itself; this is a last resort so a
    // pending exception never leaks back into the engine.
    static void CheckException(JNIEnv* env, const char* method)
    {
        if (env->ExceptionCheck())
        {
            dmLogError("appmetrica: Java exception in %s", method);
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
    }

    // ---------------------------------------------------------------------
    // Lifecycle
    // ---------------------------------------------------------------------

    void Activate(const char* api_key, const ActivateOptions& options)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "activate",
            "(Landroid/app/Activity;Ljava/lang/String;ZIZZZLjava/lang/String;)V");
        if (mid == 0) return;

        jobject activity = thread.GetActivity()->clazz;
        jstring j_api_key = NewJString(env, api_key);
        jstring j_profile = NewJString(env, options.m_UserProfileId);
        env->CallStaticVoidMethod(cls, mid, activity, j_api_key,
            options.m_Logs ? JNI_TRUE : JNI_FALSE,
            (jint) options.m_SessionTimeout,
            options.m_CrashReporting ? JNI_TRUE : JNI_FALSE,
            options.m_LocationTracking ? JNI_TRUE : JNI_FALSE,
            options.m_DataSendingEnabled ? JNI_TRUE : JNI_FALSE,
            j_profile);
        CheckException(env, "activate");
        DeleteLocalRef(env, j_api_key);
        DeleteLocalRef(env, j_profile);
    }

    // ---------------------------------------------------------------------
    // Events
    // ---------------------------------------------------------------------

    void ReportEvent(const char* name, const char* json)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "reportEvent", "(Ljava/lang/String;Ljava/lang/String;)V");
        if (mid == 0) return;

        jstring j_name = NewJString(env, name);
        jstring j_json = NewJString(env, json);
        env->CallStaticVoidMethod(cls, mid, j_name, j_json);
        CheckException(env, "reportEvent");
        DeleteLocalRef(env, j_name);
        DeleteLocalRef(env, j_json);
    }

    // ---------------------------------------------------------------------
    // Revenue
    // ---------------------------------------------------------------------

    void ReportRevenue(const RevenueInfo& revenue)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "reportRevenue",
            "(Ljava/lang/String;Ljava/lang/String;JILjava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
        if (mid == 0) return;

        jstring j_product   = NewJString(env, revenue.m_ProductId);
        jstring j_currency  = NewJString(env, revenue.m_Currency);
        jstring j_data      = NewJString(env, revenue.m_ReceiptData);
        jstring j_signature = NewJString(env, revenue.m_ReceiptSignature);
        jstring j_payload   = NewJString(env, revenue.m_Payload);
        env->CallStaticVoidMethod(cls, mid, j_product, j_currency, (jlong) revenue.m_PriceMicros,
                                  (jint) revenue.m_Quantity, j_data, j_signature, j_payload);
        CheckException(env, "reportRevenue");
        DeleteLocalRef(env, j_product);
        DeleteLocalRef(env, j_currency);
        DeleteLocalRef(env, j_data);
        DeleteLocalRef(env, j_signature);
        DeleteLocalRef(env, j_payload);
    }

    void ReportAdRevenue(const AdRevenueInfo& ad_revenue)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "reportAdRevenue",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
            "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
        if (mid == 0) return;

        jstring j_amount         = NewJString(env, ad_revenue.m_Amount);
        jstring j_currency       = NewJString(env, ad_revenue.m_Currency);
        jstring j_ad_type        = NewJString(env, ad_revenue.m_AdType);
        jstring j_ad_network     = NewJString(env, ad_revenue.m_AdNetwork);
        jstring j_ad_unit_id     = NewJString(env, ad_revenue.m_AdUnitId);
        jstring j_ad_unit_name   = NewJString(env, ad_revenue.m_AdUnitName);
        jstring j_placement_id   = NewJString(env, ad_revenue.m_AdPlacementId);
        jstring j_placement_name = NewJString(env, ad_revenue.m_AdPlacementName);
        jstring j_precision      = NewJString(env, ad_revenue.m_Precision);
        jstring j_payload        = NewJString(env, ad_revenue.m_Payload);
        env->CallStaticVoidMethod(cls, mid, j_amount, j_currency, j_ad_type, j_ad_network,
                                  j_ad_unit_id, j_ad_unit_name, j_placement_id, j_placement_name,
                                  j_precision, j_payload);
        CheckException(env, "reportAdRevenue");
        DeleteLocalRef(env, j_amount);
        DeleteLocalRef(env, j_currency);
        DeleteLocalRef(env, j_ad_type);
        DeleteLocalRef(env, j_ad_network);
        DeleteLocalRef(env, j_ad_unit_id);
        DeleteLocalRef(env, j_ad_unit_name);
        DeleteLocalRef(env, j_placement_id);
        DeleteLocalRef(env, j_placement_name);
        DeleteLocalRef(env, j_precision);
        DeleteLocalRef(env, j_payload);
    }

    // ---------------------------------------------------------------------
    // Settings
    // ---------------------------------------------------------------------

    void SetUserProfileId(const char* user_profile_id)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "setUserProfileId", "(Ljava/lang/String;)V");
        if (mid == 0) return;

        jstring j_id = NewJString(env, user_profile_id);
        env->CallStaticVoidMethod(cls, mid, j_id);
        CheckException(env, "setUserProfileId");
        DeleteLocalRef(env, j_id);
    }

    void SetDataSendingEnabled(bool enabled)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "setDataSendingEnabled", "(Z)V");
        if (mid == 0) return;

        env->CallStaticVoidMethod(cls, mid, enabled ? JNI_TRUE : JNI_FALSE);
        CheckException(env, "setDataSendingEnabled");
    }

    void SendEventsBuffer()
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return;

        jmethodID mid = GetStaticMethod(env, cls, "sendEventsBuffer", "()V");
        if (mid == 0) return;

        env->CallStaticVoidMethod(cls, mid);
        CheckException(env, "sendEventsBuffer");
    }
}

#endif // DM_PLATFORM_ANDROID
