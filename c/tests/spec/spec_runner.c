#define _POSIX_C_SOURCE 200809L

#include "table.h"

#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct Bytes {
  unsigned char *data;
  size_t length;
} Bytes;

typedef struct FixtureCase {
  char *stem;
  char *relative;
  char *source_path;
  bool source;
  bool options;
  bool values;
  bool error;
  bool output;
  bool limits;
} FixtureCase;

typedef struct CaseList {
  FixtureCase *items;
  size_t count;
  size_t capacity;
} CaseList;

typedef struct CaseOptions {
  char input[8];
  char mode[8];
  char header[8];
  char ragged[16];
} CaseOptions;

typedef struct MemoryReader {
  const unsigned char *data;
  size_t length;
  size_t cursor;
} MemoryReader;

typedef struct JsonCursor {
  const unsigned char *data;
  size_t length;
  size_t cursor;
} JsonCursor;

typedef struct JsonString {
  unsigned char *data;
  size_t length;
  size_t capacity;
} JsonString;

typedef struct ExpectedDiagnosticStorage {
  char limit[64];
  char expected[32];
  char actual[32];
} ExpectedDiagnosticStorage;

static const char *const modes[] = {"csv", "tsv"};
static const char *const limit_names[] = {"max_input_bytes",
                                          "max_records",
                                          "max_data_rows",
                                          "max_fields_per_record",
                                          "max_total_fields",
                                          "max_columns",
                                          "max_header_bytes",
                                          "max_cell_bytes",
                                          "max_total_cell_bytes",
                                          "max_retained_source_bytes",
                                          "max_syntax_metadata_units",
                                          "max_diagnostics",
                                          "max_diagnostic_bytes",
                                          "max_canonical_output_bytes"};

static int fail(const char *path, const char *reason) {
  (void)fprintf(stderr, "C spec: %s: %s\n", path, reason);
  return 1;
}

static bool add_size(size_t left, size_t right, size_t *result) {
  if (right > SIZE_MAX - left)
    return false;
  *result = left + right;
  return true;
}

static bool read_file(const char *path, Bytes *bytes) {
  FILE *file = fopen(path, "rb");
  long end;
  unsigned char *data = NULL;
  size_t length;
  if (file == NULL)
    return false;
  if (fseek(file, 0L, SEEK_END) != 0 || (end = ftell(file)) < 0L ||
      fseek(file, 0L, SEEK_SET) != 0 || (uintmax_t)end > (uintmax_t)SIZE_MAX) {
    (void)fclose(file);
    return false;
  }
  length = (size_t)end;
  if (length != 0U) {
    data = malloc(length);
    if (data == NULL) {
      (void)fclose(file);
      return false;
    }
    if (fread(data, 1U, length, file) != length) {
      free(data);
      (void)fclose(file);
      return false;
    }
  }
  if (fclose(file) != 0) {
    free(data);
    return false;
  }
  bytes->data = data;
  bytes->length = length;
  return true;
}

static void bytes_destroy(Bytes *bytes) {
  free(bytes->data);
  bytes->data = NULL;
  bytes->length = 0U;
}

static char *copy_string(const char *source, size_t length) {
  size_t size;
  char *copy;
  if (!add_size(length, 1U, &size))
    return NULL;
  copy = malloc(size);
  if (copy == NULL)
    return NULL;
  memcpy(copy, source, length);
  copy[length] = '\0';
  return copy;
}

static bool is_directory(const char *path) {
  struct stat info;
  return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static bool path_join(char *output, size_t capacity, const char *left,
                      const char *right) {
  int length = snprintf(output, capacity, "%s/%s", left, right);
  return length >= 0 && (size_t)length < capacity;
}

static int name_compare(const void *left, const void *right) {
  const char *const *left_name = left;
  const char *const *right_name = right;
  return strcmp(*left_name, *right_name);
}

static void free_names(char **names, size_t count);

static bool read_directory_names(const char *path, char ***names,
                                 size_t *count) {
  DIR *directory = opendir(path);
  struct dirent *entry;
  char **items = NULL;
  size_t length = 0U;
  size_t capacity = 0U;
  int read_error = 0;
  int close_error;
  if (directory == NULL)
    return false;
  while (true) {
    char **grown;
    size_t next_capacity;
    errno = 0;
    entry = readdir(directory);
    if (entry == NULL) {
      read_error = errno;
      break;
    }
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
      continue;
    }
    if (length == capacity) {
      next_capacity = capacity == 0U ? 8U : capacity;
      if (next_capacity > SIZE_MAX / 2U) {
        (void)closedir(directory);
        free_names(items, length);
        return false;
      }
      next_capacity *= 2U;
      if (next_capacity > SIZE_MAX / sizeof(*items)) {
        (void)closedir(directory);
        free_names(items, length);
        return false;
      }
      grown = realloc(items, next_capacity * sizeof(*items));
      if (grown == NULL) {
        (void)closedir(directory);
        free_names(items, length);
        return false;
      }
      items = grown;
      capacity = next_capacity;
    }
    items[length] = copy_string(entry->d_name, strlen(entry->d_name));
    if (items[length] == NULL) {
      (void)closedir(directory);
      free_names(items, length);
      return false;
    }
    length++;
  }
  close_error = closedir(directory);
  if (read_error != 0 || close_error != 0) {
    free_names(items, length);
    return false;
  }
  if (length > 1U)
    qsort(items, length, sizeof(*items), name_compare);
  *names = items;
  *count = length;
  return true;
}

static void free_names(char **names, size_t count) {
  size_t index;
  for (index = 0U; index < count; index++)
    free(names[index]);
  free(names);
}

static bool names_exactly(char **names, size_t count,
                          const char *const *expected, size_t expected_count) {
  size_t index;
  if (count != expected_count)
    return false;
  for (index = 0U; index < count; index++) {
    if (strcmp(names[index], expected[index]) != 0)
      return false;
  }
  return true;
}

static FixtureCase *case_for(CaseList *list, const char *stem, size_t length) {
  size_t index;
  FixtureCase *grown;
  size_t capacity;
  for (index = 0U; index < list->count; index++) {
    if (strlen(list->items[index].stem) == length &&
        memcmp(list->items[index].stem, stem, length) == 0) {
      return &list->items[index];
    }
  }
  if (list->count == list->capacity) {
    capacity = list->capacity == 0U ? 8U : list->capacity;
    if (capacity > SIZE_MAX / 2U ||
        capacity * 2U > SIZE_MAX / sizeof(*list->items)) {
      return NULL;
    }
    capacity *= 2U;
    grown = realloc(list->items, capacity * sizeof(*list->items));
    if (grown == NULL)
      return NULL;
    list->items = grown;
    list->capacity = capacity;
  }
  memset(&list->items[list->count], 0, sizeof(*list->items));
  list->items[list->count].stem = copy_string(stem, length);
  if (list->items[list->count].stem == NULL)
    return NULL;
  return &list->items[list->count++];
}

static void case_list_destroy(CaseList *list) {
  size_t index;
  for (index = 0U; index < list->count; index++) {
    free(list->items[index].stem);
    free(list->items[index].relative);
    free(list->items[index].source_path);
  }
  free(list->items);
  memset(list, 0, sizeof(*list));
}

static bool set_companion(FixtureCase *fixture, const char *suffix) {
  bool *slot = NULL;
  if (strcmp(suffix, ".options") == 0)
    slot = &fixture->options;
  else if (strcmp(suffix, ".expected.values") == 0)
    slot = &fixture->values;
  else if (strcmp(suffix, ".expected.error") == 0)
    slot = &fixture->error;
  else if (strcmp(suffix, ".expected.output") == 0)
    slot = &fixture->output;
  else if (strcmp(suffix, ".limits") == 0)
    slot = &fixture->limits;
  if (slot == NULL || *slot)
    return false;
  *slot = true;
  return true;
}

