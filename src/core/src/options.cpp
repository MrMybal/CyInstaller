#include "cyi/options.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <regex>

namespace cyi {

json default_option_values(const Manifest& manifest, const Variables& vars)
{
    json values = json::object();
    for (const auto& o : manifest.options) {
        json v = o.default_value;
        if (v.is_string()) v = vars.resolve(v.get<std::string>());
        values[o.id] = std::move(v);
    }
    return values;
}

namespace {

std::string number_text(double d)
{
    if (d == std::floor(d) && std::abs(d) < 1e15) return std::to_string(static_cast<long long>(d));
    return json(d).dump();
}

std::string validate_value(const OptionDef& o, const json& v)
{
    const auto in_range = [&](double d) -> std::string {
        if (o.min && d < *o.min) return "must be >= " + number_text(*o.min);
        if (o.max && d > *o.max) return "must be <= " + number_text(*o.max);
        return {};
    };
    const auto has_choice = [&](const std::string& s) {
        return std::any_of(o.choices.begin(), o.choices.end(), [&](const OptionChoice& c) { return c.value == s; });
    };

    switch (o.type) {
    case OptionType::Bool:
        return v.is_boolean() ? "" : "must be true or false";
    case OptionType::Int:
        if (!v.is_number_integer()) return "must be an integer";
        return in_range(static_cast<double>(v.get<int64_t>()));
    case OptionType::Number:
        if (!v.is_number()) return "must be a number";
        return in_range(v.get<double>());
    case OptionType::Choice:
        if (!v.is_string()) return "must be a string";
        return has_choice(v.get<std::string>()) ? "" : "is not one of the allowed choices";
    case OptionType::MultiChoice:
        if (!v.is_array()) return "must be an array of strings";
        for (const auto& item : v)
            if (!item.is_string() || !has_choice(item.get<std::string>())) return "contains an invalid choice";
        return {};
    case OptionType::String:
    case OptionType::Text:
    case OptionType::Path: {
        if (!v.is_string()) return "must be a string";
        const std::string s = v.get<std::string>();
        if (o.required && s.empty()) return "is required";
        if (o.min_length && s.size() < *o.min_length) return "is too short";
        if (o.max_length && s.size() > *o.max_length) return "is too long";
        if (!o.pattern.empty() && !s.empty() && !std::regex_match(s, std::regex(o.pattern)))
            return "does not match the expected format";
        return {};
    }
    }
    return {};
}

} // namespace

json merge_option_values(const Manifest& manifest, const json& defaults, const json& provided,
                         std::vector<std::string>& errors)
{
    json values = defaults;
    if (!provided.is_null()) {
        if (!provided.is_object()) {
            errors.push_back("options must be a JSON object");
            return values;
        }
        for (const auto& [key, value] : provided.items()) {
            if (!manifest.find_option(key)) {
                errors.push_back("unknown option \"" + key + "\"");
                continue;
            }
            values[key] = value;
        }
    }
    for (const auto& o : manifest.options) {
        if (!evaluate_condition(o.when, values)) {
            values[o.id] = defaults.value(o.id, json());   // hidden options keep their default
            continue;
        }
        if (auto msg = validate_value(o, values[o.id]); !msg.empty())
            errors.push_back("option \"" + o.id + "\" " + msg);
    }
    return values;
}

void add_option_variables(Variables& vars, const json& values)
{
    for (const auto& [key, v] : values.items()) {
        std::string text;
        if (v.is_string()) text = v.get<std::string>();
        else if (v.is_boolean()) text = v.get<bool>() ? "true" : "false";
        else if (v.is_number_integer()) text = std::to_string(v.get<int64_t>());
        else if (v.is_number()) text = v.dump();
        else if (v.is_array()) {
            for (const auto& item : v) {
                if (!text.empty()) text += ';';
                text += item.is_string() ? item.get<std::string>() : item.dump();
            }
        }
        vars.set("options." + key, std::move(text));
    }
}

} // namespace cyi
