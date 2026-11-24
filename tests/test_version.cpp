#include <cyi/version.hpp>

#include <doctest/doctest.h>

using cyi::SemVer;

TEST_CASE("SemVer parsing")
{
    auto v = SemVer::parse("v1.4.0");
    REQUIRE(v);
    CHECK(v->major == 1);
    CHECK(v->minor == 4);
    CHECK(v->patch == 0);
    CHECK(v->to_string() == "1.4.0");

    auto b = SemVer::parse("1.5.0-beta.1+build.7");
    REQUIRE(b);
    CHECK(b->is_prerelease());
    CHECK(b->to_string() == "1.5.0-beta.1+build.7");

    CHECK_FALSE(SemVer::parse(""));
    CHECK_FALSE(SemVer::parse("1.4"));
    CHECK_FALSE(SemVer::parse("1.4.0.1"));
    CHECK_FALSE(SemVer::parse("01.4.0"));
    CHECK_FALSE(SemVer::parse("1.4.0-"));
    CHECK_FALSE(SemVer::parse("1.4.0-beta..1"));
    CHECK_FALSE(SemVer::parse("1.x.0"));
}

TEST_CASE("SemVer ordering follows the specification")
{
    const char* ordered[] = {"1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2",
                             "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0"};
    for (size_t i = 0; i + 1 < std::size(ordered); ++i) {
        INFO(ordered[i], " < ", ordered[i + 1]);
        CHECK(*SemVer::parse(ordered[i]) < *SemVer::parse(ordered[i + 1]));
    }
    CHECK(*SemVer::parse("1.0.0+a") == *SemVer::parse("1.0.0+b"));
}