static bool classify_file(CaseList *cases, const char *mode,
                          const char *category, const char *filename,
                          const char *full_path) {
  static const char *const companion_suffixes[] = {
      ".expected.values", ".expected.error", ".expected.output", ".options",
      ".limits"};
  FixtureCase *fixture;
  size_t name_length = strlen(filename);
  size_t index;
  const char *suffix = NULL;
  size_t stem_length = 0U;
  for (index = 0U;
       index < sizeof(companion_suffixes) / sizeof(companion_suffixes[0]);
       index++) {
    size_t suffix_length = strlen(companion_suffixes[index]);
    if (name_length > suffix_length &&
        strcmp(filename + name_length - suffix_length,
               companion_suffixes[index]) == 0) {
      suffix = companion_suffixes[index];
      stem_length = name_length - suffix_length;
      break;
    }
  }
  if (suffix != NULL) {
    fixture = case_for(cases, filename, stem_length);
    return fixture != NULL && set_companion(fixture, suffix);
  }
  if (name_length > 4U && (strcmp(filename + name_length - 4U, ".csv") == 0 ||
                           strcmp(filename + name_length - 4U, ".tsv") == 0)) {
    const char *extension = filename + name_length - 4U;
    const char *expected_extension = strcmp(mode, "csv") == 0 ? ".csv" : ".tsv";
    if (strcmp(extension, expected_extension) != 0)
      return false;
    stem_length = name_length - 4U;
    if (stem_length == 0U)
      return false;
    fixture = case_for(cases, filename, stem_length);
    if (fixture == NULL || fixture->source)
      return false;
    fixture->source = true;
    fixture->source_path = copy_string(full_path, strlen(full_path));
    if (fixture->source_path == NULL)
      return false;
    {
      char relative[1024];
      int length = snprintf(relative, sizeof(relative), "%s/%s/%s", mode,
                            category, filename);
      if (length < 0 || (size_t)length >= sizeof(relative))
        return false;
      fixture->relative = copy_string(relative, (size_t)length);
      if (fixture->relative == NULL)
        return false;
    }
    return true;
  }
  return false;
}

static bool companion_contract(const FixtureCase *fixture,
                               const char *category) {
  if (!fixture->source || !fixture->options)
    return false;
  if (strcmp(category, "valid") == 0 || strcmp(category, "canonical") == 0) {
    return fixture->values && fixture->output && !fixture->error &&
           !fixture->limits;
  }
  if (strcmp(category, "invalid") == 0) {
    return fixture->error && !fixture->values && !fixture->output &&
           !fixture->limits;
  }
  if (strcmp(category, "limits") == 0) {
    return fixture->limits && fixture->error && !fixture->values &&
           !fixture->output;
  }
  return false;
}

static bool utf8_valid(const unsigned char *data, size_t length) {
  size_t offset = 0U;
  while (offset < length) {
    unsigned char a = data[offset];
    size_t remaining = length - offset;
    if (a <= 0x7fU)
      offset++;
    else if (a >= 0xc2U && a <= 0xdfU && remaining >= 2U &&
             data[offset + 1U] >= 0x80U && data[offset + 1U] <= 0xbfU)
      offset += 2U;
    else if (a >= 0xe0U && a <= 0xefU && remaining >= 3U) {
      unsigned char b = data[offset + 1U];
      unsigned char c = data[offset + 2U];
      if (c < 0x80U || c > 0xbfU || (a == 0xe0U && (b < 0xa0U || b > 0xbfU)) ||
          (a == 0xedU && (b < 0x80U || b > 0x9fU)) ||
          ((a != 0xe0U && a != 0xedU) && (b < 0x80U || b > 0xbfU)))
        return false;
      offset += 3U;
    } else if (a >= 0xf0U && a <= 0xf4U && remaining >= 4U) {
      unsigned char b = data[offset + 1U];
      unsigned char c = data[offset + 2U];
      unsigned char d = data[offset + 3U];
      if (c < 0x80U || c > 0xbfU || d < 0x80U || d > 0xbfU ||
          (a == 0xf0U && (b < 0x90U || b > 0xbfU)) ||
          (a == 0xf4U && (b < 0x80U || b > 0x8fU)) ||
          ((a != 0xf0U && a != 0xf4U) && (b < 0x80U || b > 0xbfU)))
        return false;
      offset += 4U;
    } else
      return false;
  }
  return true;
}

static bool valid_text_companion(const Bytes *bytes) {
  size_t index;
  if (bytes->length == 0U || bytes->data[bytes->length - 1U] != 0x0aU ||
      (bytes->length > 1U && bytes->data[bytes->length - 2U] == 0x0aU) ||
      (bytes->length >= 3U && bytes->data[0] == 0xefU &&
       bytes->data[1] == 0xbbU && bytes->data[2] == 0xbfU) ||
      !utf8_valid(bytes->data, bytes->length))
    return false;
  for (index = 0U; index < bytes->length; index++) {
    if (bytes->data[index] == 0x0dU)
      return false;
  }
  return true;
}

static bool read_line(const unsigned char *data, size_t length, size_t *cursor,
                      const unsigned char **line, size_t *line_length) {
  size_t start = *cursor;
  size_t end = start;
  if (start >= length)
    return false;
  while (end < length && data[end] != 0x0aU)
    end++;
  if (end == length || end == start)
    return false;
  *line = data + start;
  *line_length = end - start;
  *cursor = end + 1U;
  return true;
}

static bool exact_value(const unsigned char *line, size_t length,
                        const char *prefix, char *value, size_t capacity) {
  size_t prefix_length = strlen(prefix);
  size_t value_length;
  if (length <= prefix_length || memcmp(line, prefix, prefix_length) != 0)
    return false;
  value_length = length - prefix_length;
  if (value_length >= capacity)
    return false;
  memcpy(value, line + prefix_length, value_length);
  value[value_length] = '\0';
  return true;
}

static bool parse_options(const Bytes *bytes, const char *container_mode,
                          CaseOptions *options) {
  size_t cursor = 0U;
  const unsigned char *line;
  size_t length;
  if (!valid_text_companion(bytes) ||
      !read_line(bytes->data, bytes->length, &cursor, &line, &length) ||
      !exact_value(line, length, "input=", options->input,
                   sizeof(options->input)) ||
      !read_line(bytes->data, bytes->length, &cursor, &line, &length) ||
      !exact_value(line, length, "mode=", options->mode,
                   sizeof(options->mode)) ||
      !read_line(bytes->data, bytes->length, &cursor, &line, &length) ||
      !exact_value(line, length, "header=", options->header,
                   sizeof(options->header)) ||
      !read_line(bytes->data, bytes->length, &cursor, &line, &length) ||
      !exact_value(line, length, "ragged=", options->ragged,
                   sizeof(options->ragged)) ||
      cursor != bytes->length)
    return false;
  if (strcmp(options->input, "bytes") != 0 &&
      strcmp(options->input, "reader") != 0 &&
      strcmp(options->input, "file") != 0)
    return false;
  if (strcmp(options->mode, "csv") != 0 && strcmp(options->mode, "tsv") != 0 &&
      strcmp(options->mode, "auto") != 0)
    return false;
  if (strcmp(options->header, "present") != 0 &&
      strcmp(options->header, "absent") != 0)
    return false;
  if (strcmp(options->ragged, "error") != 0 &&
      strcmp(options->ragged, "pad-empty") != 0 &&
      strcmp(options->ragged, "truncate") != 0)
    return false;
  if (strcmp(options->mode, "auto") == 0) {
    if (strcmp(options->input, "file") != 0)
      return false;
    if (strcmp(container_mode, "csv") != 0 &&
        strcmp(container_mode, "tsv") != 0)
      return false;
  } else if (strcmp(options->input, "file") != 0 &&
             strcmp(options->mode, container_mode) != 0)
    return false;
  return true;
}

static bool parse_decimal(const unsigned char *data, size_t length,
                          uint64_t *value, bool positive) {
  size_t index;
  uint64_t parsed = 0U;
  if (length == 0U || (length > 1U && data[0] == '0'))
    return false;
  for (index = 0U; index < length; index++) {
    unsigned int digit;
    if (data[index] < '0' || data[index] > '9')
      return false;
    digit = (unsigned int)(data[index] - '0');
    if (parsed > (UINT64_MAX - digit) / 10U)
      return false;
    parsed = parsed * 10U + digit;
  }
  if (positive && parsed == 0U)
    return false;
  *value = parsed;
  return true;
}

