// Win64 Lua 5.1 imports backed by the native LuaJIT C API. Guest and host
// pointers share an address space. C callbacks do not share a calling convention.
#include "rt.h"
#include <lua.h>
#include <luajit.h>
#include <lauxlib.h>
#include <lualib.h>
#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(lua_Number) == 8 && sizeof(lua_Integer) == 8, "LuaJIT numeric ABI");
_Static_assert(sizeof(lua_Debug) == 120 && offsetof(lua_Debug, i_ci) == 116, "LuaJIT debug ABI");
_Static_assert(sizeof(luaL_Reg) == 16, "LuaJIT registration ABI");

#define LUA_IMPORT(name) void I_lua51_dll_##name(CPU *c)
#define STATE ((lua_State *)PTR(A0))
#define INDEX ((int32_t)A1)
#define INTEGER(v) RET((uint32_t)(v))

// Stable, precompiled C callbacks avoid executable allocations and preserve all
// of a closure's own upvalues. One slot per distinct function, shared by states.
enum { SLOT_COUNT = 4096 };
static _Atomic uint64_t callback_ids[SLOT_COUNT];

static int __attribute__((noinline)) invoke_guest(lua_State *L, unsigned slot) {
    CPU *cpu = rt_cur();
    if (!cpu) return luaL_error(L, "Lua callback outside a translated thread");
    uint64_t address = atomic_load_explicit(&callback_ids[slot], memory_order_acquire);
    uint64_t args[] = {G(L)};
    CPU saved = *cpu;
    int nresults = (int32_t)guest_call(cpu, address, 1, args);
    *cpu = saved;
    return nresults;
}

#define SLOTS16(M,A,B) M(A,B,0) M(A,B,1) M(A,B,2) M(A,B,3) M(A,B,4) M(A,B,5) M(A,B,6) M(A,B,7) \
                       M(A,B,8) M(A,B,9) M(A,B,a) M(A,B,b) M(A,B,c) M(A,B,d) M(A,B,e) M(A,B,f)
#define SLOTS256(M,A) SLOTS16(M,A,0) SLOTS16(M,A,1) SLOTS16(M,A,2) SLOTS16(M,A,3) \
                      SLOTS16(M,A,4) SLOTS16(M,A,5) SLOTS16(M,A,6) SLOTS16(M,A,7) \
                      SLOTS16(M,A,8) SLOTS16(M,A,9) SLOTS16(M,A,a) SLOTS16(M,A,b) \
                      SLOTS16(M,A,c) SLOTS16(M,A,d) SLOTS16(M,A,e) SLOTS16(M,A,f)
#define SLOTS(M) SLOTS256(M,0) SLOTS256(M,1) SLOTS256(M,2) SLOTS256(M,3) \
                 SLOTS256(M,4) SLOTS256(M,5) SLOTS256(M,6) SLOTS256(M,7) \
                 SLOTS256(M,8) SLOTS256(M,9) SLOTS256(M,a) SLOTS256(M,b) \
                 SLOTS256(M,c) SLOTS256(M,d) SLOTS256(M,e) SLOTS256(M,f)
#define DECLARE_CALLBACK(a,b,d) static int cb_##a##b##d(lua_State *L) { return invoke_guest(L,0x##a##b##d); }
#define CALLBACK_NAME(a,b,d) cb_##a##b##d,
SLOTS(DECLARE_CALLBACK)
static const lua_CFunction callbacks[SLOT_COUNT] = {SLOTS(CALLBACK_NAME)};

static lua_CFunction as_native(lua_State *L, uint64_t address) {
    if (!address) return NULL;
    unsigned hash = (unsigned)(((address >> 4) * UINT64_C(11400714819323198485)) >> 52);
    for (unsigned n=0; n<SLOT_COUNT; ++n) {
        unsigned i = (hash+n) & (SLOT_COUNT-1);
        uint64_t stored = atomic_load_explicit(&callback_ids[i], memory_order_acquire);
        if (stored == address) return callbacks[i];
        if (!stored && (atomic_compare_exchange_strong(&callback_ids[i], &stored, address) ||
                        stored == address)) return callbacks[i];
    }
    luaL_error(L, "Lua guest callback table exhausted");
    return NULL;
}

static _Atomic(lua_CFunction) initial_panic;
static void host_panic(CPU *c) {
    lua_CFunction fn = atomic_load(&initial_panic);
    INTEGER(fn ? fn(STATE) : 0);
}
LUA_IMPORT(lua_atpanic) {
    lua_State *L = STATE;
    lua_CFunction old = lua_atpanic(L, as_native(L,A1));
    if (!old) { RET(0); return; }
    for (unsigned i=0; i<SLOT_COUNT; ++i) if (callbacks[i] == old) {
        RET(atomic_load(&callback_ids[i]));
        return;
    }
    atomic_store(&initial_panic,old);
    RET(rt_host_fn(host_panic,"LuaJIT default panic"));
}

