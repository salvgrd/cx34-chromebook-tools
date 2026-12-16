// SPDX-License-Identifier: BSD-3-Clause
#include "cli.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <format>
#include <optional>
#include <ostream>

namespace cbi {

namespace {

template <typename T>
std::optional<T> parse_unsigned(std::string_view s, int base)
{
    T value{};
    const auto* end = s.data() + s.size();
    const auto [ptr, ec] = std::from_chars(s.data(), end, value, base);
    if (s.empty() || ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

// strtoull(s, nullptr, 0) prefixes: 0x for hex, a leading 0 for octal.
std::optional<std::uint64_t> parse_value(std::string_view s)
{
    if (s.starts_with("0x") || s.starts_with("0X")) {
        return parse_unsigned<std::uint64_t>(s.substr(2), 16);
    }
    if (s.size() > 1 && s.starts_with('0')) {
        return parse_unsigned<std::uint64_t>(s.substr(1), 8);
    }
    return parse_unsigned<std::uint64_t>(s, 10);
}

constexpr std::string_view kSetUsage = "Usage: cbi-tool set <tag> <value> <size>\n";

void report_failure(std::ostream& err, std::string_view verb, const EcError& e)
{
    if (e.ioctl_failed()) {
        err << std::format("ioctl v{} failed: errno {} ({}), EC result {} ({})\n",
                           protocol_number(e.protocol), e.sys_errno,
                           std::strerror(e.sys_errno), static_cast<std::uint32_t>(e.result),
                           ec_result_name(e.result));
    }
    err << std::format("CBI {} failed: {}\n", verb, e.legacy_code());
    if (!e.ioctl_failed()) {
        err << std::format("EC result: {} ({})\n", static_cast<std::uint32_t>(e.result),
                           ec_result_name(e.result));
    }
}

int run_get(const GetCommand& cmd, EcTransport& ec, std::ostream& out, std::ostream& err)
{
    const auto bytes = cbi_get(ec, cmd.tag);
    if (!bytes) {
        report_failure(err, "get", bytes.error());
        return 1;
    }

    std::uint64_t value = 0;
    for (std::size_t i = 0; i < std::min<std::size_t>(bytes->size(), 8); ++i) {
        value |= std::uint64_t{(*bytes)[i]} << (8 * i);
    }

    out << std::format("Tag {}: as uint64: {} (0x{:x})\n", static_cast<std::uint32_t>(cmd.tag),
                       value, value);
    out << std::format("Raw bytes ({}): ", bytes->size());
    for (const auto b : *bytes) {
        out << std::format("{:02x} ", b);
    }
    out << "\nBinary: ";
    for (const auto b : *bytes) {
        for (int bit = 0; bit < 8; ++bit) {
            out << ((b >> bit) & 1);
        }
        out << ' ';
    }
    out << '\n';
    return 0;
}

int run_set(const SetCommand& cmd, EcTransport& ec, std::ostream& out, std::ostream& err)
{
    std::array<std::uint8_t, 8> data{};
    for (unsigned i = 0; i < cmd.size; ++i) {
        data[i] = static_cast<std::uint8_t>(cmd.value >> (8 * i));
    }

    if (const auto ok = cbi_set(ec, cmd.tag, std::span{data}.first(cmd.size)); !ok) {
        report_failure(err, "set", ok.error());
        err << "Make sure: 1) wp=on is NOT active, 2) you have root\n";
        return 1;
    }

    out << std::format("Successfully wrote tag {} = {} (0x{:x}), size={}\n",
                       static_cast<std::uint32_t>(cmd.tag), cmd.value, cmd.value, cmd.size);
    out << "Reboot for the change to take effect.\n";
    return 0;
}

} // namespace

std::string usage_text()
{
    return "Usage: cbi-tool get <tag>\n"
           "       cbi-tool set <tag> <value> <size>\n"
           "\n"
           "CBI tags:\n"
           "  0  BOARD_VERSION    1  OEM_ID\n"
           "  2  SKU_ID           3  DRAM_PART_NUM\n"
           "  4  OEM_NAME         5  MODEL_ID\n"
           "  6  FW_CONFIG        7  PCB_SUPPLIER\n"
           "  8  SSFC             9  REWORK_ID\n"
           "\n"
           "Example (set fw_config bit 5):\n"
           "  sudo cbi-tool get 6\n"
           "  sudo cbi-tool set 6 <current|32> 4\n";
}

std::expected<Command, ArgError> parse_args(std::span<const std::string_view> args)
{
    if (args.size() < 3) {
        return std::unexpected(ArgError{usage_text()});
    }

    const auto raw_tag = parse_unsigned<std::uint32_t>(args[2], 10);
    const auto tag = raw_tag ? to_cbi_tag(*raw_tag) : std::nullopt;
    if (!tag) {
        return std::unexpected(ArgError{std::format("Invalid tag: {} (must be 0-12)\n", args[2])});
    }

    if (args[1] == "get") {
        return GetCommand{*tag};
    }
    if (args[1] != "set") {
        return std::unexpected(ArgError{usage_text()});
    }

    if (args.size() < 5) {
        return std::unexpected(ArgError{std::string{kSetUsage}});
    }
    const auto size = parse_unsigned<unsigned>(args[4], 10);
    if (!size || *size < 1 || *size > 8) {
        return std::unexpected(ArgError{std::format("Size must be 1-8 (got {})\n", args[4])});
    }
    const auto value = parse_value(args[3]);
    if (!value) {
        return std::unexpected(ArgError{std::format("Invalid value: {}\n", args[3])});
    }
    if (*size < 8 && (*value >> (8 * *size)) != 0) {
        return std::unexpected(ArgError{std::format(
            "Value {} (0x{:x}) does not fit in {} bytes\n", *value, *value, *size)});
    }
    return SetCommand{*tag, *value, *size};
}

int run(const Command& command, EcTransport& ec, std::ostream& out, std::ostream& err)
{
    if (const auto* get = std::get_if<GetCommand>(&command)) {
        return run_get(*get, ec, out, err);
    }
    return run_set(std::get<SetCommand>(command), ec, out, err);
}

} // namespace cbi
