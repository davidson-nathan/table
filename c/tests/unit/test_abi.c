#include "table_abi.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void check(bool condition, const char *message) {
  if (!condition) {
    (void)fprintf(stderr, "C ABI: %s\n", message);
    failures++;
  }
}

static table_abi_options defaults(void) {
  table_abi_options options;
  memset(&options, 0, sizeof(options));
  options.struct_size = sizeof(options);
  options.limits.struct_size = sizeof(options.limits);
  check(table_abi_default_options(&options) == TABLE_ABI_STATUS_OK,
        "default options");
  return options;
}

static table_abi_error error_value(void) {
  table_abi_error error;
  memset(&error, 0, sizeof(error));
  error.struct_size = sizeof(error);
  return error;
}

static void test_lifecycle_and_failures(void) {
  static const unsigned char valid[] = "a,b\n";
  static const unsigned char invalid[] = "\"";
  table_abi_options options = defaults();
  table_abi_error error = error_value();
  table_abi_table *first = NULL;
  table_abi_table *second = NULL;
  table_abi_source_tree *tree = NULL;
  table_abi_bytes bytes = {sizeof(bytes), NULL, 0U};
  table_abi_status status;

  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &first, &error) ==
            TABLE_ABI_STATUS_OK,
        "first parse succeeds");
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &second, &error) ==
            TABLE_ABI_STATUS_OK,
        "repeated parse succeeds");
  table_abi_table_destroy(&first);
  check(first == NULL, "destroy nulls table");
  table_abi_table_destroy(&first);
  table_abi_table_destroy(&second);
  check(second == NULL, "second table destroyed");

  status = table_abi_parse(invalid, sizeof(invalid) - 1U, &options, &first,
                           &error);
  check(status == TABLE_ABI_STATUS_ERROR && first == NULL,
        "failed parse publishes no handle");
  table_abi_table_destroy(&first);
  check(first == NULL, "destroy after failed parse is safe");

  options.mode = INT32_C(77);
  status = table_abi_parse(valid, sizeof(valid) - 1U, &options, &first, &error);
  check(status == TABLE_ABI_STATUS_INVALID_ARGUMENT && first == NULL,
        "unknown enum rejected");

  options = defaults();
  options.struct_size = sizeof(options) - 1U;
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &first, &error) ==
            TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            first == NULL,
        "small options rejected without handle");
  options = defaults();
  options.limits.struct_size = sizeof(options.limits) - 1U;
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &first, &error) ==
            TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            first == NULL,
        "small nested limits rejected");
  options = defaults();
  error.category = TABLE_ABI_CATEGORY_IO_FAILURE;
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, NULL, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_ABI_CATEGORY_IO_FAILURE &&
            table_abi_parse_lossless(valid, sizeof(valid) - 1U, &options, NULL,
                                     &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_ABI_CATEGORY_IO_FAILURE &&
            table_abi_parse_file(
                "tests/fixtures/spec/csv/valid/singleton-empty.csv", &options,
                NULL, &error) == TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_ABI_CATEGORY_IO_FAILURE &&
            table_abi_parse_file_lossless(
                "tests/fixtures/spec/csv/valid/singleton-empty.csv", &options,
                NULL, &error) == TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_ABI_CATEGORY_IO_FAILURE,
        "null parse outputs rejected without changing error");
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &first, NULL) ==
            TABLE_ABI_STATUS_OK,
        "null error accepted");
  table_abi_table_destroy(&first);
  check(table_abi_parse(NULL, 0U, &options, &first, &error) ==
            TABLE_ABI_STATUS_OK,
        "empty null source accepted");
  table_abi_table_destroy(&first);
  check(table_abi_parse_file(NULL, &options, &first, &error) ==
            TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            first == NULL,
        "null path rejected without handle");

  check(table_abi_parse_lossless(valid, sizeof(valid) - 1U, &options, &tree,
                                 &error) == TABLE_ABI_STATUS_OK,
        "lossless parse succeeds");
  check(table_abi_source_tree_table(tree) != NULL, "borrowed table view exists");
  {
    const table_abi_table *view = table_abi_source_tree_table(tree);
    table_abi_source_tree *wrong_tree = (table_abi_source_tree *)view;
    table_abi_source_tree_destroy(&wrong_tree);
    check(wrong_tree == (table_abi_source_tree *)view && tree != NULL &&
              table_abi_source_tree_length(tree) > 0U,
          "tree destroy rejects table pointer");
    check(table_abi_unmarshal(valid, sizeof(valid) - 1U, &options,
                              (table_abi_table *)view, &error) ==
              TABLE_ABI_STATUS_INVALID_ARGUMENT,
          "borrowed view rejected as unmarshal destination");
  }
  {
    table_abi_table *wrong_table = (table_abi_table *)tree;
    table_abi_table_destroy(&wrong_table);
    check(wrong_table == (table_abi_table *)tree,
          "table destroy preserves mismatched handle");
    check(table_abi_unmarshal(valid, sizeof(valid) - 1U, &options,
                              (table_abi_table *)tree, &error) ==
              TABLE_ABI_STATUS_INVALID_ARGUMENT,
          "source tree rejected as unmarshal destination");
  }
  check(tree != NULL && table_abi_source_tree_length(tree) > 0U,
        "table destroy rejects tree pointer");
  table_abi_source_tree_destroy(&tree);
  check(tree == NULL, "source tree destroy nulls handle");
  table_abi_source_tree_destroy(&tree);
}

