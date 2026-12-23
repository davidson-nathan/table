#include "table/table.hpp"
#include "parser_test_support.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <new>
#include <streambuf>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>

namespace table {
namespace {

thread_local bool fail_parser_allocation = false;

constexpr std::array<std::int64_t, 14> kDefaults{
    16777216, 1000000, 1000000, 16384, 16777216, 16384, 1048576,
    1048576, 67108864, 16777216, 16777216, 1, 65536, 67108864};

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

std::int64_t& limit_value(Limits& limits, Limit limit) noexcept {
  switch (limit) {
    case Limit::MaxInputBytes:
      return limits.max_input_bytes;
    case Limit::MaxRecords:
      return limits.max_records;
    case Limit::MaxDataRows:
      return limits.max_data_rows;
    case Limit::MaxFieldsPerRecord:
      return limits.max_fields_per_record;
    case Limit::MaxTotalFields:
      return limits.max_total_fields;
    case Limit::MaxColumns:
      return limits.max_columns;
    case Limit::MaxHeaderBytes:
      return limits.max_header_bytes;
    case Limit::MaxCellBytes:
      return limits.max_cell_bytes;
    case Limit::MaxTotalCellBytes:
      return limits.max_total_cell_bytes;
    case Limit::MaxRetainedSourceBytes:
      return limits.max_retained_source_bytes;
    case Limit::MaxSyntaxMetadataUnits:
      return limits.max_syntax_metadata_units;
    case Limit::MaxDiagnostics:
      return limits.max_diagnostics;
    case Limit::MaxDiagnosticBytes:
      return limits.max_diagnostic_bytes;
    case Limit::MaxCanonicalOutputBytes:
      return limits.max_canonical_output_bytes;
  }
  return limits.max_input_bytes;
}

Error category_error(ErrorCategory category) noexcept {
  Error result;
  result.category = category;
  return result;
}

Error limit_error(Limit limit) noexcept {
  Error result;
  result.category = ErrorCategory::ResourceLimit;
  result.limit = limit;
  return result;
}

template <class T, class Function>
Result<T> guarded(Function&& function) noexcept {
  try {
    return function();
  } catch (const std::bad_alloc&) {
    return Result<T>::failure(category_error(ErrorCategory::ResourceLimit));
  } catch (const std::length_error&) {
    return Result<T>::failure(category_error(ErrorCategory::ResourceLimit));
  } catch (...) {
    return Result<T>::failure(
        category_error(ErrorCategory::UnsupportedRepresentation));
  }
}

bool normalize_limits(Limits& limits, Error& error) noexcept {
  for (std::uint8_t index = 0; index < 14; ++index) {
    const auto limit = static_cast<Limit>(index);
    auto& value = limit_value(limits, limit);
    if (value < 0) {
      error.category = ErrorCategory::InvalidMode;
      error.limit = limit;
      return false;
    }
    if (value == 0) {
      value = kDefaults[index];
    }
  }
  return true;
}

bool concrete_mode(Mode mode) noexcept {
  return mode == Mode::Csv || mode == Mode::Tsv;
}

bool valid_options(const Options& options, bool allow_auto,
                   Options& normalized, Error& error) noexcept {
  normalized = options;
  if ((!concrete_mode(normalized.mode) &&
       !(allow_auto && normalized.mode == Mode::Auto)) ||
      (normalized.header != HeaderMode::Absent &&
       normalized.header != HeaderMode::Present) ||
      (normalized.ragged != RaggedPolicy::Error &&
       normalized.ragged != RaggedPolicy::PadEmpty &&
       normalized.ragged != RaggedPolicy::Truncate)) {
    error.category = ErrorCategory::InvalidMode;
    return false;
  }
  return normalize_limits(normalized.limits, error);
}

bool checked_add(std::size_t left, std::size_t right,
                 std::size_t& result) noexcept {
  if (right > std::numeric_limits<std::size_t>::max() - left) {
    return false;
  }
  result = left + right;
  return true;
}

bool checked_add_u64(std::uint64_t left, std::uint64_t right,
                     std::uint64_t& result) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left) {
    return false;
  }
  result = left + right;
  return true;
}

std::size_t decimal_width(std::uint64_t value) noexcept {
  std::size_t result = 1;
  while (value >= 10) {
    value /= 10;
    ++result;
  }
  return result;
}

std::size_t diagnostic_size(const Error& error) noexcept {
  std::size_t size = category_name(error.category).size();
  const auto add_field = [&size](std::string_view key,
                                 std::uint64_t value) noexcept {
    const std::size_t amount = key.size() + 1 + decimal_width(value) + 1;
    if (amount > std::numeric_limits<std::size_t>::max() - size) {
      size = std::numeric_limits<std::size_t>::max();
    } else {
      size += amount;
    }
  };
  if (error.position) {
    add_field("byte_offset", static_cast<std::uint64_t>(error.position->byte_offset));
    add_field("byte_length", static_cast<std::uint64_t>(error.position->byte_length));
    add_field("line", static_cast<std::uint64_t>(error.position->line));
    add_field("column", static_cast<std::uint64_t>(error.position->column));
  }
  if (error.record) {
    add_field("record", *error.record);
  }
  if (error.field) {
    add_field("field", *error.field);
  }
  if (error.limit) {
    const auto amount = std::string_view("limit=").size() +
                        limit_name(*error.limit).size() + 1;
    size = amount > std::numeric_limits<std::size_t>::max() - size
               ? std::numeric_limits<std::size_t>::max()
               : size + amount;
  }
  if (error.expected_width) {
    add_field("expected_width", *error.expected_width);
  }
  if (error.actual_width) {
    add_field("actual_width", *error.actual_width);
  }
  if (error.first_occurrence) {
    add_field("first_byte_offset",
              static_cast<std::uint64_t>(error.first_occurrence->byte_offset));
    add_field("first_byte_length",
              static_cast<std::uint64_t>(error.first_occurrence->byte_length));
    add_field("first_line",
              static_cast<std::uint64_t>(error.first_occurrence->line));
    add_field("first_column",
              static_cast<std::uint64_t>(error.first_occurrence->column));
  }
  if (error.expected) {
    const auto expected_size = std::string_view("expected=").size() +
                               token_name(*error.expected).size() + 1;
    const auto actual_size = std::string_view("actual=").size() +
                             (error.actual ? token_name(*error.actual).size()
                                           : 0) +
                             1;
    if (expected_size > std::numeric_limits<std::size_t>::max() - size ||
        actual_size > std::numeric_limits<std::size_t>::max() -
                          (size + expected_size)) {
      return std::numeric_limits<std::size_t>::max();
    }
    size += expected_size + actual_size;
  }
  return size;
}

void apply_diagnostic_budget(Error& error, const Limits& limits) noexcept {
  if (error.category == ErrorCategory::ResourceLimit && error.limit == Limit::MaxDiagnosticBytes) {
    return;
  }
  if (diagnostic_size(error) >
      static_cast<std::uint64_t>(limits.max_diagnostic_bytes)) {
    error = limit_error(Limit::MaxDiagnosticBytes);
  }
}

