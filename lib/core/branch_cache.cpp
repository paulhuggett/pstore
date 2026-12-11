//===- lib/core/branch_cache.cpp ------------------------------------------===//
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
/// \file branch_cache.cpp
/// \brief A cache of HAMT branches materialised from branch_delta records.

#include "pstore/core/branch_cache.hpp"

namespace pstore::index::details {

  // find
  // ~~~~
  auto branch_cache::find (address const addr) -> std::optional<entry> {
    std::lock_guard<std::mutex> const lock{mut_};
    auto const pos = map_.find (addr);
    if (pos == map_.end ()) {
      ++stats_.misses;
      return std::nullopt;
    }
    ++stats_.hits;
    // Make this the most recently used entry.
    lru_.splice (lru_.begin (), lru_, pos->second);
    return pos->second->e;
  }

  // insert
  // ~~~~~~
  void branch_cache::insert (address const addr, entry e, std::size_t const node_bytes) {
    std::size_t const bytes = node_bytes + entry_overhead;
    std::lock_guard<std::mutex> const lock{mut_};
    if (auto const pos = map_.find (addr); pos != map_.end ()) {
      this->erase (pos);
    }
    if (bytes > capacity_) {
      return;
    }
    this->evict_to (capacity_ - bytes);
    lru_.push_front (record{addr, std::move (e), bytes});
    map_.emplace (addr, lru_.begin ());
    size_bytes_ += bytes;
    ++stats_.insertions;
  }

  // erase from
  // ~~~~~~~~~~
  void branch_cache::erase_from (address const first) {
    std::lock_guard<std::mutex> const lock{mut_};
    for (auto pos = map_.lower_bound (first); pos != map_.end ();) {
      auto const next = std::next (pos);
      this->erase (pos);
      pos = next;
    }
  }

  // clear
  // ~~~~~
  void branch_cache::clear () {
    std::lock_guard<std::mutex> const lock{mut_};
    map_.clear ();
    lru_.clear ();
    size_bytes_ = 0;
  }

  // set capacity
  // ~~~~~~~~~~~~
  void branch_cache::set_capacity (std::size_t const capacity) {
    std::lock_guard<std::mutex> const lock{mut_};
    capacity_ = capacity;
    this->evict_to (capacity);
  }

  std::size_t branch_cache::capacity () const {
    std::lock_guard<std::mutex> const lock{mut_};
    return capacity_;
  }

  std::size_t branch_cache::size_bytes () const {
    std::lock_guard<std::mutex> const lock{mut_};
    return size_bytes_;
  }

  std::size_t branch_cache::size () const {
    std::lock_guard<std::mutex> const lock{mut_};
    return map_.size ();
  }

  auto branch_cache::stats () const -> statistics {
    std::lock_guard<std::mutex> const lock{mut_};
    return stats_;
  }

  // evict to
  // ~~~~~~~~
  /// Evicts least recently used entries until at most \p capacity bytes are in use. The caller
  /// must hold mut_.
  void branch_cache::evict_to (std::size_t const capacity) {
    while (size_bytes_ > capacity) {
      PSTORE_ASSERT (!lru_.empty ());
      this->erase (map_.find (lru_.back ().addr));
      ++stats_.evictions;
    }
  }

  // erase
  // ~~~~~
  /// The caller must hold mut_.
  void branch_cache::erase (std::map<address, lru_list::iterator>::iterator const pos) {
    PSTORE_ASSERT (pos != map_.end ());
    PSTORE_ASSERT (size_bytes_ >= pos->second->bytes);
    size_bytes_ -= pos->second->bytes;
    lru_.erase (pos->second);
    map_.erase (pos);
  }

} // end namespace pstore::index::details
