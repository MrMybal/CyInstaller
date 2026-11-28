#include "cyi/events.hpp"

#include "cyi/error.hpp"
#include "cyi/messages.hpp"
#include "cyi/text.hpp"
#include "cyi/version.hpp"
#include "sys.hpp"

#include "cyi/platform.hpp"

#include <cmath>
#include <cstdio>
#include <ctime>
#include <iostream>

namespace cyi {

using json = nlohmann::json;
using namespace std::chrono_literals;

std::string_view to_string(LogLevel l) noexcept
{
    switch (l) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info:  return "info";
    case LogLevel::Warn:  return "warn";
    case LogLevel::Error: return "error";
    }
    return "info";
}

std::string_view to_string(StepStatus s) noexcept
{
    switch (s) {
    case StepStatus::Start:   return "start";
    case StepStatus::Done:    return "done";
    case StepStatus::Skipped: return "skipped";
    case StepStatus::Failed:  return "failed";
    }
    return "start";
}

namespace {

std::string human_size(uint64_t bytes)
{
    const char* units[] = {"B", "KB", "MB", "GB"};
    double      v       = static_cast<double>(bytes);
    int         u       = 0;
    while (v >= 1024 && u < 3) {
        v /= 1024;
        ++u;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), u == 0 ? "%.0f %s" : "%.1f %s", v, units[u]);
    return buf;
}

} // namespace

// --- TextEventSink ----------------------------------------------------------------------------

TextEventSink::TextEventSink(bool quiet, bool verbose, std::string lang) : quiet_(quiet), verbose_(verbose), lang_(std::move(lang)) {}

void TextEventSink::end_progress_line()
{
    if (progress_line_) {
        std::cout << "\n";
        progress_line_ = false;
    }
}

void TextEventSink::start(std::string_view, std::string_view) {}

void TextEventSink::step(std::string_view, StepStatus status, std::string_view label)
{
    std::lock_guard lock(mutex_);
    if (quiet_) return;
    end_progress_line();
    const std::string text = localize_message(label, lang_);
    if (status == StepStatus::Start && !label.empty()) std::cout << "- " << text << "\n";
    else if (status == StepStatus::Failed && !label.empty()) std::cout << (french() ? "  échec : " : "  failed: ") << text << "\n";
    std::cout.flush();
}

void TextEventSink::progress(std::string_view, uint64_t current, uint64_t total)
{
    std::lock_guard lock(mutex_);
    if (quiet_) return;
    const auto now = std::chrono::steady_clock::now();
    if (current != total && now - last_progress_ < 100ms) return;
    last_progress_ = now;

    std::string line = "  " + human_size(current);
    if (total > 0) {
        const int pct    = static_cast<int>(current * 100 / total);
        const int filled = pct / 5;
        line += " / " + human_size(total) + "  [" + std::string(filled, '#') + std::string(20 - filled, '.') + "] " +
                std::to_string(pct) + " %";
    }
    std::cout << "\r" << line << "    " << std::flush;
    progress_line_ = true;
}

void TextEventSink::log(LogLevel level, std::string_view message)
{
    std::lock_guard lock(mutex_);
    if (level == LogLevel::Debug && !verbose_) return;
    if (quiet_ && level != LogLevel::Error) return;
    end_progress_line();
    auto& out = level == LogLevel::Error ? std::cerr : std::cout;
    if (level == LogLevel::Warn) out << (french() ? "  attention : " : "  warning: ");
    else if (level == LogLevel::Error) out << (french() ? "erreur : " : "error: ");
    else out << "  ";
    out << localize_message(message, lang_) << "\n" << std::flush;
}

void TextEventSink::result(const json& r)
{
    std::lock_guard lock(mutex_);
    end_progress_line();
    if (r.value("code", 0) != 0) {
        std::cerr << (french() ? "erreur : " : "error: ") << localize_message(r.value("message", std::string("operation failed")), lang_) << "\n";
    } else if (!quiet_ && r.contains("message")) {
        std::cout << localize_message(r["message"].get<std::string>(), lang_) << "\n";
    }
    std::cout.flush();
}

// --- JsonEventSink ----------------------------------------------------------------------------

void JsonEventSink::emit(json event)
{
    event["v"] = kProtocol;
    std::ostream& out = out_ ? *out_ : std::cout;
    out << event.dump(-1, ' ', false, json::error_handler_t::replace) << "\n" << std::flush;
}

