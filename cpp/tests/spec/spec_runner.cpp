#define _POSIX_C_SOURCE 200809L

#include "table/table.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

constexpr std::array<std::string_view, 2> kModes{"csv", "tsv"};
constexpr std::array<std::string_view, 4> kCategories{
    "valid", "invalid", "canonical", "limits"};
constexpr std::array<std::string_view, 5> kCompanions{
    ".options", ".expected.values", ".expected.error", ".expected.output",
    ".limits"};
constexpr std::array<std::string_view, 14> kLimitNames{
    "max_input_bytes",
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

struct ByteLess {
  bool operator()(const std::string& left, const std::string& right) const noexcept {
    return std::lexicographical_compare(
        left.begin(), left.end(), right.begin(), right.end(),
        [](char a, char b) {
          return static_cast<unsigned char>(a) < static_cast<unsigned char>(b);
        });
  }
};

using ErrorFields = std::map<std::string, std::string, ByteLess>;

struct Fixture {
  std::string mode_directory;
  std::string category;
  std::string stem;
  std::string relative_source;
  fs::path source_path;
  std::map<std::string, fs::path, ByteLess> companions;
};

struct FixtureOptions {
  std::string input;
  table::Mode mode{table::Mode::Csv};
  bool auto_mode{};
  table::HeaderMode header{table::HeaderMode::Absent};
  table::RaggedPolicy ragged{table::RaggedPolicy::Error};
};

struct Json {
  enum class Kind { Null, Boolean, Number, String, Array, Object } kind{Kind::Null};
  bool boolean{};
  std::string text;
  std::vector<Json> array;
  std::vector<std::pair<std::string, Json>> object;

  bool operator==(const Json& other) const {
    if (kind != other.kind) {
      return false;
    }
    switch (kind) {
      case Kind::Null:
        return true;
      case Kind::Boolean:
        return boolean == other.boolean;
      case Kind::Number:
      case Kind::String:
        return text == other.text;
      case Kind::Array:
        return array == other.array;
      case Kind::Object:
        return object == other.object;
    }
    return false;
  }
};

void append_view(std::string& output, std::string_view value) {
  output.append(value.data(), value.size());
}

bool decode_utf8(std::string_view bytes, std::size_t offset,
                 std::uint32_t& scalar, std::size_t& width) noexcept {
  if (offset >= bytes.size()) {
    return false;
  }
  const auto first = static_cast<unsigned char>(bytes[offset]);
  const auto continuation = [&bytes](std::size_t index) noexcept {
    return index < bytes.size() &&
           static_cast<unsigned char>(bytes[index]) >= 0x80U &&
           static_cast<unsigned char>(bytes[index]) <= 0xbfU;
  };
  if (first <= 0x7fU) {
    scalar = first;
    width = 1;
    return true;
  }
  if (first >= 0xc2U && first <= 0xdfU) {
    if (!continuation(offset + 1)) {
      return false;
    }
    scalar = ((first & 0x1fU) << 6U) |
             (static_cast<unsigned char>(bytes[offset + 1]) & 0x3fU);
    width = 2;
    return true;
  }
  if (first >= 0xe0U && first <= 0xefU) {
    if (offset + 2 >= bytes.size()) {
      return false;
    }
    const auto second = static_cast<unsigned char>(bytes[offset + 1]);
    const auto third = static_cast<unsigned char>(bytes[offset + 2]);
    if (!continuation(offset + 2) ||
        (first == 0xe0U && (second < 0xa0U || second > 0xbfU)) ||
        (first == 0xedU && (second < 0x80U || second > 0x9fU)) ||
        (first != 0xe0U && first != 0xedU &&
         (second < 0x80U || second > 0xbfU))) {
      return false;
    }
    scalar = ((first & 0x0fU) << 12U) | ((second & 0x3fU) << 6U) |
             (third & 0x3fU);
    width = 3;
    return true;
  }
  if (first >= 0xf0U && first <= 0xf4U) {
    if (offset + 3 >= bytes.size()) {
      return false;
    }
    const auto second = static_cast<unsigned char>(bytes[offset + 1]);
    const auto third = static_cast<unsigned char>(bytes[offset + 2]);
    const auto fourth = static_cast<unsigned char>(bytes[offset + 3]);
    if (!continuation(offset + 2) || !continuation(offset + 3) ||
        (first == 0xf0U && (second < 0x90U || second > 0xbfU)) ||
        (first == 0xf4U && (second < 0x80U || second > 0x8fU)) ||
        (first != 0xf0U && first != 0xf4U &&
         (second < 0x80U || second > 0xbfU))) {
      return false;
    }
    scalar = ((first & 0x07U) << 18U) | ((second & 0x3fU) << 12U) |
             ((third & 0x3fU) << 6U) | (fourth & 0x3fU);
    width = 4;
    return true;
  }
  return false;
}

bool valid_utf8(std::string_view bytes) noexcept {
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    std::uint32_t scalar = 0;
    std::size_t width = 0;
    if (!decode_utf8(bytes, offset, scalar, width)) {
      return false;
    }
    offset += width;
  }
  return true;
}

bool read_file(const fs::path& path, std::string& contents,
               std::uintmax_t maximum = 128U * 1024U * 1024U) {
  std::error_code error;
  const auto length = fs::file_size(path, error);
  if (error || length > maximum) {
    return false;
  }
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open()) {
    return false;
  }
  contents.assign(std::istreambuf_iterator<char>(file),
                  std::istreambuf_iterator<char>());
  return !file.bad() && contents.size() == length;
}

