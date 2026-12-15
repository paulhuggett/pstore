//===- include/pstore/support/portab.hpp ------------------*- mode: C++ -*-===//
//*                   _        _      *
//*  _ __   ___  _ __| |_ __ _| |__   *
//* | '_ \ / _ \| '__| __/ _` | '_ \  *
//* | |_) | (_) | |  | || (_| | |_) | *
//* | .__/ \___/|_|   \__\__,_|_.__/  *
//* |_|                               *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef PSTORE_SUPPORT_PORTAB_HPP
#define PSTORE_SUPPORT_PORTAB_HPP

#include <type_traits>
#include <version>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <Windows.h>
#endif // _WIN32

#include "pstore/config/config.hpp"

#ifdef PSTORE_EXCEPTIONS
#  define PSTORE_TRY try
#  define PSTORE_CATCH(x, code) catch (x) code
#else
#  define PSTORE_TRY
#  define PSTORE_CATCH(x, code)
#endif

namespace pstore {

  template <typename Function>
  void no_ex_escape (Function fn) {
    // Just call fn and catch any exception it may throw.
    // clang-format off
    PSTORE_TRY {
      fn ();
    }
    PSTORE_CATCH (..., {
      //! OCLINT(PH - don't warn about an empty catch)
    })
    // clang-format on
  }

} // end namespace pstore

/// PSTORE_CPP_RTTI: Defined if RTTI is enabled.
#ifdef __cpp_rtti
#  define PSTORE_CPP_RTTI __cpp_rtti
#elif defined(_MSC_VER) && defined(_CPPRTTI)
#  define PSTORE_CPP_RTTI 199711
#else
#  undef PSTORE_CPP_RTTI
#endif

#ifndef __has_builtin
#  define __has_builtin(x) 0
#endif

/// A function-like feature checking macro that is a wrapper around
/// `__has_attribute`, which is defined by GCC 5+ and Clang and evaluates to a
/// nonzero constant integer if the attribute is supported or 0 if not.
/// It evaluates to zero if `__has_attribute` is not defined by the compiler.
#ifdef __has_attribute
#  define PSTORE_HAS_ATTRIBUTE(x) __has_attribute (x)
#else
#  define PSTORE_HAS_ATTRIBUTE(x) false
#endif

/// A macro which is a wrapper around __builtin_expect() which is available with both GCC and Clang
/// to tell the compiler whether a particular branch is likely to be taken.
#if __has_builtin(__builtin_expect)
#  define PSTORE_LIKELY(expr) __builtin_expect ((expr), true)
#  define PSTORE_UNLIKELY(expr) __builtin_expect ((expr), false)
#else
#  define PSTORE_LIKELY(expr) (expr)
#  define PSTORE_UNLIKELY(expr) (expr)
#endif


#ifdef _WIN32
#  ifdef min
#    undef min
#  endif
#  ifdef max
#    undef max
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#endif

/// PSTORE_REQUIRES_LOCK_HELD - Declares that the caller of a function must hold the lock \p x
/// when the function is called. Precede both the declaration and the definition with it.
///
/// With MSVC this is SAL's _Requires_lock_held_, which is checked by /analyze (PREfast). It
/// has no equivalent for other compilers: Clang's requires_capability() attribute only
/// accepts types annotated as capabilities, which std::unique_lock<> is not.
#if defined(_MSC_VER)
#  include <sal.h>
#  define PSTORE_REQUIRES_LOCK_HELD(x) _Requires_lock_held_ (x)
#else
#  define PSTORE_REQUIRES_LOCK_HELD(x)
#endif


// Use of the _Nonnull/_Nullable keywords draws an warning from clang ("Type nullability specifier
// is a Clang extention") which the LLVM build does not suppress.
#if defined(PSTORE_HAVE_NONNULL_KEYWORD)
#  define PSTORE_NONNULL _Nonnull
#else
#  define PSTORE_NONNULL
#endif
#if defined(PSTORE_HAVE_NULLABLE_KEYWORD)
#  define PSTORE_NULLABLE _Nullable
#else
#  define PSTORE_NULLABLE
#endif

#ifdef _WIN32
using ssize_t = SSIZE_T;
#endif

#endif // PSTORE_SUPPORT_PORTAB_HPP
