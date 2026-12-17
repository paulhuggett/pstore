//===- include/pstore/exchange/import_rule.hpp ------------*- mode: C++ -*-===//
//*  _                            _                _       *
//* (_)_ __ ___  _ __   ___  _ __| |_   _ __ _   _| | ___  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | '__| | | | |/ _ \ *
//* | | | | | | | |_) | (_) | |  | |_  | |  | |_| | |  __/ *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |_|   \__,_|_|\___| *
//*             |_|                                        *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_rule.hpp
/// \brief The connection between pstore's import grammar and peejay's rules library.
///
/// Each production in the import grammar is modelled by a rule derived from
/// peejay::rules::rule<>. A peejay::rules::context holds the stack of active rules and passes each
/// event from the JSON parser to the rule at the top of that stack. The importer class brings
/// together that stack, the parser, and pstore's own import context.

#ifndef PSTORE_EXCHANGE_IMPORT_RULE_HPP
#define PSTORE_EXCHANGE_IMPORT_RULE_HPP

// standard library
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>

// 3rd party
#include "peejay/json.hpp"
#include "peejay/rules/non_terminal_rule.hpp"

// pstore
#include "pstore/exchange/import_context.hpp"
#include "pstore/support/uint128.hpp"

namespace pstore::exchange::import_ns {

  template <typename T>
  using not_null = gsl::not_null<T>;

  /// The compile-time configuration of the JSON parser used for import.
  struct json_policies {
    /// The maximum length of a string in the input. Section data is base64 encoded in a single
    /// string so this must be generous.
    static constexpr std::size_t max_length = 65535;
    /// The maximum nesting depth of values in the input.
    static constexpr std::size_t max_stack_depth = 200;
    /// Track the input line number so that errors can be reported to the user.
    static constexpr bool pos_tracking = true;
    /// The exporter can emit comments (pstore-export --comments) so they must be accepted.
    static constexpr bool comments = true;

    using float_type = double;
    using integer_type = std::int64_t;
  };

  /// Converts a peejay UTF-8 string view to a std::string_view. peejay's strings are
  /// std::u8string_view rather than std::string_view so the two are not interchangeable.
  inline std::string_view as_string_view (std::u8string_view const s) noexcept {
    // char may alias any object type so viewing the UTF-8 code units as char is safe.
    return {reinterpret_cast<char const *> (s.data ()), s.size ()};
  }

  /// Returns a view of the code units of \p s as char8_t: the type that peejay's parser
  /// accepts as input.
  constexpr auto as_u8_view (std::string_view const s) noexcept {
    return s |
           std::views::transform ([] (char const c) noexcept { return static_cast<char8_t> (c); });
  }

  /// The base class of each of the rules in the import grammar.
  using rule = peejay::rules::rule<json_policies>;
  /// The stack of active rules. Each of a rule's event handlers is passed a pointer to it.
  using parse_stack = peejay::rules::context_base<json_policies>;
  /// A list of the rules that a rule may push: the type of its `children` member.
  template <typename... Rules>
  using rule_list = peejay::type_list::type_list<Rules...>;

  /// A base class for the rules which parse an object with a fixed set of properties.
  template <std::size_t RequiredElements, std::size_t OptionalElements = 0,
            typename... UserRules>
  using object_rule =
    peejay::rules::object_rule<json_policies, RequiredElements, OptionalElements, UserRules...>;
  /// A base class for the rules which parse a string that names one of a set of values.
  template <typename T, std::size_t Elements>
  using enum_rule = peejay::rules::enum_rule<json_policies, T, Elements>;

  /// A digest written as a string of hexadecimal digits. It is held in an arrayvec<> so that a
  /// rule can contain it.
  using digest_string = peejay::arrayvec<char8_t, 32>;
  /// The rule which parses a digest_string.
  using digest_string_rule = peejay::rules::string_rule<json_policies, digest_string>;

