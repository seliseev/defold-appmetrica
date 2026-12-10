#ifndef DEFOLD_APPMETRICA_PRIVATE_H
#define DEFOLD_APPMETRICA_PRIVATE_H

#if defined(DM_PLATFORM_ANDROID)

#include <stdint.h>

namespace dmAppMetrica
{
    // Implemented in appmetrica_android.cpp. Every const char* is valid
    // UTF-8 (checked by the Lua layer) and may be null (passed to Java as
    // null) unless stated otherwise.

    struct ActivateOptions
    {
        bool        m_Logs;
        int         m_SessionTimeout;       // <= 0: SDK default
        bool        m_CrashReporting;
        bool        m_DataSendingEnabled;
        const char* m_UserProfileId;
    };

    // Returns false if activation failed (invalid key, SDK exception).
    bool Activate(const char* api_key, const ActivateOptions& options);

    // json: JSON object string or null
    void ReportEvent(const char* name, const char* json);

    struct RevenueInfo
    {
        const char* m_ProductId;
        const char* m_Currency;             // 3 upper-case letters
        int64_t     m_PriceMicros;
        int         m_Quantity;             // <= 0: not sent
        const char* m_ReceiptData;
        const char* m_ReceiptSignature;
        const char* m_Payload;              // JSON string
    };

    // Returns false if the report was not sent.
    bool ReportRevenue(const RevenueInfo& revenue);

    struct AdRevenueInfo
    {
        const char* m_Amount;               // decimal string, not null
        const char* m_Currency;             // 3 upper-case letters
        const char* m_AdType;
        const char* m_AdNetwork;
        const char* m_AdUnitId;
        const char* m_AdUnitName;
        const char* m_AdPlacementId;
        const char* m_AdPlacementName;
        const char* m_Precision;
        const char* m_Payload;              // JSON object string
    };

    bool ReportAdRevenue(const AdRevenueInfo& ad_revenue);

    void SetUserProfileId(const char* user_profile_id);
    void SetDataSendingEnabled(bool enabled);
    void SendEventsBuffer();
}

#endif // DM_PLATFORM_ANDROID

#endif
