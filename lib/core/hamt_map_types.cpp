//===- lib/core/hamt_map_types.cpp ----------------------------------------===//
//*  _                     _                             _                          *
//* | |__   __ _ _ __ ___ | |_   _ __ ___   __ _ _ __   | |_ _   _ _ __   ___  ___  *
//* | '_ \ / _` | '_ ` _ \| __| | '_ ` _ \ / _` | '_ \  | __| | | | '_ \ / _ \/ __| *
//* | | | | (_| | | | | | | |_  | | | | | | (_| | |_) | | |_| |_| | |_) |  __/\__ \ *
//* |_| |_|\__,_|_| |_| |_|\__| |_| |_| |_|\__,_| .__/   \__|\__, | .__/ \___||___/ *
//*                                             |_|          |___/|_|               *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file hamt_map_types.cpp
#include "pstore/core/hamt_map_types.hpp"

#include <algorithm>
#include <new>

namespace pstore::index::details {

  //*  _ _                                  _      *
  //* | (_)_ _  ___ __ _ _ _   _ _  ___  __| |___  *
  //* | | | ' \/ -_) _` | '_| | ' \/ _ \/ _` / -_) *
  //* |_|_|_||_\___\__,_|_|   |_||_\___/\__,_\___| *
  //*                                              *

  linear_node::signature_type const linear_node::node_signature_ = {
    {'I', 'n', 'd', 'x', 'L', 'n', 'e', 'r'}};

  // operator new
  // ~~~~~~~~~~~~
  void * linear_node::operator new (std::size_t const s, nchildren const size) {
    (void) s;
    std::size_t const actual_bytes = linear_node::size_bytes (size.n);
    PSTORE_ASSERT (actual_bytes >= s);
    return ::operator new (actual_bytes);
  }

  // operator delete
  // ~~~~~~~~~~~~~~~
  void linear_node::operator delete (void * const p, nchildren const /*size*/) {
    ::operator delete (p);
  }
  void linear_node::operator delete (void * const p) {
    ::operator delete (p);
  }

  // (ctor)
  // ~~~~~~
  linear_node::linear_node (std::size_t const size)
          : size_{size} {

    static_assert (std::is_standard_layout_v<linear_node>, "linear_node must be standard-layout");
    static_assert (alignof (linear_node) >= 8,
                   "linear_node must have alignment >= 8 to ensure the bottom three bits are 0");

    static_assert (offsetof (linear_node, signature_) == 0,
                   "offsetof (linear_node, signature_) must be 0");
    static_assert (offsetof (linear_node, size_) == 8, "offsetof (linear_node, size_) must be 8");
    static_assert (offsetof (linear_node, leaves_) == 16, "offset of the first child must be 16");

    std::fill_n (&leaves_[0], size, address::null ());
  }

  linear_node::linear_node (linear_node const & rhs)
          : size_{rhs.size ()} {

    std::copy (rhs.begin (), rhs.end (), &leaves_[0]);
  }

  // allocate
  // ~~~~~~~~
  std::unique_ptr<linear_node> linear_node::allocate (std::size_t const num_children,
                                                      linear_node const & from_node) {
    // Allocate the new node and fill in the basic fields.
    auto new_node =
      std::unique_ptr<linear_node> (new (nchildren{num_children}) linear_node (num_children));

    std::size_t const num_to_copy = std::min (num_children, from_node.size ());
    auto const * const src_begin = from_node.leaves_;
    // Note that the last argument is '&leaves[0]' rather than just 'leaves' to defeat
    // an MSVC debug assertion that thinks it knows how big the leaves_ array is...
    std::copy (src_begin, src_begin + num_to_copy, &new_node->leaves_[0]);

    return new_node;
  }

  std::unique_ptr<linear_node> linear_node::allocate (address const a, address const b) {
    auto result = std::unique_ptr<linear_node> (new (nchildren{2U}) linear_node (2U));
    (*result)[0] = a;
    (*result)[1] = b;
    return result;
  }

  // allocate from
  // ~~~~~~~~~~~~~
  std::unique_ptr<linear_node> linear_node::allocate_from (linear_node const & orig_node,
                                                           std::size_t const extra_children) {
    return linear_node::allocate (orig_node.size () + extra_children, orig_node);
  }