bool valid_text_companion(std::string_view contents) noexcept {
  if (contents.empty() || contents.back() != '\n' ||
      (contents.size() >= 3 &&
       static_cast<unsigned char>(contents[0]) == 0xefU &&
       static_cast<unsigned char>(contents[1]) == 0xbbU &&
       static_cast<unsigned char>(contents[2]) == 0xbfU) ||
      contents.find('\r') != std::string_view::npos || !valid_utf8(contents)) {
    return false;
  }
  std::size_t start = 0;
  while (start + 1 < contents.size()) {
    const auto end = contents.find('\n', start);
    if (end == std::string_view::npos || end == start) {
      return false;
    }
    const auto line = contents.substr(start, end - start);
    const auto whitespace = [](unsigned char byte) {
      return byte == ' ' || byte == '\t' || byte == '\v' || byte == '\f';
    };
    if (whitespace(static_cast<unsigned char>(line.front())) ||
        whitespace(static_cast<unsigned char>(line.back()))) {
      return false;
    }
    for (const unsigned char byte : line) {
      if (byte < 0x20U && byte != '\t') {
        return false;
      }
    }
    start = end + 1;
  }
  return start == contents.size();
}

void append_utf8(std::string& output, std::uint32_t scalar) {
  if (scalar <= 0x7fU) {
    output.push_back(static_cast<char>(scalar));
  } else if (scalar <= 0x7ffU) {
    output.push_back(static_cast<char>(0xc0U | (scalar >> 6U)));
    output.push_back(static_cast<char>(0x80U | (scalar & 0x3fU)));
  } else if (scalar <= 0xffffU) {
    output.push_back(static_cast<char>(0xe0U | (scalar >> 12U)));
    output.push_back(static_cast<char>(0x80U | ((scalar >> 6U) & 0x3fU)));
    output.push_back(static_cast<char>(0x80U | (scalar & 0x3fU)));
  } else {
    output.push_back(static_cast<char>(0xf0U | (scalar >> 18U)));
    output.push_back(static_cast<char>(0x80U | ((scalar >> 12U) & 0x3fU)));
    output.push_back(static_cast<char>(0x80U | ((scalar >> 6U) & 0x3fU)));
    output.push_back(static_cast<char>(0x80U | (scalar & 0x3fU)));
  }
}

class JsonParser {
 public:
  explicit JsonParser(std::string_view input) : input_(input) {}

  bool parse(Json& output) {
    return parse_value(output) && cursor_ == input_.size();
  }

 private:
  bool parse_value(Json& output) {
    if (cursor_ >= input_.size()) {
      return false;
    }
    const char current = input_[cursor_];
    if (current == '"') {
      output.kind = Json::Kind::String;
      return parse_string(output.text);
    }
    if (current == '[') {
      return parse_array(output);
    }
    if (current == '{') {
      return parse_object(output);
    }
    if (current == 't' && consume_literal("true")) {
      output.kind = Json::Kind::Boolean;
      output.boolean = true;
      return true;
    }
    if (current == 'f' && consume_literal("false")) {
      output.kind = Json::Kind::Boolean;
      output.boolean = false;
      return true;
    }
    if (current == 'n' && consume_literal("null")) {
      output.kind = Json::Kind::Null;
      return true;
    }
    return parse_number(output);
  }

  bool parse_string(std::string& output) {
    if (cursor_ >= input_.size() || input_[cursor_] != '"') {
      return false;
    }
    ++cursor_;
    while (cursor_ < input_.size()) {
      const auto byte = static_cast<unsigned char>(input_[cursor_]);
      if (byte == '"') {
        ++cursor_;
        return true;
      }
      if (byte == '\\') {
        ++cursor_;
        if (cursor_ >= input_.size()) {
          return false;
        }
        const char escape = input_[cursor_++];
        switch (escape) {
          case '"':
            output.push_back('"');
            break;
          case '\\':
            output.push_back('\\');
            break;
          case '/':
            output.push_back('/');
            break;
          case 'b':
            output.push_back('\b');
            break;
          case 'f':
            output.push_back('\f');
            break;
          case 'n':
            output.push_back('\n');
            break;
          case 'r':
            output.push_back('\r');
            break;
          case 't':
            output.push_back('\t');
            break;
          case 'u': {
            std::uint32_t scalar = 0;
            if (!parse_code_unit(scalar)) {
              return false;
            }
            if (scalar >= 0xd800U && scalar <= 0xdbffU) {
              if (input_.size() - cursor_ < 6 || input_[cursor_] != '\\' ||
                  input_[cursor_ + 1] != 'u') {
                return false;
              }
              cursor_ += 2;
              std::uint32_t low = 0;
              if (!parse_code_unit(low) || low < 0xdc00U || low > 0xdfffU) {
                return false;
              }
              scalar = 0x10000U + ((scalar - 0xd800U) << 10U) +
                       (low - 0xdc00U);
            } else if (scalar >= 0xdc00U && scalar <= 0xdfffU) {
              return false;
            }
            append_utf8(output, scalar);
            break;
          }
          default:
            return false;
        }
        continue;
      }
      if (byte < 0x20U) {
        return false;
      }
      if (byte < 0x80U) {
        output.push_back(static_cast<char>(byte));
        ++cursor_;
        continue;
      }
      std::uint32_t scalar = 0;
      std::size_t width = 0;
      if (!decode_utf8(input_, cursor_, scalar, width)) {
        return false;
      }
      append_view(output, input_.substr(cursor_, width));
      cursor_ += width;
    }
    return false;
  }

