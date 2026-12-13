//===- unittests/adt/test_small_vector.cpp --------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// These tests were originally part of the peejay project
// (https://github.com/paulhuggett/peejay).
//
//===----------------------------------------------------------------------===//

// GCC's -Wmaybe-uninitialized analysis reports false positives when small_vector's
// std::variant<> is inlined: it diagnoses reads of the (inactive) std::vector<> alternative on paths
// where the variant holds the inline array.
#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#include <gmock/gmock.h>

#include <exception>
#include <numeric>
#include <sstream>

#include "pstore/adt/small_vector.hpp"
#if __cpp_lib_ranges
#  include <ranges>
#endif

using pstore::small_vector;
using testing::ElementsAre;

class copy_ex : public std::domain_error {
public:
  copy_ex ()
          : std::domain_error{"copy"} {}
};
struct copy_throws {
  copy_throws () noexcept = default;
  explicit copy_throws (int v_) noexcept
          : v{v_} {}
  copy_throws (copy_throws const & rhs) {
    if (throws) {
      throw copy_ex{};
    }
    throws = rhs.throws;
    v = rhs.v;
  }
  copy_throws (copy_throws &&) noexcept = default;

  ~copy_throws () noexcept = default;

  copy_throws & operator= (copy_throws const & rhs) {
    if (&rhs != this) {
      if (throws) {
        throw copy_ex{};
      }
      throws = rhs.throws;
      v = rhs.v;
    }
    return *this;
  }
  copy_throws & operator= (copy_throws &&) noexcept = default;

  constexpr bool operator== (copy_throws const & rhs) const noexcept {
    return throws == rhs.throws && v == rhs.v;
  }
  constexpr bool operator!= (copy_throws const & rhs) const noexcept { return !operator== (rhs); }
  constexpr bool operator== (int rhs) const noexcept { return v == rhs; }
  constexpr bool operator!= (int rhs) const noexcept { return !operator== (rhs); }
  /// This member variable is present to defeat a warning that the copy ctor
  /// should be declared with attribute noreturn.
  bool throws = true;
  int v = 0;
};

struct move_ex : public std::domain_error {
  move_ex ()
          : std::domain_error{"move"} {}
};
struct move_throws {
  move_throws () = default;
  explicit move_throws (int v_)
          : v{v_} {}
  move_throws (move_throws const &) noexcept = default;
  // NOLINTNEXTLINE
  move_throws (move_throws && rhs) {
    if (throws) {
      throw move_ex{};
    }
    throws = rhs.throws;
    v = rhs.v;
  }
  ~move_throws () noexcept = default;

  move_throws & operator= (move_throws const &) noexcept = default;
  // NOLINTNEXTLINE
  move_throws & operator= (move_throws && rhs) {
    if (&rhs != this) {
      if (throws) {
        throw move_ex{};
      }
      throws = rhs.throws;
      v = rhs.v;
    }
    return *this;
  }

  bool operator== (move_throws const & rhs) const noexcept {
    return throws == rhs.throws && v == rhs.v;
  }
  bool operator!= (move_throws const & rhs) const noexcept { return !operator== (rhs); }

  /// Much like in the copy_throws class, this member variable is present to
  /// defeat a warning that moves should be declared with attribute noreturn.
  bool throws = true;
  int v = 0;
};

// Check the noexcept attributes on the small_vector ctor/assign members.
// 1/3: int
static_assert (std::is_nothrow_constructible_v<pstore::small_vector<int>>);
static_assert (std::is_nothrow_move_constructible_v<pstore::small_vector<int>>);
static_assert (std::is_nothrow_move_assignable_v<pstore::small_vector<int>>);
// 2/3: copy_thorws
static_assert (std::is_nothrow_constructible_v<pstore::small_vector<copy_throws>>);
static_assert (std::is_nothrow_move_constructible_v<pstore::small_vector<copy_throws>>);
static_assert (std::is_nothrow_move_assignable_v<pstore::small_vector<copy_throws>>);
// 3/3: move_throws
static_assert (std::is_nothrow_constructible_v<pstore::small_vector<move_throws>>);
static_assert (!std::is_nothrow_move_constructible_v<pstore::small_vector<move_throws>>);
static_assert (!std::is_nothrow_move_assignable_v<pstore::small_vector<move_throws>>);

// NOLINTNEXTLINE
TEST (SmallVector, DefaultCtor) {
  pstore::small_vector<int, 8> const b;
  EXPECT_EQ (0U, b.size ()) << "expected the initial size to be number number of stack elements";
  EXPECT_EQ (8U, b.capacity ());
  EXPECT_TRUE (b.empty ());
}

