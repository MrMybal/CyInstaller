#pragma once

// Translation of the engine's messages for people (docs/07-cli.md §5).
//
// The engine writes its messages in English: they are part of the JSON protocol that applications
// read, and stay stable. What is shown to a person (console text, the interface) goes through
// localize_message(), which recognizes the message among the known templates ("{} is not
// installed") and returns it in the requested language. An unknown message is returned unchanged.

#include <string>
#include <string_view>

namespace cyi {

// `lang`: "fr", "fr-FR"... Anything else returns `message` as is.
std::string localize_message(std::string_view message, std::string_view lang);

} // namespace cyi
