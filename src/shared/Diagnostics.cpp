#include "../../include/shared/Diagnostics.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/ContentServices.hpp"
#include "../../include/version/VersionControl.hpp"
#include "../../include/workspace/CommandShell.hpp"
#include <fstream>
#include <string>

namespace papertrail {

namespace {

// Returns the first failed diagnostic and prefixes it with its subsystem.
DiagnosticResult checkSubsystem(const char* name, const DiagnosticResult& result) {
    if (result.status == StatusCode::Success) {
        return result;
    }
    DiagnosticResult failure = result;
    std::string prefix(name);
    prefix += ": ";
    prefix += result.details.empty() ? "invariant failed" : result.details;
    failure.details = prefix;
    return failure;
}

// The specified 31-bit linear congruential generator.
std::uint64_t nextRandom(std::uint64_t& state) {
    state = (state * 1103515245ULL + 12345ULL) & 0x7fffffffULL;
    return state;
}

// A bounded scenario keeps preconditions valid; random choices vary edits and answers.
std::string makeCommand(std::uint64_t& random, std::size_t index, std::string& answer) {
    const std::size_t phase = index % 32;
    const std::size_t cycle = index / 32;
    const std::string number = std::to_string(nextRandom(random) % 10000);
    switch (phase) {
        case 0: return "mkdir work";
        case 1: return "cd work";
        case 2: return "new a.txt";
        case 3: return "open a.txt";
        case 4: return "as ann add \"alpha beta " + number + "\"";
        case 5: return "as bob insert 1 \"gamma delta " + number + "\"";
        case 6: return "save";
        case 7: return "fork a.txt b.txt";
        case 8: return "as ann edit 1 \"current " + number + "\"";
        case 9: return "save";
        case 10: return "open b.txt";
        case 11: return "as bob edit 1 \"incoming " + number + "\"";
        case 12: return "save";
        case 13: answer = ((nextRandom(random) >> 16) & 1) ? "keep" : "take"; return "merge b.txt into a.txt";
        case 14: return "open a.txt";
        case 15: return "as ann embed b.txt";
        case 16: return "save";
        case 17: return "block unsafe";
        case 18: return "as ann add \"unsafe " + number + "\"";
        case 19: return ((nextRandom(random) >> 16) & 1) ? "discard" : "save";
        case 20: return "unblock unsafe";
        case 21: return "as ann delete 2";
        case 22: return "save";
        case 23: return "star a.txt";
        case 24: return "unstar a.txt";
        case 25: return "rm b.txt";
        case 26: return "restore " + std::to_string(cycle * 2 + 1);
        case 27: return "search alpha";
        case 28: return "cd ..";
        case 29: return "rm work";
        case 30: return "emptybin";
        default: return "ls";
    }
}

} // namespace

// Constructs a checker around the live application services.
InvariantChecker::InvariantChecker(Workspace& workspace, VersionControl& versions,
                                   ContentServices& content)
    : workspace_(&workspace), versions_(&versions), content_(&content) {}

// Validates workspace, document, version-control, and published-content invariants.
DiagnosticResult InvariantChecker::checkAll() const {
    if (workspace_ == nullptr || versions_ == nullptr || content_ == nullptr) {
        return {StatusCode::InternalError, "diagnostics: services are not bound"};
    }
    DiagnosticResult result;
    DynamicArray<Document*> documents;
    result.status = workspace_->enumerateLiveDocuments(documents);
    if (result.status != StatusCode::Success) {
        result.details = "workspace: live document enumeration failed";
        return result;
    }
    for (int index = 0; index < documents.size(); ++index) {
        result = checkSubsystem("document", documents[index]->getText().validateInvariants());
        if (result.status != StatusCode::Success) return result;
    }
    result = checkSubsystem("history", versions_->validateHistory());
    if (result.status != StatusCode::Success) return result;
    return checkSubsystem("content", content_->validateAll(*versions_));
}

// Constructs a deterministic fuzzer with no hidden application state.
Fuzzer::Fuzzer() = default;

// Resets the application, executes generated commands, and writes a replay script.
FuzzResult Fuzzer::run(std::uint64_t seed, std::size_t count, CommandShell& shell,
                       InvariantChecker& checker) const {
    FuzzResult result;
    if (count == 0) {
        result.status = StatusCode::InvalidArgument;
        return result;
    }
    result.status = shell.resetForFuzz();
    if (result.status != StatusCode::Success) return result;

    result.replayScriptPath = "fuzz_" + std::to_string(seed) + ".txt";
    std::ofstream replay(result.replayScriptPath.c_str());
    if (!replay.is_open()) {
        result.status = StatusCode::InternalError;
        return result;
    }

    std::uint64_t random = seed & 0x7fffffffULL;
    shell.executeLine("check on");
    replay << "check on\n";
    for (std::size_t index = 0; index < count; ++index) {
        std::string answer;
        std::string command = makeCommand(random, index, answer);
        replay << command << '\n';
        if (!answer.empty()) replay << answer << '\n';
        StatusCode status = shell.executeFuzzLine(command, answer);
        ++result.commandsRun;
        DiagnosticResult diagnostic = checker.checkAll();
        if ((status != StatusCode::Success && status != StatusCode::NoOp) || diagnostic.status != StatusCode::Success) {
            result.status = diagnostic.status != StatusCode::Success ? diagnostic.status : status;
            result.failingCommand = command;
            shell.finishFuzz();
            return result;
        }
    }
    replay << "check off\n";
    shell.finishFuzz();
    result.status = StatusCode::Success;
    return result;
}

} // namespace papertrail
