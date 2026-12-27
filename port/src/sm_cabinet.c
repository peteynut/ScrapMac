// D3DCompiler reads a single in-memory cabinet through the Win64 FDI callbacks.
// Use the public libarchive reader. There is no filesystem extraction here.
#include "rt.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>

struct archive;
struct archive_entry;
extern struct archive *archive_read_new(void);
extern int archive_read_support_format_cab(struct archive *);
extern int archive_read_open_memory(struct archive *, const void *, size_t);
extern int archive_read_next_header(struct archive *, struct archive_entry **);
extern ssize_t archive_read_data(struct archive *, void *, size_t);
extern int archive_read_free(struct archive *);
extern const char *archive_error_string(struct archive *);
extern const char *archive_entry_pathname(struct archive_entry *);
extern int64_t archive_entry_size(struct archive_entry *);

typedef struct { uint64_t open, read, write, close, seek, error; } Cabinet;
typedef struct {
    int32_t bytes;
    char *name, *secondary, *path;
    uint64_t context, handle;
    uint16_t date, time, attributes, set, cabinet, folder;
    int32_t error;
} Notice;
_Static_assert(offsetof(Notice,context)==32 && sizeof(Notice)==64, "FDI Win64 ABI");
enum { FDI_INFO=0, FDI_COPY=2, FDI_CLOSE=3, MAX_ARCHIVE=128 * 1024 * 1024 };
static void update_error(Cabinet *cab, int code) {
    if (!cab || !cab->error) return;
    wr32(cab->error, code);
    wr32(cab->error + 4, 0);
    wr32(cab->error + 8, code != 0);
}
static void create_reader(CPU *c) {
    Cabinet *cab = calloc(1,sizeof(*cab));
    if (cab) {
        *cab = (Cabinet){A2,A3,AN(4),AN(5),AN(6),AN(8)};
        update_error(cab,0);
    }
    RET(G(cab));
}
static void destroy_reader(CPU *c) {
    free(PTR(A0));
    RET(1);
}
static int read_bytes(CPU *c, Cabinet *cab, uint64_t input, uint8_t *out, uint32_t count) {
    while (count) {
        uint32_t chunk = count > 32768 ? 32768 : count;
        uint64_t args[] = { input, G(out), chunk };
        uint32_t got = (uint32_t)guest_call(c, cab->read, 3, args);
        if (!got || got > chunk) return 0;
        out += got;
        count -= got;
    }
    return 1;
}
static uint8_t *load_cabinet(CPU *c, Cabinet *cab, char *name, uint32_t *size) {
    uint64_t args[] = { G(name), 0x8000, 0 };
    uint64_t input = guest_call(c, cab->open, 3, args);
    if (input == UINT64_MAX) return NULL;
    uint8_t header[36];
    uint8_t *bytes = NULL;
    if (read_bytes(c,cab,input,header,sizeof(header)) && !memcmp(header,"MSCF",4)) {
        memcpy(size,header+8,4);
        if (*size >= sizeof(header) && *size <= MAX_ARCHIVE) {
            bytes = malloc(*size);
            if (bytes) {
                memcpy(bytes,header,sizeof(header));
                if (!read_bytes(c,cab,input,bytes+sizeof(header),*size-sizeof(header))) {
                    free(bytes);
                    bytes=NULL;
                }
            }
        }
    }
    guest_call(c,cab->close,1,&input);
    return bytes;
}
static uint64_t notify(CPU *c, uint64_t callback, int kind, Notice *notice) {
    uint64_t args[]={kind,G(notice)};
    return guest_call(c,callback,2,args);
}
static int unpack(CPU *c, Cabinet *cab, uint64_t fn, uint64_t user, uint8_t *bytes, uint32_t size) {
    struct archive *reader=archive_read_new();
    if (!reader) return 0;
    int success=0, members=0, selected=0, normalized=0;
    // FDI forwards the literal CFFILE name. libarchive treats these names as
    // paths and can convert backslashes to slashes, changing shader indices.
    uint32_t file_offset;
    uint16_t file_count;
    memcpy(&file_offset,bytes+16,4);
    memcpy(&file_count,bytes+28,2);
    struct archive_entry *entry;
    char empty[]="";
    Notice info={.name=empty,.secondary=empty,.path=empty,.context=user};
    uint8_t *buffer=malloc(32768);
    if (!buffer || archive_read_support_format_cab(reader)<0 ||
        archive_read_open_memory(reader,bytes,size)<0) goto done;
    if (notify(c,fn,FDI_INFO,&info)==UINT64_MAX) goto done;
    for (;;) {
        int result=archive_read_next_header(reader,&entry);
        if (result==1) {
            success=members==file_count;
            break;
        }
        if (result!=0 || archive_entry_size(entry)<0 || archive_entry_size(entry)>MAX_ARCHIVE) break;
        if (members>=file_count || file_offset>size || size-file_offset<17) break;
        uint8_t *record=bytes+file_offset;
        uint32_t expected_size;
        memcpy(&expected_size,record,4);
        if (expected_size!=archive_entry_size(entry)) break;
        char *original=(char*)record+16;
        uint8_t *end=memchr(original,0,size-file_offset-16);
        if (!end) break;
        file_offset=(uint32_t)(end-bytes)+1;
        const char *path=archive_entry_pathname(entry);
        if (!path || strcmp(original,path)) normalized++;
        Notice n={.bytes=(int32_t)expected_size,.name=original,
                  .secondary=empty,.path=empty,.context=user};
        memcpy(&n.folder,record+8,2);
        memcpy(&n.date,record+10,2);
        memcpy(&n.time,record+12,2);
        memcpy(&n.attributes,record+14,2);
        ++members;
        n.handle=notify(c,fn,FDI_COPY,&n);
        if (n.handle==UINT64_MAX) break;
        if (!n.handle) continue;
        selected++;
        ssize_t got;
        while ((got=archive_read_data(reader,buffer,32768))>0) {
            uint64_t args[]={n.handle,G(buffer),(uint64_t)got};
            if ((uint32_t)guest_call(c,cab->write,3,args)!=(uint32_t)got) {
                guest_call(c,cab->close,1,&n.handle);
                goto done;
            }
        }
        if (got<0 || !notify(c,fn,FDI_CLOSE,&n)) break;
    }
done:
    if (!success || !getenv("SM_QUIET_CAB")) {
        rt_log("[cabinet] selected %d, preserved %d literal names\n",selected,normalized);
        const char *message=archive_error_string(reader);
        rt_log("[cabinet] %s, %u bytes, %d members%s%s\n",success ? "decoded" : "read failed",
               size,members,message ? ": " : "",message ? message : "");
    }
    free(buffer);
    archive_read_free(reader);
    return success;
}
static void copy_files(CPU *c) {
    Cabinet *cab=PTR(A0);
    uint64_t fn=AN(4), user=AN(6);
    char name[1024];
    int len=snprintf(name,sizeof(name),"%s%s",A2 ? (char*)PTR(A2) : "",A1 ? (char*)PTR(A1) : "");
    if (!cab || !fn || len<0 || len>=(int)sizeof(name)) {
        RET(0);
        return;
    }
    uint32_t size=0;
    uint8_t *bytes=load_cabinet(c,cab,name,&size);
    if (!bytes) rt_log("[cabinet] could not read FDI stream, reported size %u\n",size);
    int ok=bytes && unpack(c,cab,fn,user,bytes,size);
    free(bytes);
    update_error(cab,ok ? 0 : 4);
    RET(ok);
}

