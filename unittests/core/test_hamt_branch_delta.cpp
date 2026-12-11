//===- unittests/core/test_hamt_branch_delta.cpp --------------------------===//
//*  _                     _       _                          _     *
//* | |__   __ _ _ __ ___ | |_    | |__  _ __ __ _ _ __   ___| |__  *
//* | '_ \ / _` | '_ ` _ \| __|   | '_ \| '__/ _` | '_ \ / __| '_ \ *
//* | | | | (_| | | | | | | |_    | |_) | | | (_| | | | | (__| | | |*
//* |_| |_|\__,_|_| |_| |_|\__|   |_.__/|_|  \__,_|_| |_|\___|_| |_|*
//*                                                                 *
//*      _      _ _         *
//*   __| | ___| | |_ __ _  *
//*  / _` |/ _ \ | __/ _` | *
//* | (_| |  __/ | || (_| | *
//*  \__,_|\___|_|\__\__,_| *
//*                         *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/core/hamt_map.hpp"

// Standard library includes
#include <cstring>
#include <map>
#include <vector>

// 3rd party includes
#include <gtest/gtest.h>

// pstore includes
#include "pstore/core/transaction.hpp"

// local includes
#include "check_for_error.hpp"
#include "empty_store.hpp"

using namespace std::string_literals;

using pstore::index::details::branch;
using pstore::index::details::branch_bit;
using pstore::index::details::branch_delta;
using pstore::index::details::delta_bit;
using pstore::index::details::hash_size;
using pstore::index::details::hash_type;
using pstore::index::details::index_pointer;

TEST (IndexPointerDeltaBit, FullBranchAddress) {
  index_pointer const p{pstore::address{0x108U | branch_bit}};
  EXPECT_TRUE (p.is_branch ());
  EXPECT_FALSE (p.is_delta ());
  EXPECT_EQ (p.untag_address<branch> ().to_address (), pstore::address{0x108U});
}

TEST (IndexPointerDeltaBit, DeltaBranchAddress) {
  index_pointer const p{pstore::address{0x108U | branch_bit | delta_bit}};
  EXPECT_TRUE (p.is_branch ());
  EXPECT_TRUE (p.is_address ());
  EXPECT_TRUE (p.is_delta ());
  EXPECT_EQ (p.untag_address<branch> ().to_address (), pstore::address{0x108U});
  EXPECT_EQ (p.untag_address<branch_delta> ().to_address (), pstore::address{0x108U});
}

TEST (IndexPointerDeltaBit, LeafAddressKeepsBitTwo) {
  // Leaves are only 4-byte aligned so bit 2 is part of the address.
  index_pointer const p{pstore::address{0x10CU}};
  EXPECT_TRUE (p.is_leaf ());
  EXPECT_FALSE (p.is_delta ());
  EXPECT_EQ (p.untag_address<branch> ().to_address (), pstore::address{0x10CU});
}

TEST (IndexPointerDeltaBit, HeapBranchIsNotDelta) {
  index_pointer const p{reinterpret_cast<branch *> (std::uintptr_t{0x1000})};
  EXPECT_TRUE (p.is_heap ());
  EXPECT_FALSE (p.is_delta ());
}

TEST (BranchDeltaSize, SizeBytes) {
  EXPECT_EQ (48U, branch_delta::size_bytes (1));
  EXPECT_EQ (552U, branch_delta::size_bytes (64));
}

namespace {

  using slot_map = std::map<unsigned, index_pointer>;

  hash_type bitmap_of (slot_map const & slots) noexcept {
    auto result = hash_type{0};
    for (auto const & kvp : slots) {
      result |= hash_type{1} << kvp.first;
    }
    return result;
  }

  class BranchDelta : public testing::Test {
  public:
    BranchDelta ()
            : db_{store_.file ()} {
      db_.set_vacuum_mode (pstore::database::vacuum_mode::disabled);
    }

  protected:
    using lock_guard = std::unique_lock<mock_mutex>;
    using transaction_type = pstore::transaction<lock_guard>;