static void test_bytes_and_spans(void) {
  static const unsigned char valid[] = "a\n";
  static const unsigned char wrong[] = "bad\n";
  table_abi_options options = defaults();
  table_abi_error error = error_value();
  table_abi_source_tree *tree = NULL;
  table_abi_table *table = NULL;
  table_abi_bytes bytes = {sizeof(bytes), NULL, 0U};
  table_abi_limits limits;
  table_abi_source_span span = {sizeof(span), 99U, 99U};
  table_abi_status status;
  size_t output_length;

  check(table_abi_column_count(NULL) == 0U &&
            table_abi_row_count(NULL) == 0U &&
            !table_abi_cell(NULL, 0U, 0U, NULL, NULL) &&
            !table_abi_column_name(NULL, 0U, NULL, NULL) &&
            !table_abi_column_index(NULL, NULL, 0U, NULL),
        "null table accessors return empty results");
  check(!table_abi_source_identity_copy(NULL, &bytes) &&
            !table_abi_source_record_span(NULL, 0U, &span) &&
            !table_abi_source_field_span(NULL, 0U, 0U, &span) &&
            !table_abi_source_cell_span(NULL, 0U, 0U, &span) &&
            !table_abi_source_tree_has_bom(NULL) &&
            table_abi_source_tree_length(NULL) == 0U &&
            table_abi_source_tree_table(NULL) == NULL,
        "null tree accessors return empty results");
  check(table_abi_canonical_bytes(NULL, NULL, &bytes, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            table_abi_marshal(NULL, NULL, &bytes, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            table_abi_canonical_bytes(NULL, NULL, NULL, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            table_abi_marshal(NULL, NULL, NULL, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            !table_abi_source_identity_copy(NULL, NULL),
        "null encoder inputs are rejected");
  table_abi_table_destroy(NULL);
  table_abi_source_tree_destroy(NULL);
  table_abi_bytes_destroy(NULL);
  check(table_abi_parse(NULL, 0U, NULL, NULL, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            table_abi_parse_lossless(NULL, 0U, NULL, NULL, &error) ==
                TABLE_ABI_STATUS_INVALID_ARGUMENT,
        "null handle outputs are rejected");
  {
    table_abi_error small_error = {0};
    small_error.struct_size = sizeof(table_abi_error) - 1U;
    check(table_abi_parse(valid, sizeof(valid) - 1U, NULL, &table,
                          &small_error) ==
              TABLE_ABI_STATUS_INVALID_ARGUMENT,
          "undersized error value is rejected");
  }

  check(table_abi_parse_lossless(valid, sizeof(valid) - 1U, &options, &tree,
                                 &error) == TABLE_ABI_STATUS_OK,
        "span source parses");
  check(table_abi_source_record_span(tree, 0U, &span) &&
            span.byte_offset == 0U,
        "record span copied");
  check(!table_abi_source_record_span(tree, 0U, NULL) &&
            !table_abi_source_identity_copy(tree, NULL),
        "null source output pointers are rejected");
  check(!table_abi_source_record_span(tree, 0U, &(table_abi_source_span){1U, 0U, 0U}),
        "undersized span rejected");
  check(table_abi_source_identity_copy(tree, &bytes) &&
            bytes.length == sizeof(valid) - 1U,
        "identity copied");
  table_abi_bytes_destroy(&bytes);
  check(bytes.data == NULL && bytes.length == 0U, "bytes destroy zeroes output");
  table_abi_source_tree_destroy(&tree);

  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &table, &error) ==
            TABLE_ABI_STATUS_OK,
        "encode source parses");
  check(!table_abi_cell(table, 0U, 0U, NULL, &output_length) &&
            !table_abi_column_name(table, 0U, NULL, &output_length) &&
            !table_abi_column_index(table, NULL, 0U, NULL),
        "null table accessor outputs are rejected");
  status = table_abi_canonical_bytes(table, NULL, &bytes, &error);
  check(status == TABLE_ABI_STATUS_OK, "canonical bytes succeed");
  table_abi_bytes_destroy(&bytes);
  options.mode = TABLE_ABI_MODE_TSV;
  status = table_abi_marshal(table, &options, &bytes, &error);
  check(status == TABLE_ABI_STATUS_INVALID_ARGUMENT &&
            error.category == TABLE_ABI_CATEGORY_INVALID_MODE &&
            bytes.data == NULL &&
            bytes.length == 0U,
        "marshal mode mismatch is invalid");
  options = defaults();
  memset(&limits, 0, sizeof(limits));
  limits.struct_size = sizeof(limits);
  check(table_abi_default_limits(&limits) == TABLE_ABI_STATUS_OK,
        "default output limits");
  limits.max_canonical_output_bytes = 1;
  status = table_abi_canonical_bytes(table, &limits, &bytes, &error);
  check(status == TABLE_ABI_STATUS_ERROR &&
            error.category == TABLE_ABI_CATEGORY_RESOURCE_LIMIT &&
            error.has_limit && error.limit != NULL &&
            strcmp(error.limit, "max_canonical_output_bytes") == 0 &&
            bytes.data == NULL && bytes.length == 0U,
        "canonical output limit reports resource failure");
  table_abi_table_destroy(&table);
  bytes.struct_size = sizeof(bytes) - 1U;
  check(table_abi_parse(valid, sizeof(valid) - 1U, NULL, &table, &error) ==
            TABLE_ABI_STATUS_OK,
        "second table parses");
  status = table_abi_canonical_bytes(table, NULL, &bytes, &error);
  check(status == TABLE_ABI_STATUS_INVALID_ARGUMENT && bytes.data == NULL &&
            bytes.length == 0U,
        "undersized bytes output rejected and empty");
  table_abi_table_destroy(&table);

  {
    table_abi_bytes undersized = {sizeof(table_abi_bytes) - 1U, NULL, 0U};
    table_abi_bytes_destroy(&undersized);
    check(undersized.struct_size == sizeof(table_abi_bytes) - 1U &&
              undersized.data == NULL && undersized.length == 0U,
          "undersized bytes destroy leaves value unchanged");
  }
  options = defaults();
  options.header = INT32_C(77);
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &table, &error) ==
            TABLE_ABI_STATUS_INVALID_ARGUMENT,
        "unknown header input is rejected");
  options = defaults();
  options.ragged = INT32_C(77);
  check(table_abi_parse(valid, sizeof(valid) - 1U, &options, &table, &error) ==
            TABLE_ABI_STATUS_INVALID_ARGUMENT,
        "unknown ragged input is rejected");

  status = table_abi_parse(wrong, sizeof(wrong) - 1U, NULL, &table, &error);
  check(status == TABLE_ABI_STATUS_OK, "failure case source parses");
  table_abi_table_destroy(&table);
}

int main(void) {
  test_lifecycle_and_failures();
  test_bytes_and_spans();
  return failures == 0 ? 0 : 1;
}
