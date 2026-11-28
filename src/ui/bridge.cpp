#include "bridge.hpp"

#include <cyi/error.hpp>
#include <cyi/messages.hpp>

#include <algorithm>

namespace cyi::ui {

using json = nlohmann::json;

// --- UiSink ---------------------------------------------------------------------------------------

void UiSink::start(std::string_view, std::string_view) {}

void UiSink::set_lang(std::string lang)
{
    std::lock_guard lock(mutex_);
    lang_ = std::move(lang);
}

void UiSink::step(std::string_view step, StepStatus status, std::string_view label_en)
{
    std::lock_guard   lock(mutex_);
    const std::string translated = localize_message(label_en, lang_);
    const std::string_view label = translated;
    auto it = std::find_if(data_.steps.begin(), data_.steps.end(), [&](const StepView& s) { return s.id == step; });
    if (it == data_.steps.end() || (status == StepStatus::Start && it->status != StepStatus::Start)) {
        // A step can run several times (one download per prerequisite): each run is a line.
        data_.steps.push_back({std::string(step), std::string(label), status});
        it = data_.steps.end() - 1;
    } else {
        it->status = status;
        if (!label.empty()) it->label = label;
    }
    if (status == StepStatus::Start) {
        if (!label.empty()) data_.current_label = label;
        data_.progress_current = data_.progress_total = 0;
    }
}

void UiSink::progress(std::string_view, uint64_t current, uint64_t total)
{
    std::lock_guard lock(mutex_);
    data_.progress_current = current;
    data_.progress_total   = total;
}

void UiSink::log(LogLevel level, std::string_view message_en)
{
    if (level == LogLevel::Debug) return;
    std::lock_guard   lock(mutex_);
    const std::string message = localize_message(message_en, lang_);
    std::string line = std::string(level == LogLevel::Warn ? "! " : level == LogLevel::Error ? "x " : "") + message;
    data_.log.push_back(line);
    if (data_.log.size() > 400) data_.log.erase(data_.log.begin());
    if (level == LogLevel::Warn) data_.warnings.emplace_back(message);
}

void UiSink::result(const json&) {}

Snapshot UiSink::snapshot() const
{
    std::lock_guard lock(mutex_);
    return data_;
}

void UiSink::reset()
{
    std::lock_guard lock(mutex_);
    data_ = {};
}

// --- UiPrompt -------------------------------------------------------------------------------------

bool UiPrompt::confirm(std::string_view question, bool default_answer)
{
    if (auto_answer_) return default_answer;
    std::unique_lock lock(mutex_);
    if (aborted_) return false;
    question_ = Question{std::string(question), default_answer};
    reply_.reset();
    cv_.wait(lock, [&] { return reply_.has_value() || aborted_; });
    question_.reset();
    return reply_.value_or(false);
}

std::optional<Question> UiPrompt::pending() const
{
    std::lock_guard lock(mutex_);
    return question_;
}

void UiPrompt::answer(bool yes)
{
    {
        std::lock_guard lock(mutex_);
        reply_ = yes;
    }
    cv_.notify_all();
}

void UiPrompt::abort()
{
    {
        std::lock_guard lock(mutex_);
        aborted_ = true;
    }
    cv_.notify_all();
}

// --- Runner ---------------------------------------------------------------------------------------

Runner::~Runner()
{
    cancel_.cancel();
    prompt_.abort();
    if (thread_.joinable()) thread_.join();
}

void Runner::start(Task task, std::string lang)
{
    if (thread_.joinable()) thread_.join();
    cancel_.reset();   // a Cancel clicked during the previous operation (the check) is not for this one
    sink_.reset();
    sink_.set_lang(lang);
    finished_ = false;
    running_  = true;
    started_  = true;
    thread_   = std::thread([this, task = std::move(task), lang = std::move(lang)] {
        OperationContext ctx{sink_, prompt_, cancel_, false, lang};
        json             r;
        try {
            r = task(ctx);
        } catch (const Error& e) {
            r = {{"code", static_cast<int>(e.code())}, {"status", "error"}, {"error", exit_code_name(e.code())}, {"message", e.what()}};
        } catch (const std::exception& e) {
            r = {{"code", 1}, {"status", "error"}, {"error", "ERROR"}, {"message", e.what()}};
        }
        if (!r.contains("code")) r["code"] = 0;
        if (r.contains("message") && r["message"].is_string())   // shown to the user: translated
            r["message"] = localize_message(r["message"].get<std::string>(), lang);
        {
            std::lock_guard lock(mutex_);
            result_ = std::move(r);
        }
        running_  = false;
        finished_ = true;
    });
}

json Runner::result() const
{
    std::lock_guard lock(mutex_);
    return result_;
}

int Runner::code() const { return result().value("code", 1); }

} // namespace cyi::ui