// NOLINTNEXTLINE
TEST (SmallVector, ExplicitCtorLessThanStackBuffer) {
  pstore::small_vector<int, 8> const b (std::size_t{5});
  EXPECT_EQ (5U, b.size ());
  EXPECT_EQ (8U, b.capacity ());
  EXPECT_EQ (5U * sizeof (int), b.size_bytes ());
}

// NOLINTNEXTLINE
TEST (SmallVector, ExplicitCtor0) {
  pstore::small_vector<int, 8> const b (std::size_t{0});
  EXPECT_EQ (0U, b.size ());
  EXPECT_EQ (8U, b.capacity ());
  EXPECT_EQ (0U * sizeof (int), b.size_bytes ());
  EXPECT_TRUE (b.empty ());
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorCountFirstLastFowardIteratorInBody) {
  std::array<int, 4> src{{2, 3, 5, 7}};
  pstore::small_vector<int, 4> const v (std::begin (src), std::end (src));
  EXPECT_THAT (v, ElementsAre (2, 3, 5, 7));
}
// NOLINTNEXTLINE
TEST (SmallVector, CtorCountFirstLastInputIteratorInBody) {
  std::istringstream src ("2 3 5 7");
  pstore::small_vector<int, 4> const v{std::istream_iterator<int>{src},
                                       std::istream_iterator<int>{}};
  EXPECT_THAT (v, ElementsAre (2, 3, 5, 7));
}
// NOLINTNEXTLINE
TEST (SmallVector, CtorCountFirstLastFowardIteratorLarge) {
  std::array<int, 4> src{{2, 3, 5, 7}};
  pstore::small_vector<int, 2> const v (std::begin (src), std::end (src));
  EXPECT_THAT (v, ElementsAre (2, 3, 5, 7));
}
// NOLINTNEXTLINE
TEST (SmallVector, CtorCountFirstLastInputIteratorLarge) {
  std::istringstream src ("2 3 5 7");
  pstore::small_vector<int, 2> const v{std::istream_iterator<int>{src},
                                       std::istream_iterator<int>{}};
  EXPECT_THAT (v, ElementsAre (2, 3, 5, 7));
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorCountValueInBody) {
  pstore::small_vector<int, 4> const v (std::size_t{4}, 23);
  EXPECT_THAT (v, ElementsAre (23, 23, 23, 23));
}
// NOLINTNEXTLINE
TEST (SmallVector, CtorCountValueLarge) {
  pstore::small_vector<int, 4> const v (std::size_t{5}, 23);
  EXPECT_THAT (v, ElementsAre (23, 23, 23, 23, 23));
}

// NOLINTNEXTLINE
TEST (SmallVector, ExplicitCtorGreaterThanStackBuffer) {
  pstore::small_vector<int, 8> const b (std::size_t{10});
  EXPECT_EQ (10U, b.size ());
  EXPECT_EQ (10U, b.capacity ());
  EXPECT_EQ (10 * sizeof (int), b.size_bytes ());
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorInitializerList) {
  pstore::small_vector<int, 8> const b{1, 2, 3};
  EXPECT_EQ (3U, b.size ());
  EXPECT_EQ (8U, b.capacity ());
  EXPECT_THAT (b, ::testing::ElementsAre (1, 2, 3));
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorInitializerList2) {
  pstore::small_vector<int, 2> const b{1, 2, 3, 4};
  EXPECT_THAT (b, ::testing::ElementsAre (1, 2, 3, 4));
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorCopy) {
  pstore::small_vector<int, 3> const b{3, 5};
  // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
  pstore::small_vector<int, 2> const c = b;
  EXPECT_EQ (2U, c.size ());
  EXPECT_THAT (c, ElementsAre (3, 5));
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorCopy2) {
  pstore::small_vector<int, 3> const b{3, 5, 7, 11, 13};
  // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
  pstore::small_vector<int, 3> c = b;
  EXPECT_EQ (5U, c.size ());
  EXPECT_THAT (c, ElementsAre (3, 5, 7, 11, 13));
}

// NOLINTNEXTLINE
TEST (SmallVector, CtorCopyLargeToSmall) {
  // The first of these vectors has too few in-body elements to accommodate its
  // members and therefore uses a large buffer. It is assigned to a vector
  // which _can_ hold those elements in-body.
  pstore::small_vector<int, 3> const b{3, 5, 7, 11, 13};
  pstore::small_vector<int, 5> c = b;
  EXPECT_EQ (5U, c.size ());
  EXPECT_THAT (c, ElementsAre (3, 5, 7, 11, 13));
}

