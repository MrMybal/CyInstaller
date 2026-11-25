#include "cyi/prompt_relay.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/manifest.hpp"
#include "cyi/platform.hpp"

#include <chrono>
#include <fstream>
#include <thread>

namespace cyi {

namespace {

fs::path question_file(const fs::path& dir, int n) { return dir / ("question-" + std::to_string(n) + ".json"); }
fs::path answer_file(const fs::path& dir, int n) { return dir / ("answer-" + std::to_string(n) + ".json"); }

} // namespace

RelayPrompt::RelayPrompt(fs::path dir) : dir_(std::move(dir))
{
    std::ifstream in(dir_ / "parent.pid");
    unsigned long pid = 0;
    if (in >> pid) parent_ = static_cast<uint32_t>(pid);
}

nlohmann::json RelayPrompt::ask(nlohmann::json question)
{
    const int n = next_++;
    write_json_atomic(question_file(dir_, n), question);
    const fs::path answer = answer_file(dir_, n);
    for (;;) {
        std::error_code ec;
        if (fs::exists(answer, ec)) {
            const nlohmann::json a = read_json_file(answer);
            fs::remove(answer, ec);
            if (a.value("cancelled", false)) throw Error(ExitCode::Cancelled, "cancelled");
            return a.value("answer", nlohmann::json());
        }
        if (parent_ != 0 && wait_for_process_exit(parent_, std::chrono::milliseconds(0)))
            throw Error(ExitCode::Cancelled, "the console that started this copy is gone");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

bool RelayPrompt::confirm(std::string_view question, bool default_answer)
{
    const nlohmann::json a = ask({{"kind", "confirm"}, {"question", question}, {"default", default_answer}});
    return a.is_boolean() ? a.get<bool>() : default_answer;
}

nlohmann::json RelayPrompt::ask_options(const Manifest& manifest, const nlohmann::json& current, bool all, const std::string& lang)
{
    const nlohmann::json a = ask({{"kind", "options"}, {"manifest", manifest.raw}, {"current", current}, {"all", all}, {"lang", lang}});
    return a.is_object() ? a : current;
}

std::vector<std::string> RelayPrompt::ask_components(const Manifest& manifest, const std::vector<std::string>& current,
                                                     const std::string& lang)
{
    const nlohmann::json a = ask({{"kind", "components"}, {"manifest", manifest.raw}, {"current", current}, {"lang", lang}});
    return a.is_array() ? a.get<std::vector<std::string>>() : current;
}

void prepare_prompt_relay(const fs::path& dir)
{
    fs::create_directories(dir);
    write_text_atomic(dir / "parent.pid", std::to_string(current_process_id()));
}

void answer_relayed_questions(const fs::path& dir, Prompt& prompt, int& next)
{
    for (;;) {
        const fs::path q = question_file(dir, next);
        std::error_code ec;
        if (!fs::exists(q, ec)) return;
        const nlohmann::json question = read_json_file(q);
        fs::remove(q, ec);
        nlohmann::json answer;
        try {
            const std::string kind = question.value("kind", "");
            if (kind == "confirm") {
                answer = {{"answer", prompt.confirm(question.value("question", ""), question.value("default", false))}};
            } else if (kind == "options" || kind == "components") {
                const ManifestLoadResult m = parse_manifest(question.value("manifest", nlohmann::json::object()));
                if (!m.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest in a relayed question");
                const std::string lang = question.value("lang", "");
                if (kind == "options")
                    answer = {{"answer", prompt.ask_options(*m.manifest, question.value("current", nlohmann::json::object()),
                                                            question.value("all", false), lang)}};
                else
                    answer = {{"answer", prompt.ask_components(*m.manifest, question.value("current", std::vector<std::string>{}), lang)}};
            } else {
                answer = {{"answer", nullptr}};   // unknown question: the copy keeps its default
            }
        } catch (const Error& e) {
            if (e.code() != ExitCode::Cancelled) throw;
            answer = {{"cancelled", true}};   // Ctrl+C in the console
        }
        write_json_atomic(answer_file(dir, next), answer);
        ++next;
    }
}

} // namespace cyi
