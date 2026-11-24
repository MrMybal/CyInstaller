#include "cyi/variables.hpp"

#include "cyi/error.hpp"
#include "cyi/text.hpp"

namespace cyi {

void Variables::set(std::string name, std::string value) { vars_[std::move(name)] = std::move(value); }

void Variables::set_path(std::string name, const fs::path& value) { set(std::move(name), path_to_utf8(value)); }

bool Variables::has(std::string_view name) const { return vars_.find(name) != vars_.end(); }

const std::string* Variables::find(std::string_view name) const
{
    auto it = vars_.find(name);
    return it == vars_.end() ? nullptr : &it->second;
}

std::string Variables::resolve(std::string_view text) const
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '{' && i + 1 < text.size() && text[i + 1] == '{') {
            out += '{';
            ++i;
        } else if (c == '}' && i + 1 < text.size() && text[i + 1] == '}') {
            out += '}';
            ++i;
        } else if (c == '{') {
            const size_t end = text.find('}', i);
            if (end == std::string_view::npos)
                throw Error(ExitCode::InvalidManifest, "unterminated variable in \"" + std::string(text) + "\"");
            const std::string_view name = text.substr(i + 1, end - i - 1);
            const std::string*     v    = find(name);
            if (!v) throw Error(ExitCode::InvalidManifest, "unknown variable {" + std::string(name) + "}");
            out += *v;
            i = end;
        } else {
            out += c;
        }
    }
    return out;
}

fs::path Variables::resolve_path(std::string_view text) const
{
    const std::string resolved = resolve(text);
    if (resolved.empty()) throw Error(ExitCode::InvalidManifest, "path \"" + std::string(text) + "\" resolves to an empty string");
    fs::path p = path_from_utf8(resolved);
    if (!p.is_absolute())
        throw Error(ExitCode::InvalidManifest, "path \"" + std::string(text) + "\" is not absolute (" + resolved + ")");
    return normalize_path(p);
}

} // namespace cyi