// NOLINTNEXTLINE
TEST (SmallVector, AssignLargeToLarge) {
  // The first of these vectors has too few in-body elements to accommodate its
  // members and therefore uses a large buffer. It is assigned to a vector
  // which _can_ hold those elements in-body.
  pstore::small_vector<int, 3> const b{3, 5, 7, 11, 13};
  pstore::small_vector<int, 2> c{17, 19, 23};
  c = b;
  EXPECT_EQ (5U, c.size ());
  EXPECT_THAT (c, ElementsAre (3, 5, 7, 11, 13));
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveAssignLargeToLarge) {
  // The first of these vectors has too few in-body elements to accommodate its
  // members and therefore uses a large buffer. It is assigned to a vector
  // which _can_ hold those elements in-body.
  pstore::small_vector<int, 3> b{3, 5, 7, 11, 13};
  pstore::small_vector<int, 2> c{17, 19, 23};
  c = std::move (b);
  EXPECT_EQ (5U, c.size ());
  EXPECT_THAT (c, ElementsAre (3, 5, 7, 11, 13));
}

// NOLINTNEXTLINE
TEST (SmallVector, CopyCtorThrowsSmallToSmall) {
  using sv = pstore::small_vector<copy_throws, 2>;
  sv b;
  b.emplace_back (3);
  b.emplace_back (5);
  // NOLINTNEXTLINE
  EXPECT_THROW ({ sv c = b; }, copy_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, CopyAssignThrowsSmallToSmall) {
  pstore::small_vector<copy_throws, 1> b{1};
  pstore::small_vector<copy_throws, 2> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (b), copy_ex);
  EXPECT_EQ (b.size (), 1);
  EXPECT_EQ (c.size (), 0);
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveCtorThrowsSmallToSmall) {
  using sv = pstore::small_vector<move_throws, 2>;
  sv b;
  b.emplace_back (3);
  b.emplace_back (5);
  // NOLINTNEXTLINE
  EXPECT_THROW ({ sv c = std::move (b); }, move_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveAssignThrowsSmallToSmall) {
  pstore::small_vector<move_throws, 1> b{1};
  pstore::small_vector<move_throws, 2> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (std::move (b)), move_ex);
  EXPECT_EQ (c.size (), 0);
}

// NOLINTNEXTLINE
TEST (SmallVector, CopyCtorThrowsLargeToSmall) {
  pstore::small_vector<copy_throws, 1> b;
  b.emplace_back (3);
  b.emplace_back (5);
  // We'll copy two elements from b's large array to the small container of an
  // instance of 'svs'.
  using svs = pstore::small_vector<copy_throws, 3>;
  // NOLINTNEXTLINE
  EXPECT_THROW ({ svs c = b; }, copy_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, CopyAssignThrowsLargeToSmall) {
  pstore::small_vector<copy_throws, 1> b{2};
  pstore::small_vector<copy_throws, 2> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (b), copy_ex);
  EXPECT_EQ (b.size (), 2);
  EXPECT_EQ (c.size (), 0);
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveCtorThrowsLargeToSmall) {
  pstore::small_vector<move_throws, 1> b;
  b.reserve (2);
  b.emplace_back (3);
  b.emplace_back (5);
  // We'll move two elements from b's large array to the small container of an
  // instance of 'svs'.
  using svs = pstore::small_vector<move_throws, 3>;
  // NOLINTNEXTLINE
  EXPECT_THROW ({ svs c = std::move (b); }, move_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveAssignThrowsLargeToSmall) {
  pstore::small_vector<move_throws, 1> b{2};
  pstore::small_vector<move_throws, 2> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (std::move (b)), move_ex);
  EXPECT_EQ (c.size (), 0);
}

// NOLINTNEXTLINE
TEST (SmallVector, CopyCtorThrowsSmallToLarge) {
  pstore::small_vector<copy_throws, 2> b;
  b.emplace_back (3);
  b.emplace_back (5);
  // We'll copy two elements from b's small array to the large container of an
  // instance of 'svs'.
  using svl = pstore::small_vector<copy_throws, 1>;
  // NOLINTNEXTLINE
  EXPECT_THROW ({ svl c = b; }, copy_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, CopyAssignThrowsSmallToLarge) {
  pstore::small_vector<copy_throws, 2> b{2};
  pstore::small_vector<copy_throws, 1> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (b), copy_ex);
  EXPECT_EQ (b.size (), 2);
  EXPECT_EQ (c.size (), 0);
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveCtorThrowsSmallToLarge) {
  pstore::small_vector<move_throws, 2> b;
  b.emplace_back (3);
  b.emplace_back (5);
  // We'll move two elements from b's large array to the small container of an
  // instance of 'svs'.
  using svs = pstore::small_vector<move_throws, 1>;
  // NOLINTNEXTLINE
  EXPECT_THROW ({ svs c = std::move (b); }, move_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveAssignThrowsSmallToLarge) {
  pstore::small_vector<move_throws, 2> b{2};
  pstore::small_vector<move_throws, 1> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (std::move (b)), move_ex);
  EXPECT_EQ (c.size (), 0);
}

