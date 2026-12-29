//===- bindings/nodejs/src/database.cpp -----------------------------------===//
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
/// \file database.cpp

#include "database.hpp"

#include <cmath>
#include <string>
#include <utility>

namespace {

  /// Per-environment data. Node.js may load the add-on more than once in a single process (when
  /// worker threads are used, for example) and constructors can't be shared between the instances.
  struct constructors {
    Napi::FunctionReference write_index;
    Napi::FunctionReference index_iterator;
  };

  constexpr auto head_revision = std::int64_t{-1};

  void check_no_arguments (Napi::CallbackInfo const & info) {
    if (info.Length () != 0) {
      throw Napi::TypeError::New (info.Env (), "wrong number of arguments");
    }
  }

  /// Converts a JavaScript value to an integer. The value must be a number that lies in the range
  /// of integers that JavaScript can represent exactly.
  std::int64_t as_integer (Napi::Value const & value) {
    if (!value.IsNumber ()) {
      throw Napi::TypeError::New (value.Env (), "A number was expected");
    }
    constexpr auto max_safe_integer = 9007199254740991.0; // Number.MAX_SAFE_INTEGER
    auto const d = value.As<Napi::Number> ().DoubleValue ();
    // Note that the first of these comparisons is false for NaN.
    if (!(std::abs (d) <= max_safe_integer) || std::trunc (d) != d) {
      throw Napi::TypeError::New (value.Env (), "An integer was expected");
    }
    return static_cast<std::int64_t> (d);
  }

  bool as_bool (Napi::Value const & value) {
    if (!value.IsBoolean ()) {
      throw Napi::TypeError::New (value.Env (), "A boolean was expected");
    }
    return value.As<Napi::Boolean> ().Value ();
  }

  std::string as_string (Napi::Value const & value) {
    if (!value.IsString ()) {
      throw Napi::TypeError::New (value.Env (), "A string was expected");
    }
    return value.As<Napi::String> ().Utf8Value ();
  }

  /// The index and iterator classes are only created by the bindings themselves. Their constructor
  /// is passed a pointer to the initial state, but could also be reached by JavaScript code
  /// through the "constructor" property.
  pstore_nodejs::write_index::init const & initial_state (Napi::CallbackInfo const & info) {
    if (info.Length () != 1 || !info[0].IsExternal ()) {
      throw Napi::TypeError::New (info.Env (), "Illegal constructor");
    }
    return *info[0].As<Napi::External<pstore_nodejs::write_index::init>> ().Data ();
  }

} // end anonymous namespace

namespace pstore_nodejs {

  //*     _      _        _                   *
  //*  __| |__ _| |_ __ _| |__  __ _ ___ ___  *
  //* / _` / _` |  _/ _` | '_ \/ _` (_-</ -_) *
  //* \__,_\__,_|\__\__,_|_.__/\__,_/__/\___| *
  //*                                         *
  // (ctor)
  // ~~~~~~
  database::database (Napi::CallbackInfo const & info)
          : ObjectWrap{info} {
    if (info.Length () != 1) {
      throw Napi::TypeError::New (info.Env (), "wrong number of arguments");
    }
    db_ = std::make_shared<pstore::database> (as_string (info[0]),
                                              pstore::database::access_mode::read_only);
  }

  // define
  // ~~~~~~
  Napi::Function database::define (Napi::Env env) {
    return DefineClass (env, "Database",
                        {
                          InstanceMethod<&database::get> ("get"),
                          InstanceMethod<&database::id> ("id"),
                          InstanceMethod<&database::index> ("index"),
                          InstanceMethod<&database::path> ("path"),
                          InstanceMethod<&database::revision> ("revision"),
                          InstanceMethod<&database::size> ("size"),
                          InstanceMethod<&database::sync> ("sync"),
                        });
  }

  // get
  // ~~~
  Napi::Value database::get (Napi::CallbackInfo const & info) {
    auto const env = info.Env ();
    auto addr = std::int64_t{0};
    auto size = std::int64_t{0};
    switch (info.Length ()) {
    case 1: {
      if (!info[0].IsObject ()) {
        throw Napi::TypeError::New (env, "An object was expected");
      }
      auto const extent = info[0].As<Napi::Object> ();
      addr = as_integer (extent.Get ("addr"));
      size = as_integer (extent.Get ("size"));
      break;
    }
    case 2:
      addr = as_integer (info[0]);
      size = as_integer (info[1]);
      break;
    default: throw Napi::TypeError::New (env, "wrong number of arguments");
    }

    if (addr < 0) {
      throw Napi::RangeError::New (env, "address is out of range");
    }
    if (size < 0) {
      throw Napi::RangeError::New (env, "size is out of range");
    }
    auto const bytes = static_cast<std::size_t> (size);
    auto const data = db_->getro (pstore::address{static_cast<std::uint64_t> (addr)}, bytes);
    return Napi::Buffer<std::uint8_t>::Copy (env, static_cast<std::uint8_t const *> (data.get ()),
                                             bytes);
  }

  // id
  // ~~
  Napi::Value database::id (Napi::CallbackInfo const & info) {
    check_no_arguments (info);
    return Napi::String::New (info.Env (), db_->get_header ().id ().str ());
  }

  // index
  // ~~~~~
  Napi::Value database::index (Napi::CallbackInfo const & info) {
    auto const env = info.Env ();
    if (info.Length () < 1 || info.Length () > 2) {
      throw Napi::TypeError::New (env, "wrong number of arguments");
    }
    auto const name = as_string (info[0]);
    auto const create = info.Length () < 2 || as_bool (info[1]);
    if (name != "write") {
      throw Napi::TypeError::New (env, "Unknown index");
    }
    auto index = pstore::index::get_index<pstore::trailer::indices::write> (*db_, create);
    if (!index) {
      return env.Null ();
    }
    return write_index::new_instance (env, {db_, std::move (index)});
  }

