/* SPDX-License-Identifier: MIT */
/* A connection to the card's driver on a Mac that lets only Windfall.app open it. A driver extension that Apple approved for everyone
 * may not have "Allow Any UserClient", and a connection can't be handed on (macOS ends a program that sends one). So Windfall.app has
 * a helper (hosts/mac/app/helper.c) that opens the driver, makes the calls for a program and shares its mappings with it.
 *
 * Include this after what declares IOKit. IOServiceOpen and the calls on a connection then work with either: the driver itself, or the
 * helper when macOS answers "not permitted". WINDFALL_CONNECT=helper always takes the helper. llama.cpp then loses 1 to 2%; memory
 * is as fast. Only for WF_SERVICE_CLASS: the helper opens nothing else. On other hosts than a stock Mac nothing changes. */
#ifndef WINDFALL_CONNECT_H
#define WINDFALL_CONNECT_H
#ifdef __APPLE__
#include <mach/mach.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WF_HELPER_NAME "org.windfall.mac.connect" /* for launchd: windfall-mac's helper_job */
enum { WF_HELPER_OPEN = 0x5746, WF_HELPER_CALL, WF_HELPER_MAP, WF_HELPER_CLOSE };
#define WF_HELPER_VALUES 16u
#define WF_HELPER_DATA 2048u /* a structure input: PUSH's entries (1 KiB) or a wf_display */

/* Requests and answers. OPEN goes to WF_HELPER_NAME and its answer's port is the connection, the others go to that port. Closing it,
 * or the program's end, closes the driver's. */
struct wf_helper_message {
    mach_msg_header_t header;
    mach_msg_body_t body;
    mach_msg_port_descriptor_t port; /* OPEN's answer: the connection, MAP's: a memory entry. Null in the others */
    int32_t result;
    uint32_t what;                   /* CALL: selector, MAP: type */
    uint32_t inputs, outputs, bytes; /* CALL. MAP: inputs are the options */
    uint64_t v[WF_HELPER_VALUES];    /* CALL: inputs, then outputs. MAP: v[0] the size */
    uint8_t data[WF_HELPER_DATA];    /* only `bytes` of it are sent */
    uint8_t trailer[64];
};
#define WF_HELPER_SIZE(bytes) ((mach_msg_size_t)(offsetof(struct wf_helper_message, data) + (((bytes) + 3u) & ~3u)))

static inline void wf_helper_address(struct wf_helper_message *m, mach_port_t to, mach_msg_bits_t to_kind, mach_port_t reply, int id) {
    m->header.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(to_kind, reply ? MACH_MSG_TYPE_MAKE_SEND_ONCE : 0);
    m->header.msgh_remote_port = to;
    m->header.msgh_local_port = reply;
    m->header.msgh_voucher_port = MACH_PORT_NULL;
    m->header.msgh_id = id;
    m->body.msgh_descriptor_count = 1;
    m->port.type = MACH_MSG_PORT_DESCRIPTOR;
}

