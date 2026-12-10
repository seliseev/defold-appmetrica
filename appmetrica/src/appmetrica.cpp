// appmetrica.cpp
// Lua bindings for the AppMetrica (Yandex) analytics SDK.
//
// On Android this module forwards every call to com.defold.appmetrica.AppMetricaJNI
// via the JNI bridge in appmetrica_android.cpp. On every other platform the
// extension is still declared (so the game builds) but the Lua module is not
// registered: game code should check `if appmetrica then ... end`.
// iOS support can be added later by implementing the same dmAppMetrica API.

#define LIB_NAME "AppMetricaExt"
#define MODULE_NAME "appmetrica"

#include <dmsdk/sdk.h>

#if defined(DM_PLATFORM_ANDROID)

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "appmetrica_private.h"

// ---------------------------------------------------------------------
// Validation helpers
// ---------------------------------------------------------------------

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF and
// no NUL bytes (a Lua string with an embedded NUL would be cut by JNI).
static bool IsValidUtf8(const char* s, size_t len)
{
    const unsigned char* p = (const unsigned char*) s;
    const unsigned char* end = p + len;
    while (p < end)
    {
        unsigned char c = *p;
        if (c == 0)
            return false;
        if (c < 0x80)
        {
            ++p;
            continue;
        }
        int n;
        uint32_t cp;
        if ((c & 0xE0) == 0xC0)      { n = 1; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; }
        else return false;
        if (end - p <= n)
            return false;
        for (int i = 1; i <= n; ++i)
        {
            if ((p[i] & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (p[i] & 0x3F);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000))
            return false; // overlong
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        p += n + 1;
    }
    return true;
}

// Returns the string at `idx` (must be a string) after UTF-8 validation.
static const char* CheckUtf8String(lua_State* L, int idx, const char* field)
{
    size_t len = 0;
    const char* s = lua_tolstring(L, idx, &len);
    if (!IsValidUtf8(s, len))
        luaL_error(L, "%s: '%s' is not a valid UTF-8 string (or contains a NUL byte)", MODULE_NAME, field);
    return s;
}

// Checks that `value` is an integer within [min, max]. Done on lua_Number
// before any cast, so out-of-range values never reach an integer conversion.
static lua_Number CheckIntegerRange(lua_State* L, lua_Number value, const char* field, double min, double max)
{
    // lua_pushfstring does not support precision modifiers, format here
    char msg[256];
    if (!isfinite(value) || floor(value) != value)
    {
        snprintf(msg, sizeof(msg), "%s: '%s' must be an integer, got %.17g", MODULE_NAME, field, value);
        luaL_error(L, "%s", msg);
    }
    if (value < min || value > max)
    {
        snprintf(msg, sizeof(msg), "%s: '%s' is out of range [%.0f, %.0f], got %.17g", MODULE_NAME, field, min, max, value);
        luaL_error(L, "%s", msg);
    }
    return value;
}

// ISO 4217-like code: exactly 3 Latin letters, upper-cased into `out`.
static void CheckCurrency(lua_State* L, const char* s, const char* field, char out[4])
{
    if (!s)
        luaL_error(L, "%s: '%s' is required", MODULE_NAME, field);
    for (int i = 0; i < 3; ++i)
    {
        char c = s[i];
        if (c >= 'a' && c <= 'z')
            c = (char) (c - 'a' + 'A');
        if (c < 'A' || c > 'Z')
            luaL_error(L, "%s: '%s' must be 3 Latin letters, got '%s'", MODULE_NAME, field, s);
        out[i] = c;
    }
    if (s[3] != '\0')
        luaL_error(L, "%s: '%s' must be 3 Latin letters, got '%s'", MODULE_NAME, field, s);
    out[3] = '\0';
}

// Decimal number as accepted by java.math.BigDecimal(String):
// [+-]digits[.digits][(e|E)[+-]digits], at least one digit in the mantissa.
static bool IsDecimalString(const char* s)
{
    const char* p = s;
    if (*p == '+' || *p == '-') ++p;
    int digits = 0;
    while (*p >= '0' && *p <= '9') { ++p; ++digits; }
    if (*p == '.')
    {
        ++p;
        while (*p >= '0' && *p <= '9') { ++p; ++digits; }
    }
    if (digits == 0)
        return false;
    if (*p == 'e' || *p == 'E')
    {
        ++p;
        if (*p == '+' || *p == '-') ++p;
        int exp_digits = 0;
        while (*p >= '0' && *p <= '9') { ++p; ++exp_digits; }
        if (exp_digits == 0)
            return false;
    }
    return *p == '\0';
}

// ---------------------------------------------------------------------
// Table field helpers
// ---------------------------------------------------------------------

// Reads an optional field of the table at `idx`. The value is left on the
// stack, so string pointers stay valid until the caller restores the stack.

static const char* GetOptStringField(lua_State* L, int idx, const char* key)
{
    lua_getfield(L, idx, key);
    int type = lua_type(L, -1);
    if (type == LUA_TNIL)
        return 0;
    if (type != LUA_TSTRING)
        luaL_error(L, "%s: field '%s' must be a string, got %s", MODULE_NAME, key, lua_typename(L, type));
    return CheckUtf8String(L, -1, key);
}

static bool GetOptBoolField(lua_State* L, int idx, const char* key, bool default_value)
{
    lua_getfield(L, idx, key);
    int type = lua_type(L, -1);
    if (type != LUA_TNIL && type != LUA_TBOOLEAN)
        luaL_error(L, "%s: field '%s' must be a boolean, got %s", MODULE_NAME, key, lua_typename(L, type));
    bool value = type == LUA_TNIL ? default_value : lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return value;
}

static bool GetOptIntegerField(lua_State* L, int idx, const char* key, double min, double max, lua_Number* out)
{
    lua_getfield(L, idx, key);
    int type = lua_type(L, -1);
    if (type == LUA_TNIL)
    {
        lua_pop(L, 1);
        return false;
    }
    if (type != LUA_TNUMBER)
        luaL_error(L, "%s: field '%s' must be a number, got %s", MODULE_NAME, key, lua_typename(L, type));
    lua_Number value = lua_tonumber(L, -1);
    lua_pop(L, 1);
    *out = CheckIntegerRange(L, value, key, min, max);
    return true;
}

// Calls json.encode(value at idx). On success pushes the JSON string and
// returns it; on failure pushes the error message and returns 0.
static const char* PushJsonEncode(lua_State* L, int idx)
{
    lua_getglobal(L, "json");
    if (lua_istable(L, -1))
        lua_getfield(L, -1, "encode");
    else
        lua_pushnil(L);
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1))
    {
        lua_pop(L, 1);
        lua_pushstring(L, "json.encode is not available");
        return 0;
    }
    lua_pushvalue(L, idx);
    if (lua_pcall(L, 1, 1, 0) != 0)
        return 0;
    return lua_tostring(L, -1);
}

