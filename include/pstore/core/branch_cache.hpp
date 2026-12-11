//===- include/pstore/core/branch_cache.hpp ---------------*- mode: C++ -*-===//
//*  _                          _                      _           *
//* | |__  _ __ __ _ _ __   ___| |__     ___ __ _  ___| |__   ___  *
//* | '_ \| '__/ _` | '_ \ / __| '_ \   / __/ _` |/ __| '_ \ / _ \ *
//* | |_) | | | (_| | | | | (__| | | | | (_| (_| | (__| | | |  __/ *
//* |_.__/|_|  \__,_|_| |_|\___|_| |_|  \___\__,_|\___|_| |_|\___| *
//*                                                                *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file branch_cache.hpp
/// \brief A cache of HAMT branches materialised from branch_delta records.

#ifndef PSTORE_CORE_BRANCH_CACHE_HPP
#define PSTORE_CORE_BRANCH_CACHE_HPP

#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>

#include "pstore/core/address.hpp"

namespace pstore::index::details {

  class branch;

  /// A bounded, least-recently-used cache of the branches materialised from branch_delta
  /// records, keyed by the delta's store address.
  ///
  /// Store records are immutable once written, so an entry stays valid until the address
  /// space that holds its record is released. That happens only when an uncommitted
  /// transaction is rolled back: database::truncate() calls erase_from() to discard any
  /// entries for the released addresses.
  ///
  /// All member functions are thread-safe.
  class branch_cache {
  public:
    /// A cached branch along with the chain position of the delta from which it was built.
    struct entry {
      std::shared_ptr<branch const> node;
      /// The depth() of the delta record.
      std::uint16_t depth = 0;
      /// The cumulative() count of the delta record.
      std::uint32_t cumulative = 0;
    };

    struct statistics {
      std::uint64_t hits = 0;
      std::uint64_t misses = 0;
      std::uint64_t insertions = 0;
      std::uint64_t evictions = 0;
    };

    /// The default capacity in bytes.
    static constexpr std::size_t default_capacity = std::size_t{4} * 1024U * 1024U;
    /// The bookkeeping cost charged for each entry in addition to the size of its branch.
    static constexpr std::size_t entry_overhead = 128U;

    explicit branch_cache (std::size_t capacity = default_capacity) noexcept
            : capacity_{capacity} {}
    branch_cache (branch_cache const &) = delete;
    branch_cache (branch_cache &&) noexcept = delete;
    ~branch_cache () noexcept = default;
    branch_cache & operator= (branch_cache const &) = delete;
    branch_cache & operator= (branch_cache &&) noexcept = delete;

    /// Returns the entry for the delta record at \p addr, making it the most recently used.
    std::optional<entry> find (address addr);

    /// Adds or replaces the entry for the delta record at \p addr. Least recently used entries
    /// are evicted to make room. An entry larger than the cache's capacity is not stored.
    ///
    /// \param addr  The (untagged) address of the branch_delta record.
    /// \param e  The materialised branch and its chain position.
    /// \param node_bytes  The number of bytes occupied by e.node.
    void insert (address addr, entry e, std::size_t node_bytes);

    /// Discards all entries for records at addresses greater than or equal to \p first.
    void erase_from (address first);

    /// Discards all entries.
    void clear ();

    /// Sets the capacity in bytes, evicting entries if necessary. A capacity of 0 disables
    /// caching.
    void set_capacity (std::size_t capacity);
    std::size_t capacity () const;

    /// The number of bytes charged to the cache's current entries.
    std::size_t size_bytes () const;
    /// The number of entries in the cache.
    std::size_t size () const;

    statistics stats () const;

  private:
    struct record {
      address addr;
      entry e;
      std::size_t bytes;
    };
    using lru_list = std::list<record>;

    void evict_to (std::size_t capacity);
    void erase (std::map<address, lru_list::iterator>::iterator pos);

    mutable std::mutex mut_;
    std::size_t capacity_;
    std::size_t size_bytes_ = 0;
    /// Most recently used at the front.
    lru_list lru_;
    /// Ordered so that erase_from() can find a range of addresses.
    std::map<address, lru_list::iterator> map_;
    statistics stats_;
  };

} // end namespace pstore::index::details

#endif // PSTORE_CORE_BRANCH_CACHE_HPP