  bool parse_code_unit(std::uint32_t& value) noexcept {
    if (input_.size() - cursor_ < 4) {
      return false;
    }
    value = 0;
    for (std::size_t index = 0; index < 4; ++index) {
      const char digit = input_[cursor_++];
      value <<= 4U;
      if (digit >= '0' && digit <= '9') {
        value |= static_cast<std::uint32_t>(digit - '0');
      } else if (digit >= 'a' && digit <= 'f') {
        value |= static_cast<std::uint32_t>(digit - 'a' + 10);
      } else if (digit >= 'A' && digit <= 'F') {
        value |= static_cast<std::uint32_t>(digit - 'A' + 10);
      } else {
        return false;
      }
    }
    return true;
  }

  bool parse_array(Json& output) {
    ++cursor_;
    output.kind = Json::Kind::Array;
    if (cursor_ < input_.size() && input_[cursor_] == ']') {
      ++cursor_;
      return true;
    }
    while (true) {
      Json value;
      if (!parse_value(value)) {
        return false;
      }
      output.array.push_back(std::move(value));
      if (cursor_ >= input_.size()) {
        return false;
      }
      if (input_[cursor_] == ']') {
        ++cursor_;
        return true;
      }
      if (input_[cursor_++] != ',') {
        return false;
      }
    }
  }

  bool parse_object(Json& output) {
    ++cursor_;
    output.kind = Json::Kind::Object;
    if (cursor_ < input_.size() && input_[cursor_] == '}') {
      ++cursor_;
      return true;
    }
    while (true) {
      std::string key;
      if (!parse_string(key) || cursor_ >= input_.size() || input_[cursor_++] != ':') {
        return false;
      }
      for (const auto& item : output.object) {
        if (item.first == key) {
          return false;
        }
      }
      Json value;
      if (!parse_value(value)) {
        return false;
      }
      output.object.emplace_back(std::move(key), std::move(value));
      if (cursor_ >= input_.size()) {
        return false;
      }
      if (input_[cursor_] == '}') {
        ++cursor_;
        return true;
      }
      if (input_[cursor_++] != ',') {
        return false;
      }
    }
  }

  bool parse_number(Json& output) {
    const std::size_t start = cursor_;
    if (cursor_ < input_.size() && input_[cursor_] == '-') {
      ++cursor_;
    }
    if (cursor_ >= input_.size()) {
      return false;
    }
    if (input_[cursor_] == '0') {
      ++cursor_;
      if (cursor_ < input_.size() && input_[cursor_] >= '0' &&
          input_[cursor_] <= '9') {
        return false;
      }
    } else if (input_[cursor_] >= '1' && input_[cursor_] <= '9') {
      while (cursor_ < input_.size() && input_[cursor_] >= '0' &&
             input_[cursor_] <= '9') {
        ++cursor_;
      }
    } else {
      return false;
    }
    if (cursor_ < input_.size() && input_[cursor_] == '.') {
      ++cursor_;
      const std::size_t fraction = cursor_;
      while (cursor_ < input_.size() && input_[cursor_] >= '0' &&
             input_[cursor_] <= '9') {
        ++cursor_;
      }
      if (cursor_ == fraction) {
        return false;
      }
    }
    if (cursor_ < input_.size() &&
        (input_[cursor_] == 'e' || input_[cursor_] == 'E')) {
      ++cursor_;
      if (cursor_ < input_.size() &&
          (input_[cursor_] == '+' || input_[cursor_] == '-')) {
        ++cursor_;
      }
      const std::size_t exponent = cursor_;
      while (cursor_ < input_.size() && input_[cursor_] >= '0' &&
             input_[cursor_] <= '9') {
        ++cursor_;
      }
      if (cursor_ == exponent) {
        return false;
      }
    }
    output.kind = Json::Kind::Number;
    output.text = std::string(input_.substr(start, cursor_ - start));
    return true;
  }

  bool consume_literal(std::string_view literal) noexcept {
    if (input_.substr(cursor_, literal.size()) != literal) {
      return false;
    }
    cursor_ += literal.size();
    return true;
  }

  std::string_view input_;
  std::size_t cursor_{};
};

Json json_string(std::string value) {
  Json result;
  result.kind = Json::Kind::String;
  result.text = std::move(value);
  return result;
}

Json json_number(std::size_t value) {
  Json result;
  result.kind = Json::Kind::Number;
  result.text = std::to_string(value);
  return result;
}

Json json_array(std::vector<Json> values = {}) {
  Json result;
  result.kind = Json::Kind::Array;
  result.array = std::move(values);
  return result;
}

Json json_object(std::vector<std::pair<std::string, Json>> values) {
  Json result;
  result.kind = Json::Kind::Object;
  result.object = std::move(values);
  return result;
}

