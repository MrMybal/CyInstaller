#pragma once

#include "cyi/context.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

// Questions of an elevated copy asked by the console that started it (docs/05-installer.md §12). The
// copy has no console of its own: it writes each question to <dir>/question-<n>.json and waits for
// <dir>/answer-<n>.json, written by the console (answer_relayed_questions). The console writes its
// process id to <dir>/parent.pid first: if it is gone, the copy stops waiting (Cancelled).
class RelayPrompt final : public Prompt {
public:
    explicit RelayPrompt(fs::path dir);
    bool interactive() const override { return true; }
    bool confirm(std::string_view question, bool default_answer) override;
    nlohmann::json ask_options(const Manifest& manifest, const nlohmann::json& current, bool all,
                               const std::string& lang) override;
    std::vector<std::string> ask_components(const Manifest& manifest, const std::vector<std::string>& current,
                                            const std::string& lang) override;

private:
    nlohmann::json ask(nlohmann::json question);

    fs::path dir_;
    int      next_   = 0;
    uint32_t parent_ = 0;
};

// The console side: prepares `dir` for a RelayPrompt of a copy about to start.
void prepare_prompt_relay(const fs::path& dir);

// The console side: answers with `prompt` the questions the copy wrote in `dir` since the last call.
// `next` is the number of the next question, kept between calls.
void answer_relayed_questions(const fs::path& dir, Prompt& prompt, int& next);

} // namespace cyi
