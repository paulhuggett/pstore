//===- tools/index_stats/index_stats.cpp ----------------------------------===//
//*  _           _                 _        _        *
//* (_)_ __   __| | _____  __  ___| |_ __ _| |_ ___  *
//* | | '_ \ / _` |/ _ \ \/ / / __| __/ _` | __/ __| *
//* | | | | | (_| |  __/>  <  \__ \ || (_| | |_\__ \ *
//* |_|_| |_|\__,_|\___/_/\_\ |___/\__\__,_|\__|___/ *
//*                                                  *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file index_stats.cpp

#include "pstore/command_line/command_line.hpp"
#include "pstore/command_line/modifiers.hpp"
#include "pstore/command_line/revision_opt.hpp"
#include "pstore/command_line/tchar.hpp"
#include "pstore/core/database.hpp"
#include "pstore/core/file_header.hpp"
#include "pstore/core/hamt_map.hpp"
#include "pstore/core/hamt_map_types.hpp"
#include "pstore/core/hamt_set.hpp"
#include "pstore/core/index_types.hpp"

using namespace pstore;
using namespace std::string_view_literals;

namespace {

  using index_pointer = index::details::index_pointer;
  using branch = index::details::branch;
  using branch_delta = index::details::branch_delta;
  using linear_node = index::details::linear_node;
  constexpr auto max_branch_depth = index::details::max_branch_depth;

  struct stats {
  public:
    explicit stats (database const & db) noexcept;

    template <typename Key, typename Hash, typename KeyEqual>
    void traverse (index::hamt_set<Key, Hash, KeyEqual> const & index) {
      traverse (index.root ());
    }

    template <typename Key, typename Value, typename Hash, typename KeyEqual>
    void traverse (index::hamt_map<Key, Value, Hash, KeyEqual> const & index) {
      traverse (index.root ());
    }

    double branching_factor () const noexcept {
      return internal_visited_ == 0 ? 0.0
                                    : static_cast<double> (internal_out_edges_) /
                                        static_cast<double> (internal_visited_);
    }
    double mean_leaf_depth () const noexcept {
      return leaves_visited_ == 0
               ? 0.0
               : static_cast<double> (leaf_depth_) / static_cast<double> (leaves_visited_);
    }
    unsigned max_depth () const noexcept { return max_depth_; }

    /// The number of branches stored as full records.
    std::size_t full_branches () const noexcept { return full_branches_; }
    /// The number of branches stored as branch_delta records.
    std::size_t delta_branches () const noexcept { return delta_branches_; }
    /// The mean length of the delta chain behind each branch_delta record.
    double mean_chain () const noexcept {
      return delta_branches_ == 0
               ? 0.0
               : static_cast<double> (chain_depth_) / static_cast<double> (delta_branches_);
    }
    /// The longest delta chain behind any branch_delta record.
    unsigned max_chain () const noexcept { return max_chain_; }
    /// The number of bytes occupied by the branch records (full and delta) that make up the
    /// index. Records further up a delta chain are not counted.
    std::uint64_t branch_bytes () const noexcept { return branch_bytes_; }

  private:
    database const & db_;

    std::uint64_t internal_out_edges_ = 0;
    std::size_t internal_visited_ = 0;
    std::uint64_t leaf_depth_ = 0;
    std::size_t leaves_visited_ = 0;
    unsigned max_depth_ = 0;

    std::size_t full_branches_ = 0;
    std::size_t delta_branches_ = 0;
    std::uint64_t chain_depth_ = 0;
    unsigned max_chain_ = 0;
    std::uint64_t branch_bytes_ = 0;

    void traverse (index_pointer root);
    void traverse (index_pointer node, unsigned depth);
    void visit_linear (linear_node const & linear);
    void visit_leaf (unsigned depth);
    void visit_branch (branch const & internal, unsigned depth);
    void record_branch_kind (index_pointer node, branch const & b);
  };

  stats::stats (database const & db) noexcept
          : db_{db} {}

  void stats::traverse (index_pointer root) {
    if (!root) {
      return;
    }
    traverse (root, 1U);
  }

