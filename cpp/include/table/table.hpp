#ifndef TABLE_CPP_TABLE_HPP
#define TABLE_CPP_TABLE_HPP

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace table {

enum class Mode : std::uint8_t { Csv, Tsv, Auto };
enum class HeaderMode : std::uint8_t { Absent, Present };
enum class RaggedPolicy : std::uint8_t { Error, PadEmpty, Truncate };

enum class ErrorCategory : std::uint8_t {
  InvalidUtf8,
  InvalidMode,
  UnexpectedToken,
  InvalidQuote,
  UnterminatedQuotedField,
  InvalidControl,
  InvalidRecord,
  InvalidHeader,
  DuplicateColumn,
  InvalidRowWidth,
  ResourceLimit,
  UnsupportedRepresentation,
  IoFailure,
  OutputFailure
};

enum class Limit : std::uint8_t {
  MaxInputBytes,
  MaxRecords,
  MaxDataRows,
  MaxFieldsPerRecord,
  MaxTotalFields,
  MaxColumns,
  MaxHeaderBytes,
  MaxCellBytes,
  MaxTotalCellBytes,
  MaxRetainedSourceBytes,
  MaxSyntaxMetadataUnits,
  MaxDiagnostics,
  MaxDiagnosticBytes,
  MaxCanonicalOutputBytes
};

enum class SourceToken : std::uint8_t {
  Delimiter,
  DoubleQuote,
  Lf,
  Crlf,
  Eof,
  Field,
  Record,
  ValidUtf8Scalar,
  Data
};

struct Limits {
  std::int64_t max_input_bytes{};
  std::int64_t max_records{};
  std::int64_t max_data_rows{};
  std::int64_t max_fields_per_record{};
  std::int64_t max_total_fields{};
  std::int64_t max_columns{};
  std::int64_t max_header_bytes{};
  std::int64_t max_cell_bytes{};
  std::int64_t max_total_cell_bytes{};
  std::int64_t max_retained_source_bytes{};
  std::int64_t max_syntax_metadata_units{};
  std::int64_t max_diagnostics{};
  std::int64_t max_diagnostic_bytes{};
  std::int64_t max_canonical_output_bytes{};
};

struct Options {
  Mode mode{Mode::Csv};
  HeaderMode header{HeaderMode::Absent};
  RaggedPolicy ragged{RaggedPolicy::Error};
  Limits limits{};
};

struct Position {
  std::int64_t byte_offset{};
  std::int64_t byte_length{};
  std::int64_t line{};
  std::int64_t column{};

  friend bool operator==(const Position& left, const Position& right) noexcept {
    return left.byte_offset == right.byte_offset &&
           left.byte_length == right.byte_length && left.line == right.line &&
           left.column == right.column;
  }
};

struct SourceSpan {
  std::int64_t byte_offset{};
  std::int64_t byte_length{};

  friend bool operator==(const SourceSpan& left,
                         const SourceSpan& right) noexcept {
    return left.byte_offset == right.byte_offset &&
           left.byte_length == right.byte_length;
  }
};

struct SynthesizedCell {
  std::size_t row{};
  std::size_t column{};

  friend bool operator==(const SynthesizedCell& left,
                         const SynthesizedCell& right) noexcept {
    return left.row == right.row && left.column == right.column;
  }
};

struct DiscardedField {
  std::size_t row{};
  std::size_t column{};
  std::size_t source_field{};

  friend bool operator==(const DiscardedField& left,
                         const DiscardedField& right) noexcept {
    return left.row == right.row && left.column == right.column &&
           left.source_field == right.source_field;
  }
};

struct RaggedMetadata {
  std::vector<SynthesizedCell> synthesized;
  std::vector<DiscardedField> discarded;

  friend bool operator==(const RaggedMetadata& left,
                         const RaggedMetadata& right) {
    return left.synthesized == right.synthesized &&
           left.discarded == right.discarded;
  }
};

struct Error {
  ErrorCategory category{ErrorCategory::UnsupportedRepresentation};
  std::optional<Position> position;
  std::optional<std::size_t> record;
  std::optional<std::size_t> field;
  std::optional<Limit> limit;
  std::optional<std::size_t> expected_width;
  std::optional<std::size_t> actual_width;
  std::optional<Position> first_occurrence;
  std::optional<SourceToken> expected;
  std::optional<SourceToken> actual;

  std::string_view message() const noexcept;
};

std::string_view category_name(ErrorCategory category) noexcept;
std::string_view limit_name(Limit limit) noexcept;
std::string_view token_name(SourceToken token) noexcept;
Limits DefaultLimits() noexcept;
Options DefaultOptions() noexcept;

template <class T>
class Result {
 public:
  static Result success(T value) { return Result(std::move(value)); }
  static Result failure(Error error) noexcept { return Result(error); }

  bool has_value() const noexcept { return value_.has_value(); }
  explicit operator bool() const noexcept { return has_value(); }
  const T* value() const noexcept {
    return value_ ? &*value_ : nullptr;
  }
  T* value() noexcept { return value_ ? &*value_ : nullptr; }
  const Error& error() const noexcept { return error_; }

 private:
  explicit Result(T value) : value_(std::move(value)) {}
  explicit Result(Error error) noexcept : error_(error) {}

  std::optional<T> value_;
  Error error_{};
};

template <>
class Result<void> {
 public:
  static Result success() noexcept { return Result(true, Error{}); }
  static Result failure(Error error) noexcept { return Result(false, error); }

  bool has_value() const noexcept { return success_; }
  explicit operator bool() const noexcept { return success_; }
  const Error& error() const noexcept { return error_; }

 private:
  Result(bool success, Error error) noexcept
      : success_(success), error_(error) {}

  bool success_{};
  Error error_{};
};

namespace detail {
class Parser;
struct Encoder;
struct TableAccess;
}

class Table {
 public:
  Table() noexcept = default;
  Table(const Table&) = default;
  Table& operator=(const Table& other);
  Table(Table&& other) noexcept;
  Table& operator=(Table&& other) noexcept;
  ~Table() = default;

  bool published() const noexcept;
  Mode mode() const noexcept;
  bool header_present() const noexcept;
  std::size_t column_count() const noexcept;
  Result<std::vector<std::string>> column_names() const noexcept;
  std::optional<std::size_t> column_index(std::string_view name) const noexcept;
  std::size_t row_count() const noexcept;
  std::optional<std::size_t> row_width(std::size_t row) const noexcept;
  Result<std::optional<std::vector<std::string>>> row(
      std::size_t row_index) const noexcept;
  Result<std::optional<std::string>> cell(std::size_t row_index,
                                          std::size_t column) const noexcept;
  RaggedPolicy ragged_policy() const noexcept;
  Result<RaggedMetadata> ragged_metadata() const noexcept;
  Result<std::string> canonical_bytes(Limits limits = {}) const noexcept;

  bool equal_content(const Table& other) const noexcept;
  bool equal_format(const Table& other) const noexcept;
  bool equal_policy(const Table& other) const noexcept;
  bool equal_full(const Table& other) const noexcept;

 private:
  friend class detail::Parser;
  friend struct detail::TableAccess;
  friend struct detail::Encoder;
  friend class SourceTree;

  bool published_{};
  Mode mode_{Mode::Csv};
  bool header_present_{};
  std::size_t column_count_{};
  std::vector<std::string> columns_;
  std::vector<std::vector<std::string>> rows_;
  RaggedPolicy ragged_{RaggedPolicy::Error};
  RaggedMetadata ragged_metadata_;
};

class SourceTree {
 public:
  SourceTree() noexcept = default;
  SourceTree(const SourceTree&) = default;
  SourceTree& operator=(const SourceTree& other);
  SourceTree(SourceTree&& other) noexcept;
  SourceTree& operator=(SourceTree&& other) noexcept;
  ~SourceTree() = default;

  bool published() const noexcept;
  // The returned immutable view remains valid while this tree is alive and unmoved.
  const Table* table() const noexcept;
  Result<std::string> identity_bytes() const noexcept;
  bool has_bom() const noexcept;
  std::int64_t source_length() const noexcept;
  std::optional<SourceSpan> record_span(std::size_t record) const noexcept;
  std::optional<SourceSpan> field_span(std::size_t record,
                                       std::size_t field) const noexcept;
  std::optional<SourceSpan> cell_span(std::size_t row,
                                      std::size_t column) const noexcept;

 private:
  friend class detail::Parser;
  friend struct detail::TableAccess;

  struct FieldInfo {
    SourceSpan span;
    Position position;
    bool quoted{};
  };
  struct RecordInfo {
    SourceSpan span;
    std::size_t first_field{};
    std::size_t field_count{};
  };
  struct QuoteInfo {
    SourceSpan span;
  };
  struct LineEndingInfo {
    SourceSpan span;
    bool crlf{};
  };

  bool published_{};
  bool has_bom_{};
  std::string source_;
  Table table_;
  std::vector<RecordInfo> records_;
  std::vector<FieldInfo> fields_;
  std::vector<QuoteInfo> quotes_;
  std::vector<QuoteInfo> doubled_quotes_;
  std::vector<LineEndingInfo> line_endings_;
};

// Source views must remain unchanged until the synchronous parse call returns.
Result<Table> Parse(std::string_view source, Options options = {}) noexcept;
// Readers are borrowed and remain open after parsing.
Result<Table> ParseReader(std::istream& reader,
                          Options options = {}) noexcept;
Result<Table> ParseFile(std::string_view path,
                        Options options = {}) noexcept;
// Successful lossless parses own the original source bytes and metadata.
Result<SourceTree> ParseLossless(std::string_view source,
                                 Options options = {}) noexcept;
Result<SourceTree> ParseReaderLossless(std::istream& reader,
                                       Options options = {}) noexcept;
Result<SourceTree> ParseFileLossless(std::string_view path,
                                     Options options = {}) noexcept;
Result<void> Unmarshal(std::string_view source, Table& destination,
                       Options options = {}) noexcept;
Result<std::string> Marshal(const Table* value,
                            Options options = {}) noexcept;

}  // namespace table

#endif
