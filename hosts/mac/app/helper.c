// SPDX-License-Identifier: MIT
// Windfall.app's helper: opens the card's driver for programs that macOS doesn't let open it (include/windfall_connect.h). launchd
// starts it when a program asks for the first time. One thread and one connection to the driver for each of a program's connections:
// the driver takes a connection's calls one after the other, too.
#define WF_HELPER_SERVER
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/notify.h>
#include <pthread.h>
#include <servers/bootstrap.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "windfall_connect.h"
#include "windfall_service.h"

enum { kMaps = 8 };
struct client {
    mach_port_t port; // the receive right
    mach_port_t voucher; // the program's: its thread works for it
    io_connect_t driver;
    struct { uint32_t type, options; mach_vm_address_t at; mach_vm_size_t size; } map[kMaps];
};
static _Atomic int clients;

// Consumes the reply port and, if there is one, `right`
static kern_return_t answer(struct wf_helper_message *m, mach_port_t reply, int id, mach_port_t right, mach_msg_type_name_t kind) {
    m->port.name = right;
    m->port.disposition = right ? kind : MACH_MSG_TYPE_COPY_SEND;
    m->bytes = 0;
    wf_helper_address(m, reply, MACH_MSG_TYPE_MOVE_SEND_ONCE, MACH_PORT_NULL, id);
    const kern_return_t r = mach_msg(&m->header, MACH_SEND_MSG, WF_HELPER_SIZE(0), 0, MACH_PORT_NULL, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
    if (r) mach_msg_destroy(&m->header); // the program is gone: gives the rights back
    return r;
}

static bool valid(const struct wf_helper_message *m) {
    return m->header.msgh_bits & MACH_MSGH_BITS_COMPLEX && m->body.msgh_descriptor_count == 1 && m->port.type == MACH_MSG_PORT_DESCRIPTOR &&
           m->header.msgh_size >= WF_HELPER_SIZE(0) && m->bytes <= WF_HELPER_DATA && m->header.msgh_size == WF_HELPER_SIZE(m->bytes) &&
           m->inputs <= (m->header.msgh_id == WF_HELPER_MAP ? UINT32_MAX : WF_HELPER_VALUES) && m->outputs <= WF_HELPER_VALUES && !m->port.name;
}

static kern_return_t map(struct client *c, uint32_t type, uint32_t options, uint64_t *bytes, mach_port_t *entry) {
    int i = 0;
    while (i < kMaps && c->map[i].size && (c->map[i].type != type || c->map[i].options != options)) i++;
    if (i == kMaps) return kIOReturnNoResources;
    if (!c->map[i].size) {
        mach_vm_address_t at = 0;
        mach_vm_size_t size = 0;
        const kern_return_t r = IOConnectMapMemory64(c->driver, type, mach_task_self(), &at, &size, options | kIOMapAnywhere);
        if (r) return r;
        c->map[i].type = type, c->map[i].options = options, c->map[i].at = at, c->map[i].size = size;
    }
    memory_object_size_t size = c->map[i].size;
    const kern_return_t r = mach_make_memory_entry_64(mach_task_self(), &size, c->map[i].at, VM_PROT_READ | VM_PROT_WRITE | MAP_MEM_VM_SHARE, entry, MACH_PORT_NULL);
    if (r) return r;
    if (size < c->map[i].size) {
        mach_port_deallocate(mach_task_self(), *entry);
        *entry = MACH_PORT_NULL;
        return kIOReturnVMError;
    }
    *bytes = c->map[i].size;
    return KERN_SUCCESS;
}

static void *serve(void *arg) {
    struct client *c = arg;
    struct wf_helper_message m;
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    pthread_setname_np("a program's connection");
    if (c->voucher) {
        const thread_t self = mach_thread_self();
        const kern_return_t r = thread_set_mach_voucher(self, c->voucher);
        if (r) fprintf(stderr, "this connection's calls will be slow: macOS refused the program's voucher (0x%x)\n", r);
        mach_port_deallocate(mach_task_self(), self);
    }
    while (mach_msg(&m.header, MACH_RCV_MSG, 0, sizeof m, c->port, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL) == MACH_MSG_SUCCESS) {
        const int id = m.header.msgh_id;
        const mach_port_t reply = m.header.msgh_remote_port;
        if (id == MACH_NOTIFY_NO_SENDERS) break; // it closed the connection, or it ended
        if (!valid(&m) || !reply || MACH_MSGH_BITS_REMOTE(m.header.msgh_bits) != MACH_MSG_TYPE_MOVE_SEND_ONCE) {
            mach_msg_destroy(&m.header);
            continue;
        }
        mach_port_t right = MACH_PORT_NULL;
        switch (id) {
        case WF_HELPER_CALL: {
            uint64_t out[WF_HELPER_VALUES] = {0};
            uint32_t outputs = m.outputs;
            m.result = IOConnectCallMethod(c->driver, m.what, m.v, m.inputs, m.bytes ? m.data : NULL, m.bytes, outputs ? out : NULL, &outputs, NULL, NULL);
            m.outputs = outputs;
            memcpy(m.v, out, sizeof out);
            break;
        }
        case WF_HELPER_MAP: m.result = map(c, m.what, m.inputs & kIOMapCacheMask, &m.v[0], &right); break;
        case WF_HELPER_CLOSE:
            if (c->driver) IOServiceClose(c->driver);
            c->driver = IO_OBJECT_NULL;
            m.result = KERN_SUCCESS;
            break;
        default: m.result = kIOReturnUnsupported;
        }
        answer(&m, reply, id, right, MACH_MSG_TYPE_MOVE_SEND);
    }
    if (c->driver) IOServiceClose(c->driver); // takes the mappings along
    mach_port_mod_refs(mach_task_self(), c->port, MACH_PORT_RIGHT_RECEIVE, -1);
    if (c->voucher) mach_port_deallocate(mach_task_self(), c->voucher);
    free(c);
    atomic_fetch_sub(&clients, 1);
    return NULL;
}

static kern_return_t open_driver(mach_port_t voucher, mach_port_t *send) {
    const io_service_t service = wf_find_accelerator();
    if (!service) return kIOReturnNoDevice;
    struct client *c = calloc(1, sizeof *c);
    if (!c) return kIOReturnNoMemory;
    kern_return_t r = IOServiceOpen(service, mach_task_self(), 0, &c->driver);
    IOObjectRelease(service);
    if (r == KERN_SUCCESS) r = mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &c->port);
    if (r == KERN_SUCCESS) r = mach_port_insert_right(mach_task_self(), c->port, c->port, MACH_MSG_TYPE_MAKE_SEND);
    mach_port_t before = MACH_PORT_NULL;
    if (r == KERN_SUCCESS) r = mach_port_request_notification(mach_task_self(), c->port, MACH_NOTIFY_NO_SENDERS, 0, c->port, MACH_MSG_TYPE_MAKE_SEND_ONCE, &before);
    pthread_t thread;
    if (r == KERN_SUCCESS) {
        if (voucher && !mach_port_mod_refs(mach_task_self(), voucher, MACH_PORT_RIGHT_SEND, 1)) c->voucher = voucher;
        atomic_fetch_add(&clients, 1);
        if (!pthread_create(&thread, NULL, serve, c)) {
            pthread_detach(thread);
            *send = c->port; // the same name: the one send right, which goes to the program
            return KERN_SUCCESS;
        }
        atomic_fetch_sub(&clients, 1);
        r = kIOReturnNoResources;
    }
    if (c->voucher) mach_port_deallocate(mach_task_self(), c->voucher);
    if (c->driver) IOServiceClose(c->driver);
    if (c->port) mach_port_destruct(mach_task_self(), c->port, -1, 0);
    free(c);
    return r;
}