// Event params: table (encoded with json.encode), ready JSON string or nil.
// Errors are argument errors. Pushes exactly one value (string or nil).
static const char* PushParamsJson(lua_State* L, int idx)
{
    if (idx < 0)
        idx = lua_gettop(L) + idx + 1;
    int type = lua_type(L, idx);
    if (type == LUA_TNIL || type == LUA_TNONE)
    {
        lua_pushnil(L);
        return 0;
    }
    if (type == LUA_TSTRING)
    {
        lua_pushvalue(L, idx);
        return CheckUtf8String(L, -1, "params");
    }
    if (type != LUA_TTABLE)
        luaL_error(L, "%s: 'params' must be a table, a JSON string or nil, got %s", MODULE_NAME, lua_typename(L, type));
    const char* json = PushJsonEncode(L, idx);
    if (!json)
        luaL_error(L, "%s: failed to encode 'params' to JSON: %s", MODULE_NAME, lua_tostring(L, -1));
    return CheckUtf8String(L, -1, "params");
}

// Payload of revenue/ad revenue: table, JSON object string or nil. An invalid
// payload must not drop the whole report: it is logged and replaced with nil.
// The Java side also drops a payload that is not a JSON object.
// Pushes exactly one value (string or nil).
static const char* PushPayloadJson(lua_State* L, int idx, const char* method)
{
    if (idx < 0)
        idx = lua_gettop(L) + idx + 1;
    int type = lua_type(L, idx);
    const char* json = 0;
    if (type == LUA_TSTRING)
    {
        lua_pushvalue(L, idx);
        json = lua_tostring(L, -1);
    }
    else if (type == LUA_TTABLE)
    {
        json = PushJsonEncode(L, idx);
        if (!json)
            dmLogWarning("%s.%s: failed to encode 'payload' to JSON (%s), sending without payload",
                         MODULE_NAME, method, lua_tostring(L, -1));
    }
    else
    {
        lua_pushnil(L);
        if (type != LUA_TNIL)
            dmLogWarning("%s.%s: 'payload' must be a table or a JSON string, got %s; sending without payload",
                         MODULE_NAME, method, lua_typename(L, type));
        return 0;
    }

    if (json)
    {
        size_t len = 0;
        lua_tolstring(L, -1, &len);
        if (IsValidUtf8(json, len))
            return json;
        dmLogWarning("%s.%s: 'payload' is not valid UTF-8, sending without payload", MODULE_NAME, method);
    }
    lua_pop(L, 1);
    lua_pushnil(L);
    return 0;
}

// ---------------------------------------------------------------------
// Lua API
// ---------------------------------------------------------------------

