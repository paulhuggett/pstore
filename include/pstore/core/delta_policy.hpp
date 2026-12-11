//===- include/pstore/core/delta_policy.hpp ---------------*- mode: C++ -*-===//
//*      _      _ _                      _ _             *
//*   __| | ___| | |_ __ _   _ __   ___ | (_) ___ _   _  *
//*  / _` |/ _ \ | __/ _` | | '_ \ / _ \| | |/ __| | | | *
//* | (_| |  __/ | || (_| | | |_) | (_) | | | (__| |_| | *
//*  \__,_|\___|_|\__\__,_| | .__/ \___/|_|_|\___|\__, | *
//*                         |_|                   |___/  *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file delta_policy.hpp
/// \brief The policy which decides whether a HAMT branch is written as a delta.

#ifndef PSTORE_CORE_DELTA_POLICY_HPP
#define PSTORE_CORE_DELTA_POLICY_HPP

#include <cstddef>
#include <cstdint>

namespace pstore {
  namespace index {
    namespace details {

      /// Decides whether a modified branch is written to the store as a branch_delta relative
      /// to the record from which it was copied, or as a full branch record.
      struct delta_policy {
        /// If false, every branch is written as a full record.
        bool enabled = true;
        /// The longest permitted chain of deltas leading to a full record. Bounds the number of
        /// records read to materialise a branch.
        std::uint16_t max_chain = 8;
        /// A delta is written only if its size is no more than this percentage of the size of
        /// the equivalent full record.
        unsigned max_size_percent = 50;
        /// A delta is written only if the total number of values carried by the chain
        /// (including the new delta) is no more than this percentage of the branch's number of
        /// children. Beyond this point, materialising the branch reads more than a full record
        /// would.
        unsigned max_cumulative_percent = 50;

        /// Returns true if a branch should be written as a delta.
        ///
        /// \param num_children  The number of children in the branch being written.
        /// \param num_changed  The number of values that the delta would carry.
        /// \param depth  The chain depth of the delta (1 if its parent is a full record).
        /// \param cumulative  The number of values carried by the chain including this delta.
        [[nodiscard]] bool use_delta (std::size_t num_children, std::size_t num_changed,
                                      std::size_t depth, std::size_t cumulative) const noexcept;
      };

    } // end namespace details
  }   // end namespace index
} // end namespace pstore

#endif // PSTORE_CORE_DELTA_POLICY_HPP
