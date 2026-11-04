#include "table/table.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <istream>
#include <limits>
#include <new>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <utility>

namespace {
std::atomic<bool> fail_next_allocation{false};
}

void* operator new(std::size_t size) {
  if (fail_next_allocation.exchange(false)) {
    throw std::bad_alloc();
  }
  if (void* allocation = std::malloc(size == 0 ? 1 : size)) {
    return allocation;
  }
  throw std::bad_alloc();
}

void* operator new[](std::size_t size) {
  if (fail_next_allocation.exchange(false)) {
    throw std::bad_alloc();
  }
  if (void* allocation = std::malloc(size == 0 ? 1 : size)) {
    return allocation;
  }
  throw std::bad_alloc();
}

void operator delete(void* allocation) noexcept { std::free(allocation); }
void operator delete[](void* allocation) noexcept { std::free(allocation); }
void operator delete(void* allocation, std::size_t) noexcept {
  std::free(allocation);
}
void operator delete[](void* allocation, std::size_t) noexcept {
  std::free(allocation);
}

namespace {

int failures = 0;

void check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "C++ unit: " << message << '\n';
    ++failures;
  }
}

class MemoryBuffer : public std::streambuf {
 public:
  explicit MemoryBuffer(std::string bytes) : bytes_(std::move(bytes)) {
    char* const begin = bytes_.empty() ? nullptr : &bytes_[0];
    setg(begin, begin, begin == nullptr ? nullptr : begin + bytes_.size());
  }

  std::size_t consumed() const noexcept {
    if (eback() == nullptr || gptr() == nullptr) {
      return 0;
    }
    return static_cast<std::size_t>(gptr() - eback());
  }

 private:
  std::string bytes_;
};

class ThrowingBuffer : public std::streambuf {
 protected:
  int_type underflow() override { throw std::runtime_error("reader failure"); }
};

class CrThenThrowBuffer : public std::streambuf {
 public:
  CrThenThrowBuffer() { setg(&cr_, &cr_, &cr_ + 1); }

 protected:
  int_type underflow() override { throw std::runtime_error("lookahead failure"); }

 private:
  char cr_{'\r'};
};

bool is_error(const table::Error& error, table::ErrorCategory category) {
  return error.category == category;
}

void test_defaults_and_empty() {
  using namespace table;
  const auto limits = DefaultLimits();
  check(limits.max_input_bytes == 16777216 &&
            limits.max_records == 1000000 &&
            limits.max_diagnostics == 1 &&
            limits.max_canonical_output_bytes == 67108864,
        "published limits are finite");
  const auto defaults = DefaultOptions();
  check(defaults.mode == Mode::Csv && defaults.header == HeaderMode::Absent &&
            defaults.ragged == RaggedPolicy::Error &&
            defaults.limits.max_input_bytes == limits.max_input_bytes,
        "default options select strict headerless CSV");

  auto empty = Parse({}, Options{});
  check(empty && empty.value()->published() &&
            !empty.value()->header_present() &&
            empty.value()->column_count() == 0 && empty.value()->row_count() == 0,
        "zero-byte input is a published empty table");
  if (empty) {
    auto bytes = empty.value()->canonical_bytes();
    check(bytes && bytes.value()->empty(), "empty table has empty canonical bytes");
  }

  Options header_options;
  header_options.header = HeaderMode::Present;
  auto bom_only = ParseLossless("\xef\xbb\xbf", header_options);
  check(bom_only && bom_only.value()->has_bom() &&
            !bom_only.value()->table()->header_present() &&
            bom_only.value()->source_length() == 3,
        "BOM-only input remains semantically empty");
  if (bom_only) {
    auto identity = bom_only.value()->identity_bytes();
    check(identity && *identity.value() == "\xef\xbb\xbf",
          "BOM-only identity retains its marker");
  }

  auto unpublished = Table{}.canonical_bytes();
  check(!unpublished &&
            is_error(unpublished.error(), ErrorCategory::UnsupportedRepresentation),
        "an unpublished value cannot be encoded");
}

