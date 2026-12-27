// ISteamNetworkingSockets012 slots 11-14, 24-27 and ISteamNetworkingUtils004 slot 0.
// SteamNetworkingMessage_t has identical field offsets in both 64-bit ABIs.
// Only copy through the last field, without assuming the same tail padding.
#include <stddef.h>
typedef struct SMMsg {
    void *data;
    int32_t size;
    uint32_t connection;
    uint8_t identity[136];
    int64_t connection_data, received, number;
    union { void (*native_free)(struct SMMsg *); uint64_t guest_free; };
    union { void (*native_release)(struct SMMsg *); uint64_t guest_release; };
    int32_t channel, flags;
    int64_t user_data;
    uint16_t lane, pad;
} SMMsg;
_Static_assert(offsetof(SMMsg, connection_data) == 152 && offsetof(SMMsg, guest_free) == 176 &&
               offsetof(SMMsg, guest_release) == 184 && offsetof(SMMsg, flags) == 196 &&
               offsetof(SMMsg, lane) == 208 && sizeof(SMMsg) == 216, "SteamNetworkingMessage_t Win64 ABI");

// Preserve Steam's private object (including its callbacks) intact. The game
// sees a translated header and accesses the same payload until Release / Send.
typedef struct {
    SMMsg guest;
    SMMsg *native;
    void *utils;
} SMMsgWrapper;
typedef int32_t (*SMMsgReceive)(void *, uint32_t, SMMsg **, int32_t);
static struct {
    uint64_t free_hook, release_hook;
    SMMsg *(*AllocateMessage)(void *, int32_t);
    void (*Release)(SMMsg *);
    int32_t (*SendMessageToConnection)(void *, uint32_t, const void *, uint32_t, int32_t, int64_t *);
    void (*SendMessages12)(void *, int32_t, SMMsg **, int64_t *);
    void (*SendMessages13)(void *, int32_t, SMMsg **, int64_t *, bool);
    int32_t (*FlushMessagesOnConnection)(void *, uint32_t);
    SMMsgReceive ReceiveMessagesOnConnection, ReceiveMessagesOnPollGroup;
    uint32_t (*CreatePollGroup)(void *);
    bool (*DestroyPollGroup)(void *, uint32_t);
    bool (*SetConnectionPollGroup)(void *, uint32_t, uint32_t);
} sm_msg;

static void sm_msg_free_data(CPU *c) {
    SMMsgWrapper *w = PTR(A0);
    if (w && w->native && w->native->native_free && w->guest.data == w->native->data) {
        SMMsg *m = w->native;
        m->native_free(m);
        m->native_free = NULL;
        m->data = w->guest.data = NULL;
        m->size = w->guest.size = 0;
        w->guest.guest_free = 0;
    }
    RET(0);
}

static void sm_msg_dispose(CPU *c, SMMsgWrapper *w) {
    if (!w)
        return;
    if (w->guest.guest_free && w->guest.guest_free != sm_msg.free_hook) {
        CPU saved = *c;
        guest_call(c, w->guest.guest_free, 1, (uint64_t[]){ G(w) });
        *c = saved;
    }
    if (w->native)
        sm_msg.Release(w->native);
    free(w);
}

static void sm_msg_release(CPU *c) {
    sm_msg_dispose(c, PTR(A0));
    RET(0);
}

static void sm_messages_bind(void *library) {
    sm_msg.free_hook = rt_host_fn(sm_msg_free_data, "SteamNetworkingMessage_t::FreeData");
    sm_msg.release_hook = rt_host_fn(sm_msg_release, "SteamNetworkingMessage_t::Release");
    sm_msg.AllocateMessage = dlsym(library, "SteamAPI_ISteamNetworkingUtils_AllocateMessage");
    sm_msg.Release = dlsym(library, "SteamAPI_SteamNetworkingMessage_t_Release");
    void *send = dlsym(library, "SteamAPI_ISteamNetworkingSockets_SendMessages");
    if (dlsym(library, "SteamAPI_SteamNetworkingSockets_SteamAPI_v013"))
        sm_msg.SendMessages13 = send;
    else if (dlsym(library, "SteamAPI_SteamNetworkingSockets_SteamAPI_v012"))
        sm_msg.SendMessages12 = send;
#define SM_MSG_BIND(name) sm_msg.name = dlsym(library, "SteamAPI_ISteamNetworkingSockets_" #name)
    SM_MSG_BIND(SendMessageToConnection);
    SM_MSG_BIND(FlushMessagesOnConnection);
    SM_MSG_BIND(ReceiveMessagesOnConnection);
    SM_MSG_BIND(CreatePollGroup);
    SM_MSG_BIND(DestroyPollGroup);
    SM_MSG_BIND(SetConnectionPollGroup);
    SM_MSG_BIND(ReceiveMessagesOnPollGroup);
#undef SM_MSG_BIND
}

static SMMsgWrapper *sm_msg_wrap(SMMsg *native, void *utils) {
    if (!native)
        return NULL;
    SMMsgWrapper *w = calloc(1, sizeof *w);
    if (!w) {
        sm_msg.Release(native);
        return NULL;
    }
    memcpy(&w->guest, native, offsetof(SMMsg, pad) + sizeof native->pad);
    w->guest.guest_free = native->native_free ? sm_msg.free_hook : 0;
    w->guest.guest_release = sm_msg.release_hook;
    w->native = native;
    w->utils = utils;
    return w;
}

