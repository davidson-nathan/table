#ifndef TABLE_CPP_PARSER_TEST_SUPPORT_HPP
#define TABLE_CPP_PARSER_TEST_SUPPORT_HPP

namespace table::detail {

class ScopedParserAllocationFailure {
 public:
  ScopedParserAllocationFailure() noexcept;
  ~ScopedParserAllocationFailure();

  ScopedParserAllocationFailure(const ScopedParserAllocationFailure&) = delete;
  ScopedParserAllocationFailure& operator=(
      const ScopedParserAllocationFailure&) = delete;

 private:
  bool previous_{};
};

void maybe_fail_parser_allocation();

}  // namespace table::detail

#endif