static bool override_limit(TableLimits *limits, const char *name,
                           uint64_t value) {
  int64_t converted;
  if (value > (uint64_t)INT64_MAX)
    return false;
  converted = (int64_t)value;
#define SET_LIMIT(key, member)                                                 \
  if (strcmp(name, key) == 0) {                                                \
    limits->member = converted;                                                \
    return true;                                                               \
  }
  SET_LIMIT("max_input_bytes", max_input_bytes)
  SET_LIMIT("max_records", max_records)
  SET_LIMIT("max_data_rows", max_data_rows)
  SET_LIMIT("max_fields_per_record", max_fields_per_record)
  SET_LIMIT("max_total_fields", max_total_fields)
  SET_LIMIT("max_columns", max_columns)
  SET_LIMIT("max_header_bytes", max_header_bytes)
  SET_LIMIT("max_cell_bytes", max_cell_bytes)
  SET_LIMIT("max_total_cell_bytes", max_total_cell_bytes)
  SET_LIMIT("max_retained_source_bytes", max_retained_source_bytes)
  SET_LIMIT("max_syntax_metadata_units", max_syntax_metadata_units)
  SET_LIMIT("max_diagnostics", max_diagnostics)
  SET_LIMIT("max_diagnostic_bytes", max_diagnostic_bytes)
  SET_LIMIT("max_canonical_output_bytes", max_canonical_output_bytes)
#undef SET_LIMIT
  return false;
}

static bool parse_limits(const Bytes *bytes, TableLimits *limits,
                         char *changed_limit, size_t changed_capacity) {
  size_t cursor = 0U;
  const unsigned char *line;
  size_t length;
  size_t separator = 0U;
  size_t index;
  uint64_t value;
  char name[64];
  if (!valid_text_companion(bytes) ||
      !read_line(bytes->data, bytes->length, &cursor, &line, &length) ||
      cursor != bytes->length)
    return false;
  while (separator < length && line[separator] != '=')
    separator++;
  if (separator == 0U || separator == length ||
      !parse_decimal(line + separator + 1U, length - separator - 1U, &value,
                     true) ||
      separator >= sizeof(name))
    return false;
  memcpy(name, line, separator);
  name[separator] = '\0';
  for (index = 0U; index < sizeof(limit_names) / sizeof(limit_names[0]);
       index++) {
    if (strcmp(name, limit_names[index]) == 0)
      break;
  }
  if (index == sizeof(limit_names) / sizeof(limit_names[0]) ||
      !override_limit(limits, name, value) || strlen(name) >= changed_capacity)
    return false;
  memcpy(changed_limit, name, strlen(name) + 1U);
  return true;
}

static bool string_append(JsonString *string, const unsigned char *data,
                          size_t length) {
  size_t needed;
  size_t capacity;
  unsigned char *grown;
  if (!add_size(string->length, length, &needed))
    return false;
  if (needed > string->capacity) {
    capacity = string->capacity == 0U ? 16U : string->capacity;
    while (capacity < needed) {
      if (capacity > SIZE_MAX / 2U) {
        capacity = needed;
        break;
      }
      capacity *= 2U;
    }
    grown = realloc(string->data, capacity);
    if (grown == NULL)
      return false;
    string->data = grown;
    string->capacity = capacity;
  }
  if (length != 0U)
    memcpy(string->data + string->length, data, length);
  string->length = needed;
  return true;
}

static bool append_scalar(JsonString *string, uint32_t scalar) {
  unsigned char bytes[4];
  size_t length;
  if (scalar <= 0x7fU) {
    bytes[0] = (unsigned char)scalar;
    length = 1U;
  } else if (scalar <= 0x7ffU) {
    bytes[0] = (unsigned char)(0xc0U | (scalar >> 6U));
    bytes[1] = (unsigned char)(0x80U | (scalar & 0x3fU));
    length = 2U;
  } else if (scalar <= 0xffffU) {
    bytes[0] = (unsigned char)(0xe0U | (scalar >> 12U));
    bytes[1] = (unsigned char)(0x80U | ((scalar >> 6U) & 0x3fU));
    bytes[2] = (unsigned char)(0x80U | (scalar & 0x3fU));
    length = 3U;
  } else {
    bytes[0] = (unsigned char)(0xf0U | (scalar >> 18U));
    bytes[1] = (unsigned char)(0x80U | ((scalar >> 12U) & 0x3fU));
    bytes[2] = (unsigned char)(0x80U | ((scalar >> 6U) & 0x3fU));
    bytes[3] = (unsigned char)(0x80U | (scalar & 0x3fU));
    length = 4U;
  }
  return string_append(string, bytes, length);
}

static int hex_value(unsigned char byte) {
  if (byte >= '0' && byte <= '9')
    return (int)(byte - '0');
  if (byte >= 'a' && byte <= 'f')
    return (int)(byte - 'a') + 10;
  if (byte >= 'A' && byte <= 'F')
    return (int)(byte - 'A') + 10;
  return -1;
}

static bool json_hex4(JsonCursor *json, uint32_t *value) {
  size_t index;
  uint32_t parsed = 0U;
  if (json->length - json->cursor < 4U)
    return false;
  for (index = 0U; index < 4U; index++) {
    int digit = hex_value(json->data[json->cursor++]);
    if (digit < 0)
      return false;
    parsed = (parsed << 4U) | (uint32_t)digit;
  }
  *value = parsed;
  return true;
}

static bool json_string(JsonCursor *json, JsonString *string) {
  static const unsigned char escapes[] = {'"',  '\\', '/',  '\b',
                                          '\f', '\n', '\r', '\t'};
  size_t index;
  if (json->cursor >= json->length || json->data[json->cursor++] != '"')
    return false;
  while (json->cursor < json->length) {
    unsigned char byte = json->data[json->cursor++];
    if (byte == '"')
      return true;
    if (byte < 0x20U)
      return false;
    if (byte == '\\') {
      unsigned char escaped;
      if (json->cursor >= json->length)
        return false;
      escaped = json->data[json->cursor++];
      if (escaped == 'u') {
        uint32_t scalar;
        if (!json_hex4(json, &scalar))
          return false;
        if (scalar >= 0xd800U && scalar <= 0xdbffU) {
          uint32_t low;
          if (json->length - json->cursor < 6U ||
              json->data[json->cursor] != '\\' ||
              json->data[json->cursor + 1U] != 'u')
            return false;
          json->cursor += 2U;
          if (!json_hex4(json, &low) || low < 0xdc00U || low > 0xdfffU)
            return false;
          scalar = 0x10000U + ((scalar - 0xd800U) << 10U) + (low - 0xdc00U);
        } else if (scalar >= 0xdc00U && scalar <= 0xdfffU)
          return false;
        if (!append_scalar(string, scalar))
          return false;
        continue;
      }
      for (index = 0U; index < sizeof(escapes); index++) {
        if (escaped == (unsigned char)"\"\\/bfnrt"[index]) {
          unsigned char decoded = escapes[index];
          if (!string_append(string, &decoded, 1U))
            return false;
          break;
        }
      }
      if (index == sizeof(escapes))
        return false;
      continue;
    }
    if (byte < 0x80U) {
      if (!string_append(string, &byte, 1U))
        return false;
    } else {
      size_t start = json->cursor - 1U;
      size_t width = byte >= 0xc2U && byte <= 0xdfU   ? 2U
                     : byte >= 0xe0U && byte <= 0xefU ? 3U
                     : byte >= 0xf0U && byte <= 0xf4U ? 4U
                                                      : 0U;
      size_t remaining = json->length - start;
      if (width == 0U || remaining < width ||
          !utf8_valid(json->data + start, width) ||
          !string_append(string, json->data + start, width))
        return false;
      json->cursor = start + width;
    }
  }
  return false;
}

