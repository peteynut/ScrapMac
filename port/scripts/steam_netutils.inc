// Virtual methods of SteamNetworkingUtils004 in Valve's isteamnetworkingutils.h.
// The flat SDK method list also contains inline helpers. In particular,
// InitRelayNetworkAccess calls virtual slot 7 with a large max age in XMM1.
// AllocateMessage (slot 0) shares its ownership bridge with the sockets API.
typedef struct {
    int32_t availability, measuring_ping, network_config, any_relay;
    char debug_message[256];
} SMUtilRelayStatus;
typedef struct { uint8_t data[512]; } SMUtilPingLocation;
_Static_assert(sizeof(SMUtilRelayStatus) == 272, "SteamRelayNetworkStatus_t ABI");
_Static_assert(sizeof(SMUtilPingLocation) == 512, "SteamNetworkPingLocation_t ABI");
_Static_assert(sizeof(size_t) == 8 && sizeof(intptr_t) == 8, "Steam config ABI");

// These function pointers use the native ARM calling convention. References
// in Valve's C++ interface are passed as pointers by the flat C API.
static struct {
    int32_t (*GetRelayNetworkStatus)(void *, SMUtilRelayStatus *);
    float (*GetLocalPingLocation)(void *, SMUtilPingLocation *);
    int (*EstimatePingTimeBetweenTwoLocations)(void *, const SMUtilPingLocation *, const SMUtilPingLocation *);
    int (*EstimatePingTimeFromLocalHost)(void *, const SMUtilPingLocation *);
    void (*ConvertPingLocationToString)(void *, const SMUtilPingLocation *, char *, int);
    bool (*ParsePingLocationString)(void *, const char *, SMUtilPingLocation *);
    bool (*CheckPingDataUpToDate)(void *, float);
    int (*GetPingToDataCenter)(void *, uint32_t, uint32_t *);
    int (*GetDirectPingToPOP)(void *, uint32_t);
    int (*GetPOPCount)(void *);
    int (*GetPOPList)(void *, uint32_t *, int);
    int64_t (*GetLocalTimestamp)(void *);
    int32_t (*GetIPv4FakeIPType)(void *, uint32_t);
    int32_t (*GetRealIdentityForFakeIP)(void *, const void *, void *);
    bool (*SetConfigValue)(void *, int32_t, int32_t, intptr_t, int32_t, const void *);
    int32_t (*GetConfigValue)(void *, int32_t, int32_t, intptr_t, int32_t *, void *, size_t *);
    const char *(*GetConfigValueInfo)(void *, int32_t, int32_t *, int32_t *);
    int32_t (*IterateGenericEditableConfigValues)(void *, int32_t, bool);
    void (*SteamNetworkingIPAddr_ToString)(void *, const void *, char *, size_t, bool);
    bool (*SteamNetworkingIPAddr_ParseString)(void *, void *, const char *);
    int32_t (*SteamNetworkingIPAddr_GetFakeIPType)(void *, const void *);
    void (*SteamNetworkingIdentity_ToString)(void *, const void *, char *, size_t);
    bool (*SteamNetworkingIdentity_ParseString)(void *, void *, const char *);
} sm_util;

static void sm_netutils_bind(void *library) {
#define SM_UTIL_BIND(name) sm_util.name = dlsym(library, "SteamAPI_ISteamNetworkingUtils_" #name)
    SM_UTIL_BIND(GetRelayNetworkStatus);
    SM_UTIL_BIND(GetLocalPingLocation);
    SM_UTIL_BIND(EstimatePingTimeBetweenTwoLocations);
    SM_UTIL_BIND(EstimatePingTimeFromLocalHost);
    SM_UTIL_BIND(ConvertPingLocationToString);
    SM_UTIL_BIND(ParsePingLocationString);
    SM_UTIL_BIND(CheckPingDataUpToDate);
    SM_UTIL_BIND(GetPingToDataCenter);
    SM_UTIL_BIND(GetDirectPingToPOP);
    SM_UTIL_BIND(GetPOPCount);
    SM_UTIL_BIND(GetPOPList);
    SM_UTIL_BIND(GetLocalTimestamp);
    SM_UTIL_BIND(GetIPv4FakeIPType);
    SM_UTIL_BIND(GetRealIdentityForFakeIP);
    SM_UTIL_BIND(SetConfigValue);
    SM_UTIL_BIND(GetConfigValue);
    SM_UTIL_BIND(GetConfigValueInfo);
    SM_UTIL_BIND(IterateGenericEditableConfigValues);
    SM_UTIL_BIND(SteamNetworkingIPAddr_ToString);
    SM_UTIL_BIND(SteamNetworkingIPAddr_ParseString);
    SM_UTIL_BIND(SteamNetworkingIPAddr_GetFakeIPType);
    SM_UTIL_BIND(SteamNetworkingIdentity_ToString);
    SM_UTIL_BIND(SteamNetworkingIdentity_ParseString);
#undef SM_UTIL_BIND
}

// Keep native and guest callback pointers on their own sides of the bridge.
// The SDK exposes 201..207 as callback settings. Also check the declared
// type so new pointer-valued options fail closed, including on reads.
static bool sm_util_config_data(void *api, int32_t key) {
    int32_t type = 0;
    return api && (key < 201 || key > 207) && sm_util.GetConfigValueInfo &&
           sm_util.GetConfigValueInfo(api, key, &type, NULL) && type >= 1 && type <= 4;
}