    /// Allocates a 4-byte, 4-byte aligned block to act as a leaf. Branch materialisation never
    /// reads leaf contents.
    static index_pointer new_leaf (transaction_type & t) {
      return index_pointer{t.allocate (4U, 4U)};
    }
    /// Writes a full branch record with the given children.
    static index_pointer write_full (transaction_type & t, slot_map const & slots);
    /// Writes a branch_delta record. The new values are given by \p changed.
    static index_pointer write_delta (transaction_type & t, index_pointer parent,
                                      std::uint16_t depth, std::uint32_t cumulative,
                                      hash_type bitmap, slot_map const & changed);

    /// Overwrites bytes of an in-store record. Must be called inside a transaction.
    template <typename T>
    void poke (index_pointer node, std::size_t offset, T const & value);

    static void check_branch (branch const & b, slot_map const & expected);
    void check_corrupt (index_pointer node) const;

    mock_mutex mutex_;
    in_memory_store store_;
    pstore::database db_;
  };

  // write full
  // ~~~~~~~~~~
  index_pointer BranchDelta::write_full (transaction_type & t, slot_map const & slots) {
    PSTORE_ASSERT (!slots.empty ());
    alignas (branch) std::array<std::uint8_t, branch::size_bytes (hash_size)> buffer{};
    auto it = slots.begin ();
    auto * const b = new (buffer.data ()) branch (it->second, it->first);
    pstore::index::details::parent_stack parents;
    for (++it; it != slots.end (); ++it) {
      b->insert_child (it->first, it->second, &parents);
    }
    index_pointer const result{b->flush (t, 0U)};
    b->~branch ();
    return result;
  }

  // write delta
  // ~~~~~~~~~~~
  index_pointer BranchDelta::write_delta (transaction_type & t, index_pointer const parent,
                                          std::uint16_t const depth, std::uint32_t const cumulative,
                                          hash_type const bitmap, slot_map const & changed) {
    std::vector<index_pointer> values;
    values.reserve (changed.size ());
    for (auto const & kvp : changed) {
      values.push_back (kvp.second);
    }
    return index_pointer{
      branch_delta::write (t, parent, depth, cumulative, bitmap, bitmap_of (changed),
                           pstore::gsl::make_span (std::as_const (values).data (),
                                                   static_cast<std::ptrdiff_t> (values.size ())))};
  }

  // poke
  // ~~~~
  template <typename T>
  void BranchDelta::poke (index_pointer const node, std::size_t const offset, T const & value) {
    auto const addr = node.untag_address<branch_delta> ().to_address ();
    auto const ptr = std::static_pointer_cast<std::uint8_t> (db_.getrw (addr, offset + sizeof (T)));
    std::memcpy (ptr.get () + offset, &value, sizeof (T));
  }

  // check branch
  // ~~~~~~~~~~~~
  void BranchDelta::check_branch (branch const & b, slot_map const & expected) {
    EXPECT_EQ (b.get_bitmap (), bitmap_of (expected));
    std::vector<std::uint64_t> expected_children;
    for (auto const & kvp : expected) {
      expected_children.push_back (kvp.second.to_address ().absolute ());
    }
    std::vector<std::uint64_t> actual_children;
    for (index_pointer const & child : b) {
      actual_children.push_back (child.to_address ().absolute ());
    }
    EXPECT_EQ (actual_children, expected_children);
  }

  // check corrupt
  // ~~~~~~~~~~~~~
  void BranchDelta::check_corrupt (index_pointer const node) const {
    check_for_error ([this, node] () { branch::get_node (db_, node); },
                     pstore::error_code::index_corrupt);
  }

  // Byte offsets of the branch_delta fields.
  constexpr std::size_t bitmap_offset = 8;
  constexpr std::size_t parent_offset = 24;
  constexpr std::size_t depth_offset = 32;
  constexpr std::size_t reserved_offset = 34;
  constexpr std::size_t values_offset = 40;

} // end anonymous namespace

TEST_F (BranchDelta, FullRecordViaIndexPointer) {
  slot_map base;
  index_pointer full;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    base = slot_map{{1U, new_leaf (t)}, {5U, new_leaf (t)}};
    full = write_full (t, base);
    t.commit ();
  }
  EXPECT_FALSE (full.is_delta ());
  check_branch (*branch::read_node (db_, full), base);
  check_branch (*branch::read_node (db_, full.untag_address<branch> ()), base);
}