  std::unique_ptr<linear_node> linear_node::allocate_from (database const & db,
                                                           index_pointer const node,
                                                           std::size_t const extra_children) {
    std::pair<std::shared_ptr<linear_node const>, linear_node const *> const p =
      linear_node::get_node (db, node);
    PSTORE_ASSERT (p.second != nullptr);
    return linear_node::allocate_from (*p.second, extra_children);
  }

  // get node
  // ~~~~~~~~
  auto linear_node::get_node (database const & db, index_pointer const node)
    -> std::pair<std::shared_ptr<linear_node const>, linear_node const *> {

    if (node.is_heap ()) {
      auto const * ptr = node.untag<linear_node const *> ();
      PSTORE_ASSERT (ptr->signature_ == node_signature_);
      return {nullptr, ptr};
    }

    // Read an existing node. First work out its size.
    auto const addr = node.untag_address<linear_node> ();
    std::size_t const in_store_size = linear_node::size_bytes (db.getro (addr)->size ());

    // Now access the data block for this linear node. We need to use the "raw address"
    // version of getro() because in_store_size is a number of bytes, not a number of
    // instances of linear_node.
    auto ln =
      std::static_pointer_cast<linear_node const> (db.getro (addr.to_address (), in_store_size));
#if PSTORE_SIGNATURE_CHECKS_ENABLED
    if (ln->signature_ != node_signature_) {
      raise (pstore::error_code::index_corrupt);
    }
#endif
    auto const * const p = ln.get ();
    return {std::move (ln), p};
  }

  // flush
  // ~~~~~
  address linear_node::flush (transaction_base & transaction) const {
    std::size_t const num_bytes = this->size_bytes ();

    std::shared_ptr<void> ptr;
    address result;
    std::tie (ptr, result) = transaction.alloc_rw (num_bytes, alignof (linear_node));
    new (ptr.get ()) linear_node (*this);
    return result;
  }

  //*  _                     _     *
  //* | |__ _ _ __ _ _ _  __| |_   *
  //* | '_ \ '_/ _` | ' \/ _| ' \  *
  //* |_.__/_| \__,_|_||_\__|_||_| *
  //*                              *
  branch::signature_type const branch::node_signature_ = {{'I', 'n', 't', 'e', 'r', 'n', 'a', 'l'}};

  // ctor (one child)
  // ~~~~~~~~~~~~~~~~
  branch::branch (index_pointer const & leaf, hash_type const hash)
          : bitmap_{hash_type{1} << hash}
          , children_{{leaf}} {

    static_assert (std::is_standard_layout_v<branch>, "internal branch must be standard-layout");
    static_assert (alignof (branch) >= 8,
                   "branch must have alignment >= 8 to ensure the bottom three bits are 0");

    static_assert (offsetof (branch, signature_) == 0, "offsetof (branch, signature) must be 0");
    static_assert (offsetof (branch, bitmap_) == 8, "offsetof (branch, bitmap_) must be 8");
    static_assert (offsetof (branch, children_) == 16, "offset of the first child must be 16.");
  }

  // ctor (two children)
  // ~~~~~~~~~~~~~~~~~~~
  branch::branch (index_pointer const & existing_leaf, index_pointer const & new_leaf,
                  hash_type const existing_hash, hash_type const new_hash)
          : bitmap_ (hash_type{1} << existing_hash | hash_type{1} << new_hash) {

    auto const index_a = get_new_index (new_hash, existing_hash);
    auto const index_b = static_cast<unsigned> (index_a == 0);

    PSTORE_ASSERT ((index_a & 1) == index_a); //! OCLINT(PH - bitwise in conditional is ok)
    PSTORE_ASSERT ((index_b & 1) == index_b); //! OCLINT(PH - bitwise in conditional is ok)
    PSTORE_ASSERT (index_a != index_b);

    children_[index_a] = index_pointer{new_leaf};
    children_[index_b] = existing_leaf;
  }

  // copy ctor
  // ~~~~~~~~~
  branch::branch (branch const & rhs)
          : bitmap_{rhs.bitmap_} {

    auto const * const first = std::begin (rhs.children_);
    std::copy (first, first + rhs.size (), std::begin (children_));
  }