bool utf8_decode(std::string_view source, std::size_t offset,
                 std::uint32_t& scalar, std::size_t& width) noexcept {
  if (offset >= source.size()) {
    return false;
  }
  const auto first = static_cast<unsigned char>(source[offset]);
  const auto continuation = [&source](std::size_t index) noexcept {
    return index < source.size() &&
           static_cast<unsigned char>(source[index]) >= 0x80U &&
           static_cast<unsigned char>(source[index]) <= 0xbfU;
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
             (static_cast<unsigned char>(source[offset + 1]) & 0x3fU);
    width = 2;
    return true;
  }
  if (first >= 0xe0U && first <= 0xefU) {
    if (offset + 2 >= source.size()) {
      return false;
    }
    const auto second = static_cast<unsigned char>(source[offset + 1]);
    if (!continuation(offset + 2) ||
        (first == 0xe0U && (second < 0xa0U || second > 0xbfU)) ||
        (first == 0xedU && (second < 0x80U || second > 0x9fU)) ||
        (first != 0xe0U && first != 0xedU &&
         (second < 0x80U || second > 0xbfU))) {
      return false;
    }
    scalar = ((first & 0x0fU) << 12U) | ((second & 0x3fU) << 6U) |
             (static_cast<unsigned char>(source[offset + 2]) & 0x3fU);
    width = 3;
    return true;
  }
  if (first >= 0xf0U && first <= 0xf4U) {
    if (offset + 3 >= source.size()) {
      return false;
    }
    const auto second = static_cast<unsigned char>(source[offset + 1]);
    if (!continuation(offset + 2) || !continuation(offset + 3) ||
        (first == 0xf0U && (second < 0x90U || second > 0xbfU)) ||
        (first == 0xf4U && (second < 0x80U || second > 0x8fU)) ||
        (first != 0xf0U && first != 0xf4U &&
         (second < 0x80U || second > 0xbfU))) {
      return false;
    }
    scalar = ((first & 0x07U) << 18U) | ((second & 0x3fU) << 12U) |
             ((static_cast<unsigned char>(source[offset + 2]) & 0x3fU) << 6U) |
             (static_cast<unsigned char>(source[offset + 3]) & 0x3fU);
    width = 4;
    return true;
  }
  return false;
}

bool semantic_string_valid(Mode mode, std::string_view value) noexcept {
  std::size_t offset = 0;
  while (offset < value.size()) {
    std::uint32_t scalar = 0;
    std::size_t width = 0;
    if (!utf8_decode(value, offset, scalar, width)) {
      return false;
    }
    if (scalar == 0x0dU || scalar == 0x7fU ||
        (scalar <= 0x1fU && scalar != 0x0aU &&
         !(mode == Mode::Tsv && scalar == 0x09U))) {
      return false;
    }
    offset += width;
  }
  return true;
}

class Input {
 public:
  Input(std::string_view source, const Limits& limits, bool retain)
      : source_(source), limits_(limits), retain_(retain) {}
  Input(std::istream& reader, const Limits& limits, bool retain)
      : reader_(&reader), limits_(limits), retain_(retain) {}

  bool byte_at(std::size_t offset, unsigned char& value, bool& available) {
    available = false;
    if (reader_ == nullptr) {
      if (offset >= source_.size()) {
        return true;
      }
      if (static_cast<std::uint64_t>(offset) >=
          static_cast<std::uint64_t>(limits_.max_input_bytes)) {
        error_ = limit_error(Limit::MaxInputBytes);
        has_error_ = true;
        return false;
      }
      if (retain_ && static_cast<std::uint64_t>(offset) >=
                         static_cast<std::uint64_t>(limits_.max_retained_source_bytes)) {
        error_ = limit_error(Limit::MaxRetainedSourceBytes);
        has_error_ = true;
        return false;
      }
      value = static_cast<unsigned char>(source_[offset]);
      available = true;
      return true;
    }
    while (buffer_.size() <= offset) {
      if (eof_) {
        return true;
      }
      if (reader_->bad() || (reader_->fail() && !reader_->eof())) {
        error_ = category_error(ErrorCategory::IoFailure);
        has_error_ = true;
        return false;
      }
      std::istream::int_type next{};
      try {
        next = reader_->peek();
      } catch (...) {
        error_ = category_error(ErrorCategory::IoFailure);
        has_error_ = true;
        return false;
      }
      if (std::char_traits<char>::eq_int_type(
              next, std::char_traits<char>::eof())) {
        if (reader_->bad()) {
          error_ = category_error(ErrorCategory::IoFailure);
          has_error_ = true;
          return false;
        }
        eof_ = true;
        return true;
      }
      if (static_cast<std::uint64_t>(buffer_.size()) >=
          static_cast<std::uint64_t>(limits_.max_input_bytes)) {
        error_ = limit_error(Limit::MaxInputBytes);
        has_error_ = true;
        return false;
      }
      if (retain_ && static_cast<std::uint64_t>(buffer_.size()) >=
                         static_cast<std::uint64_t>(limits_.max_retained_source_bytes)) {
        error_ = limit_error(Limit::MaxRetainedSourceBytes);
        has_error_ = true;
        return false;
      }
      std::size_t next_size = 0;
      if (!checked_add(buffer_.size(), 1, next_size)) {
        error_ = limit_error(Limit::MaxInputBytes);
        has_error_ = true;
        return false;
      }
      buffer_.reserve(next_size);
      std::istream::int_type consumed{};
      try {
        consumed = reader_->get();
      } catch (...) {
        error_ = category_error(ErrorCategory::IoFailure);
        has_error_ = true;
        return false;
      }
      if (std::char_traits<char>::eq_int_type(
              consumed, std::char_traits<char>::eof()) ||
          consumed != next) {
        error_ = category_error(ErrorCategory::IoFailure);
        has_error_ = true;
        return false;
      }
      buffer_.push_back(std::char_traits<char>::to_char_type(consumed));
      if (buffer_.size() != next_size) {
        error_ = category_error(ErrorCategory::UnsupportedRepresentation);
        has_error_ = true;
        return false;
      }
    }
    value = static_cast<unsigned char>(buffer_[offset]);
    available = true;
    return true;
  }

  const Error& error() const noexcept { return error_; }

  std::string take_reader_source() { return std::move(buffer_); }
  std::string copy_source() const {
    return source_.empty() ? std::string{}
                           : std::string(source_.data(), source_.size());
  }
  std::string take_source() {
    return reader_ == nullptr ? copy_source() : take_reader_source();
  }

 private:
  std::string_view source_;
  std::istream* reader_{};
  const Limits& limits_;
  bool retain_{};
  bool eof_{};
  bool has_error_{};
  Error error_{};
  std::string buffer_;
};

struct ParsedField {
  std::string value;
  SourceSpan span;
  Position position;
  bool quoted{};
};

}  // namespace

namespace detail {

class Parser {
 public:
  enum class State { Start, FieldStart, Unquoted, Quoted, AfterQuote };

  Parser(Input& input, const Options& options, bool lossless,
         Table& result_table, SourceTree* result_tree)
      : input_(input), options_(options), lossless_(lossless),
        table_(result_table), tree_(result_tree) {
    table_.mode_ = options_.mode;
    table_.ragged_ = options_.ragged;
  }

