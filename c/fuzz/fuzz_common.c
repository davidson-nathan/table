#include "fuzz_common.h"

#include "table.h"

#include <dirent.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct SeedNames {
  char **items;
  size_t count;
  size_t capacity;
} SeedNames;

typedef struct SourceBytes {
  unsigned char *data;
  size_t length;
} SourceBytes;

static int compare_names(const void *left, const void *right) {
  const char *const *a = left;
  const char *const *b = right;
  return strcmp(*a, *b);
}

static bool add_name(SeedNames *names, const char *name) {
  char **grown;
  char *copy;
  size_t capacity;
  if (names->count == names->capacity) {
    capacity = names->capacity == 0U ? 8U : names->capacity;
    if (capacity > SIZE_MAX / 2U ||
        capacity * 2U > SIZE_MAX / sizeof(*names->items))
      return false;
    capacity *= 2U;
    grown = realloc(names->items, capacity * sizeof(*names->items));
    if (grown == NULL)
      return false;
    names->items = grown;
    names->capacity = capacity;
  }
  if (strlen(name) == SIZE_MAX)
    return false;
  copy = malloc(strlen(name) + 1U);
  if (copy == NULL)
    return false;
  memcpy(copy, name, strlen(name) + 1U);
  names->items[names->count++] = copy;
  return true;
}

static void names_destroy(SeedNames *names) {
  size_t index;
  for (index = 0U; index < names->count; index++)
    free(names->items[index]);
  free(names->items);
  memset(names, 0, sizeof(*names));
}

static bool seed_names_read(const char *directory_path, SeedNames *names) {
  DIR *directory = opendir(directory_path);
  struct dirent *entry;
  if (directory == NULL)
    return false;
  while ((entry = readdir(directory)) != NULL) {
    size_t length = strlen(entry->d_name);
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
      continue;
    if (length <= 4U || (strcmp(entry->d_name + length - 4U, ".csv") != 0 &&
                         strcmp(entry->d_name + length - 4U, ".tsv") != 0)) {
      (void)closedir(directory);
      return false;
    }
    if (!add_name(names, entry->d_name)) {
      (void)closedir(directory);
      return false;
    }
  }
  if (closedir(directory) != 0)
    return false;
  if (names->count == 0U)
    return false;
  qsort(names->items, names->count, sizeof(*names->items), compare_names);
  return true;
}

static bool path_join(char *path, size_t capacity, const char *directory,
                      const char *name) {
  int length = snprintf(path, capacity, "%s/%s", directory, name);
  return length >= 0 && (size_t)length < capacity;
}

