#pragma once

// Runs an engine operation on a worker thread and exposes its progress to the interface.
// The engine reports through EventSink and asks through Prompt: both are thread-safe here,
// and a question blocks the worker until the interface answers it.

#include <cyi/context.hpp>
#include <cyi/events.hpp>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi::ui {

struct StepView {
    std::string id;
    std::string label;
    StepStatus  status = StepStatus::Start;
};

struct Snapshot {
    std::vector<StepView>    steps;
    std::string              current_label;
    uint64_t                 progress_current = 0;
    uint64_t                 progress_total   = 0;
    std::vector<std::string> log;   // newest last
    std::vector<std::string> warnings;
};

class UiSink final : public EventSink {
public:
    void start(std::string_view operation, std::string_view app_id) override;
    void step(std::string_view step, StepStatus status, std::string_view label) override;
    void progress(std::string_view step, uint64_t current, uint64_t total) override;
    void log(LogLevel level, std::string_view message) override;
    void result(const nlohmann::json& result) override;

    Snapshot snapshot() const;
    void     reset();
    void     set_lang(std::string lang);   // labels and messages are kept translated

private:
    mutable std::mutex mutex_;
    Snapshot           data_;
    std::string        lang_;
};

struct Question {
    std::string text;
    bool        default_answer = true;
};

class UiPrompt final : public Prompt {
public:
    bool interactive() const override { return true; }
    bool confirm(std::string_view question, bool default_answer) override;

    std::optional<Question> pending() const;
    void                    answer(bool yes);
    void                    set_auto_answer(bool on) { auto_answer_ = on; }   // capture mode
    void                    abort();   // unblocks a waiting question (answer: no)

private:
    mutable std::mutex      mutex_;
    std::condition_variable cv_;
    std::optional<Question> question_;
    std::optional<bool>     reply_;
    bool                    aborted_     = false;
    std::atomic<bool>       auto_answer_ = false;
};

class Runner {
public:
    using Task = std::function<nlohmann::json(OperationContext&)>;
    ~Runner();

    void start(Task task, std::string lang);
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    bool started() const { return started_; }

    // After finished(): the result object (always has "code"), even for a failure.
    nlohmann::json result() const;
    int            code() const;

    UiSink&            sink() { return sink_; }
    UiPrompt&          prompt() { return prompt_; }
    CancellationToken& cancel() { return cancel_; }

private:
    UiSink             sink_;
    UiPrompt           prompt_;
    CancellationToken  cancel_;
    std::thread        thread_;
    std::atomic<bool>  running_{false}, finished_{false}, started_{false};
    mutable std::mutex mutex_;
    nlohmann::json     result_;
};

} // namespace cyi::ui
