#include <gtest/gtest.h>
import std;
import luau;

TEST(Base, NotCopyable) {
    static_assert(!std::is_copy_constructible_v<luau::object::Base>);
    static_assert(!std::is_copy_assignable_v<luau::object::Base>);
}