// ok = appmetrica.activate(api_key, [options])
static int AppMetrica_Activate(lua_State* L)
{
    int top = lua_gettop(L);
    luaL_checktype(L, 1, LUA_TSTRING);
    const char* api_key = CheckUtf8String(L, 1, "api_key");

    dmAppMetrica::ActivateOptions options;
    options.m_Logs               = false;
    options.m_SessionTimeout     = 0;
    options.m_CrashReporting     = true;
    options.m_DataSendingEnabled = true;
    options.m_UserProfileId      = 0;

    // Unknown keys (e.g. the removed location_tracking) are ignored.
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        options.m_Logs               = GetOptBoolField(L, 2, "logs", options.m_Logs);
        options.m_CrashReporting     = GetOptBoolField(L, 2, "crash_reporting", options.m_CrashReporting);
        options.m_DataSendingEnabled = GetOptBoolField(L, 2, "data_sending_enabled", options.m_DataSendingEnabled);

        lua_Number timeout;
        if (GetOptIntegerField(L, 2, "session_timeout", 1, INT32_MAX, &timeout))
            options.m_SessionTimeout = (int) timeout;

        options.m_UserProfileId = GetOptStringField(L, 2, "user_profile_id");
    }

    bool ok = dmAppMetrica::Activate(api_key, options);
    lua_settop(L, top);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

// appmetrica.report_event(name, [params])
static int AppMetrica_ReportEvent(lua_State* L)
{
    int top = lua_gettop(L);
    luaL_checktype(L, 1, LUA_TSTRING);
    const char* name = CheckUtf8String(L, 1, "name");
    const char* json = PushParamsJson(L, 2);
    dmAppMetrica::ReportEvent(name, json);
    lua_settop(L, top);
    return 0;
}

// appmetrica.report_revenue(revenue)
static int AppMetrica_ReportRevenue(lua_State* L)
{
    int top = lua_gettop(L);
    luaL_checktype(L, 1, LUA_TTABLE);

    dmAppMetrica::RevenueInfo info;

    // int64 range; 2^63 itself is not representable as int64
    lua_Number price_micros;
    if (!GetOptIntegerField(L, 1, "price_micros", -9223372036854774784.0, 9223372036854774784.0, &price_micros))
        return luaL_error(L, "%s.report_revenue: field 'price_micros' is required", MODULE_NAME);
    info.m_PriceMicros = (int64_t) price_micros;

    lua_Number quantity = 1;
    GetOptIntegerField(L, 1, "quantity", 1, INT32_MAX, &quantity);
    info.m_Quantity = (int) quantity;

    char currency[4];
    CheckCurrency(L, GetOptStringField(L, 1, "currency"), "currency", currency);
    info.m_Currency = currency;

    info.m_ProductId        = GetOptStringField(L, 1, "product_id");
    info.m_ReceiptData      = GetOptStringField(L, 1, "receipt_data");
    info.m_ReceiptSignature = GetOptStringField(L, 1, "receipt_signature");

    lua_getfield(L, 1, "payload");
    info.m_Payload = PushPayloadJson(L, -1, "report_revenue");

    if (!dmAppMetrica::ReportRevenue(info))
        dmLogWarning("%s.report_revenue: not sent, see logcat (tag AppMetricaJNI)", MODULE_NAME);
    lua_settop(L, top);
    return 0;
}

static const char* AD_TYPES[] = { "interstitial", "rewarded", "banner", "native", "app_open", "mrec", "other", 0 };

