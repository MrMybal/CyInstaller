#include "console_prompt.hpp"

#include <cyi/manifest.hpp>
#include <cyi/messages.hpp>
#include <cyi/options.hpp>
#include <cyi/text.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <algorithm>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>

namespace cyi::cli {

using json = nlohmann::json;

namespace {

bool read_line(std::string& line)
{
#ifdef _WIN32
    // A console gives its text in its own code page through the byte functions: an "é" typed in a
    // folder name would not be UTF-8. Read as Unicode, then converted.
    const HANDLE in   = GetStdHandle(STD_INPUT_HANDLE);
    DWORD        mode = 0;
    if (in && in != INVALID_HANDLE_VALUE && GetConsoleMode(in, &mode)) {
        std::wstring wide;
        for (;;) {
            wchar_t buf[256];
            DWORD   n = 0;
            if (!ReadConsoleW(in, buf, static_cast<DWORD>(std::size(buf)), &n, nullptr) || n == 0) {
                if (wide.empty()) return false;
                break;
            }
            wide.append(buf, n);
            if (wide.back() == L'\n') break;
        }
        while (!wide.empty() && (wide.back() == L'\n' || wide.back() == L'\r')) wide.pop_back();
        line = narrow(wide);
        return true;
    }
#endif
    if (!std::getline(std::cin, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    // Text piped by PowerShell may start with a UTF-8 byte order mark.
    if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
    return true;
}

std::string trim(std::string s)
{
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

std::vector<std::string> split_list(const std::string& s)
{
    std::vector<std::string> out;
    std::stringstream        ss(s);
    std::string              item;
    while (std::getline(ss, item, ',')) {
        item = trim(item);
        if (!item.empty()) out.push_back(item);
    }
    return out;
}

std::string value_text(const json& v)
{
    if (v.is_string()) return v.get<std::string>();
    if (v.is_boolean()) return v.get<bool>() ? "yes" : "no";
    if (v.is_array()) {
        std::string s;
        for (const auto& i : v) s += (s.empty() ? "" : ",") + (i.is_string() ? i.get<std::string>() : i.dump());
        return s;
    }
    return v.dump();
}

std::string choices_text(const OptionDef& o, const std::string& lang)
{
    std::string s;
    for (const auto& c : o.choices) {
        const std::string label = c.label.get(lang);
        s += (s.empty() ? "" : ", ") + c.value + (label.empty() || label == c.value ? "" : " = " + label);
    }
    return s;
}

const OptionChoice* find_choice(const OptionDef& o, const std::string& answer)
{
    for (const auto& c : o.choices)
        if (iequals(c.value, answer)) return &c;
    // Also accept the position in the list ("2").
    if (!answer.empty() && answer.size() <= 6 &&
        std::all_of(answer.begin(), answer.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) {
        const size_t i = std::stoul(answer);   // at most six digits: always fits
        if (i >= 1 && i <= o.choices.size()) return &o.choices[i - 1];
    }
    return nullptr;
}

// Asks one option until the answer is valid. Empty answer = keep the current value.
json ask_option(const OptionDef& o, const json& current, const std::string& lang)
{
    const std::string label = o.label.get(lang).empty() ? o.id : o.label.get(lang);
    const std::string help  = o.description.get(lang);
    while (true) {
        if (!help.empty()) std::cout << "  (" << help << ")\n";
        std::cout << "  " << label;
        if (o.type == OptionType::Choice || o.type == OptionType::MultiChoice) std::cout << " {" << choices_text(o, lang) << "}";
        if (o.type == OptionType::Bool) std::cout << (current.get<bool>() ? " [Y/n]" : " [y/N]");
        else std::cout << " [" << value_text(current) << "]";
        std::cout << " : " << std::flush;

        std::string line;
        if (!read_line(line)) return current;
        const std::string a = trim(line);
        if (a.empty()) return current;

        switch (o.type) {
        case OptionType::Bool: {
            const std::string l = to_lower_ascii(a);
            if (l == "y" || l == "yes" || l == "o" || l == "oui" || l == "true" || l == "1") return true;
            if (l == "n" || l == "no" || l == "non" || l == "false" || l == "0") return false;
            break;
        }
        case OptionType::Int:
            try {
                size_t     used = 0;
                const long long v = std::stoll(a, &used);
                if (used == a.size() && (!o.min || v >= *o.min) && (!o.max || v <= *o.max)) return v;
            } catch (...) {
            }
            break;
        case OptionType::Number:
            try {
                size_t       used = 0;
                const double v    = std::stod(a, &used);
                if (used == a.size() && (!o.min || v >= *o.min) && (!o.max || v <= *o.max)) return v;
            } catch (...) {
            }
            break;
        case OptionType::Choice:
            if (const auto* c = find_choice(o, a)) return c->value;
            break;
        case OptionType::MultiChoice: {
            json values = json::array();
            bool ok     = true;
            for (const auto& item : split_list(a)) {
                const auto* c = find_choice(o, item);
                if (!c) ok = false;
                else values.push_back(c->value);
            }
            if (ok) return values;
            break;
        }
        case OptionType::String:
        case OptionType::Text:
        case OptionType::Path:
            if (o.max_length && a.size() > *o.max_length) break;
            if (o.min_length && a.size() < *o.min_length) break;
            if (!o.pattern.empty() && !std::regex_match(a, std::regex(o.pattern))) break;
            return a;
        }
        std::cout << "  invalid value, try again\n";
    }
}

} // namespace

bool stdin_is_console()
{
#ifdef _WIN32
    DWORD mode = 0;
    return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
#else
    return ::isatty(STDIN_FILENO) != 0;
#endif
}

bool ConsolePrompt::confirm(std::string_view question, bool default_answer)
{
    while (true) {
        std::cout << localize_message(question, lang_) << (default_answer ? " [Y/n] " : " [y/N] ") << std::flush;
        std::string line;
        if (!read_line(line)) return default_answer;
        const std::string a = to_lower_ascii(trim(line));
        if (a.empty()) return default_answer;
        if (a == "y" || a == "yes" || a == "o" || a == "oui") return true;
        if (a == "n" || a == "no" || a == "non") return false;
    }
}

json ConsolePrompt::ask_options(const Manifest& m, const json& current, bool all, const std::string& lang)
{
    json values = current;
    if (m.options.empty()) return values;

    // Pages in manifest order, then the options of undeclared pages ("general").
    std::vector<std::string> pages;
    for (const auto& p : m.option_pages) pages.push_back(p.id);
    for (const auto& o : m.options)
        if (std::find(pages.begin(), pages.end(), o.page) == pages.end()) pages.push_back(o.page);

    for (const auto& page_id : pages) {
        const OptionPage* page = m.find_page(page_id);
        if (page && page->collapsed && !all) continue;
        bool title_shown = false;
        for (const auto& o : m.options) {
            if (o.page != page_id || !evaluate_condition(o.when, values)) continue;
            if (!title_shown) {
                const std::string title = page && !page->title.get(lang).empty() ? page->title.get(lang) : "Settings";
                std::cout << "\n" << title << "\n";
                if (page && !page->description.get(lang).empty()) std::cout << page->description.get(lang) << "\n";
                title_shown = true;
            }
            values[o.id] = ask_option(o, values.value(o.id, o.default_value), lang);
        }
    }
    std::cout << "\n";
    return values;
}

std::vector<std::string> ConsolePrompt::ask_components(const Manifest& m, const std::vector<std::string>& current,
                                                       const std::string& lang)
{
    std::cout << "\nComponents\n";
    for (const auto& c : m.components) {
        const bool selected = std::find(current.begin(), current.end(), c.id) != current.end();
        const std::string label = c.label.get(lang).empty() ? c.id : c.label.get(lang);
        std::cout << "  [" << (selected ? 'x' : ' ') << "] " << c.id << " - " << label << (c.required ? " (required)" : "")
                  << "\n";
    }
    while (true) {
        std::string list;
        for (const auto& id : current) list += (list.empty() ? "" : ",") + id;
        std::cout << "  Components to install [" << list << "] : " << std::flush;
        std::string line;
        if (!read_line(line) || trim(line).empty()) return current;
        std::vector<std::string> chosen = split_list(line);
        const bool ok = std::all_of(chosen.begin(), chosen.end(), [&](const std::string& id) { return m.find_component(id); });
        if (ok) return chosen;
        std::cout << "  unknown component, try again\n";
    }
}

} // namespace cyi::cli
