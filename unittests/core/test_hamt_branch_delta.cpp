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
#include <functional>
#include <map>
#include <set>
#include <vector>

// 3rd party includes
#include <gtest/gtest.h>

// pstore includes
#include "pstore/core/diff.hpp"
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
    for (auto const & [slot, value] : slots) {
      result |= hash_type{1} << slot;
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
    for (auto const & [slot, value] : changed) {
      values.push_back (value);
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
    for (auto const & [slot, value] : expected) {
      expected_children.push_back (value.to_address ().absolute ());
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
  for (auto const & [slot, value] : changed) {
    expected[slot] = value;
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
    using map = std::map<std::string, std::uint64_t, std::less<>>;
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

    {
      // The writable pointer must be released before the transaction is committed: if the
      // allocation spans a region boundary, its contents are copied to the store only when
      // the pointer is destroyed.
      auto [header, addr] = t.alloc_rw<header_block> ();
      header->signature = {{'I', 'n', 'd', 'x', 'H', 'e', 'd', 'r'}};
      header->size = 4U;
      header->root = delta.to_address ();
      h3 = addr;
    }
    t.commit ();
  }

  test_trie const index{db_, h3, hash};
  ASSERT_TRUE (index.root ().is_delta ());

  using string_map = std::map<std::string, std::string, std::less<>>;
  string_map const expected{{"a", "a2"}, {"b", "b1"}, {"c", "c2"}, {"d", "d2"}};
  for (auto const & [key, value] : expected) {
    auto const it = index.find (db_, key);
    ASSERT_NE (it, index.cend (db_)) << "key " << key;
    EXPECT_EQ (it->second, value);
  }
  string_map const actual (index.begin (db_), index.end (db_));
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

//*     _     _ _                      _ _          *
//*  __| |___| | |_ __ _   _ __  ___| (_)__ _  _   *
//* / _` / -_) |  _/ _` | | '_ \/ _ \ | / _| || |  *
//* \__,_\___|_|\__\__,_| | .__/\___/_|_\__|\_, |  *
//*                       |_|               |__/   *

using pstore::index::details::delta_policy;

namespace {

  delta_policy enabled_policy () {
    delta_policy p;
    p.enabled = true;
    return p;
  }

  delta_policy disabled_policy () {
    delta_policy p;
    p.enabled = false;
    return p;
  }

} // end anonymous namespace

TEST (DeltaPolicy, EnabledByDefault) {
  EXPECT_TRUE (delta_policy{}.enabled);
}

TEST (DeltaPolicy, DisabledNeverUsesDelta) {
  EXPECT_FALSE (disabled_policy ().use_delta (64U, 1U, 1U, 1U));
}

TEST (DeltaPolicy, WideBranchWithOneChange) {
  EXPECT_TRUE (enabled_policy ().use_delta (64U, 1U, 1U, 1U));
}

TEST (DeltaPolicy, NarrowBranchIsWrittenInFull) {
  // A one-value delta (48 bytes) is bigger than a full two-child branch (32 bytes).
  EXPECT_FALSE (enabled_policy ().use_delta (2U, 1U, 1U, 1U));
}

TEST (DeltaPolicy, ChainLimit) {
  delta_policy p = enabled_policy ();
  p.max_chain = 4U;
  EXPECT_TRUE (p.use_delta (64U, 1U, 4U, 4U));
  EXPECT_FALSE (p.use_delta (64U, 1U, 5U, 5U));
}

TEST (DeltaPolicy, SizeLimit) {
  // A full 64-child branch is 528 bytes; 50% of that is 264 bytes which allows a delta carrying
  // (264 - 40) / 8 = 28 values.
  delta_policy const p = enabled_policy ();
  EXPECT_TRUE (p.use_delta (64U, 28U, 1U, 28U));
  EXPECT_FALSE (p.use_delta (64U, 29U, 1U, 29U));
}

TEST (DeltaPolicy, CumulativeLimit) {
  // 50% of 64 children allows the chain to carry 32 values.
  delta_policy const p = enabled_policy ();
  EXPECT_TRUE (p.use_delta (64U, 1U, 2U, 32U));
  EXPECT_FALSE (p.use_delta (64U, 1U, 2U, 33U));
}

namespace {

  // A hash function for keys of the form "k<N>": the hash is N. Keys k0 to k63 therefore occupy
  // the corresponding slots of the root branch.
  struct numeric_hash {
    std::uint64_t operator() (std::string const & key) const {
      PSTORE_ASSERT (key.size () > 1U && key[0] == 'k');
      return std::stoull (key.substr (1));
    }
  };

  using numeric_trie =
    pstore::index::hamt_map<std::string, std::string, numeric_hash, std::equal_to<std::string>>;
  using header_address = pstore::typed_address<pstore::index::header_block>;
  using contents = std::map<std::string, std::string, std::less<>>;

  class DeltaWriting : public BranchDelta {
  protected:
    /// Commits a revision in which \p kvs are inserted (or assigned) to the index at \p prev.
    header_address commit (header_address prev, contents const & kvs,
                           delta_policy const & policy = enabled_policy ());

    /// Returns keys k<first> to k<last - 1>, each with value "v1".
    static contents keys (unsigned first, unsigned last);

    index_pointer root_of (header_address const h) const {
      return index_pointer{db_.getro (h)->root};
    }
    std::shared_ptr<branch_delta const> delta_of (index_pointer const node) const {
      return branch_delta::read (db_, node.untag_address<branch_delta> ());
    }
    void check_contents (header_address h, contents const & expected) const;
  };

  // commit
  // ~~~~~~
  header_address DeltaWriting::commit (header_address const prev, contents const & kvs,
                                       delta_policy const & policy) {
    transaction_type t = begin (db_, lock_guard{mutex_});
    numeric_trie index{db_, prev};
    index.set_delta_policy (policy);
    for (auto const & [key, value] : kvs) {
      index.insert_or_assign (t, key, value);
    }
    header_address const result = index.flush (t, db_.get_current_revision ());
    t.commit ();
    return result;
  }

  // keys
  // ~~~~
  contents DeltaWriting::keys (unsigned const first, unsigned const last) {
    contents result;
    for (auto k = first; k < last; ++k) {
      result.try_emplace ("k" + std::to_string (k), "v1");
    }
    return result;
  }

  // check contents
  // ~~~~~~~~~~~~~~
  void DeltaWriting::check_contents (header_address const h, contents const & expected) const {
    numeric_trie const index{db_, h};
    EXPECT_EQ (index.size (), expected.size ());
    for (auto const & [key, value] : expected) {
      auto const it = index.find (db_, key);
      ASSERT_NE (it, index.cend (db_)) << "key " << key;
      EXPECT_EQ (it->second, value) << "key " << key;
    }
    contents const actual (index.begin (db_), index.end (db_));
    EXPECT_EQ (actual, expected);
  }

} // end anonymous namespace

TEST_F (DeltaWriting, DisabledPolicyWritesFullRecords) {
  header_address const h1 =
    this->commit (header_address::null (), keys (0U, 40U), disabled_policy ());
  header_address const h2 = this->commit (h1, keys (40U, 41U), disabled_policy ());
  EXPECT_FALSE (root_of (h2).is_delta ());
  check_contents (h2, keys (0U, 41U));
}

TEST_F (DeltaWriting, WideRootIsWrittenAsDelta) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  // A new branch has no origin so is written in full.
  EXPECT_FALSE (root_of (h1).is_delta ());

  header_address const h2 = this->commit (h1, keys (40U, 41U));
  index_pointer const root2 = root_of (h2);
  ASSERT_TRUE (root2.is_delta ());
  auto const d = delta_of (root2);
  EXPECT_EQ (d->parent (), root_of (h1));
  EXPECT_EQ (d->depth (), 1U);
  EXPECT_EQ (d->cumulative (), 1U);
  EXPECT_EQ (d->changed (), hash_type{1} << 40U);

  check_contents (h1, keys (0U, 40U));
  check_contents (h2, keys (0U, 41U));
}

TEST_F (DeltaWriting, UpsertReplacesSlot) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  header_address const h2 = this->commit (h1, contents{{"k5", "v2"}});
  index_pointer const root2 = root_of (h2);
  ASSERT_TRUE (root2.is_delta ());
  EXPECT_EQ (delta_of (root2)->changed (), hash_type{1} << 5U);

  contents expected = keys (0U, 40U);
  expected["k5"] = "v2";
  check_contents (h2, expected);
  check_contents (h1, keys (0U, 40U));
}

TEST_F (DeltaWriting, ChainIsRebasedAtMaxChain) {
  delta_policy policy = enabled_policy ();
  policy.max_chain = 3U;

  std::vector revisions{this->commit (header_address::null (), keys (0U, 40U), policy)};
  for (auto k = 40U; k < 45U; ++k) {
    revisions.push_back (this->commit (revisions.back (), keys (k, k + 1U), policy));
  }
  // Revisions 1-3 extend the chain, revision 4 would exceed max_chain so is written in full,
  // and revision 5 starts a new chain on top of it.
  std::vector const expected_depth{0U, 1U, 2U, 3U, 0U, 1U};
  ASSERT_EQ (revisions.size (), expected_depth.size ());
  for (auto r = std::size_t{0}; r < revisions.size (); ++r) {
    index_pointer const root = root_of (revisions[r]);
    if (expected_depth[r] == 0U) {
      EXPECT_FALSE (root.is_delta ()) << "revision " << r;
    } else {
      ASSERT_TRUE (root.is_delta ()) << "revision " << r;
      auto const d = delta_of (root);
      EXPECT_EQ (d->depth (), expected_depth[r]) << "revision " << r;
      EXPECT_EQ (d->parent (), root_of (revisions[r - 1U])) << "revision " << r;
    }
    check_contents (revisions[r], keys (0U, 40U + static_cast<unsigned> (r)));
  }
}

TEST_F (DeltaWriting, CumulativeLimitForcesFullRecord) {
  delta_policy policy = enabled_policy ();
  policy.max_chain = 100U;
  // With 41-43 children, 5% allows the chain to carry 2 values.
  policy.max_cumulative_percent = 5U;

  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U), policy);
  header_address const h2 = this->commit (h1, keys (40U, 41U), policy);
  header_address const h3 = this->commit (h2, keys (41U, 42U), policy);
  header_address const h4 = this->commit (h3, keys (42U, 43U), policy);
  ASSERT_TRUE (root_of (h2).is_delta ());
  ASSERT_TRUE (root_of (h3).is_delta ());
  EXPECT_EQ (delta_of (root_of (h3))->cumulative (), 2U);
  EXPECT_FALSE (root_of (h4).is_delta ());
  check_contents (h4, keys (0U, 43U));
}