  bool run() {
    maybe_fail_parser_allocation();
    State state = State::Start;
    unsigned char first = 0;
    unsigned char second = 0;
    unsigned char third = 0;
    bool has_first = false;
    bool has_second = false;
    bool has_third = false;
    if (!input_.byte_at(0, first, has_first)) {
      return finish_input_error();
    }
    if (has_first && first == 0xefU) {
      if (!input_.byte_at(1, second, has_second)) {
        return finish_input_error();
      }
      if (has_second && second == 0xbbU) {
        if (!input_.byte_at(2, third, has_third)) {
          return finish_input_error();
        }
        if (has_third && third == 0xbfU) {
          if (!charge_metadata(1)) {
            return false;
          }
          if (tree_ != nullptr) {
            tree_->has_bom_ = true;
          }
          cursor_ = 3;
          ++column_;
        }
      }
    }

    while (true) {
      unsigned char byte = 0;
      bool available = false;
      if (!input_.byte_at(cursor_, byte, available)) {
        return finish_input_error();
      }
      if (!available) {
        return finish_eof(state);
      }
      std::uint32_t scalar = 0;
      std::size_t width = 0;
      if (!decode_at(cursor_, scalar, width)) {
        if (failed_) {
          return false;
        }
        fail_source(ErrorCategory::InvalidUtf8, position(cursor_, 1),
                    records_committed_, fields_.size());
        return false;
      }

      if (state == State::Start) {
        if (scalar == 0x0aU || scalar == 0x0dU) {
          bool crlf = scalar == 0x0dU;
          if (crlf && !is_crlf()) {
            if (failed_) {
              return false;
            }
            fail_source(ErrorCategory::InvalidRecord, position(cursor_, 1),
                        records_committed_, 0);
            return false;
          }
          fail_source(ErrorCategory::InvalidRecord,
                      position(cursor_, crlf ? 2 : 1), records_committed_, 0);
          return false;
        }
        begin_record();
        state = State::FieldStart;
        continue;
      }

      if (state == State::FieldStart) {
        if (scalar == 0x22U) {
          field_quoted_ = true;
          quote_start_ = cursor_;
          if (!charge_metadata(1) || !consume_scalar(width)) {
            return false;
          }
          state = State::Quoted;
          continue;
        }
        if (is_delimiter(scalar)) {
          if (!commit_field() || !consume_scalar(width)) {
            return false;
          }
          record_end_ = cursor_;
          begin_field();
          continue;
        }
        if (scalar == 0x0aU || scalar == 0x0dU) {
          bool crlf = scalar == 0x0dU;
          if (crlf && !is_crlf()) {
            if (failed_) {
              return false;
            }
            fail_source(ErrorCategory::InvalidRecord, position(cursor_, 1),
                        records_committed_, fields_.size());
            return false;
          }
          if (fields_.empty()) {
            fail_source(ErrorCategory::InvalidRecord,
                        position(cursor_, crlf ? 2 : 1), records_committed_, 0);
            return false;
          }
          record_end_ = cursor_;
          if (!commit_field() || !consume_line_ending(crlf) ||
              !commit_record()) {
            return false;
          }
          state = State::Start;
          continue;
        }
        if (is_control(scalar)) {
          fail_source(ErrorCategory::InvalidControl, position(cursor_, width),
                      records_committed_, fields_.size());
          return false;
        }
        if (!append_scalar(scalar, width, false) || !consume_scalar(width)) {
          return false;
        }
        state = State::Unquoted;
        continue;
      }

      if (state == State::Unquoted) {
        if (is_delimiter(scalar)) {
          if (!commit_field() || !consume_scalar(width)) {
            return false;
          }
          record_end_ = cursor_;
          begin_field();
          state = State::FieldStart;
          continue;
        }
        if (scalar == 0x0aU || scalar == 0x0dU) {
          bool crlf = scalar == 0x0dU;
          if (crlf && !is_crlf()) {
            if (failed_) {
              return false;
            }
            fail_source(ErrorCategory::InvalidRecord, position(cursor_, 1),
                        records_committed_, fields_.size());
            return false;
          }
          record_end_ = cursor_;
          if (!commit_field() || !consume_line_ending(crlf) ||
              !commit_record()) {
            return false;
          }
          state = State::Start;
          continue;
        }
        if (scalar == 0x22U) {
          fail_source(ErrorCategory::InvalidQuote, position(cursor_, width),
                      records_committed_, fields_.size());
          return false;
        }
        if (!append_scalar(scalar, width, false) || !consume_scalar(width)) {
          return false;
        }
        continue;
      }

      if (state == State::Quoted) {
        if (scalar == 0x22U) {
          if (!consume_scalar(width)) {
            return false;
          }
          state = State::AfterQuote;
          continue;
        }
        if (scalar == 0x0aU || scalar == 0x0dU) {
          bool crlf = scalar == 0x0dU;
          if (crlf && !is_crlf()) {
            if (failed_) {
              return false;
            }
            fail_source(ErrorCategory::InvalidRecord, position(cursor_, 1),
                        records_committed_, fields_.size());
            return false;
          }
          static constexpr char lf = '\n';
          if (!append_decoded(&lf, 1, crlf ? 2 : 1) ||
              !consume_line_ending(crlf)) {
            return false;
          }
          continue;
        }
        if (!append_scalar(scalar, width, true) || !consume_scalar(width)) {
          return false;
        }
        continue;
      }

      if (state == State::AfterQuote) {
        if (scalar == 0x22U) {
          const std::size_t doubled_start = cursor_ - 1;
          static constexpr char quote = '"';
          if (!append_decoded(&quote, 1, 1) || !charge_metadata(1)) {
            return false;
          }
          if (tree_ != nullptr) {
            tree_->doubled_quotes_.push_back(
                {{static_cast<std::int64_t>(doubled_start), 2}});
          }
          if (!consume_scalar(width)) {
            return false;
          }
          state = State::Quoted;
          continue;
        }
        if (is_delimiter(scalar)) {
          if (!close_quote() || !commit_field() || !consume_scalar(width)) {
            return false;
          }
          record_end_ = cursor_;
          begin_field();
          state = State::FieldStart;
          continue;
        }
        if (scalar == 0x0aU || scalar == 0x0dU) {
          bool crlf = scalar == 0x0dU;
          if (crlf && !is_crlf()) {
            if (failed_) {
              return false;
            }
            fail_source(ErrorCategory::InvalidRecord, position(cursor_, 1),
                        records_committed_, fields_.size());
            return false;
          }
          record_end_ = cursor_;
          if (!close_quote() || !commit_field() || !consume_line_ending(crlf) ||
              !commit_record()) {
            return false;
          }
          state = State::Start;
          continue;
        }
        fail_source(ErrorCategory::InvalidQuote, position(cursor_, width),
                    records_committed_, fields_.size());
        return false;
      }
    }
  }

  Error failure() const noexcept {
    Error result = failure_;
    apply_diagnostic_budget(result, options_.limits);
    return result;
  }

  void publish() {
    table_.published_ = true;
    if (tree_ != nullptr) {
      tree_->source_ = input_.take_source();
      tree_->published_ = true;
    }
  }

 private:
  bool finish_input_error() noexcept {
    failure_ = input_.error();
    failed_ = true;
    return false;
  }

  bool finish_eof(State state) {
    switch (state) {
      case State::Start:
        return true;
      case State::FieldStart:
        if (fields_.empty()) {
          return true;
        }
        record_end_ = cursor_;
        if (!commit_field() || !commit_record()) {
          return false;
        }
        return true;
      case State::Unquoted:
        record_end_ = cursor_;
        return commit_field() && commit_record();
      case State::AfterQuote:
        record_end_ = cursor_;
        return close_quote() && commit_field() && commit_record();
      case State::Quoted:
        fail_source(ErrorCategory::UnterminatedQuotedField,
                    position(cursor_, 0), records_committed_, fields_.size());
        return false;
    }
    failure_ = category_error(ErrorCategory::UnsupportedRepresentation);
    failed_ = true;
    return false;
  }