static bool read_seed(const char *path, SourceBytes *source) {
  FILE *file = fopen(path, "rb");
  long end;
  size_t length;
  unsigned char *data = NULL;
  if (file == NULL)
    return false;
  if (fseek(file, 0L, SEEK_END) != 0 || (end = ftell(file)) < 0L ||
      fseek(file, 0L, SEEK_SET) != 0 || (uintmax_t)end > UINTMAX_C(1048576)) {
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
  source->data = data;
  source->length = length;
  return true;
}

static void source_destroy(SourceBytes *source) {
  free(source->data);
  source->data = NULL;
  source->length = 0U;
}

static TableMode seed_mode(const char *name) {
  size_t length = strlen(name);
  return length >= 4U && strcmp(name + length - 4U, ".tsv") == 0
             ? TABLE_MODE_TSV
             : TABLE_MODE_CSV;
}

static TableOptions bounded_options(TableMode mode, unsigned int flavor,
                                    unsigned int variant) {
  TableOptions options = table_default_options();
  options.mode = mode;
  options.limits.max_input_bytes = INT64_C(1048576);
  options.limits.max_records = INT64_C(10000);
  options.limits.max_data_rows = INT64_C(10000);
  options.limits.max_fields_per_record = INT64_C(4096);
  options.limits.max_total_fields = INT64_C(50000);
  options.limits.max_columns = INT64_C(4096);
  options.limits.max_header_bytes = INT64_C(262144);
  options.limits.max_cell_bytes = INT64_C(65536);
  options.limits.max_total_cell_bytes = INT64_C(1048576);
  options.limits.max_retained_source_bytes = INT64_C(1048576);
  options.limits.max_syntax_metadata_units = INT64_C(100000);
  options.limits.max_diagnostic_bytes = INT64_C(4096);
  options.limits.max_canonical_output_bytes = INT64_C(1048576);
  if (flavor != 0U) {
    options.header =
        (variant & 1U) == 0U ? TABLE_HEADER_ABSENT : TABLE_HEADER_PRESENT;
    options.ragged = (TableRaggedPolicy)(variant % 3U);
  }
  return options;
}

static bool same_error(const TableError *left, const TableError *right) {
  if (left->category != right->category ||
      left->has_position != right->has_position ||
      left->has_record != right->has_record ||
      left->has_field != right->has_field ||
      left->has_limit != right->has_limit ||
      left->has_widths != right->has_widths ||
      left->has_first_occurrence != right->has_first_occurrence ||
      left->has_expected_actual != right->has_expected_actual)
    return false;
  if (left->has_position &&
      (left->position.byte_offset != right->position.byte_offset ||
       left->position.byte_length != right->position.byte_length ||
       left->position.line != right->position.line ||
       left->position.column != right->position.column))
    return false;
  if (left->has_record && left->record != right->record)
    return false;
  if (left->has_field && left->field != right->field)
    return false;
  if (left->has_limit && strcmp(left->limit, right->limit) != 0)
    return false;
  if (left->has_widths && (left->expected_width != right->expected_width ||
                           left->actual_width != right->actual_width))
    return false;
  if (left->has_first_occurrence &&
      (left->first_occurrence.byte_offset !=
           right->first_occurrence.byte_offset ||
       left->first_occurrence.byte_length !=
           right->first_occurrence.byte_length ||
       left->first_occurrence.line != right->first_occurrence.line ||
       left->first_occurrence.column != right->first_occurrence.column))
    return false;
  if (left->has_expected_actual &&
      (strcmp(left->expected, right->expected) != 0 ||
       strcmp(left->actual, right->actual) != 0))
    return false;
  return true;
}

static bool same_bytes(const TableBytes *left, const TableBytes *right) {
  return left->length == right->length &&
         (left->length == 0U ||
          memcmp(left->data, right->data, left->length) == 0);
}

static bool execute_input(const SourceBytes *source, TableMode mode,
                          unsigned int flavor, unsigned int variant) {
  TableOptions options = bounded_options(mode, flavor, variant);
  Table first;
  Table second;
  TableError first_error;
  TableError second_error;
  TableStatus first_status;
  TableStatus second_status;
  bool okay = true;
  table_init(&first);
  table_init(&second);
  first_status =
      table_parse(source->data, source->length, &options, &first, &first_error);
  second_status = table_parse(source->data, source->length, &options, &second,
                              &second_error);
  if (first_status != second_status ||
      !same_error(&first_error, &second_error)) {
    okay = false;
  } else if (first_status == TABLE_STATUS_OK &&
             !table_equal_full(&first, &second)) {
    okay = false;
  }
  if (okay && first_status == TABLE_STATUS_OK && flavor == 2U) {
    TableBytes encoded = {0};
    TableBytes repeated = {0};
    Table parsed;
    TableError error;
    TableStatus status;
    table_init(&parsed);
    status = table_marshal(&first, &options, &encoded, &error);
    if (status != TABLE_STATUS_OK) {
      okay = false;
    } else {
      status =
          table_parse(encoded.data, encoded.length, &options, &parsed, &error);
      if (status != TABLE_STATUS_OK || !table_equal_content(&first, &parsed) ||
          !table_equal_format(&first, &parsed)) {
        okay = false;
      } else {
        status = table_marshal(&parsed, &options, &repeated, &error);
        if (status != TABLE_STATUS_OK || !same_bytes(&encoded, &repeated)) {
          okay = false;
        }
      }
    }
    table_bytes_destroy(&encoded);
    table_bytes_destroy(&repeated);
    table_destroy(&parsed);
  }
  table_destroy(&first);
  table_destroy(&second);
  return okay;
}

static unsigned char mutation_byte(unsigned int variant) {
  static const unsigned char bytes[] = {'"',  ',',   '\t',  '\n',
                                        '\r', 0xffU, 0x00U, 0x7fU};
  return bytes[variant % (unsigned int)sizeof(bytes)];
}

static bool replay_seed(const SourceBytes *seed, const char *name,
                        unsigned int flavor) {
  unsigned int variant;
  TableMode mode = seed_mode(name);
  if (!execute_input(seed, mode, flavor, 0U))
    return false;
  for (variant = 1U; variant <= 8U; variant++) {
    SourceBytes mutated = {0};
    uint64_t hash = UINT64_C(1469598103934665603);
    size_t index;
    if (seed->length != 0U) {
      mutated.data = malloc(seed->length);
      if (mutated.data == NULL)
        return false;
      memcpy(mutated.data, seed->data, seed->length);
      mutated.length = seed->length;
      for (index = 0U; index < seed->length; index++) {
        hash ^= seed->data[index];
        hash *= UINT64_C(1099511628211);
      }
      index = (size_t)((hash + variant * UINT64_C(2654435761)) %
                       (uint64_t)seed->length);
      mutated.data[index] = mutation_byte(variant);
    }
    if (!execute_input(&mutated, mode, flavor,
                       (unsigned int)(hash ^ variant))) {
      source_destroy(&mutated);
      return false;
    }
    source_destroy(&mutated);
  }
  return true;
}

int table_fuzz_replay(const char *seed_directory, unsigned int flavor) {
  SeedNames names = {0};
  size_t index;
  if (seed_directory == NULL || flavor > 2U ||
      !seed_names_read(seed_directory, &names)) {
    names_destroy(&names);
    (void)fprintf(stderr, "C fuzz: seed discovery failed: %s\n",
                  seed_directory == NULL ? "(null)" : seed_directory);
    return 1;
  }
  for (index = 0U; index < names.count; index++) {
    char path[4096];
    SourceBytes seed = {0};
    bool success;
    if (!path_join(path, sizeof(path), seed_directory, names.items[index]) ||
        !read_seed(path, &seed)) {
      source_destroy(&seed);
      (void)fprintf(stderr, "C fuzz: cannot read seed %s\n",
                    names.items[index]);
      names_destroy(&names);
      return 1;
    }
    success = replay_seed(&seed, names.items[index], flavor);
    source_destroy(&seed);
    if (!success) {
      (void)fprintf(stderr, "C fuzz: nondeterministic or invalid replay %s\n",
                    names.items[index]);
      names_destroy(&names);
      return 1;
    }
  }
  (void)printf("C fuzz: replayed %zu seeds and deterministic mutations\n",
               names.count);
  names_destroy(&names);
  return 0;
}