static bool json_equals_literal(JsonCursor *json, const char *literal) {
  size_t length = strlen(literal);
  if (json->length - json->cursor < length ||
      memcmp(json->data + json->cursor, literal, length) != 0)
    return false;
  json->cursor += length;
  return true;
}

static bool json_done(const JsonCursor *json) {
  return json->cursor == json->length;
}

static bool json_string_equal(JsonCursor *json, const unsigned char *expected,
                              size_t expected_length) {
  JsonString actual = {0};
  bool equal;
  if (!json_string(json, &actual)) {
    free(actual.data);
    return false;
  }
  equal = actual.length == expected_length &&
          (actual.length == 0U ||
           memcmp(actual.data, expected, actual.length) == 0);
  free(actual.data);
  return equal;
}

static bool json_string_matches_table(JsonCursor *json,
                                      const TableString *expected,
                                      TableMode mode) {
  JsonString actual = {0};
  bool equal;
  if (!json_string(json, &actual)) {
    free(actual.data);
    return false;
  }
  equal = actual.length == expected->length &&
          (actual.length == 0U ||
           memcmp(actual.data, expected->data, actual.length) == 0);
  if (equal) {
    TableString value;
    value.data = actual.data;
    value.length = actual.length;
    if (mode == TABLE_MODE_CSV || mode == TABLE_MODE_TSV) {
      size_t offset = 0U;
      while (offset < value.length) {
        unsigned char byte = value.data[offset];
        if ((byte < 0x20U && byte != 0x0aU &&
             !(mode == TABLE_MODE_TSV && byte == 0x09U)) ||
            byte == 0x7fU || byte == 0x0dU) {
          equal = false;
          break;
        }
        offset++;
      }
    }
  }
  free(actual.data);
  return equal;
}

static bool json_key(JsonCursor *json, const char *expected) {
  JsonString key = {0};
  size_t expected_length = strlen(expected);
  bool matches;
  if (!json_string(json, &key)) {
    free(key.data);
    return false;
  }
  matches = key.length == expected_length &&
            memcmp(key.data, expected, expected_length) == 0;
  free(key.data);
  return matches;
}

static bool json_number_equals(JsonCursor *json, size_t expected) {
  size_t start = json->cursor;
  uint64_t parsed;
  if (start >= json->length || json->data[start] < '0' ||
      json->data[start] > '9') {
    return false;
  }
  while (json->cursor < json->length && json->data[json->cursor] >= '0' &&
         json->data[json->cursor] <= '9')
    json->cursor++;
  if (!parse_decimal(json->data + start, json->cursor - start, &parsed, false))
    return false;
  return parsed == (uint64_t)expected;
}

static bool json_array_matches(JsonCursor *json, const TableString *expected,
                               size_t expected_count, TableMode mode) {
  size_t index = 0U;
  if (!json_equals_literal(json, "["))
    return false;
  if (json->cursor < json->length && json->data[json->cursor] == ']') {
    json->cursor++;
    return expected_count == 0U;
  }
  while (index < expected_count) {
    if (index != 0U && !json_equals_literal(json, ","))
      return false;
    if (!json_string_matches_table(json, &expected[index], mode))
      return false;
    index++;
  }
  return json_equals_literal(json, "]");
}

static bool json_ragged_matches(JsonCursor *json, const Table *table,
                                bool require_empty_recovery) {
  size_t index;
  if (require_empty_recovery &&
      (table->synthesized_count != 0U || table->discarded_count != 0U))
    return false;
  if (!json_equals_literal(json, "{") || !json_key(json, "policy") ||
      !json_equals_literal(json, ":"))
    return false;
  {
    const char *policy = table_ragged_name(table->ragged);
    if (policy == NULL ||
        !json_string_equal(json, (const unsigned char *)policy, strlen(policy)))
      return false;
  }
  if (require_empty_recovery)
    return true;
  if (!json_equals_literal(json, ",") || !json_key(json, "synthesized") ||
      !json_equals_literal(json, ":["))
    return false;
  for (index = 0U; index < table->synthesized_count; index++) {
    const TableSynthesizedCell *event = &table->synthesized[index];
    if ((index != 0U && !json_equals_literal(json, ",")) ||
        !json_equals_literal(json, "{") || !json_key(json, "row") ||
        !json_equals_literal(json, ":") ||
        !json_number_equals(json, event->row) ||
        !json_equals_literal(json, ",") || !json_key(json, "column") ||
        !json_equals_literal(json, ":") ||
        !json_number_equals(json, event->column) ||
        !json_equals_literal(json, "}"))
      return false;
  }
  if (!json_equals_literal(json, "],") || !json_key(json, "discarded") ||
      !json_equals_literal(json, ":["))
    return false;
  for (index = 0U; index < table->discarded_count; index++) {
    const TableDiscardedField *event = &table->discarded[index];
    if ((index != 0U && !json_equals_literal(json, ",")) ||
        !json_equals_literal(json, "{") || !json_key(json, "row") ||
        !json_equals_literal(json, ":") ||
        !json_number_equals(json, event->row) ||
        !json_equals_literal(json, ",") || !json_key(json, "column") ||
        !json_equals_literal(json, ":") ||
        !json_number_equals(json, event->column) ||
        !json_equals_literal(json, ",") || !json_key(json, "source_field") ||
        !json_equals_literal(json, ":") ||
        !json_number_equals(json, event->source_field) ||
        !json_equals_literal(json, "}"))
      return false;
  }
  return json_equals_literal(json, "]}") && json_done(json);
}

static bool values_record_matches(const unsigned char *path, size_t path_length,
                                  const unsigned char *payload,
                                  size_t payload_length, const Table *table,
                                  size_t expected_row,
                                  bool require_empty_recovery) {
  JsonCursor json = {payload, payload_length, 0U};
  if (path_length == 5U && memcmp(path, "/mode", 5U) == 0) {
    const char *mode = table_mode_name(table->mode);
    return mode != NULL &&
           json_string_equal(&json, (const unsigned char *)mode,
                             strlen(mode)) &&
           json_done(&json);
  }
  if (path_length == strlen("/header_present") &&
      memcmp(path, "/header_present", strlen("/header_present")) == 0) {
    return json_equals_literal(&json,
                               table->header_present ? "true" : "false") &&
           json_done(&json);
  }
  if (path_length == 8U && memcmp(path, "/columns", 8U) == 0) {
    return json_array_matches(&json, table->columns, table->column_names_count,
                              table->mode) &&
           json_done(&json);
  }
  if (path_length == 7U && memcmp(path, "/ragged", 7U) == 0) {
    return json_ragged_matches(&json, table, require_empty_recovery);
  }
  if (path_length > 6U && memcmp(path, "/rows/", 6U) == 0) {
    uint64_t row;
    if (!parse_decimal(path + 6U, path_length - 6U, &row, false) ||
        row != (uint64_t)expected_row || row >= (uint64_t)table->row_count)
      return false;
    return json_array_matches(&json, table->rows[expected_row].cells,
                              table->rows[expected_row].count, table->mode) &&
           json_done(&json);
  }
  return false;
}

