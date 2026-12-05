#include "../../include/version/CommitDAG.hpp"
#include "../../include/search/Tokenizer.hpp"
#include <limits>
#include <new>
#include <stdexcept>

namespace papertrail {

CommitDAG::CommitDAG() = default;

CommitDAG::~CommitDAG(){
    // The map owns the registered objects, not the parent pointers.
    for(HashMap<CommitID,Commit*>::Cursor cursor = commits_.cursor(); cursor.valid(); cursor.advance()){
        Commit* commit = cursor.value();
        delete commit;
    }
}

Commit* CommitDAG::prepareCommit(Commit* first,Commit* second,const RingQueue<Operation>* operations,Tick tick){
    if(nextCommitID_ == 0)
        return nullptr;
    Commit* prepared = nullptr;
    try {
        prepared = new Commit;
        prepared->id = nextCommitID_++;
        prepared->parent1 = first;
        prepared->parent2 = second;
        prepared->tick = tick;
        if(first){
            std::size_t parentDepth = first->depth;
            if(second && second->depth > parentDepth)
                parentDepth = second->depth;
            if(parentDepth == std::numeric_limits<std::size_t>::max()){
                delete prepared;
                return nullptr;
            }
            prepared->depth = parentDepth + 1;
            prepared->bloom.copyFrom(first->bloom);
        }
        else {
            prepared->bloom.clear();
        }
        if(second)
            prepared->bloom.unionWith(second->bloom);
        if(operations)
            prepared->operations = *operations;

        // Historical Bloom filters accumulate tokens; deletion never clears bits.
        for(std::size_t i = 0; i < prepared->operations.size(); i++){
            const Operation& op = prepared->operations.get(i);
            if(op.type() == OperationType::DeleteLine)
                continue;
            DynamicArray<std::string> tokens;
            StatusCode status = Tokenizer::tokenizeLine(op.newText().c_str(),tokens);
            if(status != StatusCode::Success && status != StatusCode::NoOp){
                delete prepared;
                return nullptr;
            }
            for(int j = 0; j < tokens.size(); j++)
                prepared->bloom.add(tokens[j].c_str());
        }
        return prepared;
    }
    catch(...){
        delete prepared;
        return nullptr;
    }
}

Commit* CommitDAG::prepareRootCommit(Tick tick){
    return prepareCommit(nullptr,nullptr,nullptr,tick);
}

Commit* CommitDAG::prepareNormalCommit(Commit* parent,const RingQueue<Operation>& operations,Tick tick){
    if(!parent || lookup(parent->id) != parent || operations.empty())
        return nullptr;
    return prepareCommit(parent,nullptr,&operations,tick);
}

Commit* CommitDAG::prepareMergeCommit(Commit* firstParent,Commit* secondParent,const RingQueue<Operation>& operations,Tick tick){
    if(!firstParent || !secondParent || firstParent == secondParent)
        return nullptr;
    if(lookup(firstParent->id) != firstParent || lookup(secondParent->id) != secondParent)
        return nullptr;
    return prepareCommit(firstParent,secondParent,&operations,tick);
}

StatusCode CommitDAG::registerPreparedCommit(Commit* prepared){
    if(!prepared || prepared->registered || prepared->id == 0)
        return StatusCode::InvalidArgument;
    if(commits_.contains(prepared->id))
        return StatusCode::AlreadyExists;
    Commit* first = prepared->parent1;
    Commit* second = prepared->parent2;
    if((first && lookup(first->id) != first) || (second && lookup(second->id) != second))
        return StatusCode::InvalidArgument;
    if((second && !first) || (second && second == first))
        return StatusCode::InvalidArgument;
    if((first && first->references == std::numeric_limits<std::size_t>::max()) || (second && second->references == std::numeric_limits<std::size_t>::max()))
        return StatusCode::CapacityExceeded;
    try {
        if(!commits_.insert(prepared->id,prepared))
            return StatusCode::CapacityExceeded;
    }
    catch(...){
        return StatusCode::CapacityExceeded;
    }
    prepared->registered = true;
    if(first)
        first->references++;
    if(second)
        second->references++;
    // Caller must acquire the new HEAD before releasing the old one.
    return StatusCode::Success;
}

void CommitDAG::discardPreparedCommit(Commit* prepared) noexcept {
    if(prepared && !prepared->registered)
        delete prepared;
}

Commit* CommitDAG::lookup(CommitID id) const {
    Commit* result = nullptr;
    return commits_.find(id,result) ? result : nullptr;
}

void CommitDAG::acquireHead(Commit* commit){
    if(!commit || lookup(commit->id) != commit)
        return;
    commit->references++;
    commit->headReferences++;
}

void CommitDAG::releaseHead(Commit* commit){
    if(!commit || lookup(commit->id) != commit || commit->headReferences == 0)
        return;
    commit->headReferences--;
    releaseReference(commit);
}

void CommitDAG::releaseReference(Commit* commit){
    if(!commit || commit->references == 0)
        return;
    commit->references--;
    if(commit->references != 0)
        return;

    // Intrusive work list avoids recursive stack overflow and new allocations.
    Commit* pending = commit;
    pending->releaseNext = nullptr;
    while(pending){
        Commit* victim = pending;
        pending = pending->releaseNext;
        Commit* parents[2] = {victim->parent1,victim->parent2};
        commits_.erase(victim->id);
        delete victim;
        for(int i = 0; i < 2; i++){
            Commit* parent = parents[i];
            if(!parent)
                continue;
            parent->references--;
            if(parent->references == 0){
                parent->releaseNext = pending;
                pending = parent;
            }
        }
    }
}

std::uint64_t CommitDAG::newStamp() const {
    if(stamp_ == std::numeric_limits<std::uint64_t>::max()){
        for(HashMap<CommitID,Commit*>::Cursor cursor = commits_.cursor(); cursor.valid(); cursor.advance()){
            Commit* commit = cursor.value();
            commit->firstStamp = 0;
            commit->secondStamp = 0;
        }
        stamp_ = 0;
    }
    return ++stamp_;
}

std::size_t CommitDAG::markAncestors(const Commit* start,std::uint64_t stamp,bool second) const {
    if(!start)
        return 0;
    RingQueue<const Commit*> pending;
    pending.push(start);
    std::size_t count = 0;
    const Commit* current = nullptr;
    while(pending.pop(current)){
        std::uint64_t& mark = second ? current->secondStamp : current->firstStamp;
        if(mark == stamp)
            continue;
        mark = stamp;
        count++;
        if(current->parent1)
            pending.push(current->parent1);
        if(current->parent2)
            pending.push(current->parent2);
    }
    return count;
}

bool CommitDAG::isAncestor(const Commit* ancestor,const Commit* descendant) const {
    if(!ancestor || !descendant || ancestor->depth > descendant->depth)
        return false;
    std::uint64_t stamp = newStamp();
    markAncestors(descendant,stamp,false);
    return ancestor->firstStamp == stamp;
}

CommonAncestorResult CommitDAG::commonAncestor(const Commit* first,const Commit* second) const {
    CommonAncestorResult result;
    if(!first || !second){
        result.status = StatusCode::InvalidArgument;
        return result;
    }
    try {
        if(stamp_ == std::numeric_limits<std::uint64_t>::max() - 1)
            stamp_++; // Force the reset before allocating the two query stamps.
        std::uint64_t stamp = newStamp();
        std::uint64_t processed = newStamp();
        std::size_t firstCount = markAncestors(first,stamp,false);
        std::size_t secondCount = markAncestors(second,stamp,true);
        std::size_t intersection = 0;
        const Commit* best = nullptr;
        // Visit only the first head's reachable subgraph, not unrelated roots.
        RingQueue<const Commit*> pending;
        pending.push(first);
        const Commit* current = nullptr;
        while(pending.pop(current)){
            if(current->firstStamp == processed)
                continue;
            current->firstStamp = processed;
            if(current->secondStamp == stamp){
                intersection++;
                if(!best || current->depth > best->depth || (current->depth == best->depth && current->id < best->id))
                    best = current;
            }
            if(current->parent1)
                pending.push(current->parent1);
            if(current->parent2)
                pending.push(current->parent2);
        }
        result.firstAhead = firstCount - intersection;
        result.secondAhead = secondCount - intersection;
        if(!best){
            result.status = StatusCode::UnrelatedHistory;
            return result;
        }
        result.status = StatusCode::Success;
        result.commit = best->id;
        result.depth = best->depth;
        return result;
    }
    catch(...){
        result = CommonAncestorResult{};
        result.status = StatusCode::CapacityExceeded;
        return result;
    }
}

DiagnosticResult CommitDAG::validate() const {
    DiagnosticResult result;
    result.status = StatusCode::Success;
    try {
        // Address map detects an invalid parent without dereferencing it.
        HashMap<std::uint64_t,Commit*> addresses;
        HashMap<CommitID,std::size_t> children;
        for(HashMap<CommitID,Commit*>::Cursor cursor = commits_.cursor(); cursor.valid(); cursor.advance()){
            CommitID id = cursor.key();
            Commit* commit = cursor.value();
            if(!commit || !commit->registered || id == 0 || commit->id != id){
                result.status = StatusCode::InternalError;
                result.details = "Invalid commit registry entry";
                continue;
            }
            if(!addresses.insert(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(commit)),commit) || !children.insert(id,0))
                throw std::bad_alloc();
        }
        if(result.status != StatusCode::Success)
            return result;
        for(HashMap<CommitID,Commit*>::Cursor cursor = commits_.cursor(); cursor.valid(); cursor.advance()){
            Commit* commit = cursor.value();
            if(result.status != StatusCode::Success)
                return result;
            Commit* parents[2] = {commit->parent1,commit->parent2};
            if((parents[1] && !parents[0]) || (parents[1] && parents[0] == parents[1])){
                result.status = StatusCode::InternalError;
                result.details = "Invalid parent layout";
                return result;
            }
            if(!parents[0] && (commit->depth != 0 || !commit->operations.empty())){
                result.status = StatusCode::InternalError;
                result.details = "Invalid root commit";
                return result;
            }
            std::size_t maxDepth = 0;
            for(int i = 0; i < 2; i++){
                Commit* parent = parents[i];
                if(!parent)
                    continue;
                if(!addresses.contains(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(parent))) || parent->depth >= commit->depth || parent->id >= commit->id){
                    result.status = StatusCode::InternalError;
                    result.details = "Invalid parent or directed cycle";
                    return result;
                }
                if(parent->depth > maxDepth)
                    maxDepth = parent->depth;
                std::size_t count = 0;
                if(!children.find(parent->id,count)){
                    result.status = StatusCode::InternalError;
                    result.details = "Missing parent count";
                    return result;
                }
                children.insert(parent->id,count + 1);
            }
            if(parents[0] && commit->depth != maxDepth + 1){
                result.status = StatusCode::InternalError;
                result.details = "Incorrect commit depth";
            }
        }
        if(result.status != StatusCode::Success)
            return result;
        for(HashMap<CommitID,Commit*>::Cursor cursor = commits_.cursor(); cursor.valid(); cursor.advance()){
            CommitID id = cursor.key();
            Commit* commit = cursor.value();
            std::size_t count = 0;
            if(!children.find(id,count) || commit->references == 0 || commit->references != count + commit->headReferences){
                result.status = StatusCode::InternalError;
                result.details = "Incorrect commit reference count";
            }
        }
        return result;
    }
    catch(...){
        result.status = StatusCode::CapacityExceeded;
        result.details = "Could not validate commit graph";
        return result;
    }
}

std::size_t CommitDAG::headReferenceCount() const {
    std::size_t total = 0;

    for(HashMap<CommitID,Commit*>::Cursor cursor = commits_.cursor(); cursor.valid(); cursor.advance()){
        Commit* commit = cursor.value();
        total += commit->headReferences;
    }

    return total;
}
// Only an empty engine may restart its ID sequence for a new fuzz run.
void CommitDAG::resetEmptyIdentity(){
    if(commits_.empty()) { nextCommitID_ = 1; stamp_ = 0; }
}

}
