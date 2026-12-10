#if defined(DM_PLATFORM_ANDROID)

#include <jni.h>
#include <stdlib.h>
#include <string.h>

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

    // NewStringUTF expects Modified UTF-8, where characters above U+FFFF are
    // written as a surrogate pair of two 3-byte sequences. The Lua layer has
    // already checked that `s` is valid standard UTF-8 without NUL bytes, so
    // only 4-byte sequences need re-encoding.
    static jstring NewJString(JNIEnv* env, const char* s)
    {
        if (!s)
            return 0;

        size_t len = strlen(s);
        bool has_4byte = false;
        for (size_t i = 0; i < len; ++i)
        {
            if (((unsigned char) s[i] & 0xF8) == 0xF0)
            {
                has_4byte = true;
                break;
            }
        }
        if (!has_4byte)
            return env->NewStringUTF(s);

        // Each 4-byte sequence becomes 6 bytes, so 1.5x is always enough.
        char* buf = (char*) malloc(len + len / 2 + 1);
        if (!buf)
            return 0;
        const unsigned char* p = (const unsigned char*) s;
        char* out = buf;
        while (*p)
        {
            if ((*p & 0xF8) == 0xF0)
            {
                unsigned int cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
                cp -= 0x10000;
                unsigned int units[2] = { 0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF) };
                for (int i = 0; i < 2; ++i)
                {
                    *out++ = (char) (0xE0 | (units[i] >> 12));
                    *out++ = (char) (0x80 | ((units[i] >> 6) & 0x3F));
                    *out++ = (char) (0x80 | (units[i] & 0x3F));
                }
                p += 4;
            }
            else
            {
                *out++ = (char) *p++;
            }
        }
        *out = '\0';
        jstring result = env->NewStringUTF(buf);
        free(buf);
        return result;
    }

    static void DeleteLocalRef(JNIEnv* env, jobject obj)
    {
        if (obj) env->DeleteLocalRef(obj);
    }

    // Returns true (and clears it) if a Java exception is pending: e.g.
    // OutOfMemoryError from NewStringUTF. Calling a Java method with a
    // pending exception is not allowed, so callers bail out.
    static bool CheckException(JNIEnv* env, const char* method)
    {
        if (env->ExceptionCheck())
        {
            dmLogError("appmetrica: Java exception in %s", method);
            env->ExceptionDescribe();
            env->ExceptionClear();
            return true;
        }
        return false;
    }

    // ---------------------------------------------------------------------
    // Lifecycle
    // ---------------------------------------------------------------------

    bool Activate(const char* api_key, const ActivateOptions& options)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return false;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return false;

        jmethodID mid = GetStaticMethod(env, cls, "activate",
            "(Landroid/app/Activity;Ljava/lang/String;ZIZZLjava/lang/String;)Z");
        if (mid == 0) return false;

        jobject activity = thread.GetActivity()->clazz;
        jstring j_api_key = NewJString(env, api_key);
        jstring j_profile = NewJString(env, options.m_UserProfileId);
        jboolean ok = JNI_FALSE;
        if (!CheckException(env, "activate (strings)"))
        {
            ok = env->CallStaticBooleanMethod(cls, mid, activity, j_api_key,
                options.m_Logs ? JNI_TRUE : JNI_FALSE,
                (jint) options.m_SessionTimeout,
                options.m_CrashReporting ? JNI_TRUE : JNI_FALSE,
                options.m_DataSendingEnabled ? JNI_TRUE : JNI_FALSE,
                j_profile);
            if (CheckException(env, "activate"))
                ok = JNI_FALSE;
        }
        DeleteLocalRef(env, j_api_key);
        DeleteLocalRef(env, j_profile);
        return ok == JNI_TRUE;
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
        if (!CheckException(env, "reportEvent (strings)"))
        {
            env->CallStaticVoidMethod(cls, mid, j_name, j_json);
            CheckException(env, "reportEvent");
        }
        DeleteLocalRef(env, j_name);
        DeleteLocalRef(env, j_json);
    }

    // ---------------------------------------------------------------------
    // Revenue
    // ---------------------------------------------------------------------

    bool ReportRevenue(const RevenueInfo& revenue)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return false;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return false;

        jmethodID mid = GetStaticMethod(env, cls, "reportRevenue",
            "(Ljava/lang/String;Ljava/lang/String;JILjava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z");
        if (mid == 0) return false;

        jstring j_product   = NewJString(env, revenue.m_ProductId);
        jstring j_currency  = NewJString(env, revenue.m_Currency);
        jstring j_data      = NewJString(env, revenue.m_ReceiptData);
        jstring j_signature = NewJString(env, revenue.m_ReceiptSignature);
        jstring j_payload   = NewJString(env, revenue.m_Payload);
        jboolean ok = JNI_FALSE;
        if (!CheckException(env, "reportRevenue (strings)"))
        {
            ok = env->CallStaticBooleanMethod(cls, mid, j_product, j_currency, (jlong) revenue.m_PriceMicros,
                                              (jint) revenue.m_Quantity, j_data, j_signature, j_payload);
            if (CheckException(env, "reportRevenue"))
                ok = JNI_FALSE;
        }
        DeleteLocalRef(env, j_product);
        DeleteLocalRef(env, j_currency);
        DeleteLocalRef(env, j_data);
        DeleteLocalRef(env, j_signature);
        DeleteLocalRef(env, j_payload);
        return ok == JNI_TRUE;
    }

    bool ReportAdRevenue(const AdRevenueInfo& ad_revenue)
    {
        dmAndroid::ThreadAttacher thread;
        JNIEnv* env = thread.GetEnv();
        if (!env) return false;

        jclass cls = GetAppMetricaClass(env);
        if (cls == 0) return false;

        jmethodID mid = GetStaticMethod(env, cls, "reportAdRevenue",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
            "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z");
        if (mid == 0) return false;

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
        jboolean ok = JNI_FALSE;
        if (!CheckException(env, "reportAdRevenue (strings)"))
        {
            ok = env->CallStaticBooleanMethod(cls, mid, j_amount, j_currency, j_ad_type, j_ad_network,
                                              j_ad_unit_id, j_ad_unit_name, j_placement_id, j_placement_name,
                                              j_precision, j_payload);
            if (CheckException(env, "reportAdRevenue"))
                ok = JNI_FALSE;
        }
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
        return ok == JNI_TRUE;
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
        if (!CheckException(env, "setUserProfileId (strings)"))
        {
            env->CallStaticVoidMethod(cls, mid, j_id);
            CheckException(env, "setUserProfileId");
        }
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