void replay_json_events(std::istream& in, EventSink& sink)
{
    const auto level_of = [](const std::string& l) {
        return l == "debug" ? LogLevel::Debug : l == "warn" ? LogLevel::Warn : l == "error" ? LogLevel::Error : LogLevel::Info;
    };
    const auto status_of = [](const std::string& s) {
        return s == "done" ? StepStatus::Done : s == "skipped" ? StepStatus::Skipped : s == "failed" ? StepStatus::Failed : StepStatus::Start;
    };
    std::string line;
    while (std::getline(in, line)) {
        json e;
        try {
            e = json::parse(line);
        } catch (const json::exception&) {
            continue;
        }
        if (!e.is_object()) continue;
        const std::string type = e.value("type", "");
        if (type == "start") sink.start(e.value("operation", ""), e.value("app_id", ""));
        else if (type == "step") sink.step(e.value("step", ""), status_of(e.value("status", "")), e.value("label", ""));
        else if (type == "progress") sink.progress(e.value("step", ""), e.value("current", uint64_t{0}), e.value("total", uint64_t{0}));
        else if (type == "log") sink.log(level_of(e.value("level", "")), e.value("message", ""));
        else if (type == "result") {
            e.erase("type");
            e.erase("v");
            sink.result(e);
        }
    }
}

void JsonEventSink::start(std::string_view operation, std::string_view app_id)
{
    std::lock_guard lock(mutex_);
    emit({{"type", "start"}, {"operation", operation}, {"app_id", app_id}, {"pid", static_cast<int>(current_process_id())}});
}

void JsonEventSink::step(std::string_view step, StepStatus status, std::string_view label)
{
    std::lock_guard lock(mutex_);
    json            e = {{"type", "step"}, {"step", step}, {"status", to_string(status)}};
    if (!label.empty()) e["label"] = label;
    emit(std::move(e));
}

void JsonEventSink::progress(std::string_view step, uint64_t current, uint64_t total)
{
    std::lock_guard lock(mutex_);
    const auto      now = std::chrono::steady_clock::now();
    if (current != total && now - last_progress_ < 100ms) return;
    last_progress_ = now;
    json e         = {{"type", "progress"}, {"step", step}, {"current", current}, {"total", total}};
    if (total > 0) e["percent"] = std::round(static_cast<double>(current) * 1000.0 / static_cast<double>(total)) / 10.0;
    emit(std::move(e));
}

void JsonEventSink::log(LogLevel level, std::string_view message)
{
    std::lock_guard lock(mutex_);
    emit({{"type", "log"}, {"level", to_string(level)}, {"message", message}});
}

void JsonEventSink::result(const json& r)
{
    std::lock_guard lock(mutex_);
    json            e = r;
    e["type"]         = "result";
    emit(std::move(e));
}

// --- FileEventSink ----------------------------------------------------------------------------

FileEventSink::FileEventSink(const std::wstring& path) { file_ = sys::open_file(std::filesystem::path(path), "ab"); }

FileEventSink::~FileEventSink()
{
    if (file_) std::fclose(file_);
}

void FileEventSink::write(std::string_view line)
{
    std::lock_guard lock(mutex_);
    if (!file_) return;
    const std::string ts = utc_now_iso8601();
    std::fprintf(file_, "%s %.*s\n", ts.c_str(), static_cast<int>(line.size()), line.data());
    std::fflush(file_);
}

void FileEventSink::start(std::string_view operation, std::string_view app_id)
{
    write("start " + std::string(operation) + " " + std::string(app_id) + " (engine " + std::string(kEngineVersion) + ")");
}

void FileEventSink::step(std::string_view step, StepStatus status, std::string_view label)
{
    write("step " + std::string(step) + " " + std::string(to_string(status)) +
          (label.empty() ? "" : " - " + std::string(label)));
}

void FileEventSink::log(LogLevel level, std::string_view message)
{
    write("[" + std::string(to_string(level)) + "] " + std::string(message));
}

// A message that is not valid UTF-8 (a system error text in another code page) never makes the log throw.
void FileEventSink::result(const json& r) { write("result " + r.dump(-1, ' ', false, json::error_handler_t::replace)); }

// --- TeeEventSink -----------------------------------------------------------------------------

void TeeEventSink::start(std::string_view o, std::string_view a)
{
    for (auto* s : sinks_) s->start(o, a);
}
void TeeEventSink::step(std::string_view st, StepStatus status, std::string_view label)
{
    for (auto* s : sinks_) s->step(st, status, label);
}
void TeeEventSink::progress(std::string_view st, uint64_t c, uint64_t t)
{
    for (auto* s : sinks_) s->progress(st, c, t);
}
void TeeEventSink::log(LogLevel l, std::string_view m)
{
    for (auto* s : sinks_) s->log(l, m);
}
void TeeEventSink::result(const json& r)
{
    for (auto* s : sinks_) s->result(r);
}

} // namespace cyi
