// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "cbi.hpp"
#include "ec_transport.hpp"

#include <cstdint>
#include <expected>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace cbi {

struct GetCommand {
    CbiTag tag;
};

struct SetCommand {
    CbiTag tag;
    std::uint64_t value;
    unsigned size; // bytes, 1-8
};

using Command = std::variant<GetCommand, SetCommand>;

struct ArgError {
    std::string message; // complete stderr text, newline-terminated
};

[[nodiscard]] std::string usage_text();

// `args` is argv, including the program name.
[[nodiscard]] std::expected<Command, ArgError> parse_args(std::span<const std::string_view> args);

// Runs the command and returns the process exit code.
[[nodiscard]] int run(const Command& command, EcTransport& ec, std::ostream& out,
                      std::ostream& err);

} // namespace cbi
