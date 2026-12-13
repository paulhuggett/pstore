//===- lib/os/thread_posix.cpp --------------------------------------------===//
//*  _   _                        _  *
//* | |_| |__  _ __ ___  __ _  __| | *
//* | __| '_ \| '__/ _ \/ _` |/ _` | *
//* | |_| | | | | |  __/ (_| | (_| | *
//*  \__|_| |_|_|  \___|\__,_|\__,_| *
//*                                  *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file thread_posix.cpp
/// \brief  Implementation of functions to get and set the name of the current thread on POSIX
///   systems.

#include "pstore/os/thread.hpp"

#ifndef _WIN32

// Standard library includes
#  include <algorithm>
#  include <array>
#  include <cerrno>
#  include <system_error>

// OS-specific includes
#  include <pthread.h>
#  include <unistd.h>

#  ifdef PSTORE_HAVE_LINUX_UNISTD_H
#    include <linux/unistd.h>
#  endif
#  ifdef PSTORE_HAVE_SYS_SYSCALL_H
#    include <sys/syscall.h>
#  endif
#  ifdef PSTORE_HAVE_PTHREAD_NP_H
#    include <pthread_np.h>
#  endif

// pstore includes
#  include "pstore/config/config.hpp"
#  include "pstore/support/error.hpp"
#  include "pstore/support/unsigned_cast.hpp"

#  if defined(PSTORE_PTHREAD_GETNAME_NP) || defined(PSTORE_PTHREAD_GET_NAME_NP)
#    define PTHREAD_GETNAME_NP 1
#  endif
#  if defined(PSTORE_PTHREAD_SETNAME_NP_1_ARG) || defined(PSTORE_PTHREAD_SETNAME_NP_2_ARGS) ||     \
    defined(PSTORE_PTHREAD_SETNAME_NP_3_ARGS) || defined(PSTORE_PTHREAD_SET_NAME_NP)
#    define PTHREAD_SETNAME_NP 1
#  endif

#  if !defined(PTHREAD_SETNAME_NP) && !defined(PTHREAD_GETNAME_NP)
#    define USE_FALLBACK 1
#  elif defined(PTHREAD_SETNAME_NP) && defined(PTHREAD_GETNAME_NP)
#    define USE_FALLBACK 0
#  else
#    error "Need to have both or neither set/get name functions"
#  endif

namespace {

#  if USE_FALLBACK
  thread_local char thread_name[name_size];
#  endif

} // end anonymous namespace

namespace pstore {
  namespace threads {

    void set_name (gsl::not_null<gsl::czstring> const name) {
      // pthread support for setting thread names comes in various non-portable forms.
      // Here I'm supporting four versions:
      // - the single argument version used by macOS.
      // - two argument form supported by Linux.
      // - three argument form supported by NetBSD.
      // - the slightly differently named form used in FreeBSD.
      int err = 0;
#  if USE_FALLBACK
      // Copy at most name_size - 1 characters, stopping at the source string's terminating NUL.
      gsl::czstring const src = name.get ();
      *std::copy (src, std::find (src, src + (name_size - 1U), '\0'), thread_name) = '\0';
#  elif defined(PSTORE_PTHREAD_SETNAME_NP_1_ARG)
      err = pthread_setname_np (name);
#  elif defined(PSTORE_PTHREAD_SETNAME_NP_2_ARGS)
      err = pthread_setname_np (pthread_self (), name);
#  elif defined(PSTORE_PTHREAD_SETNAME_NP_3_ARGS)
      err = pthread_setname_np (pthread_self (), name, nullptr);
#  elif defined(PSTORE_PTHREAD_SET_NAME_NP)
      pthread_set_name_np (pthread_self (), name);
#  else
#    error "Don't know how to set the name of the current thread"
#  endif
      if (err != 0) {
        raise (errno_erc{err}, "threads::set_name");
      }
    }

    gsl::czstring get_name (gsl::span<char, name_size> const name /*out*/) {
      auto const length = name.size ();
      if (name.data () == nullptr || length < 1) {
        raise (errno_erc{EINVAL});
      }

      PSTORE_ASSERT (length == name.size_bytes ());
      [[maybe_unused]] auto const length_u = unsigned_cast (length);
      int err = 0;
#  if USE_FALLBACK
      {
        // The output span has a fixed extent of name_size characters. Copy at most name_size - 1
        // characters, stopping at the terminating NUL.
        auto const first = std::begin (thread_name);
        auto const last = std::find (first, first + (name_size - 1U), '\0');
        *std::copy (first, last, name.data ()) = '\0';
      }
#  elif defined(PSTORE_PTHREAD_GETNAME_NP)
      err = pthread_getname_np (pthread_self (), name.data (), length_u);
#  elif defined(PSTORE_PTHREAD_GET_NAME_NP)
      pthread_get_name_np (pthread_self (), name.data (), length_u);
#  else
#    error "Don't know how to get the name of the current thread"
#  endif
      if (err != 0) {
        raise (errno_erc{err}, "threads::get_name");
      }
      name[length - 1] = '\0';
      return name.data ();
    }

  } // end namespace threads
} // end namespace pstore

#endif // !_WIN32
