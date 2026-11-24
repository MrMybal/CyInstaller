#include "test_helpers.hpp"

#include <cyi/archive.hpp>
#include <cyi/error.hpp>
#include <cyi/sha256.hpp>

#include <doctest/doctest.h>

using namespace cyi;

TEST_CASE("SHA-256 of known values")
{
    CHECK(sha256_hex({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const std::string abc = "abc";
    CHECK(sha256_hex(std::as_bytes(std::span(abc.data(), abc.size()))) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("archive path safety")
{
    CHECK(is_safe_archive_path("MonApp.exe"));
    CHECK(is_safe_archive_path("resources/icons/app.png"));
    CHECK(is_safe_archive_path("dir.with.dots/file"));

    CHECK_FALSE(is_safe_archive_path(""));
    CHECK_FALSE(is_safe_archive_path("/etc/passwd"));
    CHECK_FALSE(is_safe_archive_path("\\windows\\x"));
    CHECK_FALSE(is_safe_archive_path("C:/x.exe"));
    CHECK_FALSE(is_safe_archive_path("../evil.exe"));
    CHECK_FALSE(is_safe_archive_path("a/../../evil.exe"));
    CHECK_FALSE(is_safe_archive_path("a//b"));
    CHECK_FALSE(is_safe_archive_path("file.txt:stream"));
    CHECK_FALSE(is_safe_archive_path("CON"));
    CHECK_FALSE(is_safe_archive_path("dir/nul.txt"));
    CHECK_FALSE(is_safe_archive_path("trailing."));
    CHECK_FALSE(is_safe_archive_path("trailing /x"));
    CHECK_FALSE(is_safe_archive_path("what?.txt"));
}

TEST_CASE("extraction writes files and computes their hashes")
{
    test::TempDir tmp;
    const fs::path zip = tmp.path() / L"payload.zip";
    test::make_zip(zip, {{"App.exe", "binary"}, {"res/readme.txt", "hello"}, {"res/", ""}});

    const auto entries = list_archive(zip);
    CHECK(entries.size() == 3);

    uint64_t   last_progress = 0;
    const auto files         = extract_archive(zip, tmp.path() / L"out", [&](uint64_t done, uint64_t) {
        last_progress = done;
        return true;
    });
    REQUIRE(files.size() == 2);
    CHECK(last_progress == 11);
    CHECK(test::read_file(tmp.path() / L"out" / L"res" / L"readme.txt") == "hello");
    for (const auto& f : files) CHECK(f.sha256 == sha256_file(tmp.path() / L"out" / fs::path(f.path)));
}

TEST_CASE("zip slip is refused before anything is written")
{
    test::TempDir tmp;
    const fs::path zip = tmp.path() / L"evil.zip";
    test::make_zip(zip, {{"ok.txt", "x"}, {"sub/../../evil.txt", "pwned"}});

    CHECK_THROWS_AS(extract_archive(zip, tmp.path() / L"out"), Error);
    CHECK_FALSE(fs::exists(tmp.path() / L"evil.txt"));
    CHECK_FALSE(fs::exists(tmp.path() / L"out" / L"ok.txt"));
}

TEST_CASE("case-insensitive duplicates are refused")
{
    test::TempDir tmp;
    const fs::path zip = tmp.path() / L"dup.zip";
    test::make_zip(zip, {{"App.exe", "1"}, {"app.EXE", "2"}});
    CHECK_THROWS_AS(list_archive(zip), Error);
}

TEST_CASE("cancellation stops the extraction")
{
    test::TempDir tmp;
    const fs::path zip = tmp.path() / L"p.zip";
    test::make_zip(zip, {{"a.bin", std::string(100000, 'a')}});
    try {
        extract_archive(zip, tmp.path() / L"out", [](uint64_t, uint64_t) { return false; });
        FAIL("expected cancellation");
    } catch (const Error& e) {
        CHECK(e.code() == ExitCode::Cancelled);
    }
}