  bool decode_at(std::size_t offset, std::uint32_t& scalar,
                 std::size_t& width) {
    std::string bytes;
    bytes.reserve(4);
    unsigned char value = 0;
    bool available = false;
    if (!input_.byte_at(offset, value, available)) {
      return finish_input_error();
    }
    if (!available) {
      return false;
    }
    bytes.push_back(static_cast<char>(value));
    std::size_t needed = value <= 0x7fU ? 1 :
                         value >= 0xc2U && value <= 0xdfU ? 2 :
                         value >= 0xe0U && value <= 0xefU ? 3 :
                         value >= 0xf0U && value <= 0xf4U ? 4 : 1;
    for (std::size_t index = 1; index < needed; ++index) {
      std::size_t next_offset = 0;
      if (!checked_add(offset, index, next_offset)) {
        fail_limit(Limit::MaxInputBytes);
        return false;
      }
      if (!input_.byte_at(next_offset, value, available)) {
        return finish_input_error();
      }
      if (!available) {
        return false;
      }
      bytes.push_back(static_cast<char>(value));
    }
    if (!utf8_decode(bytes, 0, scalar, width)) {
      return false;
    }
    return true;
  }

  Position position(std::size_t offset, std::size_t length) const noexcept {
    return {static_cast<std::int64_t>(offset), static_cast<std::int64_t>(length),
            line_, column_};
  }

  void fail_source(ErrorCategory category, Position at,
                   std::size_t record, std::size_t field) noexcept {
    failure_ = category_error(category);
    failure_.position = at;
    failure_.record = record;
    failure_.field = field;
    failed_ = true;
  }

  void fail_limit(Limit limit) noexcept {
    failure_ = limit_error(limit);
    failed_ = true;
  }

  bool charge_metadata(std::uint64_t units) noexcept {
    if (!lossless_) {
      return true;
    }
    std::uint64_t next = 0;
    if (!checked_add_u64(metadata_units_, units, next) ||
        next > static_cast<std::uint64_t>(options_.limits.max_syntax_metadata_units)) {
      fail_limit(Limit::MaxSyntaxMetadataUnits);
      return false;
    }
    metadata_units_ = next;
    return true;
  }

  bool charge_header(std::size_t amount) noexcept {
    if (options_.header != HeaderMode::Present || records_committed_ != 0) {
      return true;
    }
    std::uint64_t next = 0;
    if (!checked_add_u64(header_bytes_, amount, next) ||
        next > static_cast<std::uint64_t>(options_.limits.max_header_bytes)) {
      fail_limit(Limit::MaxHeaderBytes);
      return false;
    }
    header_bytes_ = next;
    return true;
  }

  bool append_decoded(const char* data, std::size_t decoded_size,
                      std::size_t source_size) {
    std::size_t next_cell = 0;
    std::uint64_t next_total = 0;
    if (!checked_add(field_value_.size(), decoded_size, next_cell) ||
        static_cast<std::uint64_t>(next_cell) >
            static_cast<std::uint64_t>(options_.limits.max_cell_bytes)) {
      fail_limit(Limit::MaxCellBytes);
      return false;
    }
    if (!checked_add_u64(total_cell_bytes_, decoded_size, next_total) ||
        next_total > static_cast<std::uint64_t>(options_.limits.max_total_cell_bytes)) {
      fail_limit(Limit::MaxTotalCellBytes);
      return false;
    }
    if (!charge_header(source_size)) {
      return false;
    }
    field_value_.append(data, decoded_size);
    total_cell_bytes_ = next_total;
    header_precharged_ = true;
    return true;
  }

  bool append_scalar(std::uint32_t scalar, std::size_t width, bool quoted) {
    if ((scalar == 0x09U && options_.mode == Mode::Csv) ||
        (is_control(scalar) &&
         !(quoted && scalar == 0x09U && options_.mode == Mode::Tsv))) {
      fail_source(ErrorCategory::InvalidControl, position(cursor_, width),
                  records_committed_, fields_.size());
      return false;
    }
    char bytes[4];
    unsigned char current = 0;
    for (std::size_t index = 0; index < width; ++index) {
      bool available = false;
      std::size_t at = 0;
      if (!checked_add(cursor_, index, at)) {
        fail_limit(Limit::MaxInputBytes);
        return false;
      }
      if (!input_.byte_at(at, current, available)) {
        return finish_input_error();
      }
      if (!available) {
        fail_source(ErrorCategory::InvalidUtf8, position(cursor_, 1),
                    records_committed_, fields_.size());
        return false;
      }
      bytes[index] = static_cast<char>(current);
    }
    return append_decoded(bytes, width, width);
  }

  bool consume_scalar(std::size_t width) noexcept {
    std::size_t next = 0;
    if (!checked_add(cursor_, width, next) ||
        column_ == std::numeric_limits<std::int64_t>::max()) {
      fail_limit(Limit::MaxInputBytes);
      return false;
    }
    if (header_precharged_) {
      header_precharged_ = false;
    } else if (!charge_header(width)) {
      return false;
    }
    cursor_ = next;
    ++column_;
    return true;
  }

  bool consume_line_ending(bool crlf) {
    const std::size_t width = crlf ? 2 : 1;
    std::size_t next = 0;
    if (!checked_add(cursor_, width, next) ||
        line_ == std::numeric_limits<std::int64_t>::max()) {
      fail_limit(Limit::MaxInputBytes);
      return false;
    }
    if (header_precharged_) {
      header_precharged_ = false;
    } else if (!charge_header(width)) {
      return false;
    }
    if (!charge_metadata(1)) {
      return false;
    }
    if (tree_ != nullptr) {
      tree_->line_endings_.push_back(
          {{static_cast<std::int64_t>(cursor_), static_cast<std::int64_t>(width)}, crlf});
    }
    cursor_ = next;
    ++line_;
    column_ = 1;
    return true;
  }

  bool is_crlf() {
    std::size_t next = 0;
    if (!checked_add(cursor_, 1, next)) {
      fail_limit(Limit::MaxInputBytes);
      return false;
    }
    unsigned char byte = 0;
    bool available = false;
    if (!input_.byte_at(next, byte, available)) {
      finish_input_error();
      return false;
    }
    return available && byte == 0x0aU;
  }

  bool is_delimiter(std::uint32_t scalar) const noexcept {
    return scalar == (options_.mode == Mode::Csv ? 0x2cU : 0x09U);
  }

  bool is_control(std::uint32_t scalar) const noexcept {
    return scalar <= 0x1fU || scalar == 0x7fU;
  }

  void begin_record() noexcept {
    record_start_ = cursor_;
    record_position_ = position(cursor_, 0);
    first_source_field_ = tree_ == nullptr ? 0 : tree_->fields_.size();
    record_end_ = cursor_;
    fields_.clear();
    begin_field();
  }

  void begin_field() noexcept {
    field_start_ = cursor_;
    field_position_ = position(cursor_, 0);
    field_quoted_ = false;
    field_value_.clear();
  }

