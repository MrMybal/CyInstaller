#include "cyi/options.hpp"

namespace cyi {

bool evaluate_condition(const json& c, const json& values)
{
    if (c.is_null()) return true;
    if (!c.is_object()) return false;

    if (auto it = c.find("all"); it != c.end()) {
        for (const auto& sub : *it)
            if (!evaluate_condition(sub, values)) return false;
        return true;
    }
    if (auto it = c.find("any"); it != c.end()) {
        for (const auto& sub : *it)
            if (evaluate_condition(sub, values)) return true;
        return false;
    }
    if (auto it = c.find("not"); it != c.end()) return !evaluate_condition(*it, values);

    if (auto it = c.find("option"); it != c.end() && it->is_string()) {
        const std::string id = it->get<std::string>();
        if (!values.is_object() || !values.contains(id)) return false;
        const json& v = values[id];
        if (auto eq = c.find("equals"); eq != c.end()) return v == *eq;
        if (auto in = c.find("in"); in != c.end() && in->is_array()) {
            for (const auto& candidate : *in)
                if (v == candidate) return true;
            return false;
        }
    }
    return false;
}

} // namespace cyi
