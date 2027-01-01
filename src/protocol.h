#pragma once
// Splits a client message into requests, without reading or changing the bar.
#include "misc/token.h"

enum request_type {
  REQUEST_UNKNOWN,
  REQUEST_SET,
  REQUEST_DEFAULT,
  REQUEST_ANIMATE,
  REQUEST_BAR,
  REQUEST_ADD,
  REQUEST_CLONE,
  REQUEST_SUBSCRIBE,
  REQUEST_PUSH,
  REQUEST_UPDATE,
  REQUEST_TRIGGER,
  REQUEST_QUERY,
  REQUEST_REORDER,
  REQUEST_MOVE,
  REQUEST_REMOVE,
  REQUEST_RENAME,
  REQUEST_EXIT,
  REQUEST_HOTLOAD,
  REQUEST_ADD_FONT,
  REQUEST_RELOAD,

  REQUEST_TYPE_COUNT
};

#define REQUEST_MAX_WORDS 2

struct request {
  enum request_type type;

  // The word that names the request, such as --set.
  struct token domain;

  // The words that always follow it, such as the item of --set, whatever they
  // look like. A missing word is empty.
  struct token words[REQUEST_MAX_WORDS];

  // The words up to the next one that starts with a dash, but at least one,
  // each terminated by a NUL and all of them by an empty one. NULL for requests
  // that take none.
  char* arguments;
};

// Reads the next request of a message that ends with an empty token and moves
// the cursor behind it. Returns false at the end of the message. The tokens
// point into the message; the arguments are a copy.
bool request_next(char** cursor, struct request* request);
void request_destroy(struct request* request);