  bool commit_field() {
    std::size_t count = 0;
    std::uint64_t total = 0;
    if (!checked_add(fields_.size(), 1, count) ||
        static_cast<std::uint64_t>(count) >
            static_cast<std::uint64_t>(options_.limits.max_fields_per_record)) {
      fail_limit(Limit::MaxFieldsPerRecord);
      return false;
    }
    if (!checked_add_u64(total_fields_, 1, total) ||
        total > static_cast<std::uint64_t>(options_.limits.max_total_fields)) {
      fail_limit(Limit::MaxTotalFields);
      return false;
    }
    total_fields_ = total;
    if (!charge_metadata(1)) {
      return false;
    }
    ParsedField field;
    field.value = std::move(field_value_);
    field.span = {static_cast<std::int64_t>(field_start_),
                  static_cast<std::int64_t>(cursor_ - field_start_)};
    field.position = field_position_;
    field.position.byte_length = field.span.byte_length;
    field.quoted = field_quoted_;
    fields_.push_back(std::move(field));
    if (tree_ != nullptr) {
      const auto& stored = fields_.back();
      tree_->fields_.push_back(
          {stored.span, stored.position, stored.quoted});
    }
    field_value_.clear();
    return true;
  }

  bool close_quote() {
    if (tree_ != nullptr) {
      tree_->quotes_.push_back(
          {{static_cast<std::int64_t>(quote_start_),
            static_cast<std::int64_t>(cursor_ - quote_start_)}});
    }
    return true;
  }

  bool commit_record() {
    const bool is_header = options_.header == HeaderMode::Present &&
                           records_committed_ == 0;
    std::size_t width = fields_.size();
    std::uint64_t next_record = 0;
    if (!checked_add_u64(records_committed_, 1, next_record) ||
        next_record > static_cast<std::uint64_t>(options_.limits.max_records)) {
      fail_limit(Limit::MaxRecords);
      return false;
    }
    if (!is_header) {
      std::uint64_t next_data_rows = 0;
      if (!checked_add_u64(static_cast<std::uint64_t>(table_.rows_.size()), 1,
                           next_data_rows) ||
          next_data_rows >
              static_cast<std::uint64_t>(options_.limits.max_data_rows)) {
        fail_limit(Limit::MaxDataRows);
        return false;
      }
    }
    if (!has_row_width_ &&
        static_cast<std::uint64_t>(width) >
            static_cast<std::uint64_t>(options_.limits.max_columns)) {
      fail_limit(Limit::MaxColumns);
      return false;
    }
    if (!charge_metadata(1)) {
      return false;
    }

    if (is_header) {
      std::unordered_map<std::string, std::size_t> names;
      names.reserve(width);
      for (std::size_t index = 0; index < width; ++index) {
        if (fields_[index].value.empty()) {
          Position error_position = fields_[index].position;
          fail_source(ErrorCategory::InvalidHeader, error_position, 0, index);
          return false;
        }
        const auto inserted = names.emplace(fields_[index].value, index);
        if (!inserted.second) {
          Error error = category_error(ErrorCategory::DuplicateColumn);
          error.position = fields_[index].position;
          error.record = 0;
          error.field = index;
          error.first_occurrence = fields_[inserted.first->second].position;
          failure_ = error;
          failed_ = true;
          return false;
        }
      }
      table_.columns_.reserve(width);
      for (auto& field : fields_) {
        table_.columns_.push_back(std::move(field.value));
      }
      table_.column_count_ = width;
      table_.header_present_ = true;
      row_width_ = width;
      has_row_width_ = true;
    } else {
      if (!has_row_width_) {
        row_width_ = width;
        table_.column_count_ = width;
        has_row_width_ = true;
      }
      const std::size_t expected = row_width_;
      if (width != expected) {
        const bool pad = table_.ragged_ == RaggedPolicy::PadEmpty && width < expected;
        const bool truncate = table_.ragged_ == RaggedPolicy::Truncate && width > expected;
        if (!pad && !truncate) {
          Error error = category_error(ErrorCategory::InvalidRowWidth);
          record_position_.byte_length =
              static_cast<std::int64_t>(record_end_ - record_start_);
          error.position = record_position_;
          error.record = records_committed_;
          if (width > expected) {
            error.field = expected;
          }
          error.expected_width = expected;
          error.actual_width = width;
          failure_ = error;
          failed_ = true;
          return false;
        }
      }
      const std::size_t effective = expected;
      std::vector<std::string> row;
      row.reserve(effective);
      const std::size_t copied = std::min(width, effective);
      for (std::size_t index = 0; index < copied; ++index) {
        row.push_back(std::move(fields_[index].value));
      }
      if (table_.ragged_ == RaggedPolicy::PadEmpty && width < expected) {
        for (std::size_t column = width; column < expected; ++column) {
          table_.ragged_metadata_.synthesized.push_back(
              {table_.rows_.size(), column});
          row.emplace_back();
        }
      }
      if (table_.ragged_ == RaggedPolicy::Truncate && width > expected) {
        for (std::size_t column = expected; column < width; ++column) {
          table_.ragged_metadata_.discarded.push_back(
              {table_.rows_.size(), column, column});
        }
      }
      table_.rows_.push_back(std::move(row));
    }

    if (tree_ != nullptr) {
      tree_->records_.push_back(
          {{static_cast<std::int64_t>(record_start_),
            static_cast<std::int64_t>(cursor_ - record_start_)},
           first_source_field_, fields_.size()});
    }
    records_committed_ = next_record;
    fields_.clear();
    return true;
  }