static bool validate_values(const Bytes *bytes, const Table *table,
                            bool require_empty_recovery) {
  static const char *const fixed_paths[] = {"/mode", "/header_present",
                                            "/columns"};
  size_t cursor = 0U;
  size_t record_index = 0U;
  const unsigned char *line;
  size_t line_length;
  size_t row;
  for (record_index = 0U; record_index < 3U; record_index++) {
    const unsigned char *first;
    const unsigned char *second;
    size_t first_length;
    size_t second_length;
    size_t third_length;
    if (!read_line(bytes->data, bytes->length, &cursor, &line, &line_length))
      return false;
    first = memchr(line, '\t', line_length);
    if (first == NULL || (size_t)(first - line) != 5U ||
        memcmp(line, "table", 5U) != 0)
      return false;
    second = memchr(first + 1, '\t', line_length - (size_t)(first + 1 - line));
    if (second == NULL)
      return false;
    first_length = (size_t)(first + 1 - line);
    second_length = (size_t)(second - first - 1);
    third_length = line_length - (size_t)(second + 1 - line);
    if (second_length != strlen(fixed_paths[record_index]) ||
        memcmp(first + 1, fixed_paths[record_index], second_length) != 0 ||
        !values_record_matches(first + 1, second_length, second + 1,
                               third_length, table, 0U,
                               require_empty_recovery))
      return false;
    (void)first_length;
  }
  for (row = 0U; row < table->row_count; row++) {
    const unsigned char *first;
    const unsigned char *second;
    char expected_path[48];
    int expected_length;
    size_t path_length;
    size_t payload_length;
    if (!read_line(bytes->data, bytes->length, &cursor, &line, &line_length))
      return false;
    first = memchr(line, '\t', line_length);
    if (first == NULL || first - line != 5 || memcmp(line, "table", 5U) != 0)
      return false;
    second = memchr(first + 1, '\t', line_length - (size_t)(first + 1 - line));
    if (second == NULL)
      return false;
    expected_length =
        snprintf(expected_path, sizeof(expected_path), "/rows/%zu", row);
    if (expected_length < 0 || (size_t)expected_length >= sizeof(expected_path))
      return false;
    path_length = (size_t)(second - first - 1);
    payload_length = line_length - (size_t)(second + 1 - line);
    if (path_length != (size_t)expected_length ||
        memcmp(first + 1, expected_path, path_length) != 0 ||
        !values_record_matches(first + 1, path_length, second + 1,
                               payload_length, table, row,
                               require_empty_recovery))
      return false;
  }
  if (!read_line(bytes->data, bytes->length, &cursor, &line, &line_length))
    return false;
  {
    const unsigned char *first = memchr(line, '\t', line_length);
    const unsigned char *second;
    size_t path_length;
    size_t payload_length;
    if (first == NULL || first - line != 5 || memcmp(line, "table", 5U) != 0)
      return false;
    second = memchr(first + 1, '\t', line_length - (size_t)(first + 1 - line));
    if (second == NULL)
      return false;
    path_length = (size_t)(second - first - 1);
    payload_length = line_length - (size_t)(second + 1 - line);
    if (path_length != 7U || memcmp(first + 1, "/ragged", 7U) != 0 ||
        !values_record_matches(first + 1, path_length, second + 1,
                               payload_length, table, 0U,
                               require_empty_recovery))
      return false;
  }
  return cursor == bytes->length;
}

static bool source_category(const char *name) {
  static const char *const legal[] = {
      "invalid-utf8",     "invalid-quote",     "unterminated-quoted-field",
      "invalid-control",  "invalid-record",    "invalid-header",
      "duplicate-column", "invalid-row-width", "resource-limit"};
  size_t index;
  for (index = 0U; index < sizeof(legal) / sizeof(legal[0]); index++) {
    if (strcmp(name, legal[index]) == 0)
      return true;
  }
  return false;
}

static bool parse_expected_error(const Bytes *bytes, TableError *expected,
                                 ExpectedDiagnosticStorage *storage) {
  static const char *const allowed[] = {"category",
                                        "byte_offset",
                                        "byte_length",
                                        "line",
                                        "column",
                                        "record",
                                        "field",
                                        "limit",
                                        "expected_width",
                                        "actual_width",
                                        "first_byte_offset",
                                        "first_byte_length",
                                        "first_line",
                                        "first_column",
                                        "expected",
                                        "actual"};
  bool seen[sizeof(allowed) / sizeof(allowed[0])] = {false};
  uint64_t numbers[14] = {0U};
  bool number_present[14] = {false};
  char category[64] = {0};
  char limit[64] = {0};
  char expected_token[32] = {0};
  char actual_token[32] = {0};
  size_t cursor = 0U;
  size_t line_index = 0U;
  const unsigned char *line;
  size_t length;
  int previous_rank = -1;
  if (!valid_text_companion(bytes))
    return false;
  while (cursor < bytes->length) {
    size_t separator = 0U;
    size_t key_index;
    int rank;
    if (!read_line(bytes->data, bytes->length, &cursor, &line, &length))
      return false;
    while (separator < length && line[separator] != '=')
      separator++;
    if (separator == 0U || separator == length)
      return false;
    for (key_index = 0U; key_index < sizeof(allowed) / sizeof(allowed[0]);
         key_index++) {
      if (strlen(allowed[key_index]) == separator &&
          memcmp(line, allowed[key_index], separator) == 0)
        break;
    }
    if (key_index == sizeof(allowed) / sizeof(allowed[0]) || seen[key_index])
      return false;
    seen[key_index] = true;
    if (line_index == 0U && key_index != 0U)
      return false;
    if (key_index == 0U)
      rank = 0;
    else if (key_index >= 1U && key_index <= 6U)
      rank = (int)key_index;
    else if (key_index == 7U)
      rank = 7;
    else if (key_index == 8U)
      rank = 8;
    else if (key_index == 9U)
      rank = 9;
    else if (key_index == 10U)
      rank = 10;
    else if (key_index >= 11U && key_index <= 13U)
      rank = (int)key_index;
    else if (key_index == 14U)
      rank = 14;
    else
      rank = 15;
    if (rank < previous_rank)
      return false;
    previous_rank = rank;
    if (key_index == 0U) {
      size_t value_length = length - separator - 1U;
      if (value_length == 0U || value_length >= sizeof(category))
        return false;
      memcpy(category, line + separator + 1U, value_length);
      category[value_length] = '\0';
      if (!source_category(category))
        return false;
    } else if (key_index == 7U) {
      size_t value_length = length - separator - 1U;
      if (value_length == 0U || value_length >= sizeof(limit))
        return false;
      memcpy(limit, line + separator + 1U, value_length);
      limit[value_length] = '\0';
      for (key_index = 0U;
           key_index < sizeof(limit_names) / sizeof(limit_names[0]);
           key_index++) {
        if (strcmp(limit, limit_names[key_index]) == 0)
          break;
      }
      if (key_index == sizeof(limit_names) / sizeof(limit_names[0]))
        return false;
    } else if (key_index == 14U || key_index == 15U) {
      char *target = key_index == 14U ? expected_token : actual_token;
      size_t value_length = length - separator - 1U;
      if (value_length == 0U || value_length >= 32U)
        return false;
      memcpy(target, line + separator + 1U, value_length);
      target[value_length] = '\0';
    } else {
      uint64_t value;
      if (!parse_decimal(line + separator + 1U, length - separator - 1U, &value,
                         (key_index >= 3U && key_index <= 4U) ||
                             (key_index >= 12U && key_index <= 13U)))
        return false;
      numbers[key_index - 1U] = value;
      number_present[key_index - 1U] = true;
    }
    line_index++;
  }
  memset(expected, 0, sizeof(*expected));
  if (strcmp(category, "invalid-utf8") == 0)
    expected->category = TABLE_CATEGORY_INVALID_UTF8;
  else if (strcmp(category, "invalid-quote") == 0)
    expected->category = TABLE_CATEGORY_INVALID_QUOTE;
  else if (strcmp(category, "unterminated-quoted-field") == 0)
    expected->category = TABLE_CATEGORY_UNTERMINATED_QUOTED_FIELD;
  else if (strcmp(category, "invalid-control") == 0)
    expected->category = TABLE_CATEGORY_INVALID_CONTROL;
  else if (strcmp(category, "invalid-record") == 0)
    expected->category = TABLE_CATEGORY_INVALID_RECORD;
  else if (strcmp(category, "invalid-header") == 0)
    expected->category = TABLE_CATEGORY_INVALID_HEADER;
  else if (strcmp(category, "duplicate-column") == 0)
    expected->category = TABLE_CATEGORY_DUPLICATE_COLUMN;
  else if (strcmp(category, "invalid-row-width") == 0)
    expected->category = TABLE_CATEGORY_INVALID_ROW_WIDTH;
  else if (strcmp(category, "resource-limit") == 0)
    expected->category = TABLE_CATEGORY_RESOURCE_LIMIT;
  else
    return false;
  expected->has_position = number_present[0] || number_present[1] ||
                           number_present[2] || number_present[3];
  if (expected->has_position != (number_present[0] && number_present[1] &&
                                 number_present[2] && number_present[3]))
    return false;
  if (expected->has_position) {
    expected->position.byte_offset = numbers[0];
    expected->position.byte_length = numbers[1];
    expected->position.line = numbers[2];
    expected->position.column = numbers[3];
  }
  expected->has_record = number_present[4];
  expected->record = numbers[4];
  expected->has_field = number_present[5];
  expected->field = numbers[5];
  expected->has_limit = seen[7];
  /* The local strings match the storage field sizes, and the input lengths
     are checked before their terminating NUL is written. */
  if (expected->has_limit) {
    memcpy(storage->limit, limit, strlen(limit) + 1U);
    expected->limit = storage->limit;
  }
  expected->has_widths = number_present[7] || number_present[8];
  if (expected->has_widths != (number_present[7] && number_present[8]))
    return false;
  expected->expected_width = numbers[7];
  expected->actual_width = numbers[8];
  expected->has_first_occurrence = number_present[9] || number_present[10] ||
                                   number_present[11] || number_present[12];
  if (expected->has_first_occurrence !=
      (number_present[9] && number_present[10] && number_present[11] &&
       number_present[12]))
    return false;
  if (expected->has_first_occurrence) {
    expected->first_occurrence.byte_offset = numbers[9];
    expected->first_occurrence.byte_length = numbers[10];
    expected->first_occurrence.line = numbers[11];
    expected->first_occurrence.column = numbers[12];
  }
  expected->has_expected_actual = seen[14] || seen[15];
  if (expected->has_expected_actual != (seen[14] && seen[15]))
    return false;
  if (expected->has_expected_actual) {
    memcpy(storage->expected, expected_token, strlen(expected_token) + 1U);
    memcpy(storage->actual, actual_token, strlen(actual_token) + 1U);
    expected->expected = storage->expected;
    expected->actual = storage->actual;
  }
  if (expected->category == TABLE_CATEGORY_RESOURCE_LIMIT) {
    if (!expected->has_limit || expected->has_widths ||
        expected->has_first_occurrence || expected->has_expected_actual)
      return false;
  } else if (expected->has_limit)
    return false;
  if (expected->category == TABLE_CATEGORY_INVALID_ROW_WIDTH) {
    if (!expected->has_position || !expected->has_record ||
        !expected->has_widths ||
        expected->actual_width == expected->expected_width ||
        (expected->actual_width > expected->expected_width &&
         (!expected->has_field ||
          expected->field != expected->expected_width)) ||
        (expected->actual_width < expected->expected_width &&
         expected->has_field))
      return false;
  } else if (expected->has_widths)
    return false;
  if (expected->category == TABLE_CATEGORY_INVALID_HEADER ||
      expected->category == TABLE_CATEGORY_DUPLICATE_COLUMN) {
    if (!expected->has_position || !expected->has_record ||
        !expected->has_field || expected->record != 0U)
      return false;
  }
  if (expected->category == TABLE_CATEGORY_DUPLICATE_COLUMN) {
    if (!expected->has_first_occurrence)
      return false;
  } else if (expected->has_first_occurrence)
    return false;
  if (expected->has_field && (!expected->has_record || !expected->has_position))
    return false;
  if (expected->category != TABLE_CATEGORY_RESOURCE_LIMIT &&
      !expected->has_position)
    return false;
  if (expected->has_expected_actual) {
    static const char *const token_names[] = {
        "delimiter", "double-quote",      "LF",  "CRLF", "EOF", "field",
        "record",    "valid-utf8-scalar", "data"};
    bool valid_expected = false;
    bool valid_actual = false;
    size_t token;
    for (token = 0U; token < sizeof(token_names) / sizeof(token_names[0]);
         token++) {
      if (strcmp(expected_token, token_names[token]) == 0)
        valid_expected = true;
      if (strcmp(actual_token, token_names[token]) == 0)
        valid_actual = true;
    }
    if (!valid_expected || !valid_actual)
      return false;
  }
  return true;
}