// appmetrica.report_ad_revenue(ad_revenue)
static int AppMetrica_ReportAdRevenue(lua_State* L)
{
    int top = lua_gettop(L);
    luaL_checktype(L, 1, LUA_TTABLE);

    dmAppMetrica::AdRevenueInfo info;

    // amount: finite number (formatted without float noise) or decimal string
    char amount_buf[64];
    lua_getfield(L, 1, "amount");
    int amount_type = lua_type(L, -1);
    if (amount_type == LUA_TNUMBER)
    {
        lua_Number value = lua_tonumber(L, -1);
        if (!isfinite(value))
            return luaL_error(L, "%s.report_ad_revenue: field 'amount' must be finite", MODULE_NAME);
        // %.15g of a finite double always fits into 64 bytes
        snprintf(amount_buf, sizeof(amount_buf), "%.15g", value);
        info.m_Amount = amount_buf;
    }
    else if (amount_type == LUA_TSTRING)
    {
        // kept on the stack until lua_settop, no copy and no truncation
        info.m_Amount = lua_tostring(L, -1);
        if (!IsDecimalString(info.m_Amount))
            return luaL_error(L, "%s.report_ad_revenue: field 'amount' is not a decimal number: '%s'",
                              MODULE_NAME, info.m_Amount);
    }
    else
    {
        return luaL_error(L, "%s.report_ad_revenue: field 'amount' must be a number or a string, got %s",
                          MODULE_NAME, lua_typename(L, amount_type));
    }

    char currency[4];
    CheckCurrency(L, GetOptStringField(L, 1, "currency"), "currency", currency);
    info.m_Currency = currency;

    info.m_AdType = GetOptStringField(L, 1, "ad_type");
    if (info.m_AdType)
    {
        bool known = false;
        for (int i = 0; AD_TYPES[i]; ++i)
            known = known || strcmp(AD_TYPES[i], info.m_AdType) == 0;
        if (!known)
            return luaL_error(L, "%s.report_ad_revenue: unknown ad_type '%s'", MODULE_NAME, info.m_AdType);
    }

    info.m_AdNetwork       = GetOptStringField(L, 1, "ad_network");
    info.m_AdUnitId        = GetOptStringField(L, 1, "ad_unit_id");
    info.m_AdUnitName      = GetOptStringField(L, 1, "ad_unit_name");
    info.m_AdPlacementId   = GetOptStringField(L, 1, "ad_placement_id");
    info.m_AdPlacementName = GetOptStringField(L, 1, "ad_placement_name");
    info.m_Precision       = GetOptStringField(L, 1, "precision");

    lua_getfield(L, 1, "payload");
    info.m_Payload = PushPayloadJson(L, -1, "report_ad_revenue");

    if (!dmAppMetrica::ReportAdRevenue(info))
        dmLogWarning("%s.report_ad_revenue: not sent, see logcat (tag AppMetricaJNI)", MODULE_NAME);
    lua_settop(L, top);
    return 0;
}

// appmetrica.set_user_profile_id(id) - nil resets the id
static int AppMetrica_SetUserProfileId(lua_State* L)
{
    int top = lua_gettop(L);
    const char* id = 0;
    if (!lua_isnoneornil(L, 1))
    {
        luaL_checktype(L, 1, LUA_TSTRING);
        id = CheckUtf8String(L, 1, "id");
    }
    dmAppMetrica::SetUserProfileId(id);
    lua_settop(L, top);
    return 0;
}

// appmetrica.set_data_sending_enabled(enabled)
static int AppMetrica_SetDataSendingEnabled(lua_State* L)
{
    DM_LUA_STACK_CHECK(L, 0);
    luaL_checktype(L, 1, LUA_TBOOLEAN);
    dmAppMetrica::SetDataSendingEnabled(lua_toboolean(L, 1) != 0);
    return 0;
}

// appmetrica.send_events_buffer()
static int AppMetrica_SendEventsBuffer(lua_State* L)
{
    DM_LUA_STACK_CHECK(L, 0);
    dmAppMetrica::SendEventsBuffer();
    return 0;
}

// ---------------------------------------------------------------------
// Lua registration
// ---------------------------------------------------------------------

static const luaL_reg Module_methods[] =
{
    {"activate",                 AppMetrica_Activate},
    {"report_event",             AppMetrica_ReportEvent},
    {"report_revenue",           AppMetrica_ReportRevenue},
    {"report_ad_revenue",        AppMetrica_ReportAdRevenue},
    {"set_user_profile_id",      AppMetrica_SetUserProfileId},
    {"set_data_sending_enabled", AppMetrica_SetDataSendingEnabled},
    {"send_events_buffer",       AppMetrica_SendEventsBuffer},
    {0, 0}
};

static void LuaInit(lua_State* L)
{
    DM_LUA_STACK_CHECK(L, 0);
    luaL_register(L, MODULE_NAME, Module_methods);
    lua_pop(L, 1);
}

#endif // DM_PLATFORM_ANDROID

// ---------------------------------------------------------------------
// Extension entry points
// ---------------------------------------------------------------------

static dmExtension::Result AppInitializeAppMetrica(dmExtension::AppParams* params)
{
    return dmExtension::RESULT_OK;
}

static dmExtension::Result InitializeAppMetrica(dmExtension::Params* params)
{
#if defined(DM_PLATFORM_ANDROID)
    LuaInit(params->m_L);
    dmLogInfo("Registered extension %s", MODULE_NAME);
#endif
    return dmExtension::RESULT_OK;
}

static dmExtension::Result AppFinalizeAppMetrica(dmExtension::AppParams* params)
{
    return dmExtension::RESULT_OK;
}

static dmExtension::Result FinalizeAppMetrica(dmExtension::Params* params)
{
    return dmExtension::RESULT_OK;
}

// DM_DECLARE_EXTENSION(symbol, name, app_init, app_final, init, update, on_event, final)
// The symbol must match ext.manifest `name`.
DM_DECLARE_EXTENSION(AppMetricaExt, LIB_NAME,
    AppInitializeAppMetrica, AppFinalizeAppMetrica,
    InitializeAppMetrica, 0, 0, FinalizeAppMetrica)
