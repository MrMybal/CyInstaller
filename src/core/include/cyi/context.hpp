#pragma once

#include "cyi/events.hpp"

#include <atomic>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

struct Manifest;

// Questions asked to the user. The console and the future CyUI interface implement it;
// non-interactive runs use NonInteractivePrompt.
class Prompt {
public:
    virtual ~Prompt() = default;
    virtual bool interactive() const = 0;
    virtual bool confirm(std::string_view question, bool default_answer) = 0;

    // Asks the option values. `current` holds every option with its current/default value;
    // the answer must contain every option too. `all` includes the collapsed ("advanced") pages.
    virtual nlohmann::json ask_options(const Manifest&, const nlohmann::json& current, bool /*all*/,
                                       const std::string& /*lang*/)
    {
        return current;
    }
    // Asks which optional components to install. `current` is the current selection.
    virtual std::vector<std::string> ask_components(const Manifest&, const std::vector<std::string>& current,
                                                    const std::string& /*lang*/)
    {
        return current;
    }
};

class NonInteractivePrompt final : public Prompt {
public:
    explicit NonInteractivePrompt(bool assume_yes) : assume_yes_(assume_yes) {}
    bool interactive() const override { return false; }
    bool confirm(std::string_view, bool default_answer) override { return assume_yes_ || default_answer; }

private:
    bool assume_yes_;
};

class CancellationToken {
public:
    void cancel() noexcept { cancelled_ = true; }
    void reset() noexcept { cancelled_ = false; }   // before a new operation: a past request does not cancel it
    bool cancelled() const noexcept { return cancelled_; }
    void throw_if_cancelled() const;   // throws cyi::Error(Cancelled)

private:
    std::atomic<bool> cancelled_{false};
};

struct OperationContext {
    EventSink&         events;
    Prompt&            prompt;
    CancellationToken& cancel;
    bool               assume_yes = false;   // --yes
    std::string        lang;                 // UI language for localized texts
};

} // namespace cyi
