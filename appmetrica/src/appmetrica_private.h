#ifndef DEFOLD_APPMETRICA_PRIVATE_H
#define DEFOLD_APPMETRICA_PRIVATE_H

#if defined(DM_PLATFORM_ANDROID)

#include <stdint.h>

namespace dmAppMetrica
{
    // Implemented in appmetrica_android.cpp. Every const char* may be null
    // (passed to Java as null) unless stated otherwise.

    struct ActivateOptions
    {
        bool        m_Logs;
        int         m_SessionTimeout;       // <= 0: SDK default
        bool        m_CrashReporting;
        bool        m_LocationTracking;
        bool        m_DataSendingEnabled;
        const char* m_UserProfileId;
    };

    void Activate(const char* api_key, const ActivateOptions& options);

    // json: JSON object string or null
    void ReportEvent(const char* name, const char* json);

    struct RevenueInfo
    {
        const char* m_ProductId;
        const char* m_Currency;             // not null
        int64_t     m_PriceMicros;
        int         m_Quantity;             // <= 0: not sent
        const char* m_ReceiptData;
        const char* m_ReceiptSignature;
        const char* m_Payload;              // JSON string
    };

    void ReportRevenue(const RevenueInfo& revenue);

    struct AdRevenueInfo
    {
        const char* m_Amount;               // decimal string, not null
        const char* m_Currency;             // not null
        const char* m_AdType;
        const char* m_AdNetwork;
        const char* m_AdUnitId;
        const char* m_AdUnitName;
        const char* m_AdPlacementId;
        const char* m_AdPlacementName;
        const char* m_Precision;
        const char* m_Payload;              // JSON object string
    };

    void ReportAdRevenue(const AdRevenueInfo& ad_revenue);

    void SetUserProfileId(const char* user_profile_id);
    void SetDataSendingEnabled(bool enabled);
    void SendEventsBuffer();
}

#endif // DM_PLATFORM_ANDROID

#endif