void test_values_encoding_and_identity() {
  using namespace table;
  Options options = DefaultOptions();
  options.header = HeaderMode::Present;
  std::string source = "\xef\xbb\xbf" "a,b\r\n" "1,\"x\r\ny\"\r\n";
  const std::string original = source;
  auto tree_result = ParseLossless(source, options);
  check(tree_result && tree_result.value()->published(),
        "lossless parsing publishes an owned source tree");
  if (!tree_result) {
    return;
  }
  auto& tree = *tree_result.value();
  const Table* value = tree.table();
  check(value != nullptr && value->header_present() && value->column_count() == 2 &&
            value->row_count() == 1 && value->column_index("b") == 1,
        "header and indexed semantic values are available");
  if (value != nullptr) {
    auto cell = value->cell(0, 1);
    check(cell && cell.value()->has_value() &&
              **cell.value() == "x\ny",
          "quoted CRLF decodes to one semantic line feed");
    auto canonical = value->canonical_bytes();
    check(canonical && *canonical.value() == "a,b\n1,\"x\ny\"\n",
          "canonical bytes normalize line endings");
    if (canonical) {
      auto reparsed = Parse(*canonical.value(), options);
      check(reparsed && value->equal_content(*reparsed.value()) &&
                value->equal_format(*reparsed.value()),
            "canonical output reparses to equal semantic content");
      if (reparsed) {
        auto repeated = reparsed.value()->canonical_bytes();
        check(repeated && *repeated.value() == *canonical.value(),
              "canonical encoding is idempotent");
      }
    }
  }
  const auto first_record = tree.record_span(0);
  const auto first_header_field = tree.field_span(0, 1);
  const auto data_cell = tree.cell_span(0, 1);
  check(first_record && *first_record == SourceSpan{3, 5} &&
            first_header_field && *first_header_field == SourceSpan{5, 1} &&
            data_cell && *data_cell == SourceSpan{10, 6},
        "CST spans retain original byte coordinates");
  source[3] = 'z';
  auto identity = tree.identity_bytes();
  check(identity && *identity.value() == original,
        "source identity is independent of caller storage");
  if (identity) {
    (*identity.value())[3] = 'q';
    auto second_identity = tree.identity_bytes();
    check(second_identity && *second_identity.value() == original,
          "identity access returns a defensive copy");
  }

  auto names = value->column_names();
  check(names && names.value()->size() == 2 && names.value()->at(0) == "a",
        "column names are returned as owned values");
  if (names) {
    names.value()->at(0) = "changed";
    check(value->column_index("a") == 0,
          "mutating copied names does not modify the table");
  }
  auto row = value->row(0);
  check(row && row.value()->has_value(), "row access returns an owned row");
  if (row && row.value()->has_value()) {
    row.value()->value()[0] = "changed";
    auto cell = value->cell(0, 0);
    check(cell && cell.value()->has_value() && **cell.value() == "1",
          "mutating a copied row does not modify the table");
  }
}