TEST_F (DeltaWriting, NarrowBranchIsWrittenInFull) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 2U));
  header_address const h2 = this->commit (h1, keys (2U, 3U));
  EXPECT_FALSE (root_of (h2).is_delta ());
  check_contents (h2, keys (0U, 3U));
}

TEST_F (DeltaWriting, NewChildBranchUnderDeltaRoot) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  // k69 has the same root slot as k5 (69 & 63 == 5) so a new level-one branch replaces the
  // leaf in slot 5.
  header_address const h2 = this->commit (h1, contents{{"k69", "v1"}});
  index_pointer const root2 = root_of (h2);
  ASSERT_TRUE (root2.is_delta ());
  EXPECT_EQ (delta_of (root2)->changed (), hash_type{1} << 5U);

  auto const [child, index] = branch::read_node (db_, root2)->lookup (5U);
  ASSERT_NE (index, pstore::index::details::not_found);
  EXPECT_TRUE (child.is_branch ());
  EXPECT_FALSE (child.is_delta ());

  contents expected = keys (0U, 40U);
  expected["k69"] = "v1";
  check_contents (h2, expected);
}

TEST_F (DeltaWriting, DiffSeesOnlyNewLeaves) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  auto const r1 = db_.get_current_revision ();
  header_address const h2 = this->commit (h1, keys (40U, 42U));
  ASSERT_TRUE (root_of (h2).is_delta ());

  numeric_trie const index{db_, h2};
  std::vector<pstore::address> added;
  pstore::diff (db_, index, r1, std::back_inserter (added));
  std::set<std::string, std::less<>> added_keys;
  for (pstore::address const a : added) {
    added_keys.insert (index.load_leaf (db_, a).first);
  }
  EXPECT_EQ (added_keys, (std::set<std::string, std::less<>>{"k40", "k41"}));
}