  // path
  // ~~~~
  Napi::Value database::path (Napi::CallbackInfo const & info) {
    check_no_arguments (info);
    return Napi::String::New (info.Env (), db_->path ());
  }

  // revision
  // ~~~~~~~~
  Napi::Value database::revision (Napi::CallbackInfo const & info) {
    check_no_arguments (info);
    return Napi::Number::New (info.Env (), db_->get_current_revision ());
  }

  // size
  // ~~~~
  Napi::Value database::size (Napi::CallbackInfo const & info) {
    check_no_arguments (info);
    return Napi::Number::New (info.Env (), static_cast<double> (db_->size ()));
  }

  // sync
  // ~~~~
  Napi::Value database::sync (Napi::CallbackInfo const & info) {
    auto const env = info.Env ();
    if (info.Length () != 1) {
      throw Napi::TypeError::New (env, "wrong number of arguments");
    }
    auto const v = as_integer (info[0]);
    auto revision = pstore::head_revision;
    if (v != head_revision) {
      // pstore::head_revision is the largest value of the type. It's excluded so that there's just
      // one way to ask for the head.
      if (v < 0 || v >= std::int64_t{pstore::head_revision}) {
        throw Napi::RangeError::New (env, "revision number is out of range");
      }
      revision = static_cast<pstore::revision_number> (v);
    }
    db_->sync (revision);
    return Napi::Number::New (env, db_->get_current_revision ());
  }


  //*             _ _         _         _          *
  //* __ __ ___ _(_) |_ ___  (_)_ _  __| |_____ __ *
  //* \ V  V / '_| |  _/ -_) | | ' \/ _` / -_) \ / *
  //*  \_/\_/|_| |_|\__\___| |_|_||_\__,_\___/_\_\ *
  //*                                              *
  // (ctor)
  // ~~~~~~
  write_index::write_index (Napi::CallbackInfo const & info)
          : ObjectWrap{info}
          , state_{initial_state (info)} {}

  // define
  // ~~~~~~
  Napi::Function write_index::define (Napi::Env env) {
    return DefineClass (
      env, "WriteIndex",
      {
        InstanceMethod<&write_index::size> ("size"),
        InstanceMethod<&write_index::iterator> (Napi::Symbol::WellKnown (env, "iterator")),
      });
  }

  // new instance
  // ~~~~~~~~~~~~
  Napi::Value write_index::new_instance (Napi::Env env, init state) {
    return env.GetInstanceData<constructors> ()->write_index.New (
      {Napi::External<init>::New (env, &state)});
  }

  // size
  // ~~~~
  Napi::Value write_index::size (Napi::CallbackInfo const & info) {
    check_no_arguments (info);
    return Napi::Number::New (info.Env (), static_cast<double> (state_.index->size ()));
  }

  // iterator
  // ~~~~~~~~
  Napi::Value write_index::iterator (Napi::CallbackInfo const & info) {
    return index_iterator::new_instance (info.Env (), state_);
  }


  //*  _         _           _ _                _            *
  //* (_)_ _  __| |_____ __ (_) |_ ___ _ _ __ _| |_ ___ _ _  *
  //* | | ' \/ _` / -_) \ / | |  _/ -_) '_/ _` |  _/ _ \ '_| *
  //* |_|_||_\__,_\___/_\_\ |_|\__\___|_| \__,_|\__\___/_|   *
  //*                                                        *
  // (ctor)
  // ~~~~~~
  index_iterator::index_iterator (Napi::CallbackInfo const & info)
          : ObjectWrap{info}
          , state_{initial_state (info)}
          , pos_{state_.index->begin (*state_.db)}
          , end_{state_.index->end (*state_.db)} {}

  // define
  // ~~~~~~
  Napi::Function index_iterator::define (Napi::Env env) {
    return DefineClass (env, "IndexIterator",
                        {
                          InstanceMethod<&index_iterator::next> ("next"),
                        });
  }

  // new instance
  // ~~~~~~~~~~~~
  Napi::Value index_iterator::new_instance (Napi::Env env, write_index::init state) {
    return env.GetInstanceData<constructors> ()->index_iterator.New (
      {Napi::External<write_index::init>::New (env, &state)});
  }

  // next
  // ~~~~
  Napi::Value index_iterator::next (Napi::CallbackInfo const & info) {
    auto const env = info.Env ();
    auto result = Napi::Object::New (env);
    auto const done = pos_ == end_;
    result.Set ("done", done);
    if (done) {
      result.Set ("value", env.Undefined ());
      return result;
    }

    auto const & [key, extent] = *pos_;
    auto value = Napi::Object::New (env);
    value.Set ("addr", static_cast<double> (extent.addr.absolute ()));
    value.Set ("size", static_cast<double> (extent.size));

    auto entry = Napi::Array::New (env, 2);
    entry.Set (0U, key);
    entry.Set (1U, value);
    result.Set ("value", entry);

    ++pos_;
    return result;
  }

} // end namespace pstore_nodejs

namespace {

  Napi::Object init (Napi::Env env, Napi::Object exports) {
    auto ctors = std::make_unique<constructors> ();
    ctors->write_index = Napi::Persistent (pstore_nodejs::write_index::define (env));
    ctors->index_iterator = Napi::Persistent (pstore_nodejs::index_iterator::define (env));
    env.SetInstanceData (ctors.release ()); // The environment takes ownership.

    exports.Set ("Database", pstore_nodejs::database::define (env));
    return exports;
  }

} // end anonymous namespace

NODE_API_MODULE (pstore_native, init)