  Input& input_;
  const Options& options_;
  bool lossless_{};
  Table& table_;
  SourceTree* tree_{};
  std::size_t cursor_{};
  std::int64_t line_{1};
  std::int64_t column_{1};
  std::size_t record_start_{};
  std::size_t record_end_{};
  std::size_t field_start_{};
  std::size_t quote_start_{};
  std::size_t first_source_field_{};
  Position record_position_{};
  Position field_position_{};
  bool field_quoted_{};
  bool header_precharged_{};
  bool has_row_width_{};
  bool failed_{};
  std::size_t row_width_{};
  std::uint64_t records_committed_{};
  std::uint64_t total_fields_{};
  std::uint64_t total_cell_bytes_{};
  std::uint64_t metadata_units_{};
  std::uint64_t header_bytes_{};
  std::string field_value_;
  std::vector<ParsedField> fields_;
  Error failure_{};
};

struct Encoder {
  static Result<std::string> encode(const Table& value,
                                   const Limits& limits) noexcept {
    return guarded<std::string>([&]() {
      if (!value.published_) {
        return Result<std::string>::failure(
            category_error(ErrorCategory::UnsupportedRepresentation));
      }
      if (value.header_present_ &&
          (value.columns_.empty() ||
           value.column_count_ != value.columns_.size())) {
        return Result<std::string>::failure(
            category_error(ErrorCategory::UnsupportedRepresentation));
      }
      if (!concrete_mode(value.mode_)) {
        return Result<std::string>::failure(
            category_error(ErrorCategory::UnsupportedRepresentation));
      }
      std::size_t size = 0;
      const auto add_size = [&size](std::size_t amount) noexcept {
        return checked_add(size, amount, size);
      };
      bool has_records = value.header_present_ || !value.rows_.empty();
      if (value.header_present_) {
        std::unordered_map<std::string_view, std::size_t> names;
        names.reserve(value.columns_.size());
        for (std::size_t index = 0; index < value.columns_.size(); ++index) {
          if (value.columns_[index].empty() ||
              !names.emplace(value.columns_[index], index).second) {
            return Result<std::string>::failure(
                category_error(ErrorCategory::UnsupportedRepresentation));
          }
        }
      }
      const auto count_record = [&](const std::vector<std::string>& fields,
                                    bool first_record) noexcept -> bool {
        if (fields.empty()) {
          return false;
        }
        for (std::size_t index = 0; index < fields.size(); ++index) {
          const auto& field = fields[index];
          if (!semantic_string_valid(value.mode_, field)) {
            return false;
          }
          bool quote = fields.size() == 1 && field.empty();
          if (first_record && index == 0 && field.size() >= 3 &&
              static_cast<unsigned char>(field[0]) == 0xefU &&
              static_cast<unsigned char>(field[1]) == 0xbbU &&
              static_cast<unsigned char>(field[2]) == 0xbfU) {
            quote = true;
          }
          for (const char byte : field) {
            if (byte == (value.mode_ == Mode::Csv ? ',' : '\t') ||
                byte == '"' || byte == '\n') {
              quote = true;
            }
          }
          if (index != 0 && !add_size(1)) {
            return false;
          }
          if (!add_size(field.size())) {
            return false;
          }
          if (quote) {
            std::size_t quote_count =
                static_cast<std::size_t>(std::count(field.begin(), field.end(), '"'));
            if (!checked_add(quote_count, 2, quote_count) || !add_size(quote_count)) {
              return false;
            }
          }
        }
        return add_size(1);
      };
      if (value.header_present_ && !count_record(value.columns_, true)) {
        Error error = category_error(ErrorCategory::UnsupportedRepresentation);
        for (const auto& column : value.columns_) {
          if (!semantic_string_valid(value.mode_, column)) {
            error.category = ErrorCategory::InvalidControl;
            break;
          }
        }
        return Result<std::string>::failure(error);
      }
      for (std::size_t row_index = 0; row_index < value.rows_.size(); ++row_index) {
        const auto& row = value.rows_[row_index];
        if (row.empty() || row.size() != value.column_count_) {
          return Result<std::string>::failure(
              category_error(ErrorCategory::UnsupportedRepresentation));
        }
        if (!count_record(row, !value.header_present_ && row_index == 0)) {
          Error error = category_error(ErrorCategory::UnsupportedRepresentation);
          for (const auto& cell : row) {
            if (!semantic_string_valid(value.mode_, cell)) {
              error.category = ErrorCategory::InvalidControl;
              break;
            }
          }
          return Result<std::string>::failure(error);
        }
      }
      if (static_cast<std::uint64_t>(size) >
          static_cast<std::uint64_t>(limits.max_canonical_output_bytes)) {
        return Result<std::string>::failure(
            limit_error(Limit::MaxCanonicalOutputBytes));
      }
      if (!has_records) {
        return Result<std::string>::success(std::string{});
      }
      std::string output;
      output.reserve(size);
      const auto write_record = [&](const std::vector<std::string>& fields,
                                    bool first_record) {
        for (std::size_t index = 0; index < fields.size(); ++index) {
          const auto& field = fields[index];
          bool quote = fields.size() == 1 && field.empty();
          if (first_record && index == 0 && field.size() >= 3 &&
              static_cast<unsigned char>(field[0]) == 0xefU &&
              static_cast<unsigned char>(field[1]) == 0xbbU &&
              static_cast<unsigned char>(field[2]) == 0xbfU) {
            quote = true;
          }
          for (const char byte : field) {
            if (byte == (value.mode_ == Mode::Csv ? ',' : '\t') ||
                byte == '"' || byte == '\n') {
              quote = true;
            }
          }
          if (index != 0) {
            output.push_back(value.mode_ == Mode::Csv ? ',' : '\t');
          }
          if (quote) {
            output.push_back('"');
          }
          for (const char byte : field) {
            output.push_back(byte);
            if (quote && byte == '"') {
              output.push_back('"');
            }
          }
          if (quote) {
            output.push_back('"');
          }
        }
        output.push_back('\n');
      };
      if (value.header_present_) {
        write_record(value.columns_, true);
      }
      for (std::size_t row_index = 0; row_index < value.rows_.size(); ++row_index) {
        write_record(value.rows_[row_index],
                     !value.header_present_ && row_index == 0);
      }
      if (output.size() != size) {
        return Result<std::string>::failure(
            category_error(ErrorCategory::UnsupportedRepresentation));
      }
      return Result<std::string>::success(std::move(output));
    });
  }
};

struct TableAccess {
  static Table& table(SourceTree& value) noexcept { return value.table_; }
};

}  // namespace detail

detail::ScopedParserAllocationFailure::
    ScopedParserAllocationFailure() noexcept
    : previous_(fail_parser_allocation) {
  fail_parser_allocation = true;
}

detail::ScopedParserAllocationFailure::~ScopedParserAllocationFailure() {
  fail_parser_allocation = previous_;
}

void detail::maybe_fail_parser_allocation() {
  if (fail_parser_allocation) {
    fail_parser_allocation = false;
    throw std::bad_alloc();
  }
}

std::string_view category_name(ErrorCategory category) noexcept {
  switch (category) {
    case ErrorCategory::InvalidUtf8:
      return "invalid-utf8";
    case ErrorCategory::InvalidMode:
      return "invalid-mode";
    case ErrorCategory::UnexpectedToken:
      return "unexpected-token";
    case ErrorCategory::InvalidQuote:
      return "invalid-quote";
    case ErrorCategory::UnterminatedQuotedField:
      return "unterminated-quoted-field";
    case ErrorCategory::InvalidControl:
      return "invalid-control";
    case ErrorCategory::InvalidRecord:
      return "invalid-record";
    case ErrorCategory::InvalidHeader:
      return "invalid-header";
    case ErrorCategory::DuplicateColumn:
      return "duplicate-column";
    case ErrorCategory::InvalidRowWidth:
      return "invalid-row-width";
    case ErrorCategory::ResourceLimit:
      return "resource-limit";
    case ErrorCategory::UnsupportedRepresentation:
      return "unsupported-representation";
    case ErrorCategory::IoFailure:
      return "io-failure";
    case ErrorCategory::OutputFailure:
      return "output-failure";
  }
  return "unsupported-representation";
}

std::string_view limit_name(Limit limit) noexcept {
  const auto index = static_cast<std::size_t>(limit);
  return index < kLimitNames.size() ? kLimitNames[index] : std::string_view{};
}

std::string_view token_name(SourceToken token) noexcept {
  switch (token) {
    case SourceToken::Delimiter:
      return "delimiter";
    case SourceToken::DoubleQuote:
      return "double-quote";
    case SourceToken::Lf:
      return "LF";
    case SourceToken::Crlf:
      return "CRLF";
    case SourceToken::Eof:
      return "EOF";
    case SourceToken::Field:
      return "field";
    case SourceToken::Record:
      return "record";
    case SourceToken::ValidUtf8Scalar:
      return "valid-utf8-scalar";
    case SourceToken::Data:
      return "data";
  }
  return "data";
}

std::string_view Error::message() const noexcept {
  switch (category) {
    case ErrorCategory::InvalidUtf8:
      return "invalid UTF-8 source";
    case ErrorCategory::InvalidMode:
      return "invalid mode or option";
    case ErrorCategory::UnexpectedToken:
      return "unexpected token";
    case ErrorCategory::InvalidQuote:
      return "invalid quote transition";
    case ErrorCategory::UnterminatedQuotedField:
      return "unterminated quoted field";
    case ErrorCategory::InvalidControl:
      return "invalid control character";
    case ErrorCategory::InvalidRecord:
      return "invalid record";
    case ErrorCategory::InvalidHeader:
      return "invalid header";
    case ErrorCategory::DuplicateColumn:
      return "duplicate column";
    case ErrorCategory::InvalidRowWidth:
      return "invalid row width";
    case ErrorCategory::ResourceLimit:
      return "resource limit exceeded";
    case ErrorCategory::UnsupportedRepresentation:
      return "unsupported representation";
    case ErrorCategory::IoFailure:
      return "input operation failed";
    case ErrorCategory::OutputFailure:
      return "output operation failed";
  }
  return "unsupported representation";
}

