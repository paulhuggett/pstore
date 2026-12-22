//===- bindings/nodejs/src/database.hpp -------------------*- mode: C++ -*-===//
//*      _       _        _                     *
//*   __| | __ _| |_ __ _| |__   __ _ ___  ___  *
//*  / _` |/ _` | __/ _` | '_ \ / _` / __|/ _ \ *
//* | (_| | (_| | || (_| | |_) | (_| \__ \  __/ *
//*  \__,_|\__,_|\__\__,_|_.__/ \__,_|___/\___| *
//*                                             *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file database.hpp
/// \brief The classes which are exposed to JavaScript by the Node.js bindings.
///
/// The bindings are compiled with NODE_ADDON_API_CPP_EXCEPTIONS_ALL defined, so an exception
/// which leaves one of the member functions called by JavaScript is rethrown as a JavaScript
/// error.

#ifndef PSTORE_BINDINGS_NODEJS_DATABASE_HPP
#define PSTORE_BINDINGS_NODEJS_DATABASE_HPP

#include <cstdint>
#include <memory>

#include <napi.h>

#include "pstore/core/database.hpp"
#include "pstore/core/hamt_map.hpp"
#include "pstore/core/index_types.hpp"

namespace pstore_nodejs {

  /// A read-only connection to a pstore database.
  class database final : public Napi::ObjectWrap<database> {
  public:
    explicit database (Napi::CallbackInfo const & info);
    static Napi::Function define (Napi::Env env);

  private:
    // get(addr,size)/get(extent)
    // Returns a buffer containing the data at the extent given by addr,size.
    Napi::Value get (Napi::CallbackInfo const & info);
    // id()
    // Returns the database UUID.
    Napi::Value id (Napi::CallbackInfo const & info);
    // index(name[,create])
    // Returns the named index. If the index does not yet exist and 'create' is
    // true or missing then an empty index is returned; if 'create' is false, null
    // is returned.
    Napi::Value index (Napi::CallbackInfo const & info);
    // path()
    // Returns the path of the database store file.
    Napi::Value path (Napi::CallbackInfo const & info);
    // revision()
    // Returns the revision to which the database is currently synced.
    Napi::Value revision (Napi::CallbackInfo const & info);
    // size()
    // Returns the logical size in bytes of the database store file. Note that,
    // on some platforms, this may be less than the physical size of the file.
    Napi::Value size (Napi::CallbackInfo const & info);
    // sync(rev)
    // Switches to revision number 'rev' (or the most recent revision if 'rev' is
    // -1). Returns the resulting revision number.
    Napi::Value sync (Napi::CallbackInfo const & info);

    std::shared_ptr<pstore::database> db_;
  };

  /// An iterable collection of the [key, extent] pairs in the database's "write" index.
  class write_index final : public Napi::ObjectWrap<write_index> {
  public:
    using index_type = pstore::index::write_index;
    /// The values from which an instance is constructed.
    struct init {
      std::shared_ptr<pstore::database> db;
      std::shared_ptr<index_type> index;
    };

    explicit write_index (Napi::CallbackInfo const & info);
    static Napi::Function define (Napi::Env env);
    static Napi::Value new_instance (Napi::Env env, init state);

  private:
    // Returns the number of entries in the index.
    Napi::Value size (Napi::CallbackInfo const & info);
    // The implementation of [Symbol.iterator]().
    Napi::Value iterator (Napi::CallbackInfo const & info);

    init state_;
  };

  /// An implementation of the JavaScript iterator protocol for write_index.
  class index_iterator final : public Napi::ObjectWrap<index_iterator> {
  public:
    explicit index_iterator (Napi::CallbackInfo const & info);
    static Napi::Function define (Napi::Env env);
    static Napi::Value new_instance (Napi::Env env, write_index::init state);

  private:
    // Returns an object conforming to the IteratorResult interface.
    Napi::Value next (Napi::CallbackInfo const & info);

    write_index::init state_;
    write_index::index_type::iterator pos_;
    write_index::index_type::iterator end_;
  };

} // end namespace pstore_nodejs

#endif // PSTORE_BINDINGS_NODEJS_DATABASE_HPP
