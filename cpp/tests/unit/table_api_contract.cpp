#include "table/table.hpp"

#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using table::Limits;
using table::Options;
using table::Result;
using table::SourceTree;
using table::Table;

static_assert(std::is_same<decltype(Options{}.mode), table::Mode>::value,
              "options expose an explicit mode");
static_assert(std::is_same<decltype(Options{}.header), table::HeaderMode>::value,
              "options expose explicit header selection");
static_assert(std::is_same<decltype(Options{}.ragged), table::RaggedPolicy>::value,
              "options expose an explicit ragged policy");
static_assert(std::is_same<decltype(std::declval<const Result<Table>&>().error()),
                           const table::Error&>::value,
              "results expose structured diagnostics by immutable reference");
static_assert(std::is_same<decltype(table::Parse(std::string_view{}, Options{})),
                           Result<Table>>::value,
              "byte parsing returns a result-owned semantic table");
static_assert(std::is_same<decltype(table::ParseReader(
                               std::declval<std::istream&>(), Options{})),
                           Result<Table>>::value,
              "reader parsing returns a semantic table");
static_assert(std::is_same<decltype(table::ParseFile(std::string_view{},
                                                     Options{})),
                           Result<Table>>::value,
              "file parsing returns a semantic table");
static_assert(std::is_same<decltype(table::ParseLossless(std::string_view{},
                                                         Options{})),
                           Result<SourceTree>>::value,
              "lossless parsing returns an owning source tree");
static_assert(std::is_same<decltype(table::ParseReaderLossless(
                               std::declval<std::istream&>(), Options{})),
                           Result<SourceTree>>::value,
              "reader lossless parsing returns an owning source tree");
static_assert(std::is_same<decltype(table::ParseFileLossless(std::string_view{},
                                                             Options{})),
                           Result<SourceTree>>::value,
              "file lossless parsing returns an owning source tree");
static_assert(std::is_same<decltype(std::declval<const Table&>().column_names()),
                           Result<std::vector<std::string>>>::value,
              "column names are returned as an owned copy");
static_assert(std::is_same<decltype(std::declval<const Table&>().row(0)),
                           Result<std::optional<std::vector<std::string>>>>::value,
              "row access distinguishes a missing row from an API failure");
static_assert(std::is_same<decltype(std::declval<const Table&>().cell(0, 0)),
                           Result<std::optional<std::string>>>::value,
              "cell access returns an owned string value");
static_assert(std::is_same<decltype(std::declval<const Table&>().ragged_metadata()),
                           Result<table::RaggedMetadata>>::value,
              "ragged metadata is returned as an owned copy");
static_assert(std::is_same<decltype(std::declval<const Table&>().canonical_bytes(
                               Limits{})),
                           Result<std::string>>::value,
              "canonical encoding returns owned bytes");
static_assert(std::is_same<decltype(std::declval<const SourceTree&>()
                                        .identity_bytes()),
                           Result<std::string>>::value,
              "identity bytes are returned as an owned copy");
static_assert(std::is_same<decltype(table::Unmarshal(std::string_view{},
                                                     std::declval<Table&>(),
                                                     Options{})),
                           Result<void>>::value,
              "unmarshal reports atomic completion");
static_assert(std::is_same<decltype(table::Marshal(
                               std::declval<const Table*>(), Options{})),
                           Result<std::string>>::value,
              "marshal returns canonical bytes");
static_assert(std::is_same<decltype(std::declval<const SourceTree&>().table()),
                           const Table*>::value,
              "source-tree table access is a borrowed immutable view");
static_assert(std::is_same<decltype(std::declval<const SourceTree&>().record_span(0)),
                           std::optional<table::SourceSpan>>::value,
              "source record spans are value results");
static_assert(std::is_same<decltype(std::declval<const SourceTree&>().field_span(0, 0)),
                           std::optional<table::SourceSpan>>::value,
              "source field spans are value results");
static_assert(std::is_same<decltype(std::declval<const SourceTree&>().cell_span(0, 0)),
                           std::optional<table::SourceSpan>>::value,
              "semantic cell spans are value results");
static_assert(std::is_same<decltype(std::declval<const Table&>().equal_full(
                               std::declval<const Table&>())),
                           bool>::value,
              "full equality is an immutable value comparison");
static_assert(std::is_nothrow_move_constructible<Table>::value,
              "table moves preserve ownership without throwing");
static_assert(std::is_nothrow_move_constructible<SourceTree>::value,
              "source-tree moves preserve ownership without throwing");

int main() { return 0; }