// NOLINTNEXTLINE
TEST (SmallVector, CopyCtorThrowsLargeToLarge) {
  pstore::small_vector<copy_throws, 2> b;
  // Reserve to avoid a possible move operation during vector resize.
  b.reserve (3);
  b.emplace_back (3);
  b.emplace_back (5);
  b.emplace_back (7);
  using svl = pstore::small_vector<copy_throws, 1>;
  // We'll copy two elements from b's large array to the large container of an
  // instance of 'svl'.
  // NOLINTNEXTLINE
  EXPECT_THROW ({ svl c{b}; }, copy_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, CopyAssignThrowsLargeToLarge) {
  pstore::small_vector<copy_throws, 2> b{3};
  pstore::small_vector<copy_throws, 1> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (b), copy_ex);
  EXPECT_EQ (b.size (), 3);
  EXPECT_EQ (c.size (), 0);
}

// NOLINTNEXTLINE
TEST (SmallVector, CopyMoveAssignSmallToLarge) {
  pstore::small_vector<copy_throws, 2> b{};
  b.reserve (2);
  b.emplace_back (3);
  b.emplace_back (5);
  pstore::small_vector<copy_throws, 1> c;
  // NOLINTNEXTLINE
  EXPECT_NO_THROW (c.operator= (std::move (b)));
  EXPECT_THAT (c, testing::ElementsAre (3, 5));
}
// NOLINTNEXTLINE
TEST (SmallVector, CopyMoveAssignLargeToLarge) {
  pstore::small_vector<copy_throws, 2> b{};
  b.reserve (3);
  b.emplace_back (3);
  b.emplace_back (5);
  b.emplace_back (7);
  pstore::small_vector<copy_throws, 1> c{2};
  // NOLINTNEXTLINE
  EXPECT_NO_THROW (c.operator= (std::move (b)));
  EXPECT_THAT (c, testing::ElementsAre (3, 5, 7));
}

// NOLINTNEXTLINE
TEST (SmallVector, MoveCtorThrowsLargeToLarge) {
  using svl = pstore::small_vector<copy_throws, 1>;
  svl b;
  b.reserve (2);
  b.emplace_back (3);
  b.emplace_back (5);
  /// The large-to-large move operation is unusual in that we can simply move
  /// the underlying vector instance rather than moving the individual
  /// instances.
  // NOLINTNEXTLINE
  EXPECT_NO_THROW ({ svl c = std::move (b); });
}
// NOLINTNEXTLINE
TEST (SmallVector, MoveAssignThrowsLargeToLarge) {
  pstore::small_vector<move_throws, 2> b{3};
  pstore::small_vector<move_throws, 1> c;
  // NOLINTNEXTLINE
  EXPECT_THROW (c.operator= (std::move (b)), move_ex);
  EXPECT_EQ (c.size (), 0);
}

// NOLINTNEXTLINE
TEST (SmallVector, MoveCtor) {
  pstore::small_vector<int, 4> a (std::size_t{4});
  std::iota (a.begin (), a.end (), 0); // fill with increasing values
  pstore::small_vector<int, 3> const b (std::move (a));

  EXPECT_THAT (b, ElementsAre (0, 1, 2, 3));
}

// NOLINTNEXTLINE
TEST (SmallVector, MoveCtorLargeToLarge) {
  pstore::small_vector<int, 3> a (std::size_t{4});
  std::iota (a.begin (), a.end (), 0); // fill with increasing values
  pstore::small_vector<int, 2> const b (std::move (a));

  EXPECT_THAT (b, ElementsAre (0, 1, 2, 3));
}

// NOLINTNEXTLINE
TEST (SmallVector, AssignInitializerList) {
  pstore::small_vector<int, 3> b{1, 2, 3};
  b.assign ({4, 5, 6, 7});
  EXPECT_THAT (b, ElementsAre (4, 5, 6, 7));
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignLargeInitializerList) {
  pstore::small_vector<int, 3> b{1, 2, 3, 4};
  b.assign ({5, 6, 7, 8});
  EXPECT_THAT (b, ElementsAre (5, 6, 7, 8));
}

// NOLINTNEXTLINE
TEST (SmallVector, OperatorEqCopy) {
  pstore::small_vector<int, 3> const b{5, 7};
  pstore::small_vector<int, 3> c;
  c = b;
  EXPECT_THAT (c, ElementsAre (5, 7));
}

