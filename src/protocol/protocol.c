#include "protocol/protocol.h"

static const struct {
  char* domain;
  uint32_t words;
  bool arguments;
} g_requests[REQUEST_TYPE_COUNT] = {
  [REQUEST_SET]       = { DOMAIN_SET,       1, true  },
  [REQUEST_DEFAULT]   = { DOMAIN_DEFAULT,   0, true  },
  [REQUEST_ANIMATE]   = { DOMAIN_ANIMATE,   2, false },
  [REQUEST_BAR]       = { DOMAIN_BAR,       0, true  },
  [REQUEST_ADD]       = { DOMAIN_ADD,       0, true  },
  [REQUEST_CLONE]     = { DOMAIN_CLONE,     0, true  },
  [REQUEST_SUBSCRIBE] = { DOMAIN_SUBSCRIBE, 0, true  },
  [REQUEST_PUSH]      = { DOMAIN_PUSH,      0, true  },
  [REQUEST_UPDATE]    = { DOMAIN_UPDATE,    0, false },
  [REQUEST_TRIGGER]   = { DOMAIN_TRIGGER,   0, true  },
  [REQUEST_QUERY]     = { DOMAIN_QUERY,     0, true  },
  [REQUEST_REORDER]   = { DOMAIN_REORDER,   0, true  },
  [REQUEST_MOVE]      = { DOMAIN_MOVE,      0, true  },
  [REQUEST_REMOVE]    = { DOMAIN_REMOVE,    0, true  },
  [REQUEST_RENAME]    = { DOMAIN_RENAME,    0, true  },
  [REQUEST_EXIT]      = { DOMAIN_EXIT,      0, false },
  [REQUEST_HOTLOAD]   = { DOMAIN_HOTLOAD,   1, false },
  [REQUEST_ADD_FONT]  = { DOMAIN_ADD_FONT,  1, false },
  [REQUEST_RELOAD]    = { DOMAIN_RELOAD,    0, true  },
};

static char* request_copy_arguments(char** message) {
  char* cursor = *message;
  bool end_of_batch = false;
  while (true) {
    if (*cursor == '\0' && *(cursor + 1) == '\0') {
      end_of_batch = true;
      break;
    }

    if (*cursor == '\0' && *(cursor + 1) == '-')
      break;

    cursor++;
  }
  size_t length = cursor - *message + 1;
  char* arguments = malloc(length + 1);
  memcpy(arguments, *message, length);
  arguments[length] = '\0';
  if (end_of_batch) *message = cursor;
  else *message = cursor + 1;
  return arguments;
}

bool request_next(char** cursor, struct request* request) {
  *request = (struct request) { .type = REQUEST_UNKNOWN };
  request->domain = get_token(cursor);
  if (request->domain.length == 0) return false;

  for (int type = REQUEST_UNKNOWN + 1; type < REQUEST_TYPE_COUNT; type++) {
    if (token_equals(request->domain, g_requests[type].domain)) {
      request->type = type;
      break;
    }
  }

  for (uint32_t i = 0; i < g_requests[request->type].words; i++) {
    request->words[i] = get_token(cursor);
  }

  // An unknown request takes the words that seem to belong to it.
  if (request->type == REQUEST_UNKNOWN || g_requests[request->type].arguments)
    request->arguments = request_copy_arguments(cursor);
  return true;
}

void request_destroy(struct request* request) {
  free(request->arguments);
  request->arguments = NULL;
}