TEST_F (DeltaWriting, IndexTakesPolicyFromDatabase) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  EXPECT_TRUE (numeric_trie (db_, h1).get_delta_policy ().enabled);

  // Inserts one key using an index that takes its policy from the database.
  auto const insert_one = [this] (header_address const prev, std::string const & key) {
    transaction_type t = begin (db_, lock_guard{mutex_});
    numeric_trie index{db_, prev};
    EXPECT_EQ (index.get_delta_policy ().enabled, db_.get_delta_policy ().enabled);
    index.insert_or_assign (t, key, std::string{"v1"});
    header_address const result = index.flush (t, db_.get_current_revision ());
    t.commit ();
    return result;
  };

  db_.set_delta_policy (disabled_policy ());
  header_address const h2 = insert_one (h1, "k40");
  EXPECT_FALSE (root_of (h2).is_delta ());

  db_.set_delta_policy (enabled_policy ());
  header_address const h3 = insert_one (h2, "k41");
  EXPECT_TRUE (root_of (h3).is_delta ());
  check_contents (h3, keys (0U, 42U));
}

TEST_F (DeltaWriting, TwoFlushesInOneTransaction) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  header_address h2;
  index_pointer first_root;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    numeric_trie index{db_, h1};
    index.set_delta_policy (enabled_policy ());
    index.insert_or_assign (t, "k40"s, "v1"s);
    index.flush (t, db_.get_current_revision ());
    first_root = index.root ();
    index.insert_or_assign (t, "k41"s, "v1"s);
    h2 = index.flush (t, db_.get_current_revision ());
    t.commit ();
  }
  // The second flush's root is a delta on the first flush's root, written in the same
  // transaction.
  index_pointer const root2 = root_of (h2);
  ASSERT_TRUE (root2.is_delta ());
  ASSERT_TRUE (first_root.is_delta ());
  auto const d = delta_of (root2);
  EXPECT_EQ (d->parent (), first_root);
  EXPECT_EQ (d->depth (), 2U);
  check_contents (h2, keys (0U, 42U));
}