  // ctor (bitmap and children)
  // ~~~~~~~~~~~~~~~~~~~~~~~~~~
  branch::branch (hash_type const bitmap, gsl::span<index_pointer const> const children) noexcept
          : bitmap_{bitmap} {
    PSTORE_ASSERT (bit_count::pop_count (bitmap) == static_cast<std::size_t> (children.size ()));
    std::copy (children.data (), children.data () + children.size (), std::begin (children_));
  }

  // make shared [static]
  // ~~~~~~~~~~~
  auto branch::make_shared (hash_type const bitmap, gsl::span<index_pointer const> const children)
    -> std::shared_ptr<branch const> {
    auto const num_children = static_cast<std::size_t> (children.size ());
    PSTORE_ASSERT (num_children > 0U && num_children <= hash_size);
    // size_bytes() is at least sizeof (branch) for any non-empty branch. Taking the maximum
    // makes it clear (to static analysers in particular) that constructing the branch cannot
    // overrun the allocation even if this function were called with no children.
    void * const mem =
      ::operator new (std::max (sizeof (branch), branch::size_bytes (num_children)));
    auto * const b = new (mem) branch (bitmap, children);
    // The object was created with placement new so the deleter must call the destructor
    // before releasing the memory. If the shared_ptr constructor throws, it calls the deleter.
    return std::shared_ptr<branch> (b, [] (branch * const p) noexcept {
      p->~branch ();
      ::operator delete (p);
    });
  }

  // validate after load
  // ~~~~~~~~~~~~~~~~~~~
  /// Perform crude validation of the branch that we've just read from the store.
  ///
  /// - We know that if this node is not on the heap then none of its immediate
  ///   children can be on the heap because creating a heap node causes all of its
  ///   parents to be recursively modified.
  /// - Child nodes (whether internal, linear, or leaf) will always be at a lower
  ///   store address than the parent node because they are written to the store
  ///   in depth-first order.
  /// - All child node addresses should be different.
  ///
  /// \param internal  The node to be validated.
  /// \param addr  The address from which this node was loaded.
  /// \return  A boolean indicating whether the validation was successful.
  bool branch::validate_after_load (branch const & internal, typed_address<branch> const addr) {
#if PSTORE_SIGNATURE_CHECKS_ENABLED
    if (internal.signature_ != node_signature_) {
      return false;
    }
#endif
    return std::all_of (std::begin (internal), std::end (internal),
                        [addr] (index_pointer const & child) {
                          if (child.is_heap () || child.untag_address<branch> () >= addr) {
                            return false;
                          }
                          return true;
                        });
  }

  // read node [static]
  // ~~~~~~~~~
  auto branch::read_node (database const & db, typed_address<branch> const addr)
    -> std::shared_ptr<branch const> {
    /// Sadly, loading a branch node needs to done in three stages:
    /// 1. Load the basic structure.
    /// 2. Calculate the actual size of the child pointer array.
    /// 3. Load the complete structure along with its child pointer array.
    auto base = std::static_pointer_cast<branch const> (
      db.getro (addr.to_address (), sizeof (branch) - sizeof (branch::children_)));

    if (base->get_bitmap () == 0) {
      raise (error_code::index_corrupt, db.path ());
    }
    std::size_t const actual_size = branch::size_bytes (base->size ());
    base.reset ();

    PSTORE_ASSERT (actual_size > sizeof (branch) - sizeof (branch::children_));
    auto resl = std::static_pointer_cast<branch const> (db.getro (addr.to_address (), actual_size));

    if (!validate_after_load (*resl, addr)) {
      raise (error_code::index_corrupt, db.path ());
    }

    return resl;
  }

  auto branch::read_node (database const & db, index_pointer const node)
    -> std::shared_ptr<branch const> {
    PSTORE_ASSERT (node.is_branch () && node.is_address ());
    if (node.is_delta ()) {
      return branch::read_delta (db, node);
    }
    return branch::read_node (db, node.untag_address<branch> ());
  }