TEST_F (BranchDelta, SingleDeltaReplacesAndAdds) {
  slot_map base;
  slot_map changed;
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    base = slot_map{{1U, new_leaf (t)}, {5U, new_leaf (t)}, {9U, new_leaf (t)}};
    index_pointer const full = write_full (t, base);
    changed = slot_map{{0U, new_leaf (t)}, {5U, new_leaf (t)}, {63U, new_leaf (t)}};
    delta = write_delta (t, full, 1U, 3U, bitmap_of (base) | bitmap_of (changed), changed);
    t.commit ();
  }
  ASSERT_TRUE (delta.is_delta ());

  slot_map expected = base;
  for (auto const & kvp : changed) {
    expected[kvp.first] = kvp.second;
  }

  auto const [owner, b] = branch::get_node (db_, delta);
  ASSERT_NE (owner, nullptr);
  EXPECT_EQ (owner.get (), b);
  check_branch (*b, expected);
  check_branch (*branch::read_node (db_, delta), expected);
}

TEST_F (BranchDelta, ChainOfThree) {
  std::vector<index_pointer> leaves;
  index_pointer d1;
  index_pointer d2;
  index_pointer d3;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    for (auto ctr = 0; ctr < 5; ++ctr) {
      leaves.push_back (new_leaf (t));
    }
    slot_map const base{{2U, leaves[0]}};
    index_pointer const full = write_full (t, base);
    // d1: add slot 3.
    d1 = write_delta (t, full, 1U, 1U, 0b0'1100U, slot_map{{3U, leaves[1]}});
    // d2: replace slot 2, add slot 4.
    d2 = write_delta (t, d1, 2U, 3U, 0b1'1100U, slot_map{{2U, leaves[2]}, {4U, leaves[3]}});
    // d3: replace slot 3.
    d3 = write_delta (t, d2, 3U, 4U, 0b1'1100U, slot_map{{3U, leaves[4]}});
    t.commit ();
  }
  check_branch (*branch::read_node (db_, d1), slot_map{{2U, leaves[0]}, {3U, leaves[1]}});
  check_branch (*branch::read_node (db_, d2),
                slot_map{{2U, leaves[2]}, {3U, leaves[1]}, {4U, leaves[3]}});
  check_branch (*branch::read_node (db_, d3),
                slot_map{{2U, leaves[2]}, {3U, leaves[4]}, {4U, leaves[3]}});
}

namespace {

  // A hash function with a hard-wired map from key to hash value.
  class hash_function {
  public:
    using map = std::map<std::string, std::uint64_t>;
    explicit hash_function (map const & m)
            : map_{m} {}
    std::uint64_t operator() (std::string const & str) const {
      auto const it = map_.find (str);
      PSTORE_ASSERT (it != map_.end ());
      return it->second;
    }

  private:
    map const & map_;
  };

  using test_trie =
    pstore::index::hamt_map<std::string, std::string, hash_function, std::equal_to<std::string>>;

} // end anonymous namespace

// Builds two revisions of a real index, then re-expresses the second revision's root as a delta
// on the first's and checks that the index behaves identically.
TEST_F (BranchDelta, IndexWithDeltaRoot) {
  using pstore::index::header_block;
  using header_address = pstore::typed_address<header_block>;

  hash_function::map const hashes{{"a", 0U}, {"b", 1U}, {"c", 5U}, {"d", 63U}};
  hash_function const hash{hashes};

  header_address h1;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    test_trie index{db_, header_address::null (), hash};
    index.insert_or_assign (t, "a"s, "a1"s);
    index.insert_or_assign (t, "b"s, "b1"s);
    h1 = index.flush (t, db_.get_current_revision ());
    t.commit ();
  }
  header_address h2;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    test_trie index{db_, h1, hash};
    index.insert_or_assign (t, "a"s, "a2"s);
    index.insert_or_assign (t, "c"s, "c2"s);
    index.insert_or_assign (t, "d"s, "d2"s);
    h2 = index.flush (t, db_.get_current_revision ());
    t.commit ();
  }

  header_address h3;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const root1{db_.getro (h1)->root};
    index_pointer const root2{db_.getro (h2)->root};
    auto const b1 = branch::read_node (db_, root1);
    auto const b2 = branch::read_node (db_, root2);

    // Any slot that is new or whose value differs goes into the delta.
    slot_map changed;
    for (auto slot = 0U; slot < hash_size; ++slot) {
      auto const [v2, i2] = b2->lookup (slot);
      if (i2 == pstore::index::details::not_found) {
        continue;
      }
      if (auto const [v1, i1] = b1->lookup (slot);
          i1 == pstore::index::details::not_found || v1 != v2) {
        changed[slot] = v2;
      }
    }
    ASSERT_EQ (changed.size (), 3U); // a (replaced), c, d (added)
    index_pointer const delta = write_delta (
      t, root1, 1U, static_cast<std::uint32_t> (changed.size ()), b2->get_bitmap (), changed);

    auto [header, addr] = t.alloc_rw<header_block> ();
    header->signature = {{'I', 'n', 'd', 'x', 'H', 'e', 'd', 'r'}};
    header->size = 4U;
    header->root = delta.to_address ();
    h3 = addr;
    t.commit ();
  }

  test_trie const index{db_, h3, hash};
  ASSERT_TRUE (index.root ().is_delta ());

  std::map<std::string, std::string> const expected{
    {"a", "a2"}, {"b", "b1"}, {"c", "c2"}, {"d", "d2"}};
  for (auto const & kvp : expected) {
    auto const it = index.find (db_, kvp.first);
    ASSERT_NE (it, index.cend (db_)) << "key " << kvp.first;
    EXPECT_EQ (it->second, kvp.second);
  }
  std::map<std::string, std::string> const actual (index.begin (db_), index.end (db_));
  EXPECT_EQ (actual, expected);
}