bool expected_values(const table::Table& value, std::string& error,
                     bool require_empty_recovery,
                     std::vector<std::pair<std::string, Json>>& expected) {
  const auto mode_name = value.mode() == table::Mode::Csv ? "csv" : "tsv";
  expected.emplace_back("/mode", json_string(mode_name));
  Json header;
  header.kind = Json::Kind::Boolean;
  header.boolean = value.header_present();
  expected.emplace_back("/header_present", std::move(header));

  auto columns = value.column_names();
  if (!columns) {
    error = "column access failed";
    return false;
  }
  std::vector<Json> column_values;
  for (const auto& column : *columns.value()) {
    column_values.push_back(json_string(column));
  }
  expected.emplace_back("/columns", json_array(std::move(column_values)));

  for (std::size_t row_index = 0; row_index < value.row_count(); ++row_index) {
    auto row = value.row(row_index);
    if (!row || !row.value()->has_value()) {
      error = "row access failed";
      return false;
    }
    std::vector<Json> cells;
    for (const auto& cell : row.value()->value()) {
      cells.push_back(json_string(cell));
    }
    expected.emplace_back("/rows/" + std::to_string(row_index),
                          json_array(std::move(cells)));
  }

  auto metadata = value.ragged_metadata();
  if (!metadata) {
    error = "ragged metadata access failed";
    return false;
  }
  if (require_empty_recovery &&
      (!metadata.value()->synthesized.empty() ||
       !metadata.value()->discarded.empty())) {
    error = "canonical consumer produced ragged recovery metadata";
    return false;
  }
  const char* policy = "error";
  if (value.ragged_policy() == table::RaggedPolicy::PadEmpty) {
    policy = "pad-empty";
  } else if (value.ragged_policy() == table::RaggedPolicy::Truncate) {
    policy = "truncate";
  }
  std::vector<Json> synthesized;
  for (const auto& event : metadata.value()->synthesized) {
    synthesized.push_back(json_object({
        {"row", json_number(event.row)},
        {"column", json_number(event.column)}}));
  }
  std::vector<Json> discarded;
  for (const auto& event : metadata.value()->discarded) {
    discarded.push_back(json_object({
        {"row", json_number(event.row)},
        {"column", json_number(event.column)},
        {"source_field", json_number(event.source_field)}}));
  }
  expected.emplace_back(
      "/ragged",
      json_object({{"policy", json_string(policy)},
                   {"synthesized", json_array(std::move(synthesized))},
                   {"discarded", json_array(std::move(discarded))}}));
  return true;
}

bool validate_values(std::string_view contents, const table::Table& value,
                     std::string& reason, bool require_empty_recovery = false) {
  std::vector<std::pair<std::string, Json>> expected;
  if (!expected_values(value, reason, require_empty_recovery, expected)) {
    return false;
  }
  std::size_t start = 0;
  std::size_t index = 0;
  while (start + 1 < contents.size()) {
    const auto end = contents.find('\n', start);
    if (end == std::string_view::npos || index >= expected.size()) {
      reason = "values companion has an extra or incomplete record";
      return false;
    }
    const auto line = contents.substr(start, end - start);
    const auto first_tab = line.find('\t');
    const auto second_tab = first_tab == std::string_view::npos
                                ? first_tab
                                : line.find('\t', first_tab + 1);
    if (first_tab == std::string_view::npos ||
        second_tab == std::string_view::npos ||
        line.find('\t', second_tab + 1) != std::string_view::npos ||
        line.substr(0, first_tab) != "table" ||
        line.substr(first_tab + 1, second_tab - first_tab - 1) !=
            expected[index].first) {
      reason = "values companion record key or order is invalid";
      return false;
    }
    Json actual;
    JsonParser parser(line.substr(second_tab + 1));
    if (!parser.parse(actual)) {
      reason = "values companion payload differs from semantic values";
      return false;
    }
    bool matches = actual == expected[index].second;
    if (require_empty_recovery && expected[index].first == "/ragged") {
      const auto find_policy = [](const Json& ragged) -> const Json* {
        if (ragged.kind != Json::Kind::Object) {
          return nullptr;
        }
        for (const auto& field : ragged.object) {
          if (field.first == "policy") {
            return &field.second;
          }
        }
        return nullptr;
      };
      const Json* actual_policy = find_policy(actual);
      const Json* expected_policy = find_policy(expected[index].second);
      matches = actual_policy != nullptr && expected_policy != nullptr &&
                *actual_policy == *expected_policy;
    }
    if (!matches) {
      reason = "values companion payload differs from semantic values";
      return false;
    }
    ++index;
    start = end + 1;
  }
  if (start != contents.size() || index != expected.size()) {
    reason = "values companion is incomplete";
    return false;
  }
  return true;
}

ErrorFields error_fields(const table::Error& error) {
  ErrorFields fields;
  fields.emplace("category", std::string(table::category_name(error.category)));
  const auto add = [&fields](std::string_view key, std::uint64_t value) {
    fields.emplace(std::string(key), std::to_string(value));
  };
  if (error.position) {
    add("byte_offset", static_cast<std::uint64_t>(error.position->byte_offset));
    add("byte_length", static_cast<std::uint64_t>(error.position->byte_length));
    add("line", static_cast<std::uint64_t>(error.position->line));
    add("column", static_cast<std::uint64_t>(error.position->column));
  }
  if (error.record) {
    add("record", *error.record);
  }
  if (error.field) {
    add("field", *error.field);
  }
  if (error.limit) {
    fields.emplace("limit", std::string(table::limit_name(*error.limit)));
  }
  if (error.expected_width) {
    add("expected_width", *error.expected_width);
  }
  if (error.actual_width) {
    add("actual_width", *error.actual_width);
  }
  if (error.first_occurrence) {
    add("first_byte_offset",
        static_cast<std::uint64_t>(error.first_occurrence->byte_offset));
    add("first_byte_length",
        static_cast<std::uint64_t>(error.first_occurrence->byte_length));
    add("first_line", static_cast<std::uint64_t>(error.first_occurrence->line));
    add("first_column",
        static_cast<std::uint64_t>(error.first_occurrence->column));
  }
  if (error.expected && error.actual) {
    fields.emplace("expected", std::string(table::token_name(*error.expected)));
    fields.emplace("actual", std::string(table::token_name(*error.actual)));
  }
  return fields;
}

