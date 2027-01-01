#pragma once
// Copies, comparison and JSON escaping of C strings.
#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static inline bool string_equals(const char *a, const char *b) {
  return a && b && strcmp(a, b) == 0;
}

static inline char *string_copy(char *s) {
  int length = strlen(s);
  char *result = malloc(length + 1);
  if (!result) return NULL;

  memcpy(result, s, length);
  result[length] = '\0';
  return result;
}

static inline char *cfstring_copy(CFStringRef string) {
  CFIndex num_bytes = CFStringGetMaximumSizeForEncoding(CFStringGetLength(string), kCFStringEncodingUTF8);
  char *result = malloc(num_bytes + 1);
  if (!result) return NULL;

  if (!CFStringGetCString(string, result, num_bytes + 1, kCFStringEncodingUTF8)) {
    free(result);
    result = NULL;
  }

  return result;
}

static inline char* escape_string(char* string) {
  if (!string) return NULL;
  size_t len = strlen(string);
  char* buffer = malloc(6*len + 1);
  size_t cursor = 0;
  const char* hex = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)string[i];
    if (c == '"' || c == '\\') {
      buffer[cursor++] = '\\';
      buffer[cursor++] = c;
    }
    else if (c == '\n') {
      buffer[cursor++] = '\\';
      buffer[cursor++] = 'n';
    }
    else if (c < 0x20) {
      buffer[cursor++] = '\\';
      buffer[cursor++] = 'u';
      buffer[cursor++] = '0';
      buffer[cursor++] = '0';
      buffer[cursor++] = hex[c >> 4];
      buffer[cursor++] = hex[c & 0xf];
    }
    else {
      buffer[cursor++] = c;
    }
  }
  buffer[cursor] = '\0';
  return buffer;
}

static inline char* format_bool(bool b) {
  return b ? "on" : "off";
}