static bool equal_errors(const TableError *actual, const TableError *expected) {
  if (actual->category != expected->category)
    return false;
  if (expected->has_position &&
      (!actual->has_position ||
       actual->position.byte_offset != expected->position.byte_offset ||
       actual->position.byte_length != expected->position.byte_length ||
       actual->position.line != expected->position.line ||
       actual->position.column != expected->position.column))
    return false;
  if (expected->has_record &&
      (!actual->has_record || actual->record != expected->record))
    return false;
  if (expected->has_field &&
      (!actual->has_field || actual->field != expected->field))
    return false;
  if (expected->has_limit &&
      (!actual->has_limit || strcmp(actual->limit, expected->limit) != 0))
    return false;
  if (expected->has_widths &&
      (!actual->has_widths ||
       actual->expected_width != expected->expected_width ||
       actual->actual_width != expected->actual_width))
    return false;
  if (expected->has_first_occurrence &&
      (!actual->has_first_occurrence ||
       actual->first_occurrence.byte_offset !=
           expected->first_occurrence.byte_offset ||
       actual->first_occurrence.byte_length !=
           expected->first_occurrence.byte_length ||
       actual->first_occurrence.line != expected->first_occurrence.line ||
       actual->first_occurrence.column != expected->first_occurrence.column))
    return false;
  if (expected->has_expected_actual &&
      (!actual->has_expected_actual ||
       (strcmp(actual->expected, expected->expected) != 0 ||
        strcmp(actual->actual, expected->actual) != 0)))
    return false;
  return true;
}

static TableStatus memory_peek(void *context, unsigned char *byte) {
  MemoryReader *reader = context;
  if (reader->cursor == reader->length)
    return TABLE_STATUS_EOF;
  *byte = reader->data[reader->cursor];
  return TABLE_STATUS_OK;
}

static TableStatus memory_consume(void *context, size_t count) {
  MemoryReader *reader = context;
  if (count > reader->length - reader->cursor)
    return TABLE_STATUS_IO_FAILURE;
  reader->cursor += count;
  return TABLE_STATUS_OK;
}

static bool write_temporary_bytes(const Bytes *bytes, char *path,
                                  size_t path_capacity) {
  static const char template[] = "/tmp/table-spec-XXXXXX";
  size_t offset = 0U;
  int descriptor;
  if (sizeof(template) > path_capacity)
    return false;
  memcpy(path, template, sizeof(template));
  descriptor = mkstemp(path);
  if (descriptor < 0)
    return false;
  while (offset < bytes->length) {
    ssize_t written =
        write(descriptor, bytes->data + offset, bytes->length - offset);
    if (written <= 0) {
      (void)close(descriptor);
      (void)unlink(path);
      return false;
    }
    offset += (size_t)written;
  }
  if (close(descriptor) != 0) {
    (void)unlink(path);
    return false;
  }
  return true;
}

static bool fixture_paths(const char *root, FixtureCase *fixture, char *options,
                          size_t options_capacity, char *values,
                          size_t values_capacity, char *error,
                          size_t error_capacity, char *output,
                          size_t output_capacity, char *limits,
                          size_t limits_capacity) {
  char directory[2048];
  char folder[2048];
  size_t relative_length = strlen(fixture->relative);
  char *slash = strrchr(fixture->relative, '/');
  char filename[1024];
  int length;
  if (slash == NULL || relative_length >= sizeof(directory) ||
      strlen(fixture->stem) + 32U >= sizeof(filename))
    return false;
  memcpy(directory, fixture->relative, (size_t)(slash - fixture->relative));
  directory[slash - fixture->relative] = '\0';
  length = snprintf(filename, sizeof(filename), "%s.options", fixture->stem);
  if (length < 0 || (size_t)length >= sizeof(filename))
    return false;
  if (!path_join(folder, sizeof(folder), root, directory) ||
      !path_join(options, options_capacity, folder, filename))
    return false;
#define COMPANION_PATH(dst, capacity, suffix)                                  \
  do {                                                                         \
    char companion[1024];                                                      \
    int result =                                                               \
        snprintf(companion, sizeof(companion), "%s%s", fixture->stem, suffix); \
    if (result < 0 || (size_t)result >= sizeof(companion) ||                   \
        !path_join(dst, capacity, folder, companion))                          \
      return false;                                                            \
  } while (0)
  COMPANION_PATH(values, values_capacity, ".expected.values");
  COMPANION_PATH(error, error_capacity, ".expected.error");
  COMPANION_PATH(output, output_capacity, ".expected.output");
  COMPANION_PATH(limits, limits_capacity, ".limits");
#undef COMPANION_PATH
  return true;
}

