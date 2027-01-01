// Splits messages into requests without a bar.
#include <assert.h>
#include <stdio.h>

#include "protocol/protocol.h"

// The literal adds the empty token that ends a message.
#define MESSAGE(text) (char[]){ text "\0" }

static struct request next(char** cursor) {
  struct request request;
  assert(request_next(cursor, &request));
  return request;
}

static void expect_arguments(struct request* request, uint32_t count, const char** expected) {
  char* cursor = request->arguments;
  for (uint32_t i = 0; i < count; i++) {
    struct token token = get_token(&cursor);
    assert(strcmp(token.text, expected[i]) == 0);
  }
  assert(get_token(&cursor).length == 0);
}

int main(void) {
  char* cursor = MESSAGE("--animate\0sin\0" "10\0"
                         "--set\0-item\0label=a\0icon=b\0"
                         "--query\0bar\0"
                         "--update\0"
                         "--nonsense\0word\0"
                         "--hotload");

  struct request request = next(&cursor);
  assert(request.type == REQUEST_ANIMATE && !request.arguments);
  assert(strcmp(request.words[0].text, "sin") == 0);
  assert(token_to_uint32t(request.words[1]) == 10);
  request_destroy(&request);

  // The item of --set may start with a dash.
  request = next(&cursor);
  assert(request.type == REQUEST_SET);
  assert(strcmp(request.words[0].text, "-item") == 0);
  expect_arguments(&request, 2, (const char*[]){ "label=a", "icon=b" });
  request_destroy(&request);

  request = next(&cursor);
  assert(request.type == REQUEST_QUERY);
  expect_arguments(&request, 1, (const char*[]){ "bar" });
  request_destroy(&request);

  request = next(&cursor);
  assert(request.type == REQUEST_UPDATE && !request.arguments);
  request_destroy(&request);

  request = next(&cursor);
  assert(request.type == REQUEST_UNKNOWN);
  assert(strcmp(request.domain.text, "--nonsense") == 0);
  expect_arguments(&request, 1, (const char*[]){ "word" });
  request_destroy(&request);

  // Missing words are empty, and the message ends once.
  request = next(&cursor);
  assert(request.type == REQUEST_HOTLOAD && request.words[0].length == 0);
  request_destroy(&request);
  assert(!request_next(&cursor, &request) && !request.arguments);
  assert(!request_next(&cursor, &request));

  // Every type is known by its name.
  char* names = MESSAGE("--bar\0a=b\0--add\0item\0--reload\0path\0--load-font\0F\0--exit");
  enum request_type types[] = { REQUEST_BAR, REQUEST_ADD, REQUEST_RELOAD,
                                REQUEST_ADD_FONT, REQUEST_EXIT };
  for (uint32_t i = 0; i < 5; i++) {
    request = next(&names);
    assert(request.type == types[i]);
    request_destroy(&request);
  }

  puts("protocol: passed");
  return 0;
}
