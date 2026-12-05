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

// Advances a small deterministic generator used by the command fuzzer.
std::uint64_t nextRandom(std::uint64_t& state) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

// Builds one deterministic command that exercises shell parsing and state changes.
std::string makeCommand(std::uint64_t& random, bool hasDocument) {
    const std::size_t choice = static_cast<std::size_t>(nextRandom(random) % (hasDocument ? 12 : 4));
    if (!hasDocument) {
        if (choice == 0) return "new doc0.txt";
        if (choice == 1) return "mkdir folder" + std::to_string(nextRandom(random) % 1000);
        if (choice == 2) return "open missing.txt";
        return "ls name asc";
    }
    switch (choice) {
        case 0: return "as ann add \"line " + std::to_string(nextRandom(random) % 1000) + "\"";
        case 1: return "as ann insert 1 \"inserted\"";
        case 2: return "as ann edit 1 \"edited\"";
        case 3: return "as ann delete 999999";
        case 4: return "show";
        case 5: return "status";
        case 6: return "save";
        case 7: return "discard";
        case 8: return "search line";
        case 9: return "block unsafe";
        case 10: return "unblock unsafe";
        default: return "check off";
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
    return checkSubsystem("content", content_->validateAll());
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

    std::uint64_t random = seed == 0 ? 0x9e3779b97f4a7c15ULL : seed;
    bool hasDocument = false;
    for (std::size_t index = 0; index < count; ++index) {
        std::string command = makeCommand(random, hasDocument);
        replay << command << '\n';
        StatusCode commandStatus = shell.executeLine(command.c_str());
        ++result.commandsRun;
        if (!hasDocument && command == "new doc0.txt" && commandStatus == StatusCode::Success) {
            hasDocument = true;
            const std::string openCommand = "open doc0.txt";
            replay << openCommand << '\n';
            shell.executeLine(openCommand.c_str());
        }
        DiagnosticResult diagnostic = checker.checkAll();
        if (diagnostic.status != StatusCode::Success) {
            result.status = diagnostic.status;
            result.failingCommand = command;
            return result;
        }
    }
    result.status = StatusCode::Success;
    return result;
}

} // namespace papertrail
