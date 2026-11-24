#include "app.hpp"

#include <cyi/options.hpp>
#include <cyi/text.hpp>

#include "cyui_include.hpp"

#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <regex>
#include <unordered_map>

namespace cyi::ui {

const char* T(const char* english)
{
    static std::unordered_map<std::string, std::string> cache;   // UI thread only
    auto it = cache.find(english);
    if (it == cache.end()) it = cache.emplace(english, cyui::tr(english)).first;
    return it->second.c_str();
}

std::string human_size(uint64_t bytes)
{
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double      v       = static_cast<double>(bytes);
    int         u       = 0;
    while (v >= 1024 && u < 4) {
        v /= 1024;
        ++u;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), u == 0 ? "%.0f %s" : "%.1f %s", v, units[u]);
    return buf;
}

namespace {

int resize_callback(ImGuiInputTextCallbackData* data)
{
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* s = static_cast<std::string*>(data->UserData);
        s->resize(static_cast<size_t>(data->BufTextLen));
        data->Buf = s->data();
    }
    return 0;
}

} // namespace

bool input_text(const char* id, std::string& value, bool multiline, float width)
{
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;
    if (value.capacity() < 16) value.reserve(16);
    if (multiline)
        return ImGui::InputTextMultiline(id, value.data(), value.capacity() + 1, ImVec2(width, ImGui::GetTextLineHeight() * 5),
                                         flags, resize_callback, &value);
    ImGui::SetNextItemWidth(width);
    return ImGui::InputText(id, value.data(), value.capacity() + 1, flags, resize_callback, &value);
}

std::optional<fs::path> pick_folder(HWND owner, const fs::path& start)
{
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return std::nullopt;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    // Start in the nearest existing parent.
    fs::path existing = start;
    std::error_code ec;
    while (!existing.empty() && !fs::exists(existing, ec) && existing != existing.parent_path()) existing = existing.parent_path();
    IShellItem* folder = nullptr;
    if (!existing.empty() && SUCCEEDED(SHCreateItemFromParsingName(existing.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
        dlg->SetFolder(folder);
        folder->Release();
    }
    std::optional<fs::path> out;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                out = fs::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return out;
}

void native_path_options(const Manifest& m, json& values)
{
    for (const auto& o : m.options) {
        if (o.type != OptionType::Path || !values.contains(o.id) || !values[o.id].is_string()) continue;
        std::string v = values[o.id].get<std::string>();
        if (v.size() > 2 && v[1] == ':') std::replace(v.begin(), v.end(), '/', '\\');
        values[o.id] = v;
    }
}

uint64_t folder_size(const fs::path& dir)
{
    uint64_t        total = 0;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return 0;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    }
    return total;
}

void open_path(const std::string& path_or_url)
{
    ShellExecuteW(nullptr, L"open", widen(path_or_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool option_widget(const OptionDef& o, OptionEditor& ed, const std::string& lang)
{
    json&             v     = ed.values[o.id];
    const std::string label = o.label.get(lang).empty() ? o.id : o.label.get(lang);
    const std::string help  = o.description.get(lang);
    const std::string id    = "##opt_" + o.id;
    bool              changed = false;

    cyui::property(label.c_str(), help.empty() ? nullptr : help.c_str());
    switch (o.type) {
    case OptionType::Bool: {
        bool b = v.is_boolean() && v.get<bool>();
        if (cyui::toggleSwitch(id.c_str(), &b)) {
            v       = b;
            changed = true;
        }
        break;
    }
    case OptionType::Int: {
        int i = v.is_number_integer() ? v.get<int>() : 0;
        ImGui::SetNextItemWidth(cyui::dp(160));
        if (ImGui::InputInt(id.c_str(), &i)) {
            if (o.min) i = std::max(i, static_cast<int>(*o.min));
            if (o.max) i = std::min(i, static_cast<int>(*o.max));
            v       = i;
            changed = true;
        }
        break;
    }
    case OptionType::Number: {
        double d = v.is_number() ? v.get<double>() : 0.0;
        ImGui::SetNextItemWidth(cyui::dp(160));
        if (ImGui::InputDouble(id.c_str(), &d)) {
            if (o.min) d = std::max(d, *o.min);
            if (o.max) d = std::min(d, *o.max);
            v       = d;
            changed = true;
        }
        break;
    }
    case OptionType::Choice: {
        std::vector<std::string> labels;
        int                      current = 0;
        for (size_t i = 0; i < o.choices.size(); ++i) {
            const std::string l = o.choices[i].label.get(lang);
            labels.push_back(l.empty() ? o.choices[i].value : l);
            if (v.is_string() && v.get<std::string>() == o.choices[i].value) current = static_cast<int>(i);
        }
        std::vector<const char*> ptrs;
        for (const auto& l : labels) ptrs.push_back(l.c_str());
        const bool few_choices = ptrs.size() <= 3;
        if (few_choices ? cyui::segmented(id.c_str(), ptrs.data(), static_cast<int>(ptrs.size()), &current)
                  : cyui::combo(id.c_str(), &current, ptrs.data(), static_cast<int>(ptrs.size()), -1)) {
            v       = o.choices[static_cast<size_t>(current)].value;
            changed = true;
        }
        break;
    }
    case OptionType::MultiChoice: {
        if (!v.is_array()) v = json::array();
        for (const auto& c : o.choices) {
            bool on = std::find(v.begin(), v.end(), json(c.value)) != v.end();
            const std::string l = c.label.get(lang).empty() ? c.value : c.label.get(lang);
            if (ImGui::Checkbox((l + "##" + o.id + c.value).c_str(), &on)) {
                json next = json::array();
                for (const auto& other : o.choices) {
                    const bool keep = other.value == c.value ? on : std::find(v.begin(), v.end(), json(other.value)) != v.end();
                    if (keep) next.push_back(other.value);
                }
                v       = next;
                changed = true;
            }
        }
        break;
    }
    case OptionType::String:
    case OptionType::Text:
    case OptionType::Path: {
        std::string& text = ed.text[o.id];
        if (text.empty() && v.is_string()) {
            text = v.get<std::string>();
            if (o.type == OptionType::Path && text.size() > 2 && text[1] == ':') std::replace(text.begin(), text.end(), '/', '\\');
        }
        if (o.type == OptionType::Path) {
            const float browse = ImGui::CalcTextSize(T("Browse...")).x + ImGui::GetStyle().FramePadding.x * 4;
            changed |= input_text(id.c_str(), text, false, -browse);
            ImGui::SameLine();
            if (cyui::button((std::string(T("Browse...")) + "##b" + o.id).c_str())) {
                if (auto p = pick_folder(GetActiveWindow(), path_from_utf8(text))) {
                    text    = narrow(p->wstring());
                    changed = true;
                }
            }
        } else {
            changed |= input_text(id.c_str(), text, o.type == OptionType::Text);
        }
        if (changed) v = text;
        break;
    }
    }
    return changed;
}

} // namespace cyi::ui
