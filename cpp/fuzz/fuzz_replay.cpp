#include "table/table.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::size_t kMaximumSeedBytes = 1024 * 1024;

#if defined(TABLE_FUZZ_KIND_lexer)
constexpr unsigned kReplayKind = 0;
#elif defined(TABLE_FUZZ_KIND_parser)
constexpr unsigned kReplayKind = 1;
#elif defined(TABLE_FUZZ_KIND_marshal)
constexpr unsigned kReplayKind = 2;
#else
#error One bounded replay kind must be selected.
#endif

bool bytewise_less(const std::string& left, const std::string& right) noexcept {
  return std::lexicographical_compare(
      left.begin(), left.end(), right.begin(), right.end(),
      [](char a, char b) {
        return static_cast<unsigned char>(a) < static_cast<unsigned char>(b);
      });
}

bool same_error(const table::Error& left, const table::Error& right) noexcept {
  return left.category == right.category && left.position == right.position &&
         left.record == right.record && left.field == right.field &&
         left.limit == right.limit && left.expected_width == right.expected_width &&
         left.actual_width == right.actual_width &&
         left.first_occurrence == right.first_occurrence &&
         left.expected == right.expected && left.actual == right.actual;
}

bool same_span(const std::optional<table::SourceSpan>& left,
               const std::optional<table::SourceSpan>& right) noexcept {
  return left.has_value() == right.has_value() && (!left || *left == *right);
}

table::Options bounded_options(table::Mode mode, unsigned variant) noexcept {
  table::Options options = table::DefaultOptions();
  options.mode = mode;
  options.limits.max_input_bytes = 1024 * 1024;
  options.limits.max_records = 10000;
  options.limits.max_data_rows = 10000;
  options.limits.max_fields_per_record = 4096;
  options.limits.max_total_fields = 50000;
  options.limits.max_columns = 4096;
  options.limits.max_header_bytes = 262144;
  options.limits.max_cell_bytes = 65536;
  options.limits.max_total_cell_bytes = 1024 * 1024;
  options.limits.max_retained_source_bytes = 1024 * 1024;
  options.limits.max_syntax_metadata_units = 100000;
  options.limits.max_diagnostic_bytes = 4096;
  options.limits.max_canonical_output_bytes = 1024 * 1024;
  if (kReplayKind != 0) {
    options.header = (variant & 1U) == 0 ? table::HeaderMode::Absent
                                        : table::HeaderMode::Present;
    options.ragged = static_cast<table::RaggedPolicy>(variant % 3U);
  }
  return options;
}

table::Mode mode_for(const std::string& name) noexcept {
  return name.size() >= 4 && name.compare(name.size() - 4, 4, ".tsv") == 0
             ? table::Mode::Tsv
             : table::Mode::Csv;
}

bool same_tree(const table::SourceTree& left,
               const table::SourceTree& right) noexcept {
  if (left.has_bom() != right.has_bom() ||
      left.source_length() != right.source_length() || left.table() == nullptr ||
      right.table() == nullptr || !left.table()->equal_full(*right.table())) {
    return false;
  }
  auto left_bytes = left.identity_bytes();
  auto right_bytes = right.identity_bytes();
  if (!left_bytes || !right_bytes || *left_bytes.value() != *right_bytes.value()) {
    return false;
  }
  for (std::size_t record = 0; record < 10000; ++record) {
    const auto a = left.record_span(record);
    const auto b = right.record_span(record);
    if (!same_span(a, b)) {
      return false;
    }
    if (!a) {
      break;
    }
    for (std::size_t field = 0; field < 4096; ++field) {
      if (!same_span(left.field_span(record, field),
                     right.field_span(record, field))) {
        return false;
      }
      if (!left.field_span(record, field)) {
        break;
      }
    }
  }
  return true;
}