//*  _                          _                      _           *
//* | |__  _ __ __ _ _ __   ___| |__     ___ __ _  ___| |__   ___  *
//* | '_ \| '__/ _` | '_ \ / __| '_ \   / __/ _` |/ __| '_ \ / _ \ *
//* | |_) | | | (_| | | | | (__| | | | | (_| (_| | (__| | | |  __/ *
//* |_.__/|_|  \__,_|_| |_|\___|_| |_|  \___\__,_|\___|_| |_|\___| *
//*                                                                *

TEST_F (BranchDelta, MaterialisedDeltaIsCached) {
  index_pointer d1;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    d1 = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    t.commit ();
  }
  auto & cache = db_.branch_cache ();
  EXPECT_EQ (cache.size (), 0U);
  auto const first = branch::read_node (db_, d1);
  EXPECT_EQ (cache.size (), 1U);
  auto const second = branch::read_node (db_, d1);
  EXPECT_EQ (first, second) << "Expected the second read to return the cached branch";
}

TEST_F (BranchDelta, ChainWalkStopsAtCachedAncestor) {
  std::vector<index_pointer> leaves;
  index_pointer d1;
  index_pointer d2;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    for (auto ctr = 0; ctr < 3; ++ctr) {
      leaves.push_back (new_leaf (t));
    }
    index_pointer const full = write_full (t, slot_map{{1U, leaves[0]}});
    d1 = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, leaves[1]}});
    d2 = write_delta (t, d1, 2U, 2U, 0b1110U, slot_map{{3U, leaves[2]}});
    t.commit ();
  }
  auto & cache = db_.branch_cache ();
  branch::read_node (db_, d1); // Caches d1.
  auto const hits = cache.stats ().hits;
  check_branch (*branch::read_node (db_, d2),
                slot_map{{1U, leaves[0]}, {2U, leaves[1]}, {3U, leaves[2]}});
  EXPECT_EQ (cache.stats ().hits, hits + 1U) << "Expected the walk from d2 to stop at d1";
}

