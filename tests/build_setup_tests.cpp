#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <miniaudio.h>
#include <sqlite3.h>

static_assert(__cplusplus >= 202002L);

TEST_CASE("configured dependencies are available") {
    STATIC_REQUIRE(MA_VERSION_MAJOR >= 0);
    CHECK_FALSE(std::string_view{sqlite3_libversion()}.empty());
}