void test_ragged_recovery_and_ownership() {
  using namespace table;
  Options options;
  options.header = HeaderMode::Present;
  options.ragged = RaggedPolicy::PadEmpty;
  auto padded = ParseLossless("a,b,c\n1\n", options);
  check(padded && padded.value()->table()->row_width(0) == 3,
        "padding produces a row at the expected width");
  if (padded) {
    auto metadata = padded.value()->table()->ragged_metadata();
    check(metadata && metadata.value()->synthesized.size() == 2 &&
              metadata.value()->synthesized[0] == SynthesizedCell{0, 1} &&
              metadata.value()->synthesized[1] == SynthesizedCell{0, 2} &&
              !padded.value()->cell_span(0, 1),
          "synthesized cells have ordered metadata and no source span");
    if (metadata) {
      metadata.value()->synthesized.clear();
      auto unchanged = padded.value()->table()->ragged_metadata();
      check(unchanged && unchanged.value()->synthesized.size() == 2,
            "ragged metadata access is defensive");
    }
  }

  options.ragged = RaggedPolicy::Truncate;
  auto truncated = ParseLossless("a\n1,x\n", options);
  check(truncated && truncated.value()->table()->row_width(0) == 1,
        "truncation emits only the effective row width");
  if (truncated) {
    auto metadata = truncated.value()->table()->ragged_metadata();
    check(metadata && metadata.value()->discarded.size() == 1 &&
              metadata.value()->discarded[0] == DiscardedField{0, 1, 1} &&
              truncated.value()->field_span(1, 1) == SourceSpan{4, 1} &&
              !truncated.value()->cell_span(0, 1),
          "discarded fields remain in source metadata but not semantic rows");
  }

  auto parsed = Parse("x,y\n", Options{});
  check(parsed && parsed.value()->row_count() == 1,
        "table can be copied and moved with owned values");
  if (parsed) {
    Table copied = *parsed.value();
    Table moved = std::move(copied);
    check(moved.published() && !copied.published() &&
              parsed.value()->equal_full(moved),
          "move transfers value ownership and leaves a safe unpublished source");
    SourceTree copy = *padded.value();
    SourceTree moved_tree = std::move(copy);
    check(moved_tree.published() && !copy.published() &&
              moved_tree.table()->equal_full(*padded.value()->table()),
          "source-tree copy and move preserve independent ownership");
  }
}

void test_diagnostics_and_atomic_unmarshal() {
  using namespace table;
  Options options;
  options.header = HeaderMode::Present;
  auto invalid_quote = Parse("a\"b", options);
  check(!invalid_quote &&
            invalid_quote.error().category == ErrorCategory::InvalidQuote &&
            invalid_quote.error().position == Position{1, 1, 1, 2} &&
            invalid_quote.error().record == 0 && invalid_quote.error().field == 0,
        "quote errors carry stable source positions and indexes");

  const std::string invalid_utf8(1, static_cast<char>(0xff));
  auto utf8_error = Parse(invalid_utf8, options);
  check(!utf8_error &&
            utf8_error.error().category == ErrorCategory::InvalidUtf8 &&
            utf8_error.error().position == Position{0, 1, 1, 1},
        "invalid UTF-8 reports the first invalid scalar cursor");

  auto bare_cr = Parse("a\r", options);
  check(!bare_cr && bare_cr.error().category == ErrorCategory::InvalidRecord &&
            bare_cr.error().position == Position{1, 1, 1, 2},
        "bare CR is a positioned record error");

  auto duplicate = Parse("\xc3\xa9,\xc3\xa9", options);
  check(!duplicate &&
            duplicate.error().category == ErrorCategory::DuplicateColumn &&
            duplicate.error().position == Position{3, 2, 1, 3} &&
            duplicate.error().first_occurrence == Position{0, 2, 1, 1},
        "duplicate headers report both source spans");

  auto wrong_width = Parse("a,b\nx\n", options);
  check(!wrong_width &&
            wrong_width.error().category == ErrorCategory::InvalidRowWidth &&
            wrong_width.error().position == Position{4, 1, 2, 1} &&
            wrong_width.error().expected_width == 2 &&
            wrong_width.error().actual_width == 1 &&
            !wrong_width.error().field,
        "row-width errors carry widths and omit a nonexistent extra field");

  auto original = Parse("old\n", Options{});
  check(static_cast<bool>(original), "initial destination table parses");
  if (!original) {
    return;
  }
  Table destination = *original.value();
  auto failed_unmarshal = Unmarshal("\"unterminated", destination, Options{});
  check(!failed_unmarshal && destination.equal_full(*original.value()),
        "failed unmarshal leaves the destination unchanged");
  auto successful_unmarshal = Unmarshal("new\n", destination, Options{});
  auto new_cell = destination.cell(0, 0);
  check(successful_unmarshal && new_cell && new_cell.value()->has_value() &&
            **new_cell.value() == "new",
        "successful unmarshal atomically replaces the destination");
  auto mismatch = Marshal(&destination, Options{Mode::Tsv});
  check(!mismatch && mismatch.error().category == ErrorCategory::InvalidMode,
        "marshal rejects a concrete mode mismatch");
  auto null_marshal = Marshal(nullptr, Options{});
  check(!null_marshal &&
            null_marshal.error().category == ErrorCategory::UnsupportedRepresentation,
        "marshal rejects an unsupported table representation");

  Options output_limit;
  output_limit.limits.max_canonical_output_bytes = 1;
  auto no_output = destination.canonical_bytes(output_limit.limits);
  check(!no_output && no_output.error().category == ErrorCategory::ResourceLimit &&
            no_output.error().limit == Limit::MaxCanonicalOutputBytes,
        "canonical output limits fail without publishing partial bytes");
}