// NOLINTNEXTLINE
TEST (SmallVector, AssignCountLargeContainerToLarger) {
  small_vector<int, 2> b (std::size_t{4});
  int const v = 7;
  b.assign (std::size_t{5}, v);
  EXPECT_THAT (b, ElementsAre (7, 7, 7, 7, 7));
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignCountLarger) {
  small_vector<int, 3> b{1};
  int const v = 7;
  b.assign (std::size_t{5}, v);
  EXPECT_THAT (b, ElementsAre (7, 7, 7, 7, 7));
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignCountLargerThrows) {
  small_vector<copy_throws, 3> b{1};
  copy_throws const v;
  // NOLINTNEXTLINE
  EXPECT_THROW (b.assign (std::size_t{5}, v), copy_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignCountSmallerThrows) {
  small_vector<copy_throws, 3> b{3};
  copy_throws const v{7};
  // NOLINTNEXTLINE
  EXPECT_THROW (b.assign (std::size_t{2}, v), copy_ex);
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignCountSmaller) {
  small_vector<int, 3> b{1, 3};
  int const v = 7;
  b.assign (std::size_t{1}, v);
  EXPECT_THAT (b, ElementsAre (7));
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignCountUnchanged) {
  small_vector<int, 3> b{1, 3};
  int const v = 5;
  b.assign (std::size_t{2}, v);
  EXPECT_THAT (b, ElementsAre (5, 5));
}
// NOLINTNEXTLINE
TEST (SmallVector, AssignCountZero) {
  small_vector<int, 3> b{1, 3};
  using size_type = decltype (b)::size_type;
  int const v = 7;
  b.assign (size_type{0}, v);
  EXPECT_THAT (b, ElementsAre ());
}

// NOLINTNEXTLINE
TEST (SmallVector, SizeAfterResizeLarger) {
  pstore::small_vector<int, 4> b (std::size_t{4});
  std::size_t const size{10};
  b.resize (size);
  EXPECT_EQ (size, b.size ());
  EXPECT_GE (size, b.capacity ()) << "expected capacity to be at least " << size
                                  << " (the container size)";
}

// NOLINTNEXTLINE
TEST (SmallVector, ResizeLargeToLarge) {
  pstore::small_vector<int, 2> b (std::size_t{4});
  EXPECT_GE (b.capacity (), b.size ()) << "expected capacity to be at least 4 (the container size)";
  constexpr auto size = std::size_t{5};
  b.resize (size);
  EXPECT_EQ (b.size (), size);
  EXPECT_GE (b.capacity (), size) << "expected capacity to be at least " << size
                                  << " (the container size)";
}

// NOLINTNEXTLINE
TEST (SmallVector, ContentsAfterResizeLarger) {
  constexpr auto orig_size = std::size_t{8};
  constexpr auto new_size = std::size_t{10};

  pstore::small_vector<int, orig_size> b (orig_size);
  std::iota (std::begin (b), std::end (b), 37);
  b.resize (new_size);
  ASSERT_EQ (b.size (), new_size);

  std::vector<int> actual;
  std::copy_n (std::begin (b), orig_size, std::back_inserter (actual));
  EXPECT_THAT (actual, ::testing::ElementsAre (37, 38, 39, 40, 41, 42, 43, 44));
}

// NOLINTNEXTLINE
TEST (SmallVector, SizeAfterResizeSmaller) {
  pstore::small_vector<int, 8> b (std::size_t{8});
  b.resize (5);
  EXPECT_EQ (5U, b.size ());
  EXPECT_EQ (8U, b.capacity ());
  EXPECT_FALSE (b.empty ());
}

// NOLINTNEXTLINE
TEST (SmallVector, SizeAfterResize0) {
  pstore::small_vector<int, 8> b (std::size_t{8});
  b.resize (0);
  EXPECT_EQ (0U, b.size ());
  EXPECT_EQ (8U, b.capacity ());
  EXPECT_TRUE (b.empty ());
}

// NOLINTNEXTLINE
TEST (SmallVector, DataAndConstDataMatch) {
  pstore::small_vector<int, 8> b (std::size_t{8});
  auto const * const bconst = &b;
  EXPECT_EQ (bconst->data (), b.data ());
}

// NOLINTNEXTLINE
TEST (SmallVector, At) {
  pstore::small_vector<int, 1> a{3};
  EXPECT_EQ (a.at (0), 3);
  // NOLINTNEXTLINE
  EXPECT_THROW (a.at (1), std::out_of_range);
  a.push_back (4);
  EXPECT_EQ (a.at (0), 3);
  EXPECT_EQ (a.at (1), 4);
  // NOLINTNEXTLINE
  EXPECT_THROW (a.at (2), std::out_of_range);
}

// NOLINTNEXTLINE
TEST (SmallVector, IteratorNonConst) {
  pstore::small_vector<int, 4> buffer (std::size_t{4});

  // I populate the buffer manually here to ensure coverage of basic iterator
  // operations, but use std::iota() elsewhere to keep the tests simple.
  int value = 42;
  // NOLINTNEXTLINE (modernize-loop-convert)
  for (decltype (buffer)::iterator it = buffer.begin (), end = buffer.end (); it != end; ++it) {
    *it = value++;
  }

  {
    // Manually copy the contents of the buffer to a new vector.
    std::vector<int> actual;
    // NOLINTNEXTLINE (modernize-loop-convert)
    for (decltype (buffer)::iterator it = buffer.begin (), end = buffer.end (); it != end; ++it) {
      actual.push_back (*it);
    }
    EXPECT_THAT (actual, ::testing::ElementsAre (42, 43, 44, 45));
  }
}

// NOLINTNEXTLINE
TEST (SmallVector, IteratorConstFromNonConstContainer) {
  pstore::small_vector<int, 4> buffer (std::size_t{4});
  std::iota (buffer.begin (), buffer.end (), 42);

  {
    // Manually copy the contents of the buffer to a new vector but use a
    /// const iterator to do it this time.
    std::vector<int> actual;
    // NOLINTNEXTLINE(modernize-loop-convert)
    for (decltype (buffer)::const_iterator it = buffer.cbegin (), end = buffer.cend (); it != end;
         ++it) {
      actual.push_back (*it);
    }
    EXPECT_THAT (actual, ::testing::ElementsAre (42, 43, 44, 45));
  }
}

// NOLINTNEXTLINE
TEST (SmallVector, IteratorConstIteratorFromConstContainer) {
  pstore::small_vector<int, 4> buffer (std::size_t{4});
  std::iota (buffer.begin (), buffer.end (), 42);

  auto const & cbuffer = buffer;
  std::vector<int> const actual (cbuffer.begin (), cbuffer.end ());
  EXPECT_THAT (actual, ::testing::ElementsAre (42, 43, 44, 45));
}

// NOLINTNEXTLINE
TEST (SmallVector, IteratorNonConstReverse) {
  pstore::small_vector<int, 4> buffer (std::size_t{4});
  std::iota (buffer.begin (), buffer.end (), 42);

  {
    std::vector<int> const actual (buffer.rbegin (), buffer.rend ());
    EXPECT_THAT (actual, ::testing::ElementsAre (45, 44, 43, 42));
  }
  {
    std::vector<int> const actual (buffer.rcbegin (), buffer.rcend ());
    EXPECT_THAT (actual, ::testing::ElementsAre (45, 44, 43, 42));
  }
}

// NOLINTNEXTLINE
TEST (SmallVector, IteratorConstReverse) {
  // Wrap the buffer construction code in a lambda to hide the non-const
  // small_vector instance.
  auto const & cbuffer = [] () {
    pstore::small_vector<int, 4> buffer (std::size_t{4});
    std::iota (std::begin (buffer), std::end (buffer),
               42); // fill with increasing values
    return buffer;
  }();

  std::vector<int> const actual (cbuffer.rbegin (), cbuffer.rend ());
  EXPECT_THAT (actual, ::testing::ElementsAre (45, 44, 43, 42));
}

// NOLINTNEXTLINE
TEST (SmallVector, ElementAccess) {
  pstore::small_vector<int, 4> buffer (std::size_t{4});
  int count = 42;
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (std::size_t index = 0, end = buffer.size (); index != end; ++index) {
    buffer[index] = count++;
  }

  std::array<int, 4> const expected{{42, 43, 44, 45}};
  EXPECT_TRUE (std::equal (std::begin (buffer), std::end (buffer), std::begin (expected)));
}

// NOLINTNEXTLINE
TEST (SmallVector, MoveSmall) {
  pstore::small_vector<int, 4> a (std::size_t{3});
  pstore::small_vector<int, 4> b (std::size_t{4});
  std::fill (std::begin (a), std::end (a), 0);
  std::fill (std::begin (b), std::end (b), 73);

  a = std::move (b);
  EXPECT_THAT (a, ElementsAre (73, 73, 73, 73));
}

// NOLINTNEXTLINE
TEST (SmallVector, MoveLarge) {
  // The two containers start out with different sizes; one uses the small
  // buffer, the other, large.
  pstore::small_vector<int, 3> a (std::size_t{0});
  pstore::small_vector<int, 3> b (std::size_t{4});
  std::fill (std::begin (a), std::end (a), 0);
  std::fill (std::begin (b), std::end (b), 73);

  a = std::move (b);
  EXPECT_THAT (a, ElementsAre (73, 73, 73, 73));
}

// NOLINTNEXTLINE
TEST (SmallVector, Clear) {
  // The two containers start out with different sizes; one uses the small
  // buffer, the other, large.
  pstore::small_vector<int> a (std::size_t{4});
  EXPECT_EQ (4U, a.size ());
  a.clear ();
  EXPECT_EQ (0U, a.size ());
}

// NOLINTNEXTLINE
TEST (SmallVector, PushBack) {
  using ::testing::ElementsAre;
  pstore::small_vector<int, 2> a;
  a.push_back (1);
  EXPECT_THAT (a, ElementsAre (1));
  a.push_back (2);
  EXPECT_THAT (a, ElementsAre (1, 2));
  a.push_back (3);
  EXPECT_THAT (a, ElementsAre (1, 2, 3));
  a.push_back (4);
  EXPECT_THAT (a, ElementsAre (1, 2, 3, 4));
}

// NOLINTNEXTLINE
TEST (SmallVector, EmplaceBack) {
  using ::testing::ElementsAre;
  pstore::small_vector<int, 2> a;
  a.emplace_back (1);
  EXPECT_THAT (a, ElementsAre (1));
  a.emplace_back (2);
  EXPECT_THAT (a, ElementsAre (1, 2));
  a.emplace_back (3);
  EXPECT_THAT (a, ElementsAre (1, 2, 3));
  a.emplace_back (4);
  EXPECT_THAT (a, ElementsAre (1, 2, 3, 4));
}

// NOLINTNEXTLINE
TEST (SmallVector, Front) {
  pstore::small_vector<int, 1> a;
  a.push_back (1);
  EXPECT_EQ (a.front (), 1);
  a.push_back (2);
  EXPECT_EQ (a.front (), 1);
  a.insert (a.begin (), 1, 3);
  EXPECT_EQ (a.front (), 3);
}
// NOLINTNEXTLINE
TEST (SmallVector, Back) {
  pstore::small_vector<int, 1> a;
  a.push_back (1);
  EXPECT_EQ (a.back (), 1);
  a.push_back (2);
  EXPECT_EQ (a.back (), 2);
}

// NOLINTNEXTLINE
TEST (SmallVector, AppendIteratorRange) {
  pstore::small_vector<int, 4> a (std::size_t{4});
  std::iota (std::begin (a), std::end (a), 0);

  std::array<int, 4> extra{};
  std::iota (std::begin (extra), std::end (extra), 100);

  a.append (std::begin (extra), std::end (extra));

  EXPECT_THAT (a, ::testing::ElementsAre (0, 1, 2, 3, 100, 101, 102, 103));
}

// NOLINTNEXTLINE
TEST (SmallVector, CapacityReserve) {
  pstore::small_vector<int, 4> a;
  EXPECT_EQ (a.capacity (), 4U);
  a.reserve (1U);
  EXPECT_EQ (a.capacity (), 4U);
  a.reserve (10U);
  EXPECT_EQ (a.capacity (), 10U);
  a.reserve (1U);
  EXPECT_EQ (a.capacity (), 10U);
}

// NOLINTNEXTLINE
TEST (SmallVector, PopBack) {
  pstore::small_vector<int, 2> a{1, 2};
  a.pop_back ();
  EXPECT_THAT (a, testing::ElementsAre (1));
  a.pop_back ();
  EXPECT_TRUE (a.empty ());

  pstore::small_vector<int, 2> b{1, 2, 3};
  b.pop_back ();
  EXPECT_THAT (b, testing::ElementsAre (1, 2));
  b.pop_back ();
  EXPECT_THAT (b, testing::ElementsAre (1));
  b.pop_back ();
  EXPECT_TRUE (b.empty ());
}

#if __cpp_lib_ranges
// Verify that we can use small_vector<> with ranges algorithms.
// NOLINTNEXTLINE
TEST (SmallVector, RangeReverse) {
  pstore::small_vector<int, 3> sv{1, 2, 3};
  std::ranges::reverse (sv);
  EXPECT_THAT (sv, testing::ElementsAre (3, 2, 1));
}
#endif

template <typename TypeParam>
class SmallVectorErase : public testing::Test {};

using Sizes =
  testing::Types<std::integral_constant<std::size_t, 2>, std::integral_constant<std::size_t, 3>,
                 std::integral_constant<std::size_t, 4>>;
TYPED_TEST_SUITE (SmallVectorErase, Sizes, );

// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, SinglePos) {
  pstore::small_vector<int, TypeParam::value> v{1, 2, 3};
  auto const l1 = v.erase (v.cbegin ());
  EXPECT_EQ (l1, v.begin ());
  EXPECT_THAT (v, testing::ElementsAre (2, 3));
  auto const l2 = v.erase (v.cbegin ());
  EXPECT_EQ (l2, v.begin ());
  EXPECT_THAT (v, testing::ElementsAre (3));
  auto const l3 = v.erase (v.cbegin ());
  EXPECT_EQ (l3, v.begin ());
  EXPECT_TRUE (v.empty ());
}
// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, SingleSecondElement) {
  pstore::small_vector<int, TypeParam::value> v{1, 2, 3};
  auto const last = v.erase (v.begin () + 1);
  EXPECT_EQ (last, v.begin () + 1);
  EXPECT_THAT (v, testing::ElementsAre (1, 3));
}
// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, SingleFinalElement) {
  pstore::small_vector<int, TypeParam::value> v{1, 2, 3};
  auto const last = v.erase (v.begin () + 2);
  EXPECT_EQ (last, v.begin () + 2);
  EXPECT_THAT (v, testing::ElementsAre (1, 2));
}
// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, RangeAll) {
  pstore::small_vector<int, TypeParam::value> a{1, 2, 3};
  auto const last = a.erase (a.begin (), a.end ());
  EXPECT_EQ (last, a.end ());
  EXPECT_TRUE (a.empty ());
}
// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, RangeFirstTwo) {
  pstore::small_vector<int, TypeParam::value> b{1, 2, 3};
  auto const first = b.begin ();
  auto const last = b.erase (first, first + 2);
  EXPECT_EQ (last, first);
  EXPECT_THAT (b, testing::ElementsAre (3));
}
// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, RangeFirstOnly) {
  pstore::small_vector<int, TypeParam::value> b{1, 2, 3};
  auto const first = b.begin ();
  auto const last = b.erase (first, first + 1);
  EXPECT_EQ (last, first);
  EXPECT_THAT (b, testing::ElementsAre (2, 3));
}
// NOLINTNEXTLINE
TYPED_TEST (SmallVectorErase, RangeSecondToEnd) {
  pstore::small_vector<int, TypeParam::value> b{1, 2, 3};
  auto const first = b.begin () + 1;
  auto const last = b.erase (first, b.end ());
  EXPECT_EQ (last, first);
  EXPECT_THAT (b, testing::ElementsAre (1));
}

