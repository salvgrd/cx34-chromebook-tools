// SPDX-License-Identifier: BSD-3-Clause
#include "cli.hpp"

#include "fake_transport.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <cstring>
#include <format>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

namespace cbi {
namespace {

using Bytes = std::vector<std::uint8_t>;
using test::FakeTransport;

std::expected<Command, ArgError> parse(std::initializer_list<std::string_view> args)
{
    const std::vector<std::string_view> argv(args);
    return parse_args(argv);
}

std::string parse_error(std::initializer_list<std::string_view> args)
{
    const auto r = parse(args);
    EXPECT_FALSE(r.has_value());
    return r ? std::string{} : r.error().message;
}

struct RunResult {
    int exit_code;
    std::string out;
    std::string err;
};

RunResult run_with(const Command& command, FakeTransport& ec)
{
    std::ostringstream out;
    std::ostringstream err;
    const int code = run(command, ec, out, err);
    return {code, out.str(), err.str()};
}

TEST(ParseArgs, TooFewArgumentsPrintsUsage)
{
    EXPECT_EQ(parse_error({"cbi-tool"}), usage_text());
    EXPECT_EQ(parse_error({"cbi-tool", "get"}), usage_text());
}

TEST(ParseArgs, Get)
{
    const auto r = parse({"cbi-tool", "get", "6"});
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(std::holds_alternative<GetCommand>(*r));
    EXPECT_EQ(std::get<GetCommand>(*r).tag, CbiTag::FwConfig);
}

TEST(ParseArgs, TagOutOfRange)
{
    EXPECT_EQ(parse_error({"cbi-tool", "get", "13"}), "Invalid tag: 13 (must be 0-12)\n");
    EXPECT_EQ(parse_error({"cbi-tool", "get", "-1"}), "Invalid tag: -1 (must be 0-12)\n");
}

TEST(ParseArgs, TagNotANumber)
{
    EXPECT_EQ(parse_error({"cbi-tool", "get", "fw"}), "Invalid tag: fw (must be 0-12)\n");
    EXPECT_EQ(parse_error({"cbi-tool", "get", "6x"}), "Invalid tag: 6x (must be 0-12)\n");
    EXPECT_EQ(parse_error({"cbi-tool", "get", ""}), "Invalid tag:  (must be 0-12)\n");
}

TEST(ParseArgs, TagIsCheckedBeforeSubcommand)
{
    EXPECT_EQ(parse_error({"cbi-tool", "frob", "99"}), "Invalid tag: 99 (must be 0-12)\n");
}

TEST(ParseArgs, UnknownSubcommandPrintsUsage)
{
    EXPECT_EQ(parse_error({"cbi-tool", "frob", "6"}), usage_text());
}

TEST(ParseArgs, SetMissingArguments)
{
    const std::string set_usage = "Usage: cbi-tool set <tag> <value> <size>\n";
    EXPECT_EQ(parse_error({"cbi-tool", "set", "6"}), set_usage);
    EXPECT_EQ(parse_error({"cbi-tool", "set", "6", "32"}), set_usage);
}

TEST(ParseArgs, Set)
{
    const auto r = parse({"cbi-tool", "set", "6", "32", "4"});
    ASSERT_TRUE(r.has_value());
    const auto& set = std::get<SetCommand>(*r);
    EXPECT_EQ(set.tag, CbiTag::FwConfig);
    EXPECT_EQ(set.value, 32U);
    EXPECT_EQ(set.size, 4U);
}

TEST(ParseArgs, ValueAcceptsStrtoullPrefixes)
{
    auto value_of = [](std::string_view v) {
        const auto r = parse({"cbi-tool", "set", "6", v, "8"});
        return r ? std::get<SetCommand>(*r).value : ~std::uint64_t{0} - 1;
    };
    EXPECT_EQ(value_of("32"), 32U);
    EXPECT_EQ(value_of("0x20"), 32U);
    EXPECT_EQ(value_of("0X20"), 32U);
    EXPECT_EQ(value_of("040"), 32U);
    EXPECT_EQ(value_of("0"), 0U);
    EXPECT_EQ(value_of("0xffffffffffffffff"), ~std::uint64_t{0});
}

TEST(ParseArgs, ValueRejectsGarbage)
{
    for (const auto* v : {"abc", "-1", "0x", "12abc", "089", "18446744073709551616", ""}) {
        EXPECT_EQ(parse_error({"cbi-tool", "set", "6", v, "4"}),
                  std::format("Invalid value: {}\n", v));
    }
}

TEST(ParseArgs, SizeOutOfRange)
{
    EXPECT_EQ(parse_error({"cbi-tool", "set", "6", "32", "0"}), "Size must be 1-8 (got 0)\n");
    EXPECT_EQ(parse_error({"cbi-tool", "set", "6", "32", "9"}), "Size must be 1-8 (got 9)\n");
    EXPECT_EQ(parse_error({"cbi-tool", "set", "6", "32", "four"}),
              "Size must be 1-8 (got four)\n");
}

TEST(ParseArgs, ValueMustFitInSize)
{
    EXPECT_EQ(parse_error({"cbi-tool", "set", "6", "0x100", "1"}),
              "Value 256 (0x100) does not fit in 1 bytes\n");
    EXPECT_TRUE(parse({"cbi-tool", "set", "6", "0xff", "1"}).has_value());
    EXPECT_TRUE(parse({"cbi-tool", "set", "6", "0xffffffff", "4"}).has_value());
}

TEST(Run, GetPrintsValueBytesAndBits)
{
    FakeTransport ec;
    ec.reply = Bytes{0x20, 0x00, 0x00, 0x00};
    const auto r = run_with(GetCommand{CbiTag::FwConfig}, ec);

    EXPECT_EQ(r.exit_code, 0);
    EXPECT_EQ(r.out, "Tag 6: as uint64: 32 (0x20)\n"
                     "Raw bytes (4): 20 00 00 00 \n"
                     "Binary: 00000100 00000000 00000000 00000000 \n");
    EXPECT_EQ(r.err, "");
}

TEST(Run, GetUsesFirstEightBytesForValue)
{
    FakeTransport ec;
    ec.reply = Bytes{1, 0, 0, 0, 0, 0, 0, 0x80, 0xff};
    const auto r = run_with(GetCommand{CbiTag::OemName}, ec);

    EXPECT_EQ(r.exit_code, 0);
    EXPECT_TRUE(r.out.starts_with(
        "Tag 4: as uint64: 9223372036854775809 (0x8000000000000001)\n"
        "Raw bytes (9): 01 00 00 00 00 00 00 80 ff \n"));
}

TEST(Run, GetEmptyResponse)
{
    FakeTransport ec;
    const auto r = run_with(GetCommand{CbiTag::SkuId}, ec);
    EXPECT_EQ(r.exit_code, 0);
    EXPECT_EQ(r.out, "Tag 2: as uint64: 0 (0x0)\nRaw bytes (0): \nBinary: \n");
}

TEST(Run, GetIoctlFailure)
{
    FakeTransport ec;
    ec.reply = std::unexpected(EcError{Protocol::V2, ENOTTY, kEcResultUnset});
    const auto r = run_with(GetCommand{CbiTag::FwConfig}, ec);

    EXPECT_EQ(r.exit_code, 1);
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(r.err, std::format("ioctl v2 failed: errno {} ({}), EC result 255 (<unknown>)\n"
                                 "CBI get failed: -1\n",
                                 ENOTTY, std::strerror(ENOTTY)));
}

TEST(Run, GetEcError)
{
    FakeTransport ec;
    ec.reply = std::unexpected(EcError{Protocol::V1, 0, EcResult::InvalidParam});
    const auto r = run_with(GetCommand{CbiTag::FwConfig}, ec);

    EXPECT_EQ(r.exit_code, 1);
    EXPECT_EQ(r.err, "CBI get failed: -1003\nEC result: 3 (INVALID_PARAM)\n");
}

TEST(Run, SetWritesLittleEndianValue)
{
    FakeTransport ec;
    const auto r = run_with(SetCommand{CbiTag::FwConfig, 0x01020320, 4}, ec);

    EXPECT_EQ(r.exit_code, 0);
    ASSERT_EQ(ec.calls.size(), 1U);
    EXPECT_EQ(ec.calls[0].out,
              (Bytes{6, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0x20, 0x03, 0x02, 0x01}));
    EXPECT_EQ(r.out, "Successfully wrote tag 6 = 16909088 (0x1020320), size=4\n"
                     "Reboot for the change to take effect.\n");
}

TEST(Run, SetSendsExactlySizeBytes)
{
    FakeTransport ec;
    ASSERT_EQ(run_with(SetCommand{CbiTag::SkuId, 0xAB, 1}, ec).exit_code, 0);
    EXPECT_EQ(ec.calls[0].out, (Bytes{2, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0xAB}));
}

TEST(Run, SetEcError)
{
    FakeTransport ec;
    ec.reply = std::unexpected(EcError{Protocol::V2, 0, EcResult::AccessDenied});
    const auto r = run_with(SetCommand{CbiTag::FwConfig, 32, 4}, ec);

    EXPECT_EQ(r.exit_code, 1);
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(r.err, "CBI set failed: -1004\n"
                     "EC result: 4 (ACCESS_DENIED)\n"
                     "Make sure: 1) wp=on is NOT active, 2) you have root\n");
}

TEST(Run, SetIoctlFailure)
{
    FakeTransport ec;
    ec.reply = std::unexpected(EcError{Protocol::V1, EACCES, kEcResultUnset});
    const auto r = run_with(SetCommand{CbiTag::FwConfig, 32, 4}, ec);

    EXPECT_EQ(r.exit_code, 1);
    EXPECT_EQ(r.err, std::format("ioctl v1 failed: errno {} ({}), EC result 255 (<unknown>)\n"
                                 "CBI set failed: -1\n"
                                 "Make sure: 1) wp=on is NOT active, 2) you have root\n",
                                 EACCES, std::strerror(EACCES)));
}

} // namespace
} // namespace cbi
