// SPDX-License-Identifier: BSD-3-Clause
#include "unique_fd.hpp"

#include <gtest/gtest.h>

#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <type_traits>

namespace cbi {
namespace {

static_assert(!std::is_copy_constructible_v<UniqueFd>);
static_assert(!std::is_copy_assignable_v<UniqueFd>);
static_assert(std::is_nothrow_move_constructible_v<UniqueFd>);
static_assert(std::is_nothrow_move_assignable_v<UniqueFd>);

bool is_open(int fd)
{
    return ::fcntl(fd, F_GETFD) != -1;
}

std::array<int, 2> make_pipe()
{
    std::array<int, 2> fds{};
    EXPECT_EQ(::pipe(fds.data()), 0);
    return fds;
}

TEST(UniqueFd, DefaultIsInvalid)
{
    EXPECT_FALSE(UniqueFd{}.valid());
}

TEST(UniqueFd, ClosesOnDestruction)
{
    const auto [r, w] = make_pipe();
    {
        UniqueFd a{r};
        UniqueFd b{w};
        EXPECT_TRUE(is_open(r));
    }
    EXPECT_FALSE(is_open(r));
    EXPECT_FALSE(is_open(w));
}

TEST(UniqueFd, MoveTransfersOwnership)
{
    const auto [r, w] = make_pipe();
    UniqueFd closer{w};
    UniqueFd a{r};
    UniqueFd b{std::move(a)};
    EXPECT_FALSE(a.valid());
    EXPECT_EQ(b.get(), r);
    EXPECT_TRUE(is_open(r));
}

TEST(UniqueFd, MoveAssignClosesPrevious)
{
    const auto [r, w] = make_pipe();
    UniqueFd a{r};
    UniqueFd b{w};
    b = std::move(a);
    EXPECT_FALSE(is_open(w));
    EXPECT_EQ(b.get(), r);
}

} // namespace
} // namespace cbi
