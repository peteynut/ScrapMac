// The game uses SteamNetworkingSockets012. The Steam for Mac flat API
// provides its current version of that interface. Only a game request can
// start a connection or listen on a P2P virtual port.
typedef struct {
    int32_t key, type;
    uint64_t value;
} SMNetOption;
_Static_assert(sizeof(SMNetOption) == 16, "SteamNetworkingConfigValue_t stride");

// A packed 136-byte identity, 64-bit user data and the remaining state
// fields have the same offsets on both systems. Callback 1221 wraps this
// structure at different offsets, handled by the callback layout table.
typedef struct {
    uint8_t identity[136];
    int64_t data;
    uint32_t listen;
    uint8_t remote[18], padding[2];
    uint32_t pop[2];
    int32_t state, reason;
    char debug[128], description[128];
    uint32_t flags, reserved[63];
} SMNetInfo;
_Static_assert(sizeof(SMNetInfo) == 696, "SteamNetConnectionInfo_t ABI");

static struct {
    void *(*sockets)(void);
    void *(*utils)(void);
    uint32_t (*CreateListenSocketP2P)(void *, int, int, const SMNetOption *);
    uint32_t (*ConnectP2P)(void *, const void *, int, int, const SMNetOption *);
    int (*AcceptConnection)(void *, uint32_t);
    bool (*CloseConnection)(void *, uint32_t, int, const char *, bool);
    bool (*CloseListenSocket)(void *, uint32_t);
    bool (*SetConnectionUserData)(void *, uint32_t, int64_t);
    int64_t (*GetConnectionUserData)(void *, uint32_t);
    void (*SetConnectionName)(void *, uint32_t, const char *);
    bool (*GetConnectionName)(void *, uint32_t, char *, int);
    bool (*GetConnectionInfo)(void *, uint32_t, SMNetInfo *);
    int (*GetConnectionRealTimeStatus)(void *, uint32_t, void *, int, void *);
    int (*GetDetailedConnectionStatus)(void *, uint32_t, char *, int);
    bool (*GetListenSocketAddress)(void *, uint32_t, void *);
    bool (*CreateSocketPair)(void *, uint32_t *, uint32_t *, bool, const void *, const void *);
    int (*ConfigureConnectionLanes)(void *, uint32_t, int, const int *, const uint16_t *);
    bool (*GetIdentity)(void *, void *);
    int (*InitAuthentication)(void *);
    int (*GetAuthenticationStatus)(void *, void *);
    void (*RunCallbacks)(void *);
} sm_net;