// Keep these bindings local to the translated shader compiler. Forward every
// unrelated library lookup to the normal framework loader.
static char cabinet_handle;
void I_kernel32_dll_LoadLibraryExW(CPU *);
void I_kernel32_dll_GetProcAddress(CPU *);
void sm_shader_load(CPU *c) {
    char *lib=A0 ? w16_to_utf8(PTR(A0)) : NULL;
    int cabinet=lib && !strcasecmp(lib,"cabinet.dll");
    free(lib);
    if (cabinet) RET(G(&cabinet_handle));
    else I_kernel32_dll_LoadLibraryExW(c);
}
// D3DCompiler resolves its FCI write functions even for a read-only cache.
// A write would require a Windows encoder. Report ERROR_NOT_SUPPORTED.
static void no_cabinet_writer(CPU *c) {
    rt_log("[cabinet] writing shader cabinets is not available\n");
    set_last_error(50);
    RET(0);
}
void sm_shader_proc(CPU *c) {
    if (A0!=G(&cabinet_handle)) {
        I_kernel32_dll_GetProcAddress(c);
        return;
    }
    const char *name=A1>65535 ? PTR(A1) : "";
    if (!strcmp(name,"FDICreate")) RET(rt_host_fn(create_reader,"FDICreate"));
    else if (!strcmp(name,"FDIDestroy")) RET(rt_host_fn(destroy_reader,"FDIDestroy"));
    else if (!strcmp(name,"FDICopy")) RET(rt_host_fn(copy_files,"FDICopy"));
    else if (!strcmp(name,"FCICreate") || !strcmp(name,"FCIAddFile") ||
             !strcmp(name,"FCIFlushCabinet") || !strcmp(name,"FCIDestroy"))
        RET(rt_host_fn(no_cabinet_writer,"FCI writer unavailable"));
    else {
        rt_log("[cabinet] unsupported API %.48s\n",name);
        set_last_error(127);
        RET(0);
    }
}