struct throws_on_cast_to_int {
  class ex : public std::runtime_error {
  public:
    ex ()
            : std::runtime_error{"test exception"} {}
  };
  // NOLINTNEXTLINE(hicpp-explicit-conversions, google-explicit-constructor)
  [[noreturn]] operator int () const { throw ex{}; }
};

// NOLINTNEXTLINE
TEST (SmallVector, VariantIsValuelessByException) {
  pstore::small_vector<int, 4> sv{1, 2, 3, 4};
  EXPECT_EQ (sv.size (), sv.body_elements ()) << "The 'small' container is full";
  // During the switch from 'small' to 'large', we will throw an exception
  // from the object being inserted. Ensure that the container state remains
  // valid in this case.
  // NOLINTNEXTLINE
  EXPECT_THROW (sv.emplace_back (throws_on_cast_to_int{}), throws_on_cast_to_int::ex);
  EXPECT_THAT (sv, testing::ElementsAre (1, 2, 3, 4));
}

// NOLINTNEXTLINE
TEST (SmallVector, Insert1AtSecondIndex) {
  pstore::small_vector<int, 8> v{1, 2, 3};
  auto const x = 4;
  v.insert (v.begin () + 1, 1, x);
  EXPECT_THAT (v, testing::ElementsAre (1, 4, 2, 3));
}
// NOLINTNEXTLINE
TEST (SmallVector, InsertN) {
  pstore::small_vector<int, 8> v{1, 2};
  auto const x = 3;
  v.insert (v.begin () + 1, 3, x); // insert 3 copies of 'x' at [1].
  EXPECT_THAT (v, testing::ElementsAre (1, 3, 3, 3, 2));
}
// NOLINTNEXTLINE
TEST (SmallVector, InsertNAtEnd) {
  pstore::small_vector<int, 8> v{1, 2};

  auto const x = 3;
  v.insert (v.end (), 3, x); // append 3 copies of 'x'.
  EXPECT_THAT (v, testing::ElementsAre (1, 2, 3, 3, 3));
}
