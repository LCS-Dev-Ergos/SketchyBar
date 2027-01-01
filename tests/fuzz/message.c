// libFuzzer target for the checks a received Mach message passes before the
// server reads its descriptor (src/ipc/mach_validate.h). The first input byte
// selects the complex bit, the descriptor count and the descriptor type; the
// rest is the descriptor. The receiver appends a NUL before parsing a
// single-terminated descriptor. Every accepted message must tokenize without
// reading past that normalized buffer.
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ipc/mach_validate.h"
#include "base/helpers.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1) return 0;

  const uint32_t types[] = { MACH_MSG_PORT_DESCRIPTOR,
                             MACH_MSG_OOL_DESCRIPTOR,
                             MACH_MSG_OOL_PORTS_DESCRIPTOR,
                             MACH_MSG_OOL_VOLATILE_DESCRIPTOR };

  struct mach_message message = { 0 };
  message.header.msgh_bits = (data[0] & 1) ? MACH_MSGH_BITS_COMPLEX : 0;
  message.msgh_descriptor_count = (data[0] >> 1) & 3;
  message.descriptor.type = types[(data[0] >> 3) & 3];

  size_t length = size - 1;
  char* descriptor = malloc(length + 1);
  memcpy(descriptor, data + 1, length);
  descriptor[length] = '\0';
  message.descriptor.address = descriptor;
  message.descriptor.size = length;

  if (mach_message_valid(&message, sizeof(message))) {
    char* cursor = descriptor;
    struct token token = get_token(&cursor);
    while (token.text && token.length > 0) {
      assert(token.text >= descriptor);
      assert(token.text + token.length < descriptor + length);
      token = get_token(&cursor);
    }
  }

  free(descriptor);
  return 0;
}
