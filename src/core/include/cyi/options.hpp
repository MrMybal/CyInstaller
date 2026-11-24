#pragma once

#include "cyi/manifest.hpp"
#include "cyi/variables.hpp"

#include <string>
#include <vector>

namespace cyi {

// Evaluates a "when" condition (docs/03-manifest.md §8) against option values.
// A null condition is always true.
bool evaluate_condition(const json& condition, const json& option_values);

// Option values with every default applied; string defaults have their variables resolved.
json default_option_values(const Manifest& manifest, const Variables& vars);

// Merges user-provided values over the defaults and validates them.
// Unknown keys and invalid values are reported in `errors`.
json merge_option_values(const Manifest& manifest, const json& defaults, const json& provided,
                         std::vector<std::string>& errors);

// Adds "options.<id>" variables (bool -> "true"/"false", numbers as text, lists joined with ';').
void add_option_variables(Variables& vars, const json& option_values);

} // namespace cyi