bool allowed_source_category(std::string_view category) noexcept {
  constexpr std::array<std::string_view, 9> categories{
      "invalid-utf8", "invalid-quote", "unterminated-quoted-field",
      "invalid-control", "invalid-record", "invalid-header",
      "duplicate-column", "invalid-row-width", "resource-limit"};
  return std::find(categories.begin(), categories.end(), category) !=
         categories.end();
}

bool parse_expected_error(std::string_view contents, ErrorFields& expected,
                          std::string& reason) {
  if (!valid_text_companion(contents)) {
    reason = "error companion is missing or malformed";
    return false;
  }
  std::size_t start = 0;
  bool first = true;
  while (start < contents.size()) {
    const auto end = contents.find('\n', start);
    if (end == std::string_view::npos || end == start) {
      reason = "error companion has an incomplete record";
      return false;
    }
    const auto line = contents.substr(start, end - start);
    const auto equals = line.find('=');
    if (equals == std::string_view::npos || equals == 0 ||
        equals + 1 == line.size() ||
        line.find('=', equals + 1) != std::string_view::npos) {
      reason = "error companion record is malformed";
      return false;
    }
    const auto key = line.substr(0, equals);
    const auto value = line.substr(equals + 1);
    if (first) {
      if (key != "category" || !allowed_source_category(value)) {
        reason = "expected error uses an API-only or unknown category";
        return false;
      }
    } else if (key == "category") {
      reason = "error companion category must appear only once";
      return false;
    }
    if (!expected.emplace(std::string(key), std::string(value)).second) {
      reason = "error companion contains duplicate fields";
      return false;
    }
    first = false;
    start = end + 1;
  }
  if (first || start != contents.size()) {
    reason = "error companion is incomplete";
    return false;
  }
  return true;
}

bool matches_expected_error(const ErrorFields& expected,
                            const table::Error& actual) {
  const auto actual_fields = error_fields(actual);
  return std::all_of(expected.begin(), expected.end(),
                     [&actual_fields](const auto& field) {
                       const auto found = actual_fields.find(field.first);
                       return found != actual_fields.end() &&
                              found->second == field.second;
                     });
}

bool parse_options(std::string_view contents, const std::string& container_mode,
                   FixtureOptions& options, std::string& reason) {
  if (!valid_text_companion(contents)) {
    reason = "options companion is not valid structured text";
    return false;
  }
  std::array<std::string, 4> lines;
  std::size_t start = 0;
  for (std::size_t index = 0; index < lines.size(); ++index) {
    const auto end = contents.find('\n', start);
    if (end == std::string_view::npos || end == start) {
      reason = "options companion must contain four records";
      return false;
    }
    lines[index] = std::string(contents.substr(start, end - start));
    start = end + 1;
  }
  if (start != contents.size() || lines[0].rfind("input=", 0) != 0 ||
      lines[1].rfind("mode=", 0) != 0 || lines[2].rfind("header=", 0) != 0 ||
      lines[3].rfind("ragged=", 0) != 0) {
    reason = "options companion keys or order are invalid";
    return false;
  }
  options.input = lines[0].substr(6);
  const std::string mode = lines[1].substr(5);
  const std::string header = lines[2].substr(7);
  const std::string ragged = lines[3].substr(7);
  if (options.input != "bytes" && options.input != "reader" &&
      options.input != "file") {
    reason = "options companion has an unsupported input API";
    return false;
  }
  options.auto_mode = mode == "auto";
  if (mode == "csv") {
    options.mode = table::Mode::Csv;
  } else if (mode == "tsv") {
    options.mode = table::Mode::Tsv;
  } else if (mode == "auto") {
    options.mode = table::Mode::Auto;
  } else {
    reason = "options companion has an unsupported mode";
    return false;
  }
  if (options.auto_mode && options.input != "file") {
    reason = "auto mode is only applicable to file parsing";
    return false;
  }
  if (options.input != "file" &&
      (options.auto_mode ||
       std::string_view(options.mode == table::Mode::Csv ? "csv" : "tsv") !=
           std::string_view(container_mode))) {
    reason = "byte and reader modes must match the source directory";
    return false;
  }
  if (header == "present") {
    options.header = table::HeaderMode::Present;
  } else if (header == "absent") {
    options.header = table::HeaderMode::Absent;
  } else {
    reason = "options companion has an unsupported header setting";
    return false;
  }
  if (ragged == "error") {
    options.ragged = table::RaggedPolicy::Error;
  } else if (ragged == "pad-empty") {
    options.ragged = table::RaggedPolicy::PadEmpty;
  } else if (ragged == "truncate") {
    options.ragged = table::RaggedPolicy::Truncate;
  } else {
    reason = "options companion has an unsupported ragged setting";
    return false;
  }
  return true;
}

