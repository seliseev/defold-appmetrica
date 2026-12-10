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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "appmetrica_private.h"

// ---------------------------------------------------------------------
// Internal helpers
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
    return lua_tostring(L, -1);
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

static bool GetOptIntegerField(lua_State* L, int idx, const char* key, lua_Number* out)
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
    if (floor(value) != value)
        luaL_error(L, "%s: field '%s' must be an integer, got %f", MODULE_NAME, key, value);
    *out = value;
    return true;
}

// Encodes the value at `idx` with the built-in json.encode. Strings are passed
// through as-is (treated as ready JSON), nil gives null. The result is pushed
// on the stack (string or nil) and returned.
static const char* PushJson(lua_State* L, int idx, const char* what)
{
    if (idx < 0)
        idx = lua_gettop(L) + idx + 1;
    int type = lua_type(L, idx);
    if (type == LUA_TNIL)
    {
        lua_pushnil(L);
        return 0;
    }
    if (type == LUA_TSTRING)
    {
        lua_pushvalue(L, idx);
        return lua_tostring(L, -1);
    }
    if (type != LUA_TTABLE)
        luaL_error(L, "%s: %s must be a table, a JSON string or nil, got %s", MODULE_NAME, what, lua_typename(L, type));

    lua_getglobal(L, "json");
    if (lua_istable(L, -1))
        lua_getfield(L, -1, "encode");
    else
        lua_pushnil(L);
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1))
        luaL_error(L, "%s: json.encode is not available", MODULE_NAME);

    lua_pushvalue(L, idx);
    if (lua_pcall(L, 1, 1, 0) != 0)
        luaL_error(L, "%s: failed to encode %s to JSON: %s", MODULE_NAME, what, lua_tostring(L, -1));
    return lua_tostring(L, -1);
}

// ---------------------------------------------------------------------
// Lua API
// ---------------------------------------------------------------------

// appmetrica.activate(api_key, [options])
static int AppMetrica_Activate(lua_State* L)
{
    int top = lua_gettop(L);
    const char* api_key = luaL_checkstring(L, 1);

    dmAppMetrica::ActivateOptions options;
    options.m_Logs               = false;
    options.m_SessionTimeout     = 0;
    options.m_CrashReporting     = true;
    options.m_LocationTracking   = false;
    options.m_DataSendingEnabled = true;
    options.m_UserProfileId      = 0;

    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        options.m_Logs               = GetOptBoolField(L, 2, "logs", options.m_Logs);
        options.m_CrashReporting     = GetOptBoolField(L, 2, "crash_reporting", options.m_CrashReporting);
        options.m_LocationTracking   = GetOptBoolField(L, 2, "location_tracking", options.m_LocationTracking);
        options.m_DataSendingEnabled = GetOptBoolField(L, 2, "data_sending_enabled", options.m_DataSendingEnabled);

        lua_Number timeout;
        if (GetOptIntegerField(L, 2, "session_timeout", &timeout))
            options.m_SessionTimeout = (int) timeout;

        options.m_UserProfileId = GetOptStringField(L, 2, "user_profile_id");
    }

    dmAppMetrica::Activate(api_key, options);
    lua_settop(L, top);
    return 0;
}

// appmetrica.report_event(name, [params])
static int AppMetrica_ReportEvent(lua_State* L)
{
    int top = lua_gettop(L);
    const char* name = luaL_checkstring(L, 1);
    const char* json = PushJson(L, 2, "params");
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

    lua_Number price_micros;
    if (!GetOptIntegerField(L, 1, "price_micros", &price_micros))
        return luaL_error(L, "%s.report_revenue: field 'price_micros' is required", MODULE_NAME);
    info.m_PriceMicros = (int64_t) price_micros;

    lua_Number quantity = 1;
    GetOptIntegerField(L, 1, "quantity", &quantity);
    info.m_Quantity = (int) quantity;

    info.m_Currency = GetOptStringField(L, 1, "currency");
    if (!info.m_Currency)
        return luaL_error(L, "%s.report_revenue: field 'currency' is required", MODULE_NAME);

    info.m_ProductId        = GetOptStringField(L, 1, "product_id");
    info.m_ReceiptData      = GetOptStringField(L, 1, "receipt_data");
    info.m_ReceiptSignature = GetOptStringField(L, 1, "receipt_signature");

    lua_getfield(L, 1, "payload");
    info.m_Payload = PushJson(L, -1, "payload");

    dmAppMetrica::ReportRevenue(info);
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

    // amount: number (formatted without float noise) or decimal string
    char amount[64];
    lua_getfield(L, 1, "amount");
    int amount_type = lua_type(L, -1);
    if (amount_type == LUA_TNUMBER)
    {
        lua_Number value = lua_tonumber(L, -1);
        if (!isfinite(value))
            return luaL_error(L, "%s.report_ad_revenue: field 'amount' must be finite", MODULE_NAME);
        snprintf(amount, sizeof(amount), "%.15g", value);
    }
    else if (amount_type == LUA_TSTRING)
    {
        snprintf(amount, sizeof(amount), "%s", lua_tostring(L, -1));
    }
    else
    {
        return luaL_error(L, "%s.report_ad_revenue: field 'amount' must be a number or a string, got %s",
                          MODULE_NAME, lua_typename(L, amount_type));
    }
    lua_pop(L, 1);
    info.m_Amount = amount;

    info.m_Currency = GetOptStringField(L, 1, "currency");
    if (!info.m_Currency)
        return luaL_error(L, "%s.report_ad_revenue: field 'currency' is required", MODULE_NAME);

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
    info.m_Payload = PushJson(L, -1, "payload");

    dmAppMetrica::ReportAdRevenue(info);
    lua_settop(L, top);
    return 0;
}

// appmetrica.set_user_profile_id(id) - nil resets the id
static int AppMetrica_SetUserProfileId(lua_State* L)
{
    DM_LUA_STACK_CHECK(L, 0);
    const char* id = lua_isnoneornil(L, 1) ? 0 : luaL_checkstring(L, 1);
    dmAppMetrica::SetUserProfileId(id);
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