LUA_IMPORT(luaL_newstate) {
    lua_State *L = luaL_newstate();
    // Use the ARM64 interpreter for portability, with no writable code pages.
    if (L) luaJIT_setmode(L,0,LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);
    RET(G(L));
}
LUA_IMPORT(lua_pushcclosure) { lua_pushcclosure(STATE, as_native(STATE,A1), (int32_t)A2); }
LUA_IMPORT(luaL_register) {
    lua_State *L = STATE;
    const char *name = PTR(A1);
    uint64_t regs = A2;
    size_t count=0;
    // The game also creates named Lua modules before registering any methods.
    while (regs && rd64(regs+16*count)) ++count;
    // Lua owns the temporary array so an error while registering cannot leak it.
    luaL_Reg *native = lua_newuserdata(L,(count+1)*sizeof(*native));
    for (size_t i=0; i<count; ++i) {
        native[i].name = PTR(rd64(regs+16*i));
        native[i].func = as_native(L,rd64(regs+16*i+8));
    }
    native[count] = (luaL_Reg){NULL,NULL};
    if (!name) lua_pushvalue(L,-2); // register into the existing module table
    luaL_register(L,name,native);
    if (name) lua_remove(L,-2);
    else lua_pop(L,2);
}

// A Lua error may unwind directly past invoke_guest and guest_call. Always
// restore the protected caller's register file, in particular its guest RSP.
#define GUARDED_INT(expr) do { CPU saved = *c; int result = (expr); *c = saved; INTEGER(result); } while (0)
#define GUARDED_VOID(expr) do { CPU saved = *c; (expr); *c = saved; } while (0)
LUA_IMPORT(lua_pcall) { GUARDED_INT(lua_pcall(STATE,INDEX,(int32_t)A2,(int32_t)A3)); }
LUA_IMPORT(lua_call) { GUARDED_VOID(lua_call(STATE,INDEX,(int32_t)A2)); }
LUA_IMPORT(lua_close) { GUARDED_VOID(lua_close(STATE)); }
LUA_IMPORT(lua_gc) { GUARDED_INT(lua_gc(STATE,INDEX,(int32_t)A2)); }
LUA_IMPORT(luaL_loadbufferx) { GUARDED_INT(luaL_loadbufferx(STATE,PTR(A1),A2,PTR(A3),PTR(AN(4)))); }
LUA_IMPORT(luaL_loadstring) { GUARDED_INT(luaL_loadstring(STATE,PTR(A1))); }

// Win64 places the first two variadic arguments in r8 and r9, including
// bitwise copies of floating-point values. Later words follow the shadow area.
static const char *push_message(CPU *c) {
    lua_State *L = STATE;
    const char *s = PTR(A1);
    unsigned n=2;
    luaL_checkstack(L,3,"building Lua message");
    lua_pushliteral(L,"");
    while (*s) {
        const char *end = strchr(s,'%');
        if (!end) { lua_pushstring(L,s); lua_concat(L,2); break; }
        if (end!=s) { lua_pushlstring(L,s,(size_t)(end-s)); lua_concat(L,2); }
        char spec = end[1];
        if (!spec) { lua_pushliteral(L,"%"); lua_concat(L,2); break; }
        uint64_t raw=0;
        if (strchr("scdfp",spec)) {
            raw = n==2 ? A2 : n==3 ? A3 : AN(n);
            ++n;
        }
        switch (spec) {
            case 's': lua_pushstring(L,raw ? (const char *)PTR(raw) : "(null)"); break;
            case 'c': lua_pushfstring(L,"%c",(int32_t)raw); break;
            case 'd': lua_pushfstring(L,"%d",(int32_t)raw); break;
            case 'p': lua_pushfstring(L,"%p",PTR(raw)); break;
            case 'f': { double d; memcpy(&d,&raw,sizeof d); lua_pushfstring(L,"%f",d); break; }
            case '%': lua_pushliteral(L,"%"); break;
            default: lua_pushlstring(L,end,2); break;
        }
        lua_concat(L,2);
        s=end+2;
    }
    return lua_tostring(L,-1);
}
LUA_IMPORT(lua_pushfstring) { RET(G(push_message(c))); }
LUA_IMPORT(luaL_error) {
    lua_State *L = STATE;
    luaL_where(L,1);
    push_message(c);
    lua_concat(L,2);
    INTEGER(lua_error(L));
}

