// This project adds one vtable to the stock Win64 runtime. The slot numbers
// follow STEAMINVENTORY_INTERFACE_V003 in win32/runtime/steam32_slots.h.
_Static_assert(NIF == 12 && NSLOTS == 96, "Check the inventory slot generator");

// The item array has the same field offsets and stride under the Windows
// (8-byte packing) and Darwin Steamworks (4-byte packing) ABIs.
typedef struct {
    uint64_t instance;
    int32_t definition;
    uint16_t quantity, flags;
} SMInventoryItem;
_Static_assert(sizeof(SMInventoryItem) == 16, "SteamItemDetails_t ABI");

static struct {
    void *(*accessor)(void);
    int32_t (*GetResultStatus)(void *, int32_t);
    bool (*GetResultItems)(void *, int32_t, SMInventoryItem *, uint32_t *);
    bool (*GetResultItemProperty)(void *, int32_t, uint32_t, const char *, char *, uint32_t *);
    uint32_t (*GetResultTimestamp)(void *, int32_t);
    bool (*CheckResultSteamID)(void *, int32_t, uint64_t);
    void (*DestroyResult)(void *, int32_t);
    bool (*GetAllItems)(void *, int32_t *);
    bool (*GetItemsByID)(void *, int32_t *, const uint64_t *, uint32_t);
    bool (*LoadItemDefinitions)(void *);
    bool (*GetItemDefinitionIDs)(void *, int32_t *, uint32_t *);
    bool (*GetItemDefinitionProperty)(void *, int32_t, const char *, char *, uint32_t *);
} sm_inv;

static void sm_inventory_bind(void *library) {
    // Resolve only read queries and disposal of transient result handles.
    // No inventory mutations or purchases are linked.
#define SM_INV(name) sm_inv.name = dlsym(library, "SteamAPI_ISteamInventory_" #name)
    SM_INV(GetResultStatus);
    SM_INV(GetResultItems);
    SM_INV(GetResultItemProperty);
    SM_INV(GetResultTimestamp);
    SM_INV(CheckResultSteamID);
    SM_INV(DestroyResult);
    SM_INV(GetAllItems);
    SM_INV(GetItemsByID);
    SM_INV(LoadItemDefinitions);
    SM_INV(GetItemDefinitionIDs);
    SM_INV(GetItemDefinitionProperty);
#undef SM_INV
    sm_inv.accessor = dlsym(library, "SteamAPI_SteamInventory_v003");
}

static void sm_inventory_call(CPU *c, int iface, int slot) {
    RET(0);
    // GrantPromoItems and TriggerItemDrop are requested during ordinary
    // startup. Reject both, including invalidating their result handles.
    if (slot == 11 || slot == 18) {
        if (A1)
            wr32(A1, UINT32_MAX);
        slot_default(c, iface, slot);
        return;
    }
    void *api = S.online && sm_inv.accessor ? sm_inv.accessor() : NULL;
    if (!api) {
        slot_default(c, iface, slot);
        return;
    }
    int32_t handle = (int32_t)A1;
    switch (slot) {
    case 0:
        if (sm_inv.GetResultStatus)
            RET((uint32_t)sm_inv.GetResultStatus(api, handle));
        break;
    case 1:
        if (sm_inv.GetResultItems && A3) {
            bool ok = sm_inv.GetResultItems(api, handle, PTR(A2), PTR(A3));
            rt_log("[steam] Inventory GetResultItems(%s) success=%d\n", A2 ? "read" : "size", ok);
            RET(ok);
        }
        break;
    case 2:
        if (sm_inv.GetResultItemProperty && AN(5))
            RET(sm_inv.GetResultItemProperty(api, handle, (uint32_t)A2, PTR(A3), PTR(AN(4)), PTR(AN(5))));
        break;
    case 3:
        if (sm_inv.GetResultTimestamp)
            RET(sm_inv.GetResultTimestamp(api, handle));
        break;
    case 4:
        if (sm_inv.CheckResultSteamID)
            RET(sm_inv.CheckResultSteamID(api, handle, A2));
        break;
    case 5:
        if (sm_inv.DestroyResult)
            sm_inv.DestroyResult(api, handle);
        break;
    case 6:
        if (A1 && sm_inv.GetAllItems && sm_inv.DestroyResult) {
            bool ok = sm_inv.GetAllItems(api, PTR(A1));
            rt_log("[steam] Inventory GetAllItems accepted=%d\n", ok);
            RET(ok);
        }
        break;
    case 7:
        if (A1 && A2 && sm_inv.GetItemsByID && sm_inv.DestroyResult)
            RET(sm_inv.GetItemsByID(api, PTR(A1), PTR(A2), (uint32_t)A3));
        break;
    case 20:
        if (sm_inv.LoadItemDefinitions) {
            bool ok = sm_inv.LoadItemDefinitions(api);
            rt_log("[steam] Inventory LoadItemDefinitions accepted=%d\n", ok);
            RET(ok);
        }
        break;
    case 21:
        if (sm_inv.GetItemDefinitionIDs && A2)
            RET(sm_inv.GetItemDefinitionIDs(api, PTR(A1), PTR(A2)));
        break;
    case 22:
        if (sm_inv.GetItemDefinitionProperty && AN(4))
            RET(sm_inv.GetItemDefinitionProperty(api, (int32_t)A1, PTR(A2), PTR(A3), PTR(AN(4))));
        break;
    default:
        slot_default(c, iface, slot);
        break;
    }
}