int helper(void) {
    mach_port_t port = MACH_PORT_NULL;
    const kern_return_t r = bootstrap_check_in(bootstrap_port, WF_HELPER_NAME, &port);
    if (r) return fprintf(stderr, "only launchd starts this (%s)\n", bootstrap_strerror(r)), 1;
    for (;;) {
        struct wf_helper_message m;
        const mach_msg_return_t got = mach_msg(&m.header, MACH_RCV_MSG | MACH_RCV_TIMEOUT | MACH_RCV_VOUCHER, 0, sizeof m, port, 60000, MACH_PORT_NULL);
        if (got == MACH_RCV_TIMED_OUT) {
            if (atomic_load(&clients)) continue;
            return 0; // launchd starts it again for the next one
        }
        if (got) return fprintf(stderr, "mach_msg: 0x%x\n", got), 1;
        const mach_port_t reply = m.header.msgh_remote_port;
        if (m.header.msgh_id != WF_HELPER_OPEN || !valid(&m) || !reply || MACH_MSGH_BITS_REMOTE(m.header.msgh_bits) != MACH_MSG_TYPE_MOVE_SEND_ONCE) {
            mach_msg_destroy(&m.header);
            continue;
        }
        mach_port_t send = MACH_PORT_NULL;
        const mach_port_t voucher = MACH_MSGH_BITS_HAS_VOUCHER(m.header.msgh_bits) ? m.header.msgh_voucher_port : MACH_PORT_NULL;
        m.result = open_driver(voucher, &send);
        if (voucher) mach_port_deallocate(mach_task_self(), voucher);
        if (m.result) fprintf(stderr, "the driver: 0x%x\n", m.result);
        answer(&m, reply, WF_HELPER_OPEN, send, MACH_MSG_TYPE_MOVE_SEND);
    }
}