void test_bounded_readers_and_api_validation() {
  using namespace table;
  Options options;
  options.limits.max_input_bytes = 2;
  MemoryBuffer exact_buffer("ab");
  std::istream exact_reader(&exact_buffer);
  auto exact = ParseReader(exact_reader, options);
  check(exact && exact.value()->row_count() == 1,
        "a reader may consume an input exactly at its byte limit");

  MemoryBuffer extra_buffer("abc");
  std::istream extra_reader(&extra_buffer);
  auto over = ParseReader(extra_reader, options);
  check(!over && over.error().category == ErrorCategory::ResourceLimit &&
            over.error().limit == Limit::MaxInputBytes &&
            extra_buffer.consumed() == 2,
        "a bounded reader stops before consuming the byte beyond its limit");

  MemoryBuffer auto_buffer("data");
  std::istream auto_reader(&auto_buffer);
  options.mode = Mode::Auto;
  auto invalid_auto = ParseReader(auto_reader, options);
  check(!invalid_auto &&
            invalid_auto.error().category == ErrorCategory::InvalidMode &&
            auto_buffer.consumed() == 0,
        "reader APIs reject auto mode before reading");

  options.mode = Mode::Csv;
  options.limits.max_cell_bytes = -1;
  MemoryBuffer negative_buffer("data");
  std::istream negative_reader(&negative_buffer);
  auto negative = ParseReader(negative_reader, options);
  check(!negative && negative.error().category == ErrorCategory::InvalidMode &&
            negative.error().limit == Limit::MaxCellBytes &&
            negative_buffer.consumed() == 0,
        "negative limits fail before reader input is consumed");

  ThrowingBuffer throwing_buffer;
  std::istream throwing_reader(&throwing_buffer);
  auto io_error = ParseReader(throwing_reader, Options{});
  check(!io_error && io_error.error().category == ErrorCategory::IoFailure,
        "reader exceptions are converted to stable I/O diagnostics");

  CrThenThrowBuffer cr_buffer;
  std::istream cr_reader(&cr_buffer);
  auto lookahead_error = ParseReader(cr_reader, Options{});
  check(!lookahead_error &&
            lookahead_error.error().category == ErrorCategory::IoFailure,
        "reader failures during CRLF lookahead remain I/O errors");

  Options auto_file;
  auto unknown = ParseFile("missing.unknown", auto_file);
  check(!unknown && unknown.error().category == ErrorCategory::IoFailure,
        "concrete file mode opens arbitrary extensions");
  auto_file.mode = Mode::Auto;
  auto unknown_auto = ParseFile("missing.unknown", auto_file);
  check(!unknown_auto &&
            unknown_auto.error().category == ErrorCategory::InvalidMode,
        "auto mode rejects unknown extensions before file access");

  fail_next_allocation.store(true);
  auto allocation_error = Parse("value", Options{});
  fail_next_allocation.store(false);
  check(!allocation_error &&
            allocation_error.error().category == ErrorCategory::ResourceLimit,
        "allocation exceptions are converted without publishing a table");
}

}  // namespace

int main() {
  test_defaults_and_empty();
  test_values_encoding_and_identity();
  test_ragged_recovery_and_ownership();
  test_diagnostics_and_atomic_unmarshal();
  test_bounded_readers_and_api_validation();
  if (failures != 0) {
    return 1;
  }
  std::cout << "C++ unit: all checks passed\n";
  return 0;
}