Limits DefaultLimits() noexcept {
  return {kDefaults[0],  kDefaults[1],  kDefaults[2],  kDefaults[3],
          kDefaults[4],  kDefaults[5],  kDefaults[6],  kDefaults[7],
          kDefaults[8],  kDefaults[9],  kDefaults[10], kDefaults[11],
          kDefaults[12], kDefaults[13]};
}

Options DefaultOptions() noexcept {
  Options options;
  options.limits = DefaultLimits();
  return options;
}

Table::Table(Table&& other) noexcept
    : published_(other.published_),
      mode_(other.mode_),
      header_present_(other.header_present_),
      column_count_(other.column_count_),
      columns_(std::move(other.columns_)),
      rows_(std::move(other.rows_)),
      ragged_(other.ragged_),
      ragged_metadata_(std::move(other.ragged_metadata_)) {
  other.published_ = false;
  other.header_present_ = false;
  other.column_count_ = 0;
  other.mode_ = Mode::Csv;
  other.ragged_ = RaggedPolicy::Error;
}

Table& Table::operator=(const Table& other) {
  if (this != &other) {
    Table copy(other);
    *this = std::move(copy);
  }
  return *this;
}

Table& Table::operator=(Table&& other) noexcept {
  if (this != &other) {
    published_ = other.published_;
    mode_ = other.mode_;
    header_present_ = other.header_present_;
    column_count_ = other.column_count_;
    columns_ = std::move(other.columns_);
    rows_ = std::move(other.rows_);
    ragged_ = other.ragged_;
    ragged_metadata_ = std::move(other.ragged_metadata_);
    other.published_ = false;
    other.header_present_ = false;
    other.column_count_ = 0;
    other.mode_ = Mode::Csv;
    other.ragged_ = RaggedPolicy::Error;
  }
  return *this;
}

bool Table::published() const noexcept { return published_; }

Mode Table::mode() const noexcept { return mode_; }

bool Table::header_present() const noexcept {
  return published_ && header_present_;
}

std::size_t Table::column_count() const noexcept {
  return published_ ? column_count_ : 0;
}

Result<std::vector<std::string>> Table::column_names() const noexcept {
  return guarded<std::vector<std::string>>([&]() {
    if (!published_) {
      return Result<std::vector<std::string>>::failure(
          category_error(ErrorCategory::UnsupportedRepresentation));
    }
    return Result<std::vector<std::string>>::success(columns_);
  });
}

std::optional<std::size_t> Table::column_index(std::string_view name) const noexcept {
  if (!published_ || !header_present_) {
    return std::nullopt;
  }
  for (std::size_t index = 0; index < columns_.size(); ++index) {
    if (std::string_view(columns_[index]) == name) {
      return index;
    }
  }
  return std::nullopt;
}

std::size_t Table::row_count() const noexcept {
  return published_ ? rows_.size() : 0;
}

std::optional<std::size_t> Table::row_width(std::size_t row_index) const noexcept {
  if (!published_ || row_index >= rows_.size()) {
    return std::nullopt;
  }
  return rows_[row_index].size();
}

Result<std::optional<std::vector<std::string>>> Table::row(
    std::size_t row_index) const noexcept {
  return guarded<std::optional<std::vector<std::string>>>([&]() {
    if (!published_) {
      return Result<std::optional<std::vector<std::string>>>::failure(
          category_error(ErrorCategory::UnsupportedRepresentation));
    }
    if (row_index >= rows_.size()) {
      return Result<std::optional<std::vector<std::string>>>::success(std::nullopt);
    }
    return Result<std::optional<std::vector<std::string>>>::success(
        std::optional<std::vector<std::string>>(rows_[row_index]));
  });
}

Result<std::optional<std::string>> Table::cell(std::size_t row_index,
                                               std::size_t column) const noexcept {
  return guarded<std::optional<std::string>>([&]() {
    if (!published_) {
      return Result<std::optional<std::string>>::failure(
          category_error(ErrorCategory::UnsupportedRepresentation));
    }
    if (row_index >= rows_.size() || column >= rows_[row_index].size()) {
      return Result<std::optional<std::string>>::success(std::nullopt);
    }
    return Result<std::optional<std::string>>::success(
        std::optional<std::string>(rows_[row_index][column]));
  });
}

RaggedPolicy Table::ragged_policy() const noexcept { return ragged_; }

Result<RaggedMetadata> Table::ragged_metadata() const noexcept {
  return guarded<RaggedMetadata>([&]() {
    if (!published_) {
      return Result<RaggedMetadata>::failure(
          category_error(ErrorCategory::UnsupportedRepresentation));
    }
    return Result<RaggedMetadata>::success(ragged_metadata_);
  });
}

Result<std::string> Table::canonical_bytes(Limits limits) const noexcept {
  Error error;
  if (!normalize_limits(limits, error)) {
    return Result<std::string>::failure(error);
  }
  return detail::Encoder::encode(*this, limits);
}

bool Table::equal_content(const Table& other) const noexcept {
  if (!published_ || !other.published_) {
    return false;
  }
  return header_present_ == other.header_present_ && columns_ == other.columns_ &&
         rows_ == other.rows_;
}

bool Table::equal_format(const Table& other) const noexcept {
  return equal_content(other) && mode_ == other.mode_;
}

bool Table::equal_policy(const Table& other) const noexcept {
  return equal_content(other) && ragged_ == other.ragged_ &&
         ragged_metadata_ == other.ragged_metadata_;
}

bool Table::equal_full(const Table& other) const noexcept {
  return equal_format(other) && equal_policy(other);
}

SourceTree::SourceTree(SourceTree&& other) noexcept
    : published_(other.published_),
      has_bom_(other.has_bom_),
      source_(std::move(other.source_)),
      table_(std::move(other.table_)),
      records_(std::move(other.records_)),
      fields_(std::move(other.fields_)),
      quotes_(std::move(other.quotes_)),
      doubled_quotes_(std::move(other.doubled_quotes_)),
      line_endings_(std::move(other.line_endings_)) {
  other.published_ = false;
  other.has_bom_ = false;
}

SourceTree& SourceTree::operator=(const SourceTree& other) {
  if (this != &other) {
    SourceTree copy(other);
    *this = std::move(copy);
  }
  return *this;
}

SourceTree& SourceTree::operator=(SourceTree&& other) noexcept {
  if (this != &other) {
    published_ = other.published_;
    has_bom_ = other.has_bom_;
    source_ = std::move(other.source_);
    table_ = std::move(other.table_);
    records_ = std::move(other.records_);
    fields_ = std::move(other.fields_);
    quotes_ = std::move(other.quotes_);
    doubled_quotes_ = std::move(other.doubled_quotes_);
    line_endings_ = std::move(other.line_endings_);
    other.published_ = false;
    other.has_bom_ = false;
  }
  return *this;
}

bool SourceTree::published() const noexcept { return published_; }

const Table* SourceTree::table() const noexcept {
  return published_ ? &table_ : nullptr;
}

Result<std::string> SourceTree::identity_bytes() const noexcept {
  return guarded<std::string>([&]() {
    if (!published_) {
      return Result<std::string>::failure(
          category_error(ErrorCategory::UnsupportedRepresentation));
    }
    return Result<std::string>::success(source_);
  });
}

