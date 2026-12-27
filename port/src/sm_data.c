// Only the loader (rt.o) is compiled with -Drt_data_import=sm_data_import.
// Imports understood by the framework retain the framework's own addresses.
#include <pthread.h>
#include <string.h>
#include "rt.h"

uint64_t sm_locale_facet_vtable(void);

static pthread_once_t base_once = PTHREAD_ONCE_INIT;
static uint64_t base_methods[3];

static void init_base_methods(void) {
    // The base and derived classes have distinct vtable identities. Both use
    // the same three slots for destruction and reference management.
    memcpy(base_methods, PTR(sm_locale_facet_vtable()), sizeof(base_methods));
}

uint64_t sm_data_import(const char *name) {
    uint64_t existing = rt_data_import(name);
    if (existing)
        return existing;
    static const char prefix[] = "msvcp140.dll!";
    if (strncmp(name, prefix, sizeof(prefix) - 1))
        return 0;
    const char *symbol = name + sizeof(prefix) - 1;
    static uint64_t collate_id;
    static uint64_t wide_ctype_id;
    static uint64_t numpunct_id;
    if (!strcmp(symbol, "?id@?$collate@D@std@@2V0locale@2@A"))
        return G(&collate_id);
    if (!strcmp(symbol, "?id@?$ctype@_W@std@@2V0locale@2@A"))
        return G(&wide_ctype_id);
    if (!strcmp(symbol, "?id@?$numpunct@D@std@@2V0locale@2@A"))
        return G(&numpunct_id);
    if (!strcmp(symbol, "??_7facet@locale@std@@6B@"))
        return sm_locale_facet_vtable();
    if (!strcmp(symbol, "??_7_Facet_base@std@@6B@")) {
        pthread_once(&base_once, init_base_methods);
        return G(base_methods);
    }
    return 0;
}