#ifndef WF_HELPER_SERVER
#ifdef __cplusplus
extern "C" {
#endif
extern mach_port_t bootstrap_port;
kern_return_t bootstrap_look_up(mach_port_t, const char *, mach_port_t *);
mach_port_t mig_get_reply_port(void); /* one for each thread, kept */
void mig_dealloc_reply_port(mach_port_t);
/* IOKit's, for those who declare only what they use */
kern_return_t IOServiceOpen(mach_port_t, mach_port_t, uint32_t, mach_port_t *);
kern_return_t IOServiceClose(mach_port_t);
kern_return_t IOConnectCallScalarMethod(mach_port_t, uint32_t, const uint64_t *, uint32_t, uint64_t *, uint32_t *);
kern_return_t IOConnectCallMethod(mach_port_t, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
kern_return_t IOConnectMapMemory64(mach_port_t, uint32_t, mach_port_t, mach_vm_address_t *, mach_vm_size_t *, uint32_t);
kern_return_t IOConnectUnmapMemory64(mach_port_t, uint32_t, mach_port_t, mach_vm_address_t);
#ifdef __cplusplus
}
#endif

/* This program's connections that are the helper's, for all of its files. A free place has no port. */
struct wf_helped {
    mach_port_t port;
    struct { uint32_t used; uint32_t type; vm_address_t at; vm_size_t size; } map[8];
};
__attribute__((weak, visibility("hidden"))) struct wf_helped wf_helped_all[16];

static inline struct wf_helped *wf_helped_find(mach_port_t port) {
    for (int i = 0; i < 16; i++)
        if (__atomic_load_n(&wf_helped_all[i].port, __ATOMIC_ACQUIRE) == port) return port ? &wf_helped_all[i] : NULL;
    return NULL;
}

/* "Works for this program", for the helper's thread. Without it macOS counts the helper as a background program of its own that does
 * little, and runs it on the slow cores at a quarter of the clock. XPC does the same. */
static inline mach_port_t wf_helper_voucher(void) {
    mach_voucher_attr_recipe_data_t recipe;
    mach_port_t voucher = MACH_PORT_NULL;
    memset(&recipe, 0, sizeof recipe);
    recipe.key = MACH_VOUCHER_ATTR_KEY_BANK;
    recipe.command = 610; /* MACH_VOUCHER_ATTR_BANK_CREATE, in <bank/bank_types.h> */
    const mach_port_t host = mach_host_self();
    const kern_return_t r = host_create_mach_voucher(host, (mach_voucher_attr_raw_recipe_array_t)&recipe, sizeof recipe, &voucher);
    mach_port_deallocate(mach_task_self(), host);
    return r == KERN_SUCCESS ? voucher : MACH_PORT_NULL;
}

/* m: filled in but for its header. A helper that is gone is a driver that is gone. */
static inline kern_return_t wf_helper_ask(mach_port_t to, int id, struct wf_helper_message *m) {
    const kern_return_t gone = (kern_return_t)0xe00002d9; /* kIOReturnNotAttached */
    const mach_port_t reply = mig_get_reply_port();
    m->port.name = MACH_PORT_NULL;
    m->port.disposition = MACH_MSG_TYPE_COPY_SEND;
    wf_helper_address(m, to, MACH_MSG_TYPE_COPY_SEND, reply, id);
    const mach_port_t voucher = id == WF_HELPER_OPEN ? wf_helper_voucher() : MACH_PORT_NULL;
    if (voucher) m->header.msgh_bits |= MACH_MSGH_BITS_SET_PORTS(0, 0, MACH_MSG_TYPE_COPY_SEND), m->header.msgh_voucher_port = voucher;
    const mach_msg_return_t r = mach_msg(&m->header, MACH_SEND_MSG | MACH_RCV_MSG, WF_HELPER_SIZE(m->bytes), sizeof *m, reply, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
    if (voucher) mach_port_deallocate(mach_task_self(), voucher);
    if (r != MACH_MSG_SUCCESS) {
        if (r & 0x4000) mig_dealloc_reply_port(reply); /* MACH_RCV_*: an answer could still come to it */
        return gone;
    }
    if (m->header.msgh_id != id || !(m->header.msgh_bits & MACH_MSGH_BITS_COMPLEX)) { /* macOS's word that nobody will answer */
        mach_msg_destroy(&m->header);
        return gone;
    }
    return m->result;
}

static inline kern_return_t wf_connect_open(mach_port_t service, mach_port_t task, uint32_t type, mach_port_t *connection) {
    const kern_return_t refused = (kern_return_t)0xe00002e2; /* kIOReturnNotPermitted */
    const char *how = getenv("WINDFALL_CONNECT");
    kern_return_t r = how && !strcmp(how, "helper") && !type ? refused : (kern_return_t)IOServiceOpen(service, task, type, connection);
    mach_port_t helper = MACH_PORT_NULL;
    if (r != refused || type || bootstrap_look_up(bootstrap_port, WF_HELPER_NAME, &helper) != KERN_SUCCESS) return r;
    struct wf_helper_message m;
    memset(&m, 0, offsetof(struct wf_helper_message, data));
    r = wf_helper_ask(helper, WF_HELPER_OPEN, &m);
    mach_port_deallocate(mach_task_self(), helper);
    if (r != KERN_SUCCESS) return r;
    for (int i = 0; i < 16; i++) {
        mach_port_t none = MACH_PORT_NULL;
        if (__atomic_compare_exchange_n(&wf_helped_all[i].port, &none, m.port.name, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            *connection = m.port.name;
            return KERN_SUCCESS;
        }
    }
    mach_port_deallocate(mach_task_self(), m.port.name);
    return (kern_return_t)0xe00002be; /* kIOReturnNoResources */
}

static inline kern_return_t wf_connect_close(mach_port_t connection) {
    struct wf_helped *h = wf_helped_find(connection);
    if (!h) return IOServiceClose(connection);
    struct wf_helper_message m;
    memset(&m, 0, offsetof(struct wf_helper_message, data));
    for (int i = 0; i < 8; i++) { /* before the driver's connection goes, as macOS does it */
        if (h->map[i].used) vm_deallocate(mach_task_self(), h->map[i].at, h->map[i].size);
        h->map[i].used = 0;
    }
    __atomic_store_n(&h->port, MACH_PORT_NULL, __ATOMIC_RELEASE);
    wf_helper_ask(connection, WF_HELPER_CLOSE, &m);
    mach_port_deallocate(mach_task_self(), connection);
    return KERN_SUCCESS;
}

static inline kern_return_t wf_connect_call(mach_port_t connection, uint32_t selector, const uint64_t *in, uint32_t inputs, const void *data, size_t bytes,
                                            uint64_t *out, uint32_t *outputs) {
    struct wf_helper_message m;
    const uint32_t room = outputs ? *outputs : 0;
    if (inputs > WF_HELPER_VALUES || bytes > WF_HELPER_DATA) return (kern_return_t)0xe00002c2; /* kIOReturnBadArgument */
    m.what = selector, m.inputs = inputs, m.outputs = room < WF_HELPER_VALUES ? room : WF_HELPER_VALUES, m.bytes = (uint32_t)bytes, m.result = 0;
    memset(m.v, 0, sizeof m.v);
    if (inputs) memcpy(m.v, in, inputs * sizeof *in);
    if (bytes) memcpy(m.data, data, bytes);
    const kern_return_t r = wf_helper_ask(connection, WF_HELPER_CALL, &m);
    if (r != KERN_SUCCESS || !outputs) return r;
    if (m.outputs < room) *outputs = m.outputs;
    if (*outputs) memcpy(out, m.v, *outputs * sizeof *out);
    return r;
}

static inline kern_return_t wf_connect_scalars(mach_port_t connection, uint32_t selector, const uint64_t *in, uint32_t inputs, uint64_t *out, uint32_t *outputs) {
    if (!wf_helped_find(connection)) return IOConnectCallScalarMethod(connection, selector, in, inputs, out, outputs);
    return wf_connect_call(connection, selector, in, inputs, NULL, 0, out, outputs);
}

static inline kern_return_t wf_connect_method(mach_port_t connection, uint32_t selector, const uint64_t *in, uint32_t inputs, const void *data, size_t bytes,
                                              uint64_t *out, uint32_t *outputs, void *data_out, size_t *bytes_out) {
    if (!wf_helped_find(connection)) return IOConnectCallMethod(connection, selector, in, inputs, data, bytes, out, outputs, data_out, bytes_out);
    if (data_out || bytes_out) return (kern_return_t)0xe00002c7; /* kIOReturnUnsupported: the driver has no structure outputs */
    return wf_connect_call(connection, selector, in, inputs, data, bytes, out, outputs);
}

static inline kern_return_t wf_connect_map(mach_port_t connection, uint32_t type, mach_port_t task, uint64_t *at, uint64_t *size, uint32_t options) {
    struct wf_helped *h = wf_helped_find(connection);
    if (!h) return IOConnectMapMemory64(connection, type, task, at, size, options);
    if (!(options & 1)) return (kern_return_t)0xe00002c7; /* kIOMapAnywhere: nobody needs another place */
    int i = 0;
    for (;; i++) {
        uint32_t none = 0;
        if (i == 8) return (kern_return_t)0xe00002be;
        if (__atomic_compare_exchange_n(&h->map[i].used, &none, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) break;
    }
    struct wf_helper_message m;
    memset(&m, 0, offsetof(struct wf_helper_message, data));
    m.what = type, m.inputs = options;
    kern_return_t r = wf_helper_ask(connection, WF_HELPER_MAP, &m);
    vm_address_t address = 0;
    if (r == KERN_SUCCESS) {
        r = vm_map(mach_task_self(), &address, m.v[0], 0, VM_FLAGS_ANYWHERE, m.port.name, 0, FALSE, VM_PROT_READ | VM_PROT_WRITE,
                   VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
        mach_port_deallocate(mach_task_self(), m.port.name);
    }
    if (r != KERN_SUCCESS) {
        __atomic_store_n(&h->map[i].used, 0, __ATOMIC_RELEASE);
        return r;
    }
    h->map[i].type = type, h->map[i].at = address, h->map[i].size = m.v[0];
    *at = address, *size = m.v[0];
    return KERN_SUCCESS;
}

/* The helper keeps its own mapping until the connection closes. */
static inline kern_return_t wf_connect_unmap(mach_port_t connection, uint32_t type, mach_port_t task, uint64_t at) {
    struct wf_helped *h = wf_helped_find(connection);
    if (!h) return IOConnectUnmapMemory64(connection, type, task, at);
    for (int i = 0; i < 8; i++)
        if (h->map[i].used && h->map[i].type == type && h->map[i].at == at) {
            vm_deallocate(mach_task_self(), at, h->map[i].size);
            __atomic_store_n(&h->map[i].used, 0, __ATOMIC_RELEASE);
            return KERN_SUCCESS;
        }
    return (kern_return_t)0xe00002c2;
}

#define IOServiceOpen wf_connect_open
#define IOServiceClose wf_connect_close
#define IOConnectCallScalarMethod wf_connect_scalars
#define IOConnectCallMethod wf_connect_method
#define IOConnectMapMemory64 wf_connect_map
#define IOConnectUnmapMemory64 wf_connect_unmap
#endif
#endif
#endif