bool parse_limit(std::string_view contents, table::Options& options,
                 std::optional<table::Limit>& changed, std::string& reason) {
  if (!valid_text_companion(contents)) {
    reason = "limits companion is not valid structured text";
    return false;
  }
  const auto end = contents.find('\n');
  if (end == std::string_view::npos || end + 1 != contents.size()) {
    reason = "limits companion must contain one assignment";
    return false;
  }
  const auto line = contents.substr(0, end);
  const auto equals = line.find('=');
  if (equals == std::string_view::npos || line.find('=', equals + 1) != std::string_view::npos) {
    reason = "limits companion assignment is malformed";
    return false;
  }
  const auto name = line.substr(0, equals);
  const auto value = line.substr(equals + 1);
  const auto found = std::find(kLimitNames.begin(), kLimitNames.end(), name);
  if (found == kLimitNames.end() || value.empty() || value.front() == '0' ||
      !std::all_of(value.begin(), value.end(),
                   [](unsigned char digit) { return digit >= '0' && digit <= '9'; })) {
    reason = "limits companion has an invalid key or value";
    return false;
  }
  std::uint64_t parsed = 0;
  const auto conversion = std::from_chars(value.data(), value.data() + value.size(), parsed);
  if (conversion.ec != std::errc{} || conversion.ptr != value.data() + value.size() ||
      parsed > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    reason = "limits companion value is not a positive finite signed integer";
    return false;
  }
  const auto index = static_cast<std::size_t>(found - kLimitNames.begin());
  changed = static_cast<table::Limit>(index);
  auto& limits = options.limits;
  switch (*changed) {
    case table::Limit::MaxInputBytes:
      limits.max_input_bytes = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxRecords:
      limits.max_records = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxDataRows:
      limits.max_data_rows = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxFieldsPerRecord:
      limits.max_fields_per_record = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxTotalFields:
      limits.max_total_fields = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxColumns:
      limits.max_columns = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxHeaderBytes:
      limits.max_header_bytes = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxCellBytes:
      limits.max_cell_bytes = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxTotalCellBytes:
      limits.max_total_cell_bytes = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxRetainedSourceBytes:
      limits.max_retained_source_bytes = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxSyntaxMetadataUnits:
      limits.max_syntax_metadata_units = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxDiagnostics:
      limits.max_diagnostics = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxDiagnosticBytes:
      limits.max_diagnostic_bytes = static_cast<std::int64_t>(parsed);
      break;
    case table::Limit::MaxCanonicalOutputBytes:
      limits.max_canonical_output_bytes = static_cast<std::int64_t>(parsed);
      break;
  }
  return true;
}

bool entries_exactly(const fs::path& directory,
                     const std::vector<std::string>& expected) {
  std::vector<std::string> names;
  for (const auto& entry : fs::directory_iterator(directory)) {
    names.push_back(entry.path().filename().string());
  }
  std::sort(names.begin(), names.end(), ByteLess{});
  auto sorted_expected = expected;
  std::sort(sorted_expected.begin(), sorted_expected.end(), ByteLess{});
  return names == sorted_expected;
}

bool valid_directory_layout(const fs::path& root) {
  if (!fs::is_directory(root) ||
      !entries_exactly(root, {"csv", "tsv"})) {
    return false;
  }
  for (const auto mode : kModes) {
    const auto mode_path = root / std::string(mode);
    std::vector<std::string> categories;
    for (const auto category : kCategories) {
      categories.emplace_back(category);
    }
    if (!fs::is_directory(mode_path) || !entries_exactly(mode_path, categories)) {
      return false;
    }
    for (const auto category : kCategories) {
      if (!fs::is_directory(mode_path / std::string(category))) {
        return false;
      }
    }
  }
  return true;
}

bool collect_category(const fs::path& root, std::string_view mode,
                      std::string_view category, std::vector<Fixture>& fixtures,
                      std::string& reason) {
  const fs::path directory = root / std::string(mode) / std::string(category);
  std::map<std::string, Fixture, ByteLess> cases;
  for (const auto& entry : fs::directory_iterator(directory)) {
    if (!entry.is_regular_file()) {
      reason = "fixture category contains a nested or non-file entry";
      return false;
    }
    const std::string name = entry.path().filename().string();
    bool recognized = false;
    const std::string_view name_view(name);
    for (const auto extension : {std::string_view(".csv"),
                                 std::string_view(".tsv")}) {
      if (name_view.size() >= extension.size() &&
          name_view.substr(name_view.size() - extension.size()) == extension) {
        const std::string stem = name.substr(0, name.size() - extension.size());
        if (stem.empty() || extension.substr(1) != std::string_view(mode)) {
          reason = "source extension does not match its mode directory";
          return false;
        }
        auto& fixture = cases[stem];
        if (!fixture.source_path.empty()) {
          reason = "duplicate source stem in one fixture directory";
          return false;
        }
        fixture.mode_directory = std::string(mode);
        fixture.category = std::string(category);
        fixture.stem = stem;
        fixture.source_path = entry.path();
        fixture.relative_source = std::string(mode) + "/" +
                                  std::string(category) + "/" + name;
        recognized = true;
        break;
      }
    }
    if (recognized) {
      continue;
    }
    for (const auto suffix : kCompanions) {
      if (name.size() > suffix.size() &&
          name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
        const std::string stem = name.substr(0, name.size() - suffix.size());
        auto& fixture = cases[stem];
        const std::string key(suffix);
        if (!fixture.companions.emplace(key, entry.path()).second) {
          reason = "duplicate case companion";
          return false;
        }
        recognized = true;
        break;
      }
    }
    if (!recognized) {
      reason = "fixture category contains an unknown file suffix";
      return false;
    }
  }
  if (cases.empty()) {
    reason = "a required mode and category fixture set is empty";
    return false;
  }
  for (auto& pair : cases) {
    auto& fixture = pair.second;
    if (fixture.source_path.empty()) {
      reason = "orphan fixture companion has no source";
      return false;
    }
    std::set<std::string, ByteLess> required;
    if (category == "valid" || category == "canonical") {
      required = {".options", ".expected.values", ".expected.output"};
    } else if (category == "invalid") {
      required = {".options", ".expected.error"};
    } else {
      required = {".options", ".limits", ".expected.error"};
    }
    if (fixture.companions.size() != required.size()) {
      reason = "fixture has missing, inapplicable, or unrecognized companions";
      return false;
    }
    for (const auto& suffix : required) {
      if (fixture.companions.find(suffix) == fixture.companions.end()) {
        reason = "fixture is missing a required companion";
        return false;
      }
    }
    fixtures.push_back(std::move(fixture));
  }
  return true;
}