  // read delta [static]
  // ~~~~~~~~~~
  auto branch::read_delta (database const & db, index_pointer const node)
    -> std::shared_ptr<branch const> {
    PSTORE_ASSERT (node.is_delta ());

    // Calls f(slot) for each bit set in bm in ascending order.
    auto const for_each_slot = [] (hash_type bm, auto const f) {
      for (; bm != 0U; bm &= bm - 1U) {
        f (bit_count::ctz (bm));
      }
    };

    branch_cache & cache = db.branch_cache ();

    // Walk the parent chain (newest first) until we reach either a full branch record or a delta
    // whose materialised branch is in the cache. Termination is guaranteed because
    // branch_delta::read() checks that each parent is at a lower address than its child.
    std::vector<std::shared_ptr<branch_delta const>> chain;
    std::optional<branch_cache::entry> cached;
    index_pointer base = node;
    while (base.is_delta ()) {
      if (auto hit = cache.find (base.untag_address<branch_delta> ().to_address ())) {
        if (chain.empty ()) {
          return std::move (hit->node); // The requested branch itself was cached.
        }
        cached = std::move (hit);
        break;
      }
      auto delta = branch_delta::read (db, base.untag_address<branch_delta> ());
      if (!chain.empty ()) {
        branch_delta const & child = *chain.back ();
        if (child.depth () != delta->depth () + 1U ||
            child.cumulative () != delta->cumulative () + child.size ()) {
          raise (error_code::index_corrupt, db.path ());
        }
      }
      base = delta->parent ();
      chain.push_back (std::move (delta));
    }

    // Check that the oldest delta that we read follows on from its parent: either the cached
    // delta or a full record.
    branch_delta const & oldest = *chain.back ();
    if (std::size_t const parent_depth = cached ? cached->depth : 0U,
        parent_cumulative = cached ? cached->cumulative : 0U;
        oldest.depth () != parent_depth + 1U ||
        oldest.cumulative () != parent_cumulative + oldest.size ()) {
      raise (error_code::index_corrupt, db.path ());
    }

    // Expand the branch at the base of the chain to one entry per slot.
    std::array<index_pointer, hash_size> slots{};
    hash_type bitmap = 0;
    {
      std::shared_ptr<branch const> const parent =
        cached ? std::move (cached->node) : branch::read_node (db, base.untag_address<branch> ());
      bitmap = parent->get_bitmap ();
      auto it = parent->begin ();
      for_each_slot (bitmap, [&slots, &it] (unsigned const slot) { slots[slot] = *(it++); });
    }

    // Apply the deltas, oldest first.
    for (auto pos = chain.rbegin (), end = chain.rend (); pos != end; ++pos) {
      branch_delta const & delta = **pos;
      // A slot which is present but unchanged must be inherited from the parent.
      if ((delta.bitmap () & ~delta.changed () & ~bitmap) != 0U) {
        raise (error_code::index_corrupt, db.path ());
      }
      auto it = delta.begin ();
      for_each_slot (delta.changed (),
                     [&slots, &it] (unsigned const slot) { slots[slot] = *(it++); });
      bitmap = delta.bitmap ();
    }

    // Compact the slots in place. The n'th set bit is always at index >= n.
    std::size_t n = 0;
    for_each_slot (bitmap, [&slots, &n] (unsigned const slot) { slots[n++] = slots[slot]; });
    auto result =
      branch::make_shared (bitmap, gsl::make_span (slots.data (), static_cast<std::ptrdiff_t> (n)));

    if (!validate_after_load (*result, node.untag_address<branch> ())) {
      raise (error_code::index_corrupt, db.path ());
    }
    branch_delta const & newest = *chain.front ();
    cache.insert (node.untag_address<branch_delta> ().to_address (),
                  branch_cache::entry{result, newest.depth (), newest.cumulative ()},
                  branch::size_bytes (n));
    return result;
  }

  // get node [static]
  // ~~~~~~~~
  auto branch::get_node (database const & db, index_pointer const node)
    -> std::pair<std::shared_ptr<branch const>, branch const *> {

    if (node.is_heap ()) {
      return {nullptr, node.untag<branch *> ()};
    }

    auto store_branch = branch::read_node (db, node);
    return {std::move (store_branch), store_branch.get ()};
  }