static void sm_network_bind(void *library) {
    sm_net.sockets = dlsym(library, "SteamAPI_SteamNetworkingSockets_SteamAPI_v013");
    if (!sm_net.sockets)
        sm_net.sockets = dlsym(library, "SteamAPI_SteamNetworkingSockets_SteamAPI_v012");
    sm_net.utils = dlsym(library, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004");
#define SM_NETWORK(name) sm_net.name = dlsym(library, "SteamAPI_ISteamNetworkingSockets_" #name)
    SM_NETWORK(CreateListenSocketP2P);
    SM_NETWORK(ConnectP2P);
    SM_NETWORK(AcceptConnection);
    SM_NETWORK(CloseConnection);
    SM_NETWORK(CloseListenSocket);
    SM_NETWORK(SetConnectionUserData);
    SM_NETWORK(GetConnectionUserData);
    SM_NETWORK(SetConnectionName);
    SM_NETWORK(GetConnectionName);
    SM_NETWORK(GetConnectionInfo);
    SM_NETWORK(GetConnectionRealTimeStatus);
    SM_NETWORK(GetDetailedConnectionStatus);
    SM_NETWORK(GetListenSocketAddress);
    SM_NETWORK(CreateSocketPair);
    SM_NETWORK(ConfigureConnectionLanes);
    SM_NETWORK(GetIdentity);
    SM_NETWORK(InitAuthentication);
    SM_NETWORK(GetAuthenticationStatus);
    SM_NETWORK(RunCallbacks);
#undef SM_NETWORK
    sm_messages_bind(library);
    sm_netutils_bind(library);
}

static bool sm_network_options(int count, const SMNetOption *options) {
    if (count < 0 || (count && !options))
        return false;
    for (int i = 0; i < count; ++i) {
        // A guest callback pointer cannot run as a native function. The
        // game's standard Steam callback registrations are handled separately.
        int type = options[i].type;
        if (type < 1 || type > 4) {
            rt_log("[steam] Unsupported P2P option type %d\n", type);
            return false;
        }
    }
    return true;
}

static void sm_network_call(CPU *c, int iface, int slot) {
    RET(0);
    void *(*accessor)(void) = iface == IF_SOCKETS ? sm_net.sockets : sm_net.utils;
    void *api = S.online && accessor ? accessor() : NULL;
    if (iface == IF_NETUTILS) {
        if (slot == 0)
            sm_messages_call(c, iface, slot, api);
        else
            sm_netutils_call(c, iface, slot, api);
        return;
    }
    if ((slot >= 11 && slot <= 14) || (slot >= 24 && slot <= 27)) {
        // The message adapter still owns queued messages on a failed send
        // after disconnect. It also supplies the SDK's offline return codes.
        sm_messages_call(c, iface, slot, api);
        return;
    }
    if (!api) {
        slot_default(c, iface, slot);
        return;
    }
    uint32_t conn = (uint32_t)A1;
    switch (slot) {
    case 2: {
        const SMNetOption *options = PTR(A3);
        if (sm_net.CreateListenSocketP2P && sm_network_options((int)A2, options))
            RET(sm_net.CreateListenSocketP2P(api, (int)A1, (int)A2, options));
        rt_log("[steam] P2P listen success=%d\n", !!c->rax);
        break;
    }
    case 3: {
        const SMNetOption *options = PTR(AN(4));
        if (A1 && sm_net.ConnectP2P && sm_network_options((int)A3, options))
            RET(sm_net.ConnectP2P(api, PTR(A1), (int)A2, (int)A3, options));
        rt_log("[steam] P2P connect requested=%d\n", !!c->rax);
        break;
    }
    case 4:
        if (sm_net.AcceptConnection)
            RET((uint32_t)sm_net.AcceptConnection(api, conn));
        rt_log("[steam] P2P accept result=%u\n", (unsigned)c->rax);
        break;
    case 5:
        if (sm_net.CloseConnection)
            RET(sm_net.CloseConnection(api, conn, (int)A2, PTR(A3), (uint8_t)AN(4) != 0));
        break;
    case 6:
        if (sm_net.CloseListenSocket)
            RET(sm_net.CloseListenSocket(api, conn));
        break;
    case 7:
        if (sm_net.SetConnectionUserData)
            RET(sm_net.SetConnectionUserData(api, conn, (int64_t)A2));
        break;
    case 8:
        RET(sm_net.GetConnectionUserData ? sm_net.GetConnectionUserData(api, conn) : -1);
        break;
    case 9:
        if (sm_net.SetConnectionName)
            sm_net.SetConnectionName(api, conn, PTR(A2));
        break;
    case 10:
        if (sm_net.GetConnectionName && A2)
            RET(sm_net.GetConnectionName(api, conn, PTR(A2), (int)A3));
        break;
    case 15:
        if (sm_net.GetConnectionInfo && A2)
            RET(sm_net.GetConnectionInfo(api, conn, PTR(A2)));
        break;
    case 16:
        if (sm_net.GetConnectionRealTimeStatus)
            RET((uint32_t)sm_net.GetConnectionRealTimeStatus(api, conn, PTR(A2), (int)A3, PTR(AN(4))));
        break;
    case 17:
        RET(sm_net.GetDetailedConnectionStatus ?
            (uint32_t)sm_net.GetDetailedConnectionStatus(api, conn, PTR(A2), (int)A3) : UINT32_MAX);
        break;
    case 18:
        if (sm_net.GetListenSocketAddress && A2)
            RET(sm_net.GetListenSocketAddress(api, conn, PTR(A2)));
        break;
    case 19:
        if (sm_net.CreateSocketPair && A1 && A2)
            RET(sm_net.CreateSocketPair(api, PTR(A1), PTR(A2), (uint8_t)A3 != 0, PTR(AN(4)), PTR(AN(5))));
        break;
    case 20:
        if (sm_net.ConfigureConnectionLanes)
            RET((uint32_t)sm_net.ConfigureConnectionLanes(api, conn, (int)A2, PTR(A3), PTR(AN(4))));
        break;
    case 21:
        if (sm_net.GetIdentity && A1)
            RET(sm_net.GetIdentity(api, PTR(A1)));
        break;
    case 22:
        if (sm_net.InitAuthentication)
            RET((uint32_t)sm_net.InitAuthentication(api));
        break;
    case 23:
        if (sm_net.GetAuthenticationStatus)
            RET((uint32_t)sm_net.GetAuthenticationStatus(api, PTR(A1)));
        break;
    case 41:
        if (sm_net.RunCallbacks) {
            CPU *previous = callback_cpu;
            callback_cpu = c;
            sm_net.RunCallbacks(api);
            callback_cpu = previous;
        }
        break;
    default:
        slot_default(c, iface, slot);
        break;
    }
}
