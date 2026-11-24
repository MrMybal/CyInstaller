#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

enum class LogLevel { Debug, Info, Warn, Error };
enum class StepStatus { Start, Done, Skipped, Failed };

std::string_view to_string(LogLevel l) noexcept;
std::string_view to_string(StepStatus s) noexcept;

// Receives everything an operation reports (docs/07-cli.md §5).
class EventSink {
public:
    virtual ~EventSink() = default;
    virtual void start(std::string_view operation, std::string_view app_id)                       = 0;
    virtual void step(std::string_view step, StepStatus status, std::string_view label = {})       = 0;
    virtual void progress(std::string_view step, uint64_t current, uint64_t total)               = 0;
    virtual void log(LogLevel level, std::string_view message)                                    = 0;
    virtual void result(const nlohmann::json& result)                                             = 0;
};

// Human-readable console output.
class TextEventSink final : public EventSink {
public:
    TextEventSink(bool quiet, bool verbose);
    void start(std::string_view operation, std::string_view app_id) override;
    void step(std::string_view step, StepStatus status, std::string_view label) override;
    void progress(std::string_view step, uint64_t current, uint64_t total) override;
    void log(LogLevel level, std::string_view message) override;
    void result(const nlohmann::json& result) override;

private:
    void end_progress_line();

    bool                                  quiet_;
    bool                                  verbose_;
    bool                                  progress_line_ = false;
    std::chrono::steady_clock::time_point last_progress_{};
    std::mutex                            mutex_;
};

// JSON Lines on stdout, one object per event, each with "v" and "type".
class JsonEventSink final : public EventSink {
public:
    void start(std::string_view operation, std::string_view app_id) override;
    void step(std::string_view step, StepStatus status, std::string_view label) override;
    void progress(std::string_view step, uint64_t current, uint64_t total) override;
    void log(LogLevel level, std::string_view message) override;
    void result(const nlohmann::json& result) override;

private:
    void emit(nlohmann::json event);

    std::chrono::steady_clock::time_point last_progress_{};
    std::mutex                            mutex_;
};

// Appends timestamped lines to a log file.
class FileEventSink final : public EventSink {
public:
    explicit FileEventSink(const std::wstring& path);
    ~FileEventSink() override;
    void start(std::string_view operation, std::string_view app_id) override;
    void step(std::string_view step, StepStatus status, std::string_view label) override;
    void progress(std::string_view, uint64_t, uint64_t) override {}
    void log(LogLevel level, std::string_view message) override;
    void result(const nlohmann::json& result) override;

private:
    void write(std::string_view line);

    std::FILE* file_ = nullptr;
    std::mutex mutex_;
};

// Forwards every event to several sinks.
class TeeEventSink final : public EventSink {
public:
    void add(EventSink* sink) { sinks_.push_back(sink); }
    void start(std::string_view operation, std::string_view app_id) override;
    void step(std::string_view step, StepStatus status, std::string_view label) override;
    void progress(std::string_view step, uint64_t current, uint64_t total) override;
    void log(LogLevel level, std::string_view message) override;
    void result(const nlohmann::json& result) override;

private:
    std::vector<EventSink*> sinks_;
};

} // namespace cyi