bool replay_once(const std::string& source, table::Mode mode, unsigned variant) {
  auto options = bounded_options(mode, variant);
  if (kReplayKind == 0) {
    auto first = table::ParseLossless(source, options);
    auto second = table::ParseLossless(source, options);
    if (static_cast<bool>(first) != static_cast<bool>(second)) {
      return false;
    }
    if (!first) {
      return same_error(first.error(), second.error());
    }
    return same_tree(*first.value(), *second.value());
  }

  auto first = table::Parse(source, options);
  auto second = table::Parse(source, options);
  if (static_cast<bool>(first) != static_cast<bool>(second)) {
    return false;
  }
  if (!first) {
    return same_error(first.error(), second.error());
  }
  if (!first.value()->equal_full(*second.value())) {
    return false;
  }
  if (kReplayKind != 2) {
    return true;
  }

  auto encoded = first.value()->canonical_bytes(options.limits);
  if (!encoded) {
    return true;
  }
  auto reparse_options = options;
  reparse_options.mode = first.value()->mode();
  auto parsed = table::Parse(*encoded.value(), reparse_options);
  if (!parsed || !first.value()->equal_content(*parsed.value()) ||
      !first.value()->equal_format(*parsed.value())) {
    return false;
  }
  auto repeated = parsed.value()->canonical_bytes(reparse_options.limits);
  return repeated && *repeated.value() == *encoded.value();
}

bool replay_seed(const std::string& source, const std::string& name) {
  const auto mode = mode_for(name);
  if (!replay_once(source, mode, 0)) {
    return false;
  }
  std::uint64_t hash = UINT64_C(1469598103934665603);
  for (const unsigned char byte : source) {
    hash ^= byte;
    hash *= UINT64_C(1099511628211);
  }
  static constexpr std::array<unsigned char, 8> replacements{
      '"', ',', '\t', '\n', '\r', 0xffU, 0x00U, 0x7fU};
  for (std::size_t variant = 1; variant <= replacements.size(); ++variant) {
    std::string changed = source;
    if (!changed.empty()) {
      const auto index = static_cast<std::size_t>(
          (hash + variant * UINT64_C(2654435761)) % changed.size());
      changed[index] = static_cast<char>(replacements[variant - 1]);
    }
    if (!replay_once(changed, mode, static_cast<unsigned>(hash ^ variant))) {
      return false;
    }
  }
  return true;
}

bool read_seed(const std::filesystem::path& path, std::string& source) {
  std::error_code error;
  const auto length = std::filesystem::file_size(path, error);
  if (error || length > kMaximumSeedBytes) {
    return false;
  }
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open()) {
    return false;
  }
  source.assign(std::istreambuf_iterator<char>(file),
                std::istreambuf_iterator<char>());
  return !file.bad() && source.size() == length;
}

int run(const std::filesystem::path& directory) {
  if (!std::filesystem::is_directory(directory)) {
    std::cerr << "C++ fuzz: seed directory is unavailable\n";
    return 1;
  }
  std::vector<std::filesystem::path> seeds;
  for (const auto& entry : std::filesystem::directory_iterator(directory)) {
    if (!entry.is_regular_file()) {
      std::cerr << "C++ fuzz: seed directory contains a non-file entry\n";
      return 1;
    }
    const auto name = entry.path().filename().string();
    if (name.size() <= 4 ||
        (name.compare(name.size() - 4, 4, ".csv") != 0 &&
         name.compare(name.size() - 4, 4, ".tsv") != 0)) {
      std::cerr << "C++ fuzz: seed file has an unsupported extension\n";
      return 1;
    }
    seeds.push_back(entry.path());
  }
  if (seeds.empty()) {
    std::cerr << "C++ fuzz: no committed seeds were discovered\n";
    return 1;
  }
  std::sort(seeds.begin(), seeds.end(), [](const auto& left, const auto& right) {
    return bytewise_less(left.filename().string(), right.filename().string());
  });
  for (const auto& seed : seeds) {
    std::string source;
    if (!read_seed(seed, source) ||
        !replay_seed(source, seed.filename().string())) {
      std::cerr << "C++ fuzz: bounded replay failed for "
                << seed.filename().string() << '\n';
      return 1;
    }
  }
  std::cout << "C++ fuzz: replayed " << seeds.size()
            << " committed seeds with deterministic mutations\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    return 2;
  }
  try {
    return run(std::filesystem::path(argv[1]));
  } catch (...) {
    std::cerr << "C++ fuzz: seed replay failed\n";
    return 1;
  }
}
