#pragma once
#include "project.hpp"
#include "host.hpp"
#include "bridge.hpp"

namespace cyi::studio {
class Studio {
public:
    Studio(ui::Host& host, std::string lang, fs::path engine, fs::path capture = {});
    void open(const fs::path& file, const std::function<void(Project&)>& configure = {}, const fs::path& secret = {});
    void frame();
    bool done() const { return done_; }
private:
    enum class Action { None, New, Open, Close };
    const char* tr(const char* en, const char* fr) const;
    void draw();
    void draw_project();
    void draw_application();
    void draw_package();
    void draw_install();
    void draw_components();
    void draw_prerequisites();
    void draw_shortcuts();
    void draw_signing();
    void draw_json();
    void draw_generate();
    void do_action(Action action);
    void request(Action action);
    bool save();
    void attempt(const std::function<void()>& action);
    void validate(bool build);
    void generate();
    void error(const std::exception& e);
    void field(const char* pointer, const char* en, const char* fr);
    void flag(const char* pointer, const char* en, const char* fr, bool fallback);
    void path_field(const char* id, const char* en, const char* fr, fs::path& path, bool folder, bool persistent = true);
    void localized(json& value, const char* name);
    void asset(const char* key, const char* en, const char* fr);

    ui::Host& host_;
    std::string lang_;
    fs::path engine_, capture_, secret_;
    fs::path root_secret_;
    std::string root_keys_text_;
    uint64_t root_version_ = 1;
    int root_days_ = 30;
    bool root_keys_initialized_ = false, root_revoke_all_ = false;
    std::optional<Project> project_;
    ui::Runner runner_;
    std::vector<Issue> issues_;
    std::string status_, raw_;
    std::map<std::string,std::string> path_buffers_;
    bool dirty_ = false, raw_dirty_ = false, done_ = false, result_seen_ = true;
    int page_ = 0, frames_ = 0;
    Action pending_ = Action::None;
    bool key_dialog_ = false;
};
}