static int fixture_compare(const void *left, const void *right) {
  const FixtureCase *a = left;
  const FixtureCase *b = right;
  return strcmp(a->relative, b->relative);
}

static bool collect_cases(const char *root, CaseList *all) {
  size_t mode_index;
  static const char *const expected_modes[] = {"csv", "tsv"};
  static const char *const expected_categories[] = {"canonical", "invalid",
                                                    "limits", "valid"};
  char **root_names = NULL;
  size_t root_count = 0U;
  if (!read_directory_names(root, &root_names, &root_count) ||
      !names_exactly(root_names, root_count, expected_modes, 2U)) {
    free_names(root_names, root_count);
    return false;
  }
  free_names(root_names, root_count);
  for (mode_index = 0U; mode_index < 2U; mode_index++) {
    size_t category_index;
    char mode_path[2048];
    char **category_names = NULL;
    size_t category_count = 0U;
    if (!path_join(mode_path, sizeof(mode_path), root, modes[mode_index]) ||
        !read_directory_names(mode_path, &category_names, &category_count) ||
        !names_exactly(category_names, category_count, expected_categories,
                       4U)) {
      free_names(category_names, category_count);
      return false;
    }
    free_names(category_names, category_count);
    for (category_index = 0U; category_index < 4U; category_index++) {
      char category_path[2048];
      char **entries = NULL;
      size_t entry_count = 0U;
      size_t entry_index;
      CaseList local = {0};
      if (!path_join(category_path, sizeof(category_path), mode_path,
                     expected_categories[category_index]) ||
          !read_directory_names(category_path, &entries, &entry_count)) {
        free_names(entries, entry_count);
        return false;
      }
      for (entry_index = 0U; entry_index < entry_count; entry_index++) {
        char full_path[4096];
        struct stat info;
        if (!path_join(full_path, sizeof(full_path), category_path,
                       entries[entry_index]) ||
            stat(full_path, &info) != 0 || !S_ISREG(info.st_mode) ||
            !classify_file(&local, modes[mode_index],
                           expected_categories[category_index],
                           entries[entry_index], full_path)) {
          free_names(entries, entry_count);
          case_list_destroy(&local);
          return false;
        }
      }
      free_names(entries, entry_count);
      for (entry_index = 0U; entry_index < local.count; entry_index++) {
        FixtureCase *fixture = &local.items[entry_index];
        if (!companion_contract(fixture, expected_categories[category_index])) {
          case_list_destroy(&local);
          return false;
        }
        if (all->count == all->capacity) {
          size_t capacity = all->capacity == 0U ? 16U : all->capacity;
          FixtureCase *grown;
          if (capacity > SIZE_MAX / 2U ||
              capacity * 2U > SIZE_MAX / sizeof(*all->items)) {
            case_list_destroy(&local);
            return false;
          }
          capacity *= 2U;
          grown = realloc(all->items, capacity * sizeof(*all->items));
          if (grown == NULL) {
            case_list_destroy(&local);
            return false;
          }
          all->items = grown;
          all->capacity = capacity;
        }
        all->items[all->count++] = *fixture;
        memset(fixture, 0, sizeof(*fixture));
      }
      case_list_destroy(&local);
    }
  }
  if (all->count > 1U) {
    qsort(all->items, all->count, sizeof(*all->items), fixture_compare);
  }
  return all->count != 0U;
}

static bool same_category_limit(const TableError *actual, const char *limit) {
  return actual->category == TABLE_CATEGORY_RESOURCE_LIMIT &&
         actual->has_limit && strcmp(actual->limit, limit) == 0;
}