  // insert child
  // ~~~~~~~~~~~~
  void branch::insert_child (hash_type const hash, index_pointer const leaf,
                             gsl::not_null<parent_stack *> const parents) {
    auto const hash_index = hash & details::hash_index_mask;
    auto const bit_pos = hash_type{1} << hash_index;
    PSTORE_ASSERT (bit_pos != 0); // guarantee that we didn't shift the bit to oblivion
    // check that this slot is free.
    PSTORE_ASSERT ((this->bitmap_ & bit_pos) == 0); //! OCLINT(PH - bitwise in conditional)

    // Compute the child index by counting the number of 1 bits below bit_pos.
    unsigned const index = bit_count::pop_count (this->bitmap_ & (bit_pos - 1));
    unsigned const old_size = bit_count::pop_count (this->bitmap_);
    PSTORE_ASSERT (old_size < hash_size);
    PSTORE_ASSERT (index <= old_size);

    // Move elements from [index..old_size) to [index+1..old_size+1)
    {
      auto const children_span = gsl::make_span (&children_[0], hash_size);
      auto const num_to_move = old_size - index;

      auto const span = children_span.subspan (index, num_to_move);
      auto const d_span = children_span.subspan (index + 1, num_to_move);
      PSTORE_ASSERT (d_span.last (0).data () <= children_span.last (0).data ());

      std::move_backward (std::begin (span), std::end (span), std::end (d_span));
    }

    children_[index] = leaf;

    this->bitmap_ = this->bitmap_ | bit_pos;
    PSTORE_ASSERT (bit_count::pop_count (this->bitmap_) == old_size + 1);
    parents->push (parent_type{index_pointer{this}, index});
  }

  // store node
  // ~~~~~~~~~~
  address branch::store_node (transaction_base & transaction) const {
    std::size_t const num_bytes = branch::size_bytes (this->size ());

    auto [ptr, addr] = transaction.alloc_rw (num_bytes, alignof (branch));
    new (ptr.get ()) branch (*this);
    return addr;
  }

  // store delta or full
  // ~~~~~~~~~~~~~~~~~~~
  address branch::store_delta_or_full (transaction_base & transaction, delta_policy const & policy,
                                       index_pointer const origin) const {
    PSTORE_ASSERT (origin.is_branch () && origin.is_address ());
    database const & db = transaction.db ();

    // Materialise the origin. This also validates its delta chain (if any).
    std::shared_ptr<branch const> const original = branch::read_node (db, origin);

    // The chain depth and cumulative count that a new delta would have.
    std::size_t depth = 1U;
    std::size_t cumulative = 0U;
    if (origin.is_delta ()) {
      auto const od = branch_delta::read (db, origin.untag_address<branch_delta> ());
      depth += od->depth ();
      cumulative = od->cumulative ();
    }

    // Find the slots that are new or whose value differs from the origin. Our children have
    // already been flushed so any child that was modified now has a new store address.
    auto changed = hash_type{0};
    std::array<index_pointer, hash_size> values;
    std::size_t num_changed = 0;
    {
      auto it = this->begin ();
      for (hash_type bm = bitmap_; bm != 0U; bm &= bm - 1U) {
        unsigned const slot = bit_count::ctz (bm);
        index_pointer const child = *(it++);
        if (auto const [orig_child, orig_index] = original->lookup (slot);
            orig_index == not_found || orig_child != child) {
          changed |= hash_type{1} << slot;
          values[num_changed++] = child;
        }
      }
    }

    if (num_changed == 0U) {
      if (bitmap_ == original->get_bitmap ()) {
        // This branch is identical to its origin: there's nothing to write.
        return origin.to_address ();
      }
    } else {
      cumulative += num_changed;
      if (policy.use_delta (this->size (), num_changed, depth, cumulative)) {
        auto const d16 = static_cast<std::uint16_t> (depth);
        auto const c32 = static_cast<std::uint32_t> (cumulative);
        address const result =
          branch_delta::write (transaction, origin, d16, c32, bitmap_, changed,
                               gsl::make_span (std::as_const (values).data (),
                                               static_cast<std::ptrdiff_t> (num_changed)));
        // Write-through: this branch is exactly what materialising the new delta would produce,
        // so cache a copy now. A later transaction that modifies the branch will then find its
        // origin in the cache. If this transaction is rolled back, database::truncate() discards
        // the entry.
        auto const num_children = this->size ();
        db.branch_cache ().insert (
          index_pointer{result}.untag_address<branch_delta> ().to_address (),
          branch_cache::entry{
            branch::make_shared (
              bitmap_, gsl::make_span (this->begin (), static_cast<std::ptrdiff_t> (num_children))),
            d16, c32},
          branch::size_bytes (num_children));
        return result;
      }
    }
    return this->store_node (transaction) | branch_bit;
  }

