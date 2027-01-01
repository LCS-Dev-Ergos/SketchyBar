// Sends events with mach_send_message (src/ipc/mach.c) to a port whose queue is
// full, as when a Lua process stops reading while it waits on the daemon.
// Each send must give up after its timeout and return the rights and memory
// of the message it could not deliver. A client whose send fails must release
// its response port.
#include <assert.h>
#include <stdio.h>
#include <time.h>

#include "ipc/mach.h"

char g_name[256];

static uint64_t now(void) {
  return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static mach_msg_type_number_t port_name_count(void) {
  mach_port_name_array_t names;
  mach_port_type_array_t types;
  mach_msg_type_number_t name_count, type_count;
  assert(mach_port_names(mach_task_self(), &names, &name_count,
                         &types, &type_count) == KERN_SUCCESS);
  vm_deallocate(mach_task_self(), (vm_address_t)names, name_count * sizeof(*names));
  vm_deallocate(mach_task_self(), (vm_address_t)types, type_count * sizeof(*types));
  return name_count;
}

int main(void) {
  mach_port_t task = mach_task_self();
  mach_port_t port;
  assert(mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &port) == KERN_SUCCESS);
  assert(mach_port_insert_right(task, port, port, MACH_MSG_TYPE_MAKE_SEND) == KERN_SUCCESS);

  struct mach_port_limits limits = { .mpl_qlimit = 1 };
  assert(mach_port_set_attributes(task, port, MACH_PORT_LIMITS_INFO,
                                  (mach_port_info_t)&limits,
                                  MACH_PORT_LIMITS_INFO_COUNT) == KERN_SUCCESS);

  // The first event fills the queue, which nobody reads.
  static char event[] = "NAME\0clock\0SENDER\0routine\0\0";
  mach_send_message(port, event, sizeof(event) - 1, false);

  mach_port_urefs_t send_refs;
  assert(mach_port_get_refs(task, port, MACH_PORT_RIGHT_SEND, &send_refs) == KERN_SUCCESS);

  // Every further event gives up instead of blocking the main thread.
  for (int i = 0; i < 5; i++) {
    uint64_t start = now();
    mach_send_message(port, event, sizeof(event) - 1, false);
    uint64_t elapsed = now() - start;
    assert(elapsed >= 50 * NSEC_PER_MSEC && elapsed < 2 * NSEC_PER_SEC);
  }

  // So does a client whose daemon no longer reads, and it leaves no port.
  mach_msg_type_number_t client_names = port_name_count();
  uint64_t start = now();
  assert(!mach_send_message(port, event, sizeof(event) - 1, true));
  assert(now() - start < 2 * NSEC_PER_SEC);
  assert(port_name_count() == client_names);

  // The send rights of the undelivered events were released.
  mach_port_urefs_t refs;
  assert(mach_port_get_refs(task, port, MACH_PORT_RIGHT_SEND, &refs) == KERN_SUCCESS);
  assert(refs == send_refs);

  mach_port_status_t status;
  mach_msg_type_number_t count = MACH_PORT_RECEIVE_STATUS_COUNT;
  assert(mach_port_get_attributes(task, port, MACH_PORT_RECEIVE_STATUS,
                                  (mach_port_info_t)&status, &count) == KERN_SUCCESS);
  assert(status.mps_msgcount == 1);

  // Without its receive right the port is dead and every send to it fails.
  assert(mach_port_mod_refs(task, port, MACH_PORT_RIGHT_RECEIVE, -1) == KERN_SUCCESS);
  mach_msg_type_number_t names = port_name_count();
  for (int i = 0; i < 5; i++)
    assert(!mach_send_message(port, event, sizeof(event) - 1, true));
  assert(port_name_count() == names);

  printf("mach send timeout: passed\n");
  return 0;
}