static bool run_case(const char *root, const FixtureCase *fixture,
                     const char *category, const char *container_mode) {
  char options_path[4096];
  char values_path[4096];
  char error_path[4096];
  char output_path[4096];
  char limits_path[4096];
  Bytes source = {0};
  Bytes options_bytes = {0};
  Bytes values = {0};
  Bytes expected_error_bytes = {0};
  Bytes expected_output = {0};
  Bytes limits_bytes = {0};
  CaseOptions case_options;
  TableOptions options = table_default_options();
  Table table;
  TableSourceTree tree;
  TableError actual_error;
  TableError expected_error;
  ExpectedDiagnosticStorage expected_storage = {{0}, {0}, {0}};
  TableStatus status;
  char changed_limit[64] = {0};
  bool source_expected;
  bool needs_tree;
  bool failed = false;
  char canonical_path[] = "/tmp/table-spec-XXXXXX";
  bool canonical_path_created = false;
  if (!fixture_paths(root, (FixtureCase *)fixture, options_path,
                     sizeof(options_path), values_path, sizeof(values_path),
                     error_path, sizeof(error_path), output_path,
                     sizeof(output_path), limits_path, sizeof(limits_path)) ||
      !read_file(fixture->source_path, &source) ||
      !read_file(options_path, &options_bytes) ||
      !parse_options(&options_bytes, container_mode, &case_options)) {
    failed = true;
    goto finish;
  }
  options.mode = strcmp(case_options.mode, "auto") == 0  ? TABLE_MODE_AUTO
                 : strcmp(case_options.mode, "csv") == 0 ? TABLE_MODE_CSV
                                                         : TABLE_MODE_TSV;
  options.header = strcmp(case_options.header, "present") == 0
                       ? TABLE_HEADER_PRESENT
                       : TABLE_HEADER_ABSENT;
  options.ragged =
      strcmp(case_options.ragged, "pad-empty") == 0  ? TABLE_RAGGED_PAD_EMPTY
      : strcmp(case_options.ragged, "truncate") == 0 ? TABLE_RAGGED_TRUNCATE
                                                     : TABLE_RAGGED_ERROR;
  source_expected =
      strcmp(category, "invalid") == 0 || strcmp(category, "limits") == 0;
  needs_tree = strcmp(category, "limits") == 0 && fixture->limits;
  if (fixture->limits) {
    if (!read_file(limits_path, &limits_bytes) ||
        !parse_limits(&limits_bytes, &options.limits, changed_limit,
                      sizeof(changed_limit))) {
      failed = true;
      goto finish;
    }
    needs_tree = strcmp(changed_limit, "max_retained_source_bytes") == 0 ||
                 strcmp(changed_limit, "max_syntax_metadata_units") == 0;
  }
  if (fixture->values &&
      (!read_file(values_path, &values) || !valid_text_companion(&values))) {
    failed = true;
    goto finish;
  }
  if (fixture->error &&
      (!read_file(error_path, &expected_error_bytes) ||
       !parse_expected_error(&expected_error_bytes, &expected_error,
                             &expected_storage))) {
    failed = true;
    goto finish;
  }
  if (fixture->output && !read_file(output_path, &expected_output)) {
    failed = true;
    goto finish;
  }
  table_init(&table);
  table_source_tree_init(&tree);
  memset(&actual_error, 0, sizeof(actual_error));
  if (needs_tree) {
    if (strcmp(case_options.input, "file") == 0) {
      status = table_parse_file_lossless(fixture->source_path, &options, &tree,
                                         &actual_error);
    } else {
      status = table_parse_lossless(source.data, source.length, &options, &tree,
                                    &actual_error);
    }
  } else if (strcmp(case_options.input, "file") == 0) {
    status =
        table_parse_file(fixture->source_path, &options, &table, &actual_error);
  } else if (strcmp(case_options.input, "reader") == 0) {
    MemoryReader memory = {source.data, source.length, 0U};
    TableReader reader = {&memory, memory_peek, memory_consume};
    status = table_parse_reader(&reader, &options, &table, &actual_error);
  } else {
    status = table_parse(source.data, source.length, &options, &table,
                         &actual_error);
  }
  if (fixture->limits &&
      strcmp(changed_limit, "max_canonical_output_bytes") == 0 &&
      status == TABLE_STATUS_OK) {
    TableBytes output = {0};
    status =
        table_canonical_bytes(&table, &options.limits, &output, &actual_error);
    table_bytes_destroy(&output);
  }
  if (source_expected) {
    if (status == TABLE_STATUS_OK ||
        (fixture->limits &&
         !same_category_limit(&actual_error, changed_limit)) ||
        (!fixture->limits && !equal_errors(&actual_error, &expected_error))) {
      failed = true;
      goto parsed_finish;
    }
    if (fixture->limits && !equal_errors(&actual_error, &expected_error)) {
      failed = true;
      goto parsed_finish;
    }
  } else {
    TableBytes output = {0};
    TableBytes repeated = {0};
    Table reparsed;
    TableOptions reparse_options = options;
    TableStatus reparse_status;
    table_init(&reparsed);
    if (status != TABLE_STATUS_OK ||
        !validate_values(&values, &table, false)) {
      failed = true;
      table_destroy(&reparsed);
      table_bytes_destroy(&output);
      goto parsed_finish;
    }
    status =
        table_canonical_bytes(&table, &options.limits, &output, &actual_error);
    if (status != TABLE_STATUS_OK || output.length != expected_output.length ||
        (output.length != 0U &&
         memcmp(output.data, expected_output.data, output.length) != 0))
      failed = true;
    if (!failed) {
      reparse_options.mode = table.mode;
      reparse_status = table_parse(output.data, output.length, &reparse_options,
                                   &reparsed, &actual_error);
      if (reparse_status != TABLE_STATUS_OK ||
          !table_equal_content(&table, &reparsed) ||
          !table_equal_format(&table, &reparsed)) {
        failed = true;
      } else {
        reparse_status = table_canonical_bytes(
            &reparsed, &reparse_options.limits, &repeated, &actual_error);
        if (reparse_status != TABLE_STATUS_OK ||
            repeated.length != output.length ||
            (output.length != 0U &&
             memcmp(repeated.data, output.data, output.length) != 0))
          failed = true;
      }
    }
    table_destroy(&reparsed);
    table_bytes_destroy(&repeated);
    table_bytes_destroy(&output);
    if (!failed && strcmp(category, "canonical") == 0) {
      Table consumer;
      Table consumer_reparsed;
      TableBytes consumer_output = {0};
      TableBytes consumer_repeated = {0};
      TableStatus consumer_status;
      TableOptions consumer_options = options;
      table_init(&consumer);
      table_init(&consumer_reparsed);
      if (strcmp(case_options.mode, "auto") == 0)
        consumer_options.mode = strcmp(container_mode, "csv") == 0
                                    ? TABLE_MODE_CSV
                                    : TABLE_MODE_TSV;
      memset(&actual_error, 0, sizeof(actual_error));
      if (strcmp(case_options.input, "file") == 0) {
        if (!write_temporary_bytes(&expected_output, canonical_path,
                                   sizeof(canonical_path))) {
          failed = true;
        } else {
          canonical_path_created = true;
          consumer_status = table_parse_file(canonical_path, &consumer_options,
                                             &consumer, &actual_error);
          if (consumer_status != TABLE_STATUS_OK)
            failed = true;
        }
      } else if (strcmp(case_options.input, "reader") == 0) {
        MemoryReader memory = {expected_output.data, expected_output.length, 0U};
        TableReader reader = {&memory, memory_peek, memory_consume};
        consumer_status = table_parse_reader(&reader, &consumer_options,
                                             &consumer, &actual_error);
        if (consumer_status != TABLE_STATUS_OK)
          failed = true;
      } else {
        consumer_status = table_parse(expected_output.data,
                                      expected_output.length,
                                      &consumer_options, &consumer,
                                      &actual_error);
        if (consumer_status != TABLE_STATUS_OK)
          failed = true;
      }
      if (!failed && !validate_values(&values, &consumer, true))
        failed = true;
      if (!failed) {
        consumer_status = table_canonical_bytes(
            &consumer, &consumer_options.limits, &consumer_output,
            &actual_error);
        if (consumer_status != TABLE_STATUS_OK ||
            consumer_output.length != expected_output.length ||
            (consumer_output.length != 0U &&
             memcmp(consumer_output.data, expected_output.data,
                    consumer_output.length) != 0))
          failed = true;
      }
      if (!failed) {
        TableOptions reparse_options = consumer_options;
        reparse_options.mode = consumer.mode;
        consumer_status = table_parse(consumer_output.data,
                                      consumer_output.length, &reparse_options,
                                      &consumer_reparsed, &actual_error);
        if (consumer_status != TABLE_STATUS_OK ||
            !table_equal_content(&consumer, &consumer_reparsed) ||
            !table_equal_format(&consumer, &consumer_reparsed)) {
          failed = true;
        } else {
          consumer_status = table_canonical_bytes(
              &consumer_reparsed, &reparse_options.limits, &consumer_repeated,
              &actual_error);
          if (consumer_status != TABLE_STATUS_OK ||
              consumer_repeated.length != expected_output.length ||
              (consumer_repeated.length != 0U &&
               memcmp(consumer_repeated.data, expected_output.data,
                      consumer_repeated.length) != 0))
            failed = true;
        }
      }
      table_bytes_destroy(&consumer_repeated);
      table_bytes_destroy(&consumer_output);
      table_destroy(&consumer_reparsed);
      table_destroy(&consumer);
    }
  }
parsed_finish:
  table_destroy(&table);
  table_source_tree_destroy(&tree);
finish:
  bytes_destroy(&source);
  bytes_destroy(&options_bytes);
  bytes_destroy(&values);
  bytes_destroy(&expected_error_bytes);
  bytes_destroy(&expected_output);
  bytes_destroy(&limits_bytes);
  if (canonical_path_created)
    (void)unlink(canonical_path);
  return !failed;
}

static bool discover_and_run(const char *root) {
  CaseList cases = {0};
  size_t index;
  size_t executed = 0U;
  bool success = true;
  if (!is_directory(root) || !collect_cases(root, &cases)) {
    case_list_destroy(&cases);
    return false;
  }
  for (index = 0U; index < cases.count; index++) {
    FixtureCase *fixture = &cases.items[index];
    char *first = strchr(fixture->relative, '/');
    char *second;
    char mode[8];
    char category[16];
    size_t mode_length;
    size_t category_length;
    if (first == NULL || (second = strchr(first + 1, '/')) == NULL) {
      success = false;
      break;
    }
    mode_length = (size_t)(first - fixture->relative);
    category_length = (size_t)(second - first - 1);
    memcpy(mode, fixture->relative, mode_length);
    mode[mode_length] = '\0';
    memcpy(category, first + 1, category_length);
    category[category_length] = '\0';
    if (!run_case(root, fixture, category, mode)) {
      (void)fprintf(stderr, "C spec: failed case %s\n", fixture->relative);
      success = false;
      break;
    }
    executed++;
  }
  if (success && (index != cases.count || executed != cases.count))
    success = false;
  if (success && cases.count == 0U)
    success = false;
  if (success)
    (void)printf("C spec: %zu fixtures passed\n", cases.count);
  case_list_destroy(&cases);
  return success;
}

int main(int argc, char **argv) {
  const char *root = argc > 1 ? argv[1] : "tests/fixtures/spec";
  if (argc > 2)
    return fail(root, "unexpected argument");
  if (!discover_and_run(root))
    return fail(root, "fixture discovery or execution failed");
  return 0;
}