bool SourceTree::has_bom() const noexcept { return published_ && has_bom_; }

std::int64_t SourceTree::source_length() const noexcept {
  return published_ ? static_cast<std::int64_t>(source_.size()) : 0;
}

std::optional<SourceSpan> SourceTree::record_span(std::size_t record) const noexcept {
  if (!published_ || record >= records_.size()) {
    return std::nullopt;
  }
  return records_[record].span;
}

std::optional<SourceSpan> SourceTree::field_span(std::size_t record,
                                                std::size_t field) const noexcept {
  if (!published_ || record >= records_.size() ||
      field >= records_[record].field_count) {
    return std::nullopt;
  }
  std::size_t index = 0;
  if (!checked_add(records_[record].first_field, field, index) ||
      index >= fields_.size()) {
    return std::nullopt;
  }
  return fields_[index].span;
}

std::optional<SourceSpan> SourceTree::cell_span(std::size_t row_index,
                                               std::size_t column) const noexcept {
  if (!published_ || row_index >= table_.rows_.size() ||
      column >= table_.rows_[row_index].size()) {
    return std::nullopt;
  }
  std::size_t record = 0;
  if (!checked_add(row_index, table_.header_present_ ? 1 : 0, record) ||
      record >= records_.size() || column >= records_[record].field_count) {
    return std::nullopt;
  }
  std::size_t index = 0;
  if (!checked_add(records_[record].first_field, column, index) ||
      index >= fields_.size()) {
    return std::nullopt;
  }
  return fields_[index].span;
}

namespace {

template <class Value>
Result<Value> parse_from_input(Input& input, Options options, bool lossless) noexcept {
  return guarded<Value>([&]() {
    Value result;
    SourceTree* tree = nullptr;
    Table* parsed_table = nullptr;
    if constexpr (std::is_same<Value, SourceTree>::value) {
      tree = &result;
      parsed_table = &detail::TableAccess::table(*tree);
    } else {
      parsed_table = &result;
    }
    detail::Parser parser(input, options, lossless, *parsed_table, tree);
    if (!parser.run()) {
      return Result<Value>::failure(parser.failure());
    }
    parser.publish();
    return Result<Value>::success(std::move(result));
  });
}

Result<Options> normalize_for_parse(Options options, bool file_api) noexcept {
  Error error;
  Options normalized;
  if (!valid_options(options, file_api, normalized, error)) {
    return Result<Options>::failure(error);
  }
  return Result<Options>::success(normalized);
}

Result<Mode> resolve_file_mode(std::string_view path, Mode mode) noexcept {
  if (mode != Mode::Auto) {
    if (!concrete_mode(mode)) {
      return Result<Mode>::failure(category_error(ErrorCategory::InvalidMode));
    }
    return Result<Mode>::success(mode);
  }
  const std::size_t separator = path.find_last_of("/\\");
  const std::size_t dot = path.find_last_of('.');
  if (dot == std::string_view::npos ||
      (separator != std::string_view::npos && dot < separator) ||
      path.size() - dot != 4) {
    return Result<Mode>::failure(category_error(ErrorCategory::InvalidMode));
  }
  std::array<char, 4> extension{};
  for (std::size_t index = 0; index < extension.size(); ++index) {
    char byte = path[dot + index];
    if (byte >= 'A' && byte <= 'Z') {
      byte = static_cast<char>(byte - 'A' + 'a');
    }
    extension[index] = byte;
  }
  if (extension == std::array<char, 4>{'.', 'c', 's', 'v'}) {
    return Result<Mode>::success(Mode::Csv);
  }
  if (extension == std::array<char, 4>{'.', 't', 's', 'v'}) {
    return Result<Mode>::success(Mode::Tsv);
  }
  return Result<Mode>::failure(category_error(ErrorCategory::InvalidMode));
}

template <class Value>
Result<Value> parse_file(std::string_view path, Options options,
                         bool lossless) noexcept {
  return guarded<Value>([&]() {
    auto normalized_result = normalize_for_parse(options, true);
    if (!normalized_result) {
      return Result<Value>::failure(normalized_result.error());
    }
    Options normalized = *normalized_result.value();
    auto mode_result = resolve_file_mode(path, normalized.mode);
    if (!mode_result) {
      return Result<Value>::failure(mode_result.error());
    }
    normalized.mode = *mode_result.value();
    const std::string path_copy(path);
    std::ifstream file(path_copy, std::ios::binary);
    if (!file.is_open()) {
      return Result<Value>::failure(category_error(ErrorCategory::IoFailure));
    }
    Input input(file, normalized.limits, lossless);
    auto result = parse_from_input<Value>(input, normalized, lossless);
    file.clear();
    file.close();
    if (file.fail() && result) {
      return Result<Value>::failure(category_error(ErrorCategory::IoFailure));
    }
    return result;
  });
}

}  // namespace

Result<Table> Parse(std::string_view source, Options options) noexcept {
  auto normalized = normalize_for_parse(options, false);
  if (!normalized) {
    return Result<Table>::failure(normalized.error());
  }
  Input input(source, normalized.value()->limits, false);
  return parse_from_input<Table>(input, *normalized.value(), false);
}

Result<Table> ParseReader(std::istream& reader, Options options) noexcept {
  auto normalized = normalize_for_parse(options, false);
  if (!normalized) {
    return Result<Table>::failure(normalized.error());
  }
  Input input(reader, normalized.value()->limits, false);
  return parse_from_input<Table>(input, *normalized.value(), false);
}

Result<Table> ParseFile(std::string_view path, Options options) noexcept {
  return parse_file<Table>(path, options, false);
}

Result<SourceTree> ParseLossless(std::string_view source,
                                 Options options) noexcept {
  auto normalized = normalize_for_parse(options, false);
  if (!normalized) {
    return Result<SourceTree>::failure(normalized.error());
  }
  Input input(source, normalized.value()->limits, true);
  return parse_from_input<SourceTree>(input, *normalized.value(), true);
}

Result<SourceTree> ParseReaderLossless(std::istream& reader,
                                       Options options) noexcept {
  auto normalized = normalize_for_parse(options, false);
  if (!normalized) {
    return Result<SourceTree>::failure(normalized.error());
  }
  Input input(reader, normalized.value()->limits, true);
  return parse_from_input<SourceTree>(input, *normalized.value(), true);
}

Result<SourceTree> ParseFileLossless(std::string_view path,
                                     Options options) noexcept {
  return parse_file<SourceTree>(path, options, true);
}

Result<void> Unmarshal(std::string_view source, Table& destination,
                       Options options) noexcept {
  auto parsed = Parse(source, options);
  if (!parsed) {
    return Result<void>::failure(parsed.error());
  }
  destination = std::move(*parsed.value());
  return Result<void>::success();
}

Result<std::string> Marshal(const Table* value, Options options) noexcept {
  return guarded<std::string>([&]() {
    Error error;
    if (!concrete_mode(options.mode)) {
      return Result<std::string>::failure(category_error(ErrorCategory::InvalidMode));
    }
    if (!normalize_limits(options.limits, error)) {
      return Result<std::string>::failure(error);
    }
    if (value == nullptr || !value->published()) {
      return Result<std::string>::failure(
          category_error(ErrorCategory::UnsupportedRepresentation));
    }
    if (value->mode() != options.mode) {
      return Result<std::string>::failure(category_error(ErrorCategory::InvalidMode));
    }
    return detail::Encoder::encode(*value, options.limits);
  });
}

}  // namespace table