  /// \param s  A digest written as a string of hexadecimal digits.
  /// \returns The digest or std::nullopt if \p s is not a valid digest.
  inline std::optional<uint128> decode_digest (digest_string const & s) {
    return uint128::from_hex_string (as_string_view (std::u8string_view{s.data (), s.size ()}));
  }

  //*  _                     _             *
  //* (_)_ __  _ __  ___ _ _| |_ ___ _ _   *
  //* | | '  \| '_ \/ _ \ '_|  _/ -_) '_|  *
  //* |_|_|_|_| .__/\___/_|  \__\___|_|    *
  //*         |_|                          *
  //-MARK: importer
  /// An importer brings together the import context, the stack of rules which is driven by the
  /// JSON parser, and the parser itself. Its interface follows that of the parser.
  ///
  /// \tparam Root  The rule which parses the top-level value. If it can be constructed from a
  ///   pointer to the import context followed by the arguments passed to the importer's
  ///   constructor then it is, otherwise it is constructed from those arguments alone.
  template <typename Root>
  class importer {
  public:
    /// \param ctxt  The import context. It must outlive the importer.
    /// \param args  Further arguments to be passed to the constructor of the root rule.
    template <typename... Args>
    explicit importer (not_null<context *> const ctxt, Args &&... args)
            : importer (std::bool_constant<std::is_constructible_v<Root, not_null<context *>, Args...>>{},
                        ctxt, std::forward<Args> (args)...) {}
    importer (importer const &) = delete;
    importer (importer &&) noexcept = delete;

    ~importer () noexcept = default;

    importer & operator= (importer const &) = delete;
    importer & operator= (importer &&) noexcept = delete;

    /// Parses a range of input. An exception thrown by one of the rules is propagated to the
    /// caller.
    /// \param src  The range of UTF-8 code units to be parsed.
    /// \returns *this.
    template <typename Range>
    importer & input (Range && src) {
      parser_->input (std::forward<Range> (src));
      ctxt_->rethrow_exception ();
      return *this;
    }
    /// Informs the parser that the input is complete. An exception thrown by one of the rules
    /// is propagated to the caller.
    /// \returns *this.
    importer & eof () {
      parser_->eof ();
      ctxt_->rethrow_exception ();
      return *this;
    }

    [[nodiscard]] bool has_error () const noexcept { return parser_->has_error (); }
    [[nodiscard]] std::error_code const & last_error () const noexcept {
      return parser_->last_error ();
    }
    /// \returns The position in the input of the most recently processed code unit.
    [[nodiscard]] auto input_pos () const noexcept { return parser_->input_pos (); }
    /// \returns The position in the input of the most recently matched token.
    [[nodiscard]] auto pos () const noexcept { return parser_->pos (); }

  private:
    using rules_type = peejay::rules::context<json_policies, Root>;
    using backend_type = peejay::rules::backend<json_policies>;
    using parser_type = peejay::parser<backend_type>;

    /// Equivalent to rules->make_parser() except that the parser is constructed directly on the
    /// heap, without a temporary on the stack.
    static std::unique_ptr<parser_type> make_parser (not_null<rules_type *> const rules) {
      return std::make_unique<parser_type> (backend_type{rules.get ()});
    }

    template <typename... Args>
    importer (std::true_type, not_null<context *> const ctxt, Args &&... args)
            : ctxt_{ctxt}
            , rules_{ctxt, std::forward<Args> (args)...}
            , parser_{make_parser (&rules_)} {}
    template <typename... Args>
    importer (std::false_type, not_null<context *> const ctxt, Args &&... args)
            : ctxt_{ctxt}
            , rules_{std::forward<Args> (args)...}
            , parser_{make_parser (&rules_)} {}

    not_null<context *> ctxt_;
    rules_type rules_;
    /// The parser holds a buffer large enough for the longest string that json_policies allows
    /// (64KiB): too much for the stack.
    std::unique_ptr<parser_type> parser_;
  };

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_RULE_HPP