  void stats::traverse (index_pointer node, unsigned depth) {
    max_depth_ = std::max (max_depth_, depth);
    if (depth >= max_branch_depth && node.is_linear ()) {
      auto const linear = linear_node::get_node (db_, node);
      return this->visit_linear (*linear.second);
    }
    if (node.is_branch ()) {
      auto const b = branch::get_node (db_, node);
      this->record_branch_kind (node, *b.second);
      return this->visit_branch (*b.second, depth);
    }
    return this->visit_leaf (depth);
  }

  void stats::record_branch_kind (index_pointer const node, branch const & b) {
    if (!node.is_delta ()) {
      ++full_branches_;
      branch_bytes_ += branch::size_bytes (b.size ());
      return;
    }
    auto const delta = branch_delta::read (db_, node.untag_address<branch_delta> ());
    ++delta_branches_;
    chain_depth_ += delta->depth ();
    max_chain_ = std::max (max_chain_, unsigned{delta->depth ()});
    branch_bytes_ += branch_delta::size_bytes (delta->size ());
  }

  void stats::visit_linear (linear_node const & linear) {
    internal_out_edges_ += linear.size ();
    ++internal_visited_;
  }

  void stats::visit_leaf (unsigned depth) {
    leaf_depth_ += depth;
    ++leaves_visited_;
  }

  void stats::visit_branch (branch const & b, unsigned depth) {
    internal_out_edges_ += b.size ();
    ++internal_visited_;
    for (index_pointer child : b) {
      this->traverse (child, depth + 1U);
    }
  }

  template <trailer::indices Index>
  struct index_name {};
#define X(a)                                                                                       \
  template <>                                                                                      \
  struct index_name<trailer::indices::a> {                                                         \
    static constexpr auto name = #a;                                                               \
  };
  PSTORE_INDICES
#undef X

  template <trailer::indices Index>
  void dump_index_stats (database const & db) {
    if (auto index = index::get_index<Index> (db, false /*create*/)) {
      stats s{db};
      s.traverse (*index);

      static constexpr auto newline = PSTORE_NATIVE_TEXT ("\n");
      static constexpr auto comma = PSTORE_NATIVE_TEXT (",");
      command_line::out_stream << utf::to_native_string (index_name<Index>::name) << comma
                               << s.branching_factor () << comma << s.mean_leaf_depth () << comma
                               << s.max_depth () << comma << index->size () << comma
                               << s.full_branches () << comma << s.delta_branches () << comma
                               << s.mean_chain () << comma << s.max_chain () << comma
                               << s.branch_bytes () << newline;
    }
  }

} // namespace

#if defined(_WIN32)
int _tmain (int argc, TCHAR * argv[]) {
#else
int main (int argc, char * argv[]) {
#endif
  int exit_code = EXIT_SUCCESS;

  PSTORE_TRY {
    command_line::argument_parser args;
    auto & revision =
      args.add<command_line::opt<command_line::revision_opt, command_line::parser<std::string>>> (
        "revision"sv, command_line::desc ("The starting revision number (or 'HEAD')"));
    args.add<command_line::alias> ("r"sv, command_line::desc ("Alias for --revision"),
                                   command_line::aliasopt (revision));

    auto & db_path = args.add<command_line::string_opt> (
      command_line::positional, command_line::required, command_line::usage ("repository"),
      command_line::desc ("Database path"));

    args.parse_args (argc, argv, "Dumps statistics for the indexes in a pstore database");

    database db{db_path.get (), database::access_mode::read_only};
    db.sync (static_cast<unsigned> (revision.get ()));

    command_line::out_stream << PSTORE_NATIVE_TEXT (
      "name,branching-factor,mean-leaf-depth,max-depth,size,full-branches,delta-branches,"
      "mean-chain,max-chain,branch-bytes\n");
#define X(a) dump_index_stats<trailer::indices::a> (db);
    PSTORE_INDICES
#undef X
  }
  // clang-format off
  PSTORE_CATCH (std::exception const & ex, { // clang-format on
    command_line::error_stream << PSTORE_NATIVE_TEXT ("Error: ")
                               << utf::to_native_string (ex.what ()) << std::endl;
    exit_code = EXIT_FAILURE;
  })
  // clang-format off
  PSTORE_CATCH (..., { // clang-format on
    command_line::error_stream << PSTORE_NATIVE_TEXT ("Unknown error.") << std::endl;
    exit_code = EXIT_FAILURE;
  })
  return exit_code;
}