static int32_t sm_msg_receive(void *api, SMMsgReceive receive, uint32_t handle, SMMsg **out, int32_t limit) {
    if (!api || !receive || !sm_msg.Release || limit < 0 || (limit && !out))
        return -1;
    if (!limit)
        return 0;
    int32_t n = receive(api, handle, out, limit);
    if (n <= 0)
        return n;
    int32_t count = 0;
    for (int32_t i = 0; i < n; ++i) {
        SMMsgWrapper *w = sm_msg_wrap(out[i], NULL);
        out[i] = NULL;
        if (w)
            out[count++] = &w->guest;
    }
    return count;
}

// Transfer the existing Steam allocation whenever possible. For a custom
// buffer, copy it once and run the guest destructor on the calling guest
// thread. Steam may otherwise invoke a Win64 function on a native worker.
static SMMsg *sm_msg_take(CPU *c, SMMsgWrapper *w, int *error) {
    *error = 8; // k_EResultInvalidParam
    if (!w || w->guest.guest_release != sm_msg.release_hook)
        return NULL;
    SMMsg *g = &w->guest, *m = w->native;
    if (g->size < 0 || g->size > 512 * 1024 || (g->size && !g->data) ||
        (g->data == m->data && g->size > m->size)) {
        sm_msg_dispose(c, w);
        return NULL;
    }
    if (g->data != m->data || (g->guest_free && g->guest_free != sm_msg.free_hook)) {
        m = w->utils && sm_msg.AllocateMessage ? sm_msg.AllocateMessage(w->utils, g->size) : NULL;
        if (!m) {
            *error = 2; // k_EResultFail
            sm_msg_dispose(c, w);
            return NULL;
        }
        if (g->size)
            memcpy(m->data, g->data, (size_t)g->size);
    } else {
        w->native = NULL; // ownership passes to Steam
    }
    m->size = g->size;
    m->connection = g->connection;
    m->flags = g->flags;
    m->user_data = g->user_data;
    m->lane = g->lane;
    sm_msg_dispose(c, w);
    return m;
}

static void sm_msg_send(CPU *c, void *api, int32_t count, SMMsgWrapper *const *in, int64_t *results) {
    if (!in || count <= 0)
        return;
    SMMsg *local[32];
    SMMsg **batch = count <= 32 ? local : malloc((size_t)count * sizeof *batch);
    if (!batch || !api || (!sm_msg.SendMessages13 && !sm_msg.SendMessages12)) {
        for (int32_t i = 0; i < count; ++i) {
            sm_msg_dispose(c, in[i]);
            if (results)
                results[i] = batch ? -3 : -2; // NoConnection or Fail
        }
    } else {
        int32_t first = 0;
        for (int32_t i = 0; i < count; ++i) {
            int error;
            batch[i] = sm_msg_take(c, in[i], &error);
            if (!batch[i] && results)
                results[i] = -error;
            if (batch[i] && i + 1 < count)
                continue;
            int32_t n = i - first + (batch[i] != NULL);
            if (n) {
                int64_t *numbers = results ? results + first : NULL;
                // v012 consumes every message, including failed sends. In
                // v013 this is selected by bDeleteFailedMessages = true.
                if (sm_msg.SendMessages13)
                    sm_msg.SendMessages13(api, n, batch + first, numbers, true);
                else
                    sm_msg.SendMessages12(api, n, batch + first, numbers);
            }
            first = i + 1;
        }
    }
    if (batch != local)
        free(batch);
}

static void sm_messages_call(CPU *c, int iface, int slot, void *api) {
    RET(0);
    if (iface == IF_NETUTILS && slot == 0) {
        if (api && sm_msg.AllocateMessage && sm_msg.Release && (int32_t)A1 >= 0)
            RET(G(sm_msg_wrap(sm_msg.AllocateMessage(api, (int32_t)A1), api)));
        return;
    }
    if (iface != IF_SOCKETS)
        return;
    uint32_t handle = (uint32_t)A1;
    switch (slot) {
    case 11:
        if (!api || !sm_msg.SendMessageToConnection)
            RET(3);
        else if (!A2 && (uint32_t)A3)
            RET(8);
        else
            RET(sm_msg.SendMessageToConnection(api, handle, PTR(A2), (uint32_t)A3, (int32_t)AN(4), PTR(AN(5))));
        break;
    case 12:
        sm_msg_send(c, api, (int32_t)A1, PTR(A2), PTR(A3));
        break;
    case 13:
        RET(api && sm_msg.FlushMessagesOnConnection ? sm_msg.FlushMessagesOnConnection(api, handle) : 3);
        break;
    case 14:
    case 27:
        RET((uint32_t)sm_msg_receive(api, slot == 14 ? sm_msg.ReceiveMessagesOnConnection
                                                    : sm_msg.ReceiveMessagesOnPollGroup,
                                     handle, PTR(A2), (int32_t)A3));
        break;
    case 24:
        if (api && sm_msg.CreatePollGroup)
            RET(sm_msg.CreatePollGroup(api));
        break;
    case 25:
        if (api && sm_msg.DestroyPollGroup)
            RET(sm_msg.DestroyPollGroup(api, handle));
        break;
    case 26:
        if (api && sm_msg.SetConnectionPollGroup)
            RET(sm_msg.SetConnectionPollGroup(api, handle, (uint32_t)A2));
        break;
    default:
        slot_default(c, iface, slot);
    }
}
