#pragma once
#include "CommitDAG.hpp"
#include "../workspace/OrderStatisticAVL.hpp"

namespace papertrail {
class History {
public:
    LogResult getLog(const Commit* head) const;
    bool isOnFirstParentChain(const Commit* head,CommitID commit) const;
    ViewResult viewCommit(const Commit* head,CommitID commit,OrderStatisticAVL& output) const;
};
}