bool discover(const fs::path& root, std::vector<Fixture>& fixtures,
              std::string& reason) {
  if (!valid_directory_layout(root)) {
    reason = "fixture mode or category directory layout is invalid";
    return false;
  }
  for (const auto mode : kModes) {
    for (const auto category : kCategories) {
      if (!collect_category(root, mode, category, fixtures, reason)) {
        return false;
      }
    }
  }
  std::sort(fixtures.begin(), fixtures.end(), [](const Fixture& left,
                                                  const Fixture& right) {
    return ByteLess{}(left.relative_source, right.relative_source);
  });
  return true;
}

std::string companion_contents(const Fixture& fixture, std::string_view suffix,
                               bool& okay) {
  const auto found = fixture.companions.find(std::string(suffix));
  std::string contents;
  okay = found != fixture.companions.end() && read_file(found->second, contents);
  return contents;
}

table::Result<table::Table> parse_table(const Fixture& fixture,
                                        std::string_view source,
                                        const FixtureOptions& fixture_options,
                                        table::Options options) {
  if (fixture_options.input == "file") {
    return table::ParseFile(fixture.source_path.string(), options);
  }
  if (fixture_options.input == "reader") {
    std::istringstream reader(std::string(source),
                             std::ios::in | std::ios::binary);
    return table::ParseReader(reader, options);
  }
  return table::Parse(source, options);
}

table::Result<table::SourceTree> parse_tree(
    const Fixture& fixture, std::string_view source,
    const FixtureOptions& fixture_options, table::Options options) {
  if (fixture_options.input == "file") {
    return table::ParseFileLossless(fixture.source_path.string(), options);
  }
  if (fixture_options.input == "reader") {
    std::istringstream reader(std::string(source),
                             std::ios::in | std::ios::binary);
    return table::ParseReaderLossless(reader, options);
  }
  return table::ParseLossless(source, options);
}

bool verify_identity(const Fixture& fixture, std::string_view source,
                     const FixtureOptions& fixture_options,
                     const table::Options& options, const table::Table& expected,
  std::string& reason) {
  auto tree = parse_tree(fixture, source, fixture_options, options);
  if (!tree || tree.value()->table() == nullptr ||
      !tree.value()->table()->equal_full(expected)) {
    reason = "lossless parse did not reproduce the semantic table";
    return false;
  }
  auto identity = tree.value()->identity_bytes();
  if (!identity || *identity.value() != source ||
      tree.value()->source_length() != static_cast<std::int64_t>(source.size())) {
    reason = "identity bytes differ from the source file";
    return false;
  }
  return true;
}

bool verify_reparse(const table::Table& original, std::string_view canonical,
                    table::Options options, std::string& reason) {
  options.mode = original.mode();
  auto reparsed = table::Parse(canonical, options);
  if (!reparsed || !original.equal_content(*reparsed.value()) ||
      !original.equal_format(*reparsed.value())) {
    reason = "canonical output does not preserve AST content";
    return false;
  }
  auto repeated = reparsed.value()->canonical_bytes(options.limits);
  if (!repeated || *repeated.value() != canonical) {
    reason = "canonical output is not idempotent";
    return false;
  }
  return true;
}

bool write_temporary_file(std::string_view contents, fs::path& path) {
  std::array<char, 32> name{};
  constexpr std::string_view pattern = "/tmp/table-spec-XXXXXX";
  std::copy(pattern.begin(), pattern.end(), name.begin());
  const int descriptor = mkstemp(name.data());
  if (descriptor < 0) {
    return false;
  }
  path = name.data();
  std::size_t offset = 0;
  while (offset < contents.size()) {
    const auto written =
        write(descriptor, contents.data() + offset, contents.size() - offset);
    if (written <= 0) {
      close(descriptor);
      unlink(name.data());
      return false;
    }
    offset += static_cast<std::size_t>(written);
  }
  if (close(descriptor) != 0) {
    unlink(name.data());
    return false;
  }
  return true;
}