TEST_F (BranchDelta, DepthMustBeOneOverFullParent) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 2U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, CumulativeMustMatchSizeOverFullParent) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 7U, 0b110U, slot_map{{2U, new_leaf (t)}});
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, ChainDepthMustIncreaseByOne) {
  index_pointer d2;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    index_pointer const d1 = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    d2 = write_delta (t, d1, 3U, 2U, 0b1110U, slot_map{{3U, new_leaf (t)}});
    t.commit ();
  }
  check_corrupt (d2);
}

TEST_F (BranchDelta, ChainCumulativeMustAccumulate) {
  index_pointer d2;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    index_pointer const d1 = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    d2 = write_delta (t, d1, 2U, 1U, 0b1110U, slot_map{{3U, new_leaf (t)}});
    t.commit ();
  }
  check_corrupt (d2);
}

TEST_F (BranchDelta, UnchangedSlotMustExistInParent) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    // Slot 2 is in the bitmap but neither changed nor present in the parent.
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{1U, new_leaf (t)}});
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, ChangedMustBeSubsetOfBitmap) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, bitmap_offset, hash_type{0b010U});
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, ParentMustBeAtLowerAddress) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, parent_offset, delta); // Points to itself.
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, ParentMustBeABranch) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const leaf = new_leaf (t);
    index_pointer const full = write_full (t, slot_map{{1U, leaf}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, parent_offset, leaf);
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, ValueMustBeAtLowerAddress) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, values_offset, delta);
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, DepthMustBeNonZero) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, depth_offset, std::uint16_t{0});
    t.commit ();
  }
  check_corrupt (delta);
}

TEST_F (BranchDelta, ReservedMustBeZero) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, reserved_offset, std::uint16_t{1});
    t.commit ();
  }
  check_corrupt (delta);
}

#if PSTORE_SIGNATURE_CHECKS_ENABLED
TEST_F (BranchDelta, BadSignature) {
  index_pointer delta;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    delta = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    this->poke (delta, 0U, std::array<std::uint8_t, 8>{{'I', 'n', 't', 'e', 'r', 'n', 'a', 'l'}});
    t.commit ();
  }
  check_corrupt (delta);
}
#endif // PSTORE_SIGNATURE_CHECKS_ENABLED
