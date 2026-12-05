#include "../include/shared/Diagnostics.hpp"
#include "../include/shared/MemoryTracker.hpp"
#include "../include/version/VersionControl.hpp"
#include "../include/workspace/CommandShell.hpp"
#include "../include/workspace/ContentServices.hpp"
#include "../include/workspace/Workspace.hpp"
#include <iostream>

using namespace std;
using namespace papertrail;

namespace {

StatusCode runPaperTrail(const char* script) {
    VersionControl versions;
    Workspace workspace(versions);
    ContentServices content(workspace);
    workspace.bindContentServices(content);
    versions.bindServices(workspace, content);

    StatusCode status;
    {
        InvariantChecker checker(workspace, versions, content);
        Fuzzer fuzzer;
        CommandShell shell(workspace, versions, content, checker, fuzzer);

        if (script == nullptr) {
            status = shell.runInteractive();
        } else {
            status = shell.runScript(script);
            shell.requestExit();
        }

        if (script != nullptr && status == StatusCode::NotFound) {
            cerr << "error: " << script << " does not exist\n";
        } else if (status != StatusCode::Success) {
            cerr << shell.formatResult(status) << '\n';
        }
    }

    StatusCode released = workspace.releaseDocumentHistories();
    std::cerr << "LIVE_AFTER_SHELL " << MemoryTracker::liveAllocations() << "\\n";
    if (released != StatusCode::Success) {
        cerr << "error: could not release document history\n";
        if (status == StatusCode::Success) {
            status = released;
        }
    }
    std::cerr << "LIVE_BEFORE_RUN_RETURN " << MemoryTracker::liveAllocations() << "\\n";
    return status;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc > 2) {
        cerr << "Usage: papertrail [script]\n";
        return 1;
    }

    const char* script = nullptr;
    if (argc == 2) {
        script = argv[1];
    }

    MemoryTracker::reset();
    StatusCode status = runPaperTrail(script);
    bool hasLiveAllocations = MemoryTracker::liveAllocations() != 0;
    cout << MemoryTracker::finalReport() << '\n';
    if (status != StatusCode::Success || hasLiveAllocations) {
        return 1;
    }
    return 0;
}