  // flush
  // ~~~~~
  address branch::flush (transaction_base & transaction, unsigned const shifts) {
    return this->flush_impl (transaction, shifts, nullptr, nullptr);
  }

  address branch::flush (transaction_base & transaction, unsigned const shifts,
                         delta_policy const & policy, branch_origins const & origins) {
    return this->flush_impl (transaction, shifts, &policy, &origins);
  }

  // flush impl
  // ~~~~~~~~~~
  address branch::flush_impl (transaction_base & transaction, unsigned shifts,
                              delta_policy const * const policy,
                              branch_origins const * const origins) {
    PSTORE_ASSERT ((policy == nullptr) == (origins == nullptr));
    shifts += hash_index_bits;
    for (auto & p : *this) {
      // If it is a heap node, flush its children first (depth-first search).
      if (p.is_heap ()) {
        if (shifts < max_hash_bits) { // internal node
          PSTORE_ASSERT (p.is_branch ());
          auto * const internal = p.untag<branch *> ();
          p = internal->flush_impl (transaction, shifts, policy, origins);
          // This node is owned by a container in the outer HAMT structure. Don't
          // delete it here. If this ever changes, then add a 'delete internal;'
          // here.
        } else { // linear node
          PSTORE_ASSERT (p.is_linear ());
          auto * const linear = p.untag<linear_node *> ();
          p = linear->flush (transaction) | branch_bit;
          delete linear;
        }
      }
    }
    // Flush itself.
    if (policy != nullptr && policy->enabled) {
      if (index_pointer const origin = origins->find (this); !origin.is_empty ()) {
        return this->store_delta_or_full (transaction, *policy, origin);
      }
    }
    return this->store_node (transaction) | branch_bit;
  }

  //*     _     _ _                      _ _          *
  //*  __| |___| | |_ __ _   _ __  ___| (_)__ _  _   *
  //* / _` / -_) |  _/ _` | | '_ \/ _ \ | / _| || |  *
  //* \__,_\___|_|\__\__,_| | .__/\___/_|_\__|\_, |  *
  //*                       |_|               |__/   *
  // use delta
  // ~~~~~~~~~
  bool delta_policy::use_delta (std::size_t const num_children, std::size_t const num_changed,
                                std::size_t const depth,
                                std::size_t const cumulative) const noexcept {
    PSTORE_ASSERT (num_changed > 0U && num_changed <= num_children && num_children <= hash_size);
    PSTORE_ASSERT (depth > 0U && cumulative >= num_changed);
    return enabled && depth <= max_chain &&
           branch_delta::size_bytes (num_changed) * 100U <=
             branch::size_bytes (num_children) * max_size_percent &&
           cumulative * 100U <= num_children * max_cumulative_percent;
  }

  //*  _                     _          _     _ _         *
  //* | |__ _ _ __ _ _ _  __| |_     __| |___| | |_ __ _  *
  //* | '_ \ '_/ _` | ' \/ _| ' \   / _` / -_) |  _/ _` | *
  //* |_.__/_| \__,_|_||_\__|_||_|__\__,_\___|_|\__\__,_| *
  //*                           |___|                     *
  branch_delta::signature_type const branch_delta::node_signature_ = {
    {'I', 'n', 't', 'D', 'e', 'l', 't', 'a'}};

