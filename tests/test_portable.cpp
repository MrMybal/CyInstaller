// Portable replacements of system services: SHA-256 / SHA-512 and UTF-8 conversions.
#include "test_helpers.hpp"

#include <cyi/sha256.hpp>
#include <cyi/text.hpp>

#include <doctest/doctest.h>

#include <fstream>
#include <string>

using namespace cyi;

namespace {

std::string sha(const std::string& s)
{
    return sha256_hex(std::as_bytes(std::span(s.data(), s.size())));
}

} // namespace

TEST_CASE("sha256: FIPS 180-4 test vectors")
{
    CHECK(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("sha256: fed in pieces of every size around a block")
{
    std::string data;
    for (int i = 0; i < 300; ++i) data += static_cast<char>(i * 7 + 3);
    const std::string whole = sha(data);
    for (size_t piece : {1u, 3u, 55u, 56u, 63u, 64u, 65u, 127u}) {
        Sha256 h;
        for (size_t i = 0; i < data.size(); i += piece) h.update(data.data() + i, std::min(piece, data.size() - i));
        CHECK(h.finish() == whole);
    }
    // Padding limits: 55, 56 and 64 bytes.
    CHECK(sha(std::string(55, 'x')) != sha(std::string(56, 'x')));
    Sha256 done;
    done.finish();
    CHECK_THROWS(done.finish());
}

TEST_CASE("sha512: file hash (Monocypher)")
{
    test::TempDir tmp;
    const fs::path f = tmp.path() / L"abc.txt";
    {
        std::ofstream(f, std::ios::binary) << "abc";
    }
    CHECK(sha512_file(f) ==
          "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    CHECK(sha256_file(f) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("text: UTF-8 round trips, surrogate pairs, invalid input")
{
    const std::string s = "Réglages \xE2\x82\xAC \xF0\x9F\x98\x80 \xE6\xBC\xA2";   // é, €, 😀, 漢
    CHECK(narrow(widen(s)) == s);
    if constexpr (sizeof(wchar_t) == 2) CHECK(widen("\xF0\x9F\x98\x80").size() == 2);   // surrogate pair
    CHECK_THROWS(widen("\xC3"));             // truncated
    CHECK_THROWS(widen("\xC0\xAF"));         // overlong "/"
    CHECK_THROWS(widen("\xED\xA0\x80"));     // encoded surrogate
    CHECK_THROWS(widen("\xF4\x90\x80\x80")); // beyond U+10FFFF
    CHECK(narrow(std::wstring(1, static_cast<wchar_t>(0xD800))) == "\xEF\xBF\xBD");   // lone surrogate: U+FFFD
    CHECK(widen("") == L"");
}

TEST_CASE("text: paths in UTF-8")
{
    const fs::path p = path_from_utf8("C:/Programmes/Démo App/été.txt");
    CHECK(path_to_utf8(p) == "C:/Programmes/Démo App/été.txt");
#ifdef _WIN32
    CHECK(path_equals(path_from_utf8("C:/A/b"), path_from_utf8("c:\\a\\B\\")));   // case-insensitive on Windows
#else
    CHECK(!path_equals(path_from_utf8("/a/b"), path_from_utf8("/a/B")));          // case-sensitive elsewhere
#endif
}