LUA_IMPORT(luaL_argerror) { INTEGER(luaL_argerror(STATE,INDEX,PTR(A2))); }
LUA_IMPORT(luaL_checkinteger) { RET(luaL_checkinteger(STATE,INDEX)); }
LUA_IMPORT(luaL_checklstring) { RET(G(luaL_checklstring(STATE,INDEX,PTR(A2)))); }
LUA_IMPORT(luaL_checknumber) { RETD(luaL_checknumber(STATE,INDEX)); }
LUA_IMPORT(luaL_checktype) { luaL_checktype(STATE,INDEX,(int32_t)A2); }
LUA_IMPORT(luaL_checkudata) { RET(G(luaL_checkudata(STATE,INDEX,PTR(A2)))); }
LUA_IMPORT(luaL_newmetatable) { INTEGER(luaL_newmetatable(STATE,PTR(A1))); }
LUA_IMPORT(luaL_optlstring) { RET(G(luaL_optlstring(STATE,INDEX,PTR(A2),PTR(A3)))); }
LUA_IMPORT(luaL_optnumber) { RETD(luaL_optnumber(STATE,INDEX,AD(2))); }
LUA_IMPORT(luaL_ref) { INTEGER(luaL_ref(STATE,INDEX)); }
LUA_IMPORT(luaL_unref) { luaL_unref(STATE,INDEX,(int32_t)A2); }
LUA_IMPORT(luaL_where) { luaL_where(STATE,INDEX); }
LUA_IMPORT(lua_createtable) { lua_createtable(STATE,INDEX,(int32_t)A2); }
LUA_IMPORT(lua_getfield) { GUARDED_VOID(lua_getfield(STATE,INDEX,PTR(A2))); }
LUA_IMPORT(lua_getinfo) { INTEGER(lua_getinfo(STATE,PTR(A1),PTR(A2))); }
LUA_IMPORT(lua_getmetatable) { INTEGER(lua_getmetatable(STATE,INDEX)); }
LUA_IMPORT(lua_getstack) { INTEGER(lua_getstack(STATE,INDEX,PTR(A2))); }
LUA_IMPORT(lua_gettable) { GUARDED_VOID(lua_gettable(STATE,INDEX)); }
LUA_IMPORT(lua_gettop) { INTEGER(lua_gettop(STATE)); }
LUA_IMPORT(lua_insert) { lua_insert(STATE,INDEX); }
LUA_IMPORT(lua_isnumber) { INTEGER(lua_isnumber(STATE,INDEX)); }
LUA_IMPORT(lua_isstring) { INTEGER(lua_isstring(STATE,INDEX)); }
LUA_IMPORT(lua_isuserdata) { INTEGER(lua_isuserdata(STATE,INDEX)); }
LUA_IMPORT(lua_newuserdata) { RET(G(lua_newuserdata(STATE,A1))); }
LUA_IMPORT(lua_next) { INTEGER(lua_next(STATE,INDEX)); }
LUA_IMPORT(lua_objlen) { RET(lua_objlen(STATE,INDEX)); }
LUA_IMPORT(lua_pushboolean) { lua_pushboolean(STATE,INDEX); }
LUA_IMPORT(lua_pushinteger) { lua_pushinteger(STATE,(lua_Integer)A1); }
LUA_IMPORT(lua_pushlightuserdata) { lua_pushlightuserdata(STATE,PTR(A1)); }
LUA_IMPORT(lua_pushlstring) { lua_pushlstring(STATE,PTR(A1),A2); }
LUA_IMPORT(lua_pushnil) { lua_pushnil(STATE); }
LUA_IMPORT(lua_pushnumber) { lua_pushnumber(STATE,AD(1)); }
LUA_IMPORT(lua_pushstring) { lua_pushstring(STATE,PTR(A1)); }
LUA_IMPORT(lua_pushvalue) { lua_pushvalue(STATE,INDEX); }
LUA_IMPORT(lua_rawequal) { INTEGER(lua_rawequal(STATE,INDEX,(int32_t)A2)); }
LUA_IMPORT(lua_rawget) { lua_rawget(STATE,INDEX); }
LUA_IMPORT(lua_rawgeti) { lua_rawgeti(STATE,INDEX,(int32_t)A2); }
LUA_IMPORT(lua_rawset) { lua_rawset(STATE,INDEX); }
LUA_IMPORT(lua_rawseti) { lua_rawseti(STATE,INDEX,(int32_t)A2); }
LUA_IMPORT(lua_remove) { lua_remove(STATE,INDEX); }
LUA_IMPORT(lua_setfenv) { INTEGER(lua_setfenv(STATE,INDEX)); }
LUA_IMPORT(lua_setfield) { GUARDED_VOID(lua_setfield(STATE,INDEX,PTR(A2))); }
LUA_IMPORT(lua_setmetatable) { INTEGER(lua_setmetatable(STATE,INDEX)); }
LUA_IMPORT(lua_settable) { GUARDED_VOID(lua_settable(STATE,INDEX)); }
LUA_IMPORT(lua_settop) { lua_settop(STATE,INDEX); }
LUA_IMPORT(lua_toboolean) { INTEGER(lua_toboolean(STATE,INDEX)); }
LUA_IMPORT(lua_topointer) { RET(G(lua_topointer(STATE,INDEX))); }
LUA_IMPORT(lua_touserdata) { RET(G(lua_touserdata(STATE,INDEX))); }
LUA_IMPORT(lua_type) { INTEGER(lua_type(STATE,INDEX)); }
LUA_IMPORT(lua_typename) { RET(G(lua_typename(STATE,INDEX))); }

#define OPEN_LIB(name) LUA_IMPORT(name) { GUARDED_INT(name(STATE)); }
OPEN_LIB(luaopen_base)
OPEN_LIB(luaopen_bit)
OPEN_LIB(luaopen_debug)
OPEN_LIB(luaopen_ffi)
OPEN_LIB(luaopen_math)
OPEN_LIB(luaopen_os)
OPEN_LIB(luaopen_package)
OPEN_LIB(luaopen_string)
OPEN_LIB(luaopen_table)