bool run_fixture(const Fixture& fixture, std::string& reason) {
  std::string source;
  if (!read_file(fixture.source_path, source, 16U * 1024U * 1024U)) {
    reason = "source fixture cannot be read within the input bound";
    return false;
  }
  bool okay = false;
  const std::string options_text = companion_contents(fixture, ".options", okay);
  if (!okay) {
    reason = "options companion cannot be read";
    return false;
  }
  FixtureOptions fixture_options;
  if (!parse_options(options_text, fixture.mode_directory, fixture_options,
                     reason)) {
    return false;
  }
  table::Options options = table::DefaultOptions();
  options.mode = fixture_options.mode;
  options.header = fixture_options.header;
  options.ragged = fixture_options.ragged;

  std::optional<table::Limit> changed_limit;
  if (fixture.category == "limits") {
    const std::string limits_text = companion_contents(fixture, ".limits", okay);
    if (!okay || !parse_limit(limits_text, options, changed_limit, reason)) {
      return false;
    }
  }

  std::string expected_values_text;
  std::string expected_error_text;
  std::string expected_output;
  ErrorFields expected_error_fields;
  if (fixture.category == "valid" || fixture.category == "canonical") {
    expected_values_text =
        companion_contents(fixture, ".expected.values", okay);
    if (!okay || !valid_text_companion(expected_values_text)) {
      reason = "values companion is missing or malformed";
      return false;
    }
    expected_output =
        companion_contents(fixture, ".expected.output", okay);
    if (!okay) {
      reason = "canonical output companion is missing";
      return false;
    }
  } else {
    expected_error_text =
        companion_contents(fixture, ".expected.error", okay);
    if (!okay) {
      reason = "error companion is missing or malformed";
      return false;
    }
    if (!parse_expected_error(expected_error_text, expected_error_fields,
                              reason)) {
      return false;
    }
  }

  if (fixture.category == "invalid" || fixture.category == "limits") {
    table::Error actual;
    bool failed = false;
    const bool lossless_limit =
        changed_limit == table::Limit::MaxRetainedSourceBytes ||
        changed_limit == table::Limit::MaxSyntaxMetadataUnits;
    if (lossless_limit) {
      auto result = parse_tree(fixture, source, fixture_options, options);
      if (!result) {
        actual = result.error();
        failed = true;
      }
    } else {
      auto result = parse_table(fixture, source, fixture_options, options);
      if (!result) {
        actual = result.error();
        failed = true;
      } else if (changed_limit == table::Limit::MaxCanonicalOutputBytes) {
        auto output = result.value()->canonical_bytes(options.limits);
        if (!output) {
          actual = output.error();
          failed = true;
        }
      }
    }
    if (!failed || !matches_expected_error(expected_error_fields, actual)) {
      reason = "source rejection differs from the structured diagnostic companion";
      return false;
    }
    return true;
  }

  auto parsed = parse_table(fixture, source, fixture_options, options);
  if (!parsed) {
    reason = "valid source fixture was rejected";
    return false;
  }
  if (!validate_values(expected_values_text, *parsed.value(), reason)) {
    return false;
  }
  auto canonical = parsed.value()->canonical_bytes(options.limits);
  if (!canonical || *canonical.value() != expected_output) {
    reason = "canonical bytes differ from the raw output companion";
    return false;
  }
  if (!verify_reparse(*parsed.value(), *canonical.value(), options, reason)) {
    return false;
  }
  if (fixture.category == "canonical") {
    Fixture consumer_fixture = fixture;
    FixtureOptions consumer_fixture_options = fixture_options;
    table::Options consumer_options = options;
    fs::path temporary_path;
    if (consumer_fixture_options.auto_mode) {
      consumer_fixture_options.auto_mode = false;
      consumer_fixture_options.mode =
          fixture.mode_directory == "csv" ? table::Mode::Csv : table::Mode::Tsv;
      consumer_options.mode = consumer_fixture_options.mode;
    }
    if (consumer_fixture_options.input == "file") {
      if (!write_temporary_file(expected_output, temporary_path)) {
        reason = "canonical output could not be written for file parsing";
        return false;
      }
      consumer_fixture.source_path = temporary_path;
    }
    auto consumed =
        parse_table(consumer_fixture, expected_output,
                    consumer_fixture_options, consumer_options);
    if (!consumed) {
      if (!temporary_path.empty()) {
        std::error_code ignored;
        fs::remove(temporary_path, ignored);
      }
      reason = "canonical output was rejected by the consumer parse";
      return false;
    }
    if (!validate_values(expected_values_text, *consumed.value(), reason,
                         true)) {
      if (!temporary_path.empty()) {
        std::error_code ignored;
        fs::remove(temporary_path, ignored);
      }
      return false;
    }
    auto consumed_canonical =
        consumed.value()->canonical_bytes(consumer_options.limits);
    if (!consumed_canonical || *consumed_canonical.value() != expected_output) {
      if (!temporary_path.empty()) {
        std::error_code ignored;
        fs::remove(temporary_path, ignored);
      }
      reason = "consumer canonical bytes differ from the output companion";
      return false;
    }
    if (!verify_reparse(*consumed.value(), *consumed_canonical.value(),
                        consumer_options, reason)) {
      if (!temporary_path.empty()) {
        std::error_code ignored;
        fs::remove(temporary_path, ignored);
      }
      return false;
    }
    if (!temporary_path.empty()) {
      std::error_code ignored;
      fs::remove(temporary_path, ignored);
    }
  }
  return verify_identity(fixture, source, fixture_options, options,
                         *parsed.value(), reason);
}

int run(const fs::path& root) {
  std::vector<Fixture> fixtures;
  std::string reason;
  if (!discover(root, fixtures, reason)) {
    std::cerr << "C++ spec: " << reason << '\n';
    return 1;
  }
  std::set<std::string, ByteLess> executed;
  for (const auto& fixture : fixtures) {
    if (!executed.insert(fixture.relative_source).second) {
      std::cerr << "C++ spec: fixture was discovered more than once\n";
      return 1;
    }
    reason.clear();
    if (!run_fixture(fixture, reason)) {
      std::cerr << "C++ spec: " << fixture.relative_source << ": " << reason
                << '\n';
      return 1;
    }
  }
  if (executed.size() != fixtures.size() || fixtures.empty()) {
    std::cerr << "C++ spec: a discovered fixture was not executed exactly once\n";
    return 1;
  }
  std::cout << "C++ spec: executed " << executed.size()
            << " shared fixtures\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: table_cpp_spec FIXTURE_ROOT\n";
    return 2;
  }
  try {
    return run(fs::path(argv[1]));
  } catch (...) {
    std::cerr << "C++ spec: fixture processing failed\n";
    return 1;
  }
}
