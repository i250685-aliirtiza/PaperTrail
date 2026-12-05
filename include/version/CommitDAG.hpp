#pragma once
#include <cstddef>
#include <cstdint>
#include "Operation.hpp"
#include "../shared/RingQueue.hpp"
#include "../shared/HashMap.hpp"
#include "../search/BloomFilter.hpp"
#include "../shared/Results.hpp"

namespace papertrail {
struct Commit {
    CommitID id{};
    Commit* parent1{};
    Commit* parent2{};
    Tick tick{};
    std::size_t depth{};
    RingQueue<Operation> operations;
    BloomFilter bloom;
    std::size_t references{};

    // Bookkeeping only; published history data must not change.
    std::size_t headReferences{};
    mutable std::uint64_t firstStamp{};
    mutable std::uint64_t secondStamp{};
    bool registered{};
    Commit* releaseNext{};
};

class CommitDAG {
private:
    HashMap<CommitID,Commit*> commits_;
    CommitID nextCommitID_{1};
    mutable std::uint64_t stamp_{};

    Commit* prepareCommit(Commit* first,Commit* second,const RingQueue<Operation>* operations,Tick tick);
    std::uint64_t newStamp() const;
    std::size_t markAncestors(const Commit* start,std::uint64_t stamp,bool second) const;
    void releaseReference(Commit* commit);

public:
    CommitDAG();
    ~CommitDAG();
    CommitDAG(const CommitDAG&) = delete;
    CommitDAG& operator=(const CommitDAG&) = delete;
    CommitDAG(CommitDAG&&) = delete;
    CommitDAG& operator=(CommitDAG&&) = delete;

    Commit* prepareRootCommit(Tick tick);
    Commit* prepareNormalCommit(Commit* parent,const RingQueue<Operation>& operations,Tick tick);
    Commit* prepareMergeCommit(Commit* firstParent,Commit* secondParent,const RingQueue<Operation>& operations,Tick tick);
    StatusCode registerPreparedCommit(Commit* prepared);
    void discardPreparedCommit(Commit* prepared) noexcept;
    Commit* lookup(CommitID id) const;
    void acquireHead(Commit* commit);
    void releaseHead(Commit* commit);
    bool isAncestor(const Commit* ancestor,const Commit* descendant) const;
    CommonAncestorResult commonAncestor(const Commit* first,const Commit* second) const;
    DiagnosticResult validate() const;
    std::size_t headReferenceCount() const;
    void resetEmptyIdentity();
};
}