TEST_F (BranchDelta, ChainIsCheckedAgainstCachedAncestor) {
  index_pointer d1;
  index_pointer d2;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    index_pointer const full = write_full (t, slot_map{{1U, new_leaf (t)}});
    d1 = write_delta (t, full, 1U, 1U, 0b110U, slot_map{{2U, new_leaf (t)}});
    // Depth should be 2.
    d2 = write_delta (t, d1, 3U, 2U, 0b1110U, slot_map{{3U, new_leaf (t)}});
    t.commit ();
  }
  branch::read_node (db_, d1); // Caches d1.
  check_corrupt (d2);
}

TEST_F (DeltaWriting, FlushWritesThroughToCache) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  header_address const h2 = this->commit (h1, keys (40U, 41U));
  index_pointer const root2 = root_of (h2);
  ASSERT_TRUE (root2.is_delta ());

  // The new root was cached by flush() before anything read it.
  auto const hit = db_.branch_cache ().find (root2.untag_address<branch_delta> ().to_address ());
  ASSERT_TRUE (hit.has_value ());
  EXPECT_EQ (hit->depth, 1U);
  EXPECT_EQ (hit->cumulative, 1U);
  EXPECT_EQ (hit->node->size (), 41U);
  EXPECT_EQ (branch::read_node (db_, root2), hit->node);
  check_contents (h2, keys (0U, 41U));
}

TEST_F (DeltaWriting, NextTransactionFindsOriginInCache) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  header_address const h2 = this->commit (h1, keys (40U, 41U));
  ASSERT_TRUE (root_of (h2).is_delta ());

  auto const before = db_.branch_cache ().stats ();
  header_address const h3 = this->commit (h2, keys (41U, 42U));
  auto const after = db_.branch_cache ().stats ();
  ASSERT_TRUE (root_of (h3).is_delta ());
  EXPECT_GT (after.hits, before.hits);
  EXPECT_EQ (after.misses, before.misses) << "Expected no delta to be materialised from the store";
  check_contents (h3, keys (0U, 42U));
}

TEST_F (DeltaWriting, RollbackDiscardsWriteThrough) {
  header_address const h1 = this->commit (header_address::null (), keys (0U, 40U));
  header_address const h2 = this->commit (h1, keys (40U, 41U));
  pstore::address const committed = root_of (h2).untag_address<branch_delta> ().to_address ();
  auto & cache = db_.branch_cache ();
  ASSERT_TRUE (cache.find (committed).has_value ());

  pstore::address uncommitted;
  {
    transaction_type t = begin (db_, lock_guard{mutex_});
    numeric_trie index{db_, h2};
    index.set_delta_policy (enabled_policy ());
    index.insert_or_assign (t, "k41"s, "v1"s);
    index.flush (t, db_.get_current_revision ());
    ASSERT_TRUE (index.root ().is_delta ());
    uncommitted = index.root ().untag_address<branch_delta> ().to_address ();
    ASSERT_TRUE (cache.find (uncommitted).has_value ());
    // The transaction is rolled back when it goes out of scope.
  }
  EXPECT_FALSE (cache.find (uncommitted).has_value ());
  EXPECT_TRUE (cache.find (committed).has_value ());

  header_address const h3 = this->commit (h2, contents{{"k42", "v2"}});
  contents expected = keys (0U, 41U);
  expected["k42"] = "v2";
  check_contents (h3, expected);
}

TEST_F (DeltaWriting, WorksWithCachingDisabled) {
  db_.branch_cache ().set_capacity (0U);
  std::vector revisions{this->commit (header_address::null (), keys (0U, 40U))};
  for (auto k = 40U; k < 45U; ++k) {
    revisions.push_back (this->commit (revisions.back (), keys (k, k + 1U)));
  }
  EXPECT_EQ (delta_of (root_of (revisions.back ()))->depth (), 5U);
  for (auto r = std::size_t{0}; r < revisions.size (); ++r) {
    check_contents (revisions[r], keys (0U, 40U + static_cast<unsigned> (r)));
  }
  EXPECT_EQ (db_.branch_cache ().size (), 0U);
}
