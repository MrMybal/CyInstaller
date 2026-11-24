#pragma once

#include <cyi/context.hpp>

namespace cyi::cli {

// Asks questions in the console (docs/07-cli.md §6). Reads answers from stdin, which may also be
// a pipe when --interactive is given explicitly (scripts, tests).
class ConsolePrompt final : public Prompt {
public:
    explicit ConsolePrompt(std::string lang = {}) : lang_(std::move(lang)) {}
    bool interactive() const override { return true; }
    bool confirm(std::string_view question, bool default_answer) override;
    nlohmann::json ask_options(const Manifest& manifest, const nlohmann::json& current, bool all,
                               const std::string& lang) override;
    std::vector<std::string> ask_components(const Manifest& manifest, const std::vector<std::string>& current,
                                            const std::string& lang) override;

private:
    std::string lang_;
};

bool stdin_is_console();

} // namespace cyi::cli