static void sm_netutils_call(CPU *c, int iface, int slot, void *api) {
    RET(0);
    switch (slot) {
    case 1: {
        // Both ABIs use four int32 fields and a byte array. A null output
        // buffer requests only the availability enum.
        int32_t result = -102; // k_ESteamNetworkingAvailability_CannotTry
        if (api && sm_util.GetRelayNetworkStatus)
            result = sm_util.GetRelayNetworkStatus(api, PTR(A1));
        else if (A1) {
            SMUtilRelayStatus status = { .availability = result };
            memcpy(PTR(A1), &status, sizeof status);
        }
        RET((uint32_t)result);
        break;
    }
    case 2:
        RETF(api && A1 && sm_util.GetLocalPingLocation ? sm_util.GetLocalPingLocation(api, PTR(A1)) : -1.0f);
        break;
    case 3:
        RET((uint32_t)(api && A1 && A2 && sm_util.EstimatePingTimeBetweenTwoLocations
            ? sm_util.EstimatePingTimeBetweenTwoLocations(api, PTR(A1), PTR(A2)) : -2));
        break;
    case 4:
        RET((uint32_t)(api && A1 && sm_util.EstimatePingTimeFromLocalHost
            ? sm_util.EstimatePingTimeFromLocalHost(api, PTR(A1)) : -2));
        break;
    case 5:
        if (A2 && (int32_t)A3 > 0) {
            if (api && A1 && sm_util.ConvertPingLocationToString)
                sm_util.ConvertPingLocationToString(api, PTR(A1), PTR(A2), (int32_t)A3);
            else
                *(char *)PTR(A2) = 0;
        }
        break;
    case 6:
        if (api && A1 && A2 && sm_util.ParsePingLocationString)
            RET(sm_util.ParsePingLocationString(api, PTR(A1), PTR(A2)));
        break;
    case 7:
        if (api && sm_util.CheckPingDataUpToDate)
            RET(sm_util.CheckPingDataUpToDate(api, AF(1)));
        break;
    case 8:
        RET((uint32_t)(api && sm_util.GetPingToDataCenter
            ? sm_util.GetPingToDataCenter(api, (uint32_t)A1, PTR(A2)) : -2));
        break;
    case 9:
        RET((uint32_t)(api && sm_util.GetDirectPingToPOP ? sm_util.GetDirectPingToPOP(api, (uint32_t)A1) : -2));
        break;
    case 10:
        if (api && sm_util.GetPOPCount)
            RET((uint32_t)sm_util.GetPOPCount(api));
        break;
    case 11:
        if (api && A1 && (int32_t)A2 > 0 && sm_util.GetPOPList)
            RET((uint32_t)sm_util.GetPOPList(api, PTR(A1), (int32_t)A2));
        break;
    case 12:
        if (api && sm_util.GetLocalTimestamp)
            RET(sm_util.GetLocalTimestamp(api));
        break;
    case 13:
        // SetDebugOutputFunction may run on a native service thread.
        // A guest code address is not a callable native function.
        slot_default(c, iface, slot);
        break;
    case 14:
        if (api && sm_util.GetIPv4FakeIPType)
            RET((uint32_t)sm_util.GetIPv4FakeIPType(api, (uint32_t)A1));
        break;
    case 15:
        if (api && A1 && A2 && sm_util.GetRealIdentityForFakeIP)
            RET((uint32_t)sm_util.GetRealIdentityForFakeIP(api, PTR(A1), PTR(A2)));
        break;
    case 16: {
        int32_t type = (int32_t)AN(4);
        if (type >= 1 && type <= 4 && sm_util.SetConfigValue && sm_util_config_data(api, (int32_t)A1))
            RET(sm_util.SetConfigValue(api, (int32_t)A1, (int32_t)A2, (intptr_t)A3, type, PTR(AN(5))));
        break;
    }
    case 17:
        if (AN(6) && sm_util.GetConfigValue && sm_util_config_data(api, (int32_t)A1))
            RET((uint32_t)sm_util.GetConfigValue(api, (int32_t)A1, (int32_t)A2, (intptr_t)A3,
                                                 PTR(AN(4)), PTR(AN(5)), PTR(AN(6))));
        else
            RET(UINT32_MAX); // k_ESteamNetworkingGetConfigValue_BadValue
        break;
    case 18:
        if (api && sm_util.GetConfigValueInfo)
            RET(G(sm_util.GetConfigValueInfo(api, (int32_t)A1, PTR(A2), PTR(A3))));
        break;
    case 19:
        if (api && sm_util.IterateGenericEditableConfigValues)
            RET((uint32_t)sm_util.IterateGenericEditableConfigValues(api, (int32_t)A1, (uint8_t)A2 != 0));
        break;
    case 20:
        if (api && A1 && A2 && A3 && sm_util.SteamNetworkingIPAddr_ToString)
            sm_util.SteamNetworkingIPAddr_ToString(api, PTR(A1), PTR(A2), A3, (uint8_t)AN(4) != 0);
        break;
    case 21:
        if (api && A1 && A2 && sm_util.SteamNetworkingIPAddr_ParseString)
            RET(sm_util.SteamNetworkingIPAddr_ParseString(api, PTR(A1), PTR(A2)));
        break;
    case 22:
        if (api && A1 && sm_util.SteamNetworkingIPAddr_GetFakeIPType)
            RET((uint32_t)sm_util.SteamNetworkingIPAddr_GetFakeIPType(api, PTR(A1)));
        break;
    case 23:
        if (api && A1 && A2 && A3 && sm_util.SteamNetworkingIdentity_ToString)
            sm_util.SteamNetworkingIdentity_ToString(api, PTR(A1), PTR(A2), A3);
        break;
    case 24:
        if (api && A1 && A2 && sm_util.SteamNetworkingIdentity_ParseString)
            RET(sm_util.SteamNetworkingIdentity_ParseString(api, PTR(A1), PTR(A2)));
        break;
    default:
        slot_default(c, iface, slot);
        break;
    }
}
