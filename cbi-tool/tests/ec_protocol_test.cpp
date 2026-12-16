// SPDX-License-Identifier: BSD-3-Clause
#include "ec_protocol.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <cstdint>
#include <vector>

namespace cbi {
namespace {

using Bytes = std::vector<std::uint8_t>;

void set_v2_result(Bytes& buffer, std::uint32_t result)
{
    for (std::size_t i = 0; i < 4; ++i) {
        buffer[16 + i] = static_cast<std::uint8_t>(result >> (8 * i));
    }
}

TEST(EcResultName, KnownCodes)
{
    EXPECT_EQ(ec_result_name(EcResult::Success), "SUCCESS");
    EXPECT_EQ(ec_result_name(EcResult::AccessDenied), "ACCESS_DENIED");
    EXPECT_EQ(ec_result_name(EcResult::DupUnavailable), "DUP_UNAVAILABLE");
}

TEST(EcResultName, UnknownCodes)
{
    EXPECT_EQ(ec_result_name(static_cast<EcResult>(21)), "<unknown>");
    EXPECT_EQ(ec_result_name(kEcResultUnset), "<unknown>");
}

TEST(EcError, LegacyCodeMatchesCTool)
{
    EXPECT_EQ((EcError{Protocol::V2, EIO, kEcResultUnset}.legacy_code()), -1);
    EXPECT_EQ((EcError{Protocol::V2, 0, EcResult::AccessDenied}.legacy_code()), -1004);
    EXPECT_EQ((EcError{Protocol::V1, 0, EcResult::InvalidParam}.legacy_code()), -1003);
}

TEST(IoctlNumbers, MatchKernelAbi)
{
    static_assert(sizeof(CommandV2Header) == 20);
    // _IOWR(0xEC, 0, struct cros_ec_command) in the upstream kernel.
    EXPECT_EQ(kIoctlXcmdV2, 0xC014EC00UL);
    if constexpr (sizeof(void*) == 8) {
        static_assert(sizeof(CommandV1) == 40);
        EXPECT_EQ(kIoctlXcmdV1, 0x40283A00UL);
    }
}

TEST(EncodeV2, HeaderThenPayload)
{
    const Bytes out{0xAA, 0xBB, 0xCC};
    const auto buffer = encode_v2(0x011F, 2, out, 8);

    const Bytes expected{
        0x02, 0x00, 0x00, 0x00, // version
        0x1F, 0x01, 0x00, 0x00, // command
        0x03, 0x00, 0x00, 0x00, // outsize
        0x08, 0x00, 0x00, 0x00, // insize
        0xFF, 0x00, 0x00, 0x00, // result, unset
        0xAA, 0xBB, 0xCC, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    EXPECT_EQ(buffer, expected);
}

TEST(EncodeV2, BufferSizedForLargerOfOutAndIn)
{
    const Bytes out(12);
    EXPECT_EQ(encode_v2(0, 0, out, 0).size(), 20U + 12U);
    EXPECT_EQ(encode_v2(0, 0, {}, 256).size(), 20U + 256U);
}

TEST(DecodeV2, CopiesResponse)
{
    auto buffer = encode_v2(0x011F, 0, Bytes(8), 16);
    set_v2_result(buffer, 0);
    buffer[20] = 0x20;
    buffer[21] = 0x01;

    Bytes in(16, 0xEE);
    const auto r = decode_v2(buffer, 4, in);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, 4U);
    EXPECT_EQ(in[0], 0x20);
    EXPECT_EQ(in[1], 0x01);
    EXPECT_EQ(in[4], 0xEE);
}

TEST(DecodeV2, ClampsToCallerBuffer)
{
    auto buffer = encode_v2(0, 0, {}, 16);
    set_v2_result(buffer, 0);
    Bytes in(2);
    const auto r = decode_v2(buffer, 16, in);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, 2U);
}

TEST(DecodeV2, IoctlFailureCarriesErrnoAndResult)
{
    const auto buffer = encode_v2(0, 0, {}, 4);
    Bytes in(4);
    const auto r = decode_v2(buffer, std::unexpected(EINVAL), in);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().protocol, Protocol::V2);
    EXPECT_EQ(r.error().sys_errno, EINVAL);
    EXPECT_EQ(r.error().result, kEcResultUnset);
}

TEST(DecodeV2, EcResultError)
{
    auto buffer = encode_v2(0, 0, {}, 4);
    set_v2_result(buffer, 4);
    Bytes in(4);
    const auto r = decode_v2(buffer, 0, in);
    ASSERT_FALSE(r.has_value());
    EXPECT_FALSE(r.error().ioctl_failed());
    EXPECT_EQ(r.error().result, EcResult::AccessDenied);
}

TEST(DecodeV2, RejectsTruncatedBuffer)
{
    const Bytes buffer(10);
    EXPECT_FALSE(decode_v2(buffer, 0, {}).has_value());
}

TEST(EncodeV1, PointsAtCallerBuffers)
{
    const Bytes out{1, 2, 3};
    Bytes in(5);
    const auto cmd = encode_v1(0x0120, 1, out, in);
    EXPECT_EQ(cmd.command, 0x0120U);
    EXPECT_EQ(cmd.version, 1U);
    EXPECT_EQ(cmd.outdata, out.data());
    EXPECT_EQ(cmd.outsize, 3U);
    EXPECT_EQ(cmd.indata, in.data());
    EXPECT_EQ(cmd.insize, 5U);
    EXPECT_EQ(cmd.result, 0xFFU);
}

TEST(DecodeV1, SuccessReturnsSize)
{
    Bytes in(8);
    auto cmd = encode_v1(0, 0, {}, in);
    cmd.result = 0;
    const auto r = decode_v1(cmd, 6);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, 6U);
}

TEST(DecodeV1, IoctlFailure)
{
    const auto cmd = encode_v1(0, 0, {}, {});
    const auto r = decode_v1(cmd, std::unexpected(EPERM));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().protocol, Protocol::V1);
    EXPECT_EQ(r.error().sys_errno, EPERM);
    EXPECT_EQ(r.error().legacy_code(), -1);
}

TEST(DecodeV1, EcResultError)
{
    auto cmd = encode_v1(0, 0, {}, {});
    cmd.result = 16;
    const auto r = decode_v1(cmd, 0);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().result, EcResult::Busy);
    EXPECT_EQ(r.error().legacy_code(), -1016);
}

TEST(SelectProtocol, EnottyOnV1ProbeMeansV2)
{
    EXPECT_EQ(select_protocol(std::unexpected(ENOTTY)), Protocol::V2);
}

TEST(SelectProtocol, AnythingElseMeansV1)
{
    EXPECT_EQ(select_protocol(0), Protocol::V1);
    EXPECT_EQ(select_protocol(std::unexpected(EINVAL)), Protocol::V1);
    EXPECT_EQ(select_protocol(std::unexpected(EFAULT)), Protocol::V1);
}

TEST(DriverVersion, Accepted)
{
    EXPECT_TRUE(check_driver_version("1.0.0\n").has_value());
    EXPECT_TRUE(check_driver_version("1.0.0").has_value());
    EXPECT_TRUE(check_driver_version("1.0.0\ntrailing").has_value());
}

TEST(DriverVersion, Mismatch)
{
    const auto r = check_driver_version("2.0.0\n");
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error(), "EC version mismatch: got '2.0.0', expected '1.0.0'");
}

} // namespace
} // namespace cbi
