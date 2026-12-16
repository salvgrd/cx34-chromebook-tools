// SPDX-License-Identifier: BSD-3-Clause
#include "cbi.hpp"

#include "fake_transport.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <vector>

namespace cbi {
namespace {

using Bytes = std::vector<std::uint8_t>;
using test::FakeTransport;

TEST(CbiTag, Range)
{
    EXPECT_EQ(to_cbi_tag(0), CbiTag::BoardVersion);
    EXPECT_EQ(to_cbi_tag(6), CbiTag::FwConfig);
    EXPECT_EQ(to_cbi_tag(12), CbiTag::BatteryConfig);
    EXPECT_EQ(to_cbi_tag(13), std::nullopt);
}

TEST(CbiGet, SendsTagAndFlag)
{
    FakeTransport ec;
    ASSERT_TRUE(cbi_get(ec, CbiTag::FwConfig).has_value());

    ASSERT_EQ(ec.calls.size(), 1U);
    EXPECT_EQ(ec.calls[0].command, 0x011FU);
    EXPECT_EQ(ec.calls[0].version, 0U);
    EXPECT_EQ(ec.calls[0].out, (Bytes{6, 0, 0, 0, 0, 0, 0, 0}));
    EXPECT_EQ(ec.calls[0].in_capacity, 256U);
}

TEST(CbiGet, ReturnsOnlyBytesTheEcSent)
{
    FakeTransport ec;
    ec.reply = Bytes{0x20, 0x00, 0x00, 0x00};
    const auto r = cbi_get(ec, CbiTag::FwConfig);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, (Bytes{0x20, 0x00, 0x00, 0x00}));
}

TEST(CbiGet, PropagatesError)
{
    FakeTransport ec;
    ec.reply = std::unexpected(EcError{Protocol::V2, 0, EcResult::Unavailable});
    const auto r = cbi_get(ec, CbiTag::SkuId);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().result, EcResult::Unavailable);
}

TEST(CbiSet, PacksHeaderAndData)
{
    FakeTransport ec;
    const Bytes data{0x20, 0x00, 0x00, 0x00};
    ASSERT_TRUE(cbi_set(ec, CbiTag::FwConfig, data).has_value());

    ASSERT_EQ(ec.calls.size(), 1U);
    EXPECT_EQ(ec.calls[0].command, 0x0120U);
    EXPECT_EQ(ec.calls[0].version, 0U);
    EXPECT_EQ(ec.calls[0].out, (Bytes{
                                   6, 0, 0, 0,    // tag
                                   0, 0, 0, 0,    // flag
                                   4, 0, 0, 0,    // size
                                   0x20, 0, 0, 0, // data
                               }));
    EXPECT_EQ(ec.calls[0].in_capacity, 0U);
}

TEST(CbiSet, PropagatesError)
{
    FakeTransport ec;
    ec.reply = std::unexpected(EcError{Protocol::V1, EACCES, kEcResultUnset});
    const auto r = cbi_set(ec, CbiTag::FwConfig, Bytes{1});
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().sys_errno, EACCES);
}

} // namespace
} // namespace cbi
