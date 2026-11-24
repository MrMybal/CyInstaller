// Phase 7: translated messages, key rotation chain, startup confirmation state.
#include "test_helpers.hpp"

#include <cyi/manifest.hpp>
#include <cyi/messages.hpp>
#include <cyi/signing.hpp>
#include <cyi/update.hpp>

#include <doctest/doctest.h>

using namespace cyi;

TEST_CASE("messages: templates are translated for French only")
{
    CHECK(localize_message("Steady is not installed", "fr") == "Steady n'est pas installé");
    CHECK(localize_message("Steady is not installed", "fr-FR") == "Steady n'est pas installé");
    CHECK(localize_message("Steady is not installed", "en") == "Steady is not installed");
    CHECK(localize_message("Steady is not installed", "") == "Steady is not installed");
    CHECK(localize_message("something the catalog does not know", "fr") == "something the catalog does not know");
}

TEST_CASE("messages: names with spaces and the most specific template")
{
    CHECK(localize_message("Client App 1.2.0 installed in C:\\Apps\\Client App", "fr") ==
          "Client App 1.2.0 installé dans C:\\Apps\\Client App");
    CHECK(localize_message("Client App 1.2.0 installed in C:\\X (restart Windows to finish installing the prerequisites)", "fr") ==
          "Client App 1.2.0 installé dans C:\\X (redémarrez Windows pour terminer l'installation des prérequis)");
    CHECK(localize_message("Downloading MonApp-1.0.0-win-x64.zip", "fr") == "Téléchargement de MonApp-1.0.0-win-x64.zip");
}

TEST_CASE("messages: a message inside another one is translated too")
{
    CHECK(localize_message("checksum mismatch for a.zip (rollback incomplete, run repair)", "fr") ==
          "somme de contrôle incorrecte pour a.zip (annulation incomplète, lancez une réparation)");
    CHECK(localize_message("invalid manifest:\n/app/id: required", "fr") == "manifeste invalide :\n/app/id: required");
}

TEST_CASE("key rotation: the chain is followed only through valid links")
{
    const std::string k1 = generate_key_pair().secret_key, k2 = generate_key_pair().secret_key, k3 = generate_key_pair().secret_key;
    const std::string p1 = public_key_of(k1), p2 = public_key_of(k2), p3 = public_key_of(k3);
    const KeyRotation a  = make_key_rotation("mrmybal.app", k1, p2);
    const KeyRotation b  = make_key_rotation("mrmybal.app", k2, p3);

    CHECK(follow_key_rotations({a, b}, "mrmybal.app", p1) == p3);
    CHECK(follow_key_rotations({a, b}, "mrmybal.app", p2) == p3);   // installed after the first rotation
    CHECK(follow_key_rotations({b}, "mrmybal.app", p1) == p1);      // a missing link: no jump
    CHECK(follow_key_rotations({a}, "mrmybal.other", p1) == p1);    // bound to the application

    KeyRotation forged = b;
    forged.from        = p1;   // claims to come from the trusted key, but signed by k2
    CHECK(follow_key_rotations({forged}, "mrmybal.app", p1) == p1);
}

TEST_CASE("manifest: startup confirmation settings")
{
    auto ok = parse_manifest(nlohmann::json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.app", "name": "App", "publisher": "Me" },
        "source": { "github": "MrMybal/App" },
        "platforms": { "windows": { "main_executable": "App.exe" } },
        "update": { "confirm_startup": true, "confirm_attempts": 5 },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })"));
    REQUIRE(ok.ok());
    CHECK(ok.manifest->update.confirm_startup);
    CHECK(ok.manifest->update.confirm_attempts == 5);

    auto bad = parse_manifest(nlohmann::json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.app", "name": "App", "publisher": "Me" },
        "source": { "github": "MrMybal/App" },
        "platforms": { "windows": { "main_executable": "App.exe" } },
        "update": { "confirm_attempts": 0 },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })"));
    CHECK(!bad.ok());
}
