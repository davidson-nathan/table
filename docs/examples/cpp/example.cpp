#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include <table/table.hpp>

namespace {

void print_value(std::string_view label, std::string_view value) {
  std::cout << label << ": ";
  if (value.empty()) {
    std::cout << "<empty>";
  } else {
    std::cout << value;
  }
  std::cout << '\n';
}

void print_canonical(const std::string& bytes) {
  std::cout << "canonical: \"";
  for (char byte : bytes) {
    switch (byte) {
      case '\\':
        std::cout << "\\\\";
        break;
      case '"':
        std::cout << "\\\"";
        break;
      case '\n':
        std::cout << "\\n";
        break;
      case '\r':
        std::cout << "\\r";
        break;
      case '\t':
        std::cout << "\\t";
        break;
      default:
        std::cout.put(byte);
        break;
    }
  }
  std::cout << "\"\n";
}

}  // namespace

int main() {
  table::Options options;
  options.mode = table::Mode::Csv;
  options.header = table::HeaderMode::Present;
  options.limits = table::DefaultLimits();

  auto parsed = table::ParseFile("docs/examples/input.csv", options);
  if (!parsed) {
    std::cerr << "parse failed: "
              << table::category_name(parsed.error().category) << '\n';
    return 1;
  }

  const table::Table& value = *parsed.value();
  std::cout << "header_count: " << value.column_count() << '\n';

  auto names = value.column_names();
  if (!names) {
    std::cerr << "column lookup failed: "
              << table::category_name(names.error().category) << '\n';
    return 1;
  }
  for (std::size_t column = 0; column < names.value()->size(); ++column) {
    print_value("column[" + std::to_string(column) + "]",
                (*names.value())[column]);
  }

  for (std::size_t row = 0; row < value.row_count(); ++row) {
    for (std::size_t column = 0; column < value.column_count(); ++column) {
      auto cell = value.cell(row, column);
      if (!cell || !cell.value() || !cell.value()->has_value()) {
        std::cerr << "cell lookup failed\n";
        return 1;
      }
      print_value("cell[" + std::to_string(row) + "][" +
                      std::to_string(column) + "]",
                  cell.value()->value());
    }
  }

  auto canonical = value.canonical_bytes(options.limits);
  if (!canonical) {
    std::cerr << "encode failed: "
              << table::category_name(canonical.error().category) << '\n';
    return 1;
  }
  print_canonical(*canonical.value());

  return 0;
}