  // ctor
  // ~~~~
  branch_delta::branch_delta (index_pointer const parent, std::uint16_t const depth,
                              std::uint32_t const cumulative, hash_type const bitmap,
                              hash_type const changed,
                              gsl::span<index_pointer const> const values) noexcept
          : bitmap_{bitmap}
          , changed_{changed}
          , parent_{parent}
          , depth_{depth}
          , cumulative_{cumulative} {

    static_assert (std::is_standard_layout_v<branch_delta>, "branch_delta must be standard-layout");
    static_assert (alignof (branch_delta) >= 8,
                   "branch_delta must have alignment >= 8 to ensure the bottom three bits are 0");
    static_assert (offsetof (branch_delta, signature_) == 0, "offsetof (signature_) must be 0");
    static_assert (offsetof (branch_delta, bitmap_) == 8, "offsetof (bitmap_) must be 8");
    static_assert (offsetof (branch_delta, changed_) == 16, "offsetof (changed_) must be 16");
    static_assert (offsetof (branch_delta, parent_) == 24, "offsetof (parent_) must be 24");
    static_assert (offsetof (branch_delta, depth_) == 32, "offsetof (depth_) must be 32");
    static_assert (offsetof (branch_delta, reserved_) == 34, "offsetof (reserved_) must be 34");
    static_assert (offsetof (branch_delta, cumulative_) == 36, "offsetof (cumulative_) must be 36");
    static_assert (offsetof (branch_delta, values_) == 40, "offsetof (values_) must be 40");

    std::copy (values.data (), values.data () + values.size (), std::begin (values_));
  }

  // write [static]
  // ~~~~~
  address branch_delta::write (transaction_base & transaction, index_pointer const parent,
                               std::uint16_t const depth, std::uint32_t const cumulative,
                               hash_type const bitmap, hash_type const changed,
                               gsl::span<index_pointer const> const values) {
    PSTORE_ASSERT (parent.is_branch () && parent.is_address ());
    PSTORE_ASSERT (changed != 0U && (changed & ~bitmap) == 0U);
    PSTORE_ASSERT (depth > 0U);
    auto const num_values = static_cast<std::size_t> (values.size ());
    PSTORE_ASSERT (bit_count::pop_count (changed) == num_values);

    auto [ptr, addr] =
      transaction.alloc_rw (branch_delta::size_bytes (num_values), alignof (branch_delta));
    new (ptr.get ()) branch_delta (parent, depth, cumulative, bitmap, changed, values);
    PSTORE_ASSERT ((addr.absolute () & (branch_bit | heap_bit | delta_bit)) == 0U);
    return addr | branch_bit | delta_bit;
  }

  // validate after load [static]
  // ~~~~~~~~~~~~~~~~~~~
  bool branch_delta::validate_after_load (branch_delta const & delta,
                                          typed_address<branch_delta> const addr) noexcept {
#if PSTORE_SIGNATURE_CHECKS_ENABLED
    if (delta.signature_ != node_signature_) {
      return false;
    }
#endif
    if (delta.bitmap_ == 0U || delta.changed_ == 0U || (delta.changed_ & ~delta.bitmap_) != 0U ||
        delta.depth_ == 0U || delta.reserved_ != 0U) {
      return false;
    }
    // The parent must be a store branch at a lower address.
    if (index_pointer const & parent = delta.parent_;
        parent.is_empty () || !parent.is_branch () || parent.is_heap () ||
        parent.untag_address<branch> ().to_address () >= addr.to_address ()) {
      return false;
    }
    // As for a full branch, each value must be in-store and at a lower address.
    return std::all_of (delta.begin (), delta.end (), [addr] (index_pointer const & child) {
      return !child.is_empty () && !child.is_heap () &&
             child.untag_address<branch> ().to_address () < addr.to_address ();
    });
  }

  // read [static]
  // ~~~~
  auto branch_delta::read (database const & db, typed_address<branch_delta> const addr)
    -> std::shared_ptr<branch_delta const> {
    // As for branch::read_node(), first load the fixed-size part of the record to discover the
    // number of values then load the whole record.
    hash_type changed = 0;
    {
      auto const head = std::static_pointer_cast<branch_delta const> (
        db.getro (addr.to_address (), sizeof (branch_delta) - sizeof (branch_delta::values_)));
      changed = head->changed ();
    }
    if (changed == 0U) {
      raise (error_code::index_corrupt, db.path ());
    }
    auto resl = std::static_pointer_cast<branch_delta const> (
      db.getro (addr.to_address (), branch_delta::size_bytes (bit_count::pop_count (changed))));
    if (!validate_after_load (*resl, addr)) {
      raise (error_code::index_corrupt, db.path ());
    }
    return resl;
  }

} // namespace pstore::index::details
