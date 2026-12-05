#include "../../include/version/History.hpp"
#include "../../include/version/OperationReplay.hpp"
#include "../../include/shared/Stack.hpp"

namespace papertrail {
LogResult History::getLog(const Commit* head) const {
    LogResult result;
    if(!head){
        result.status = StatusCode::NotFound;
        return result;
    }
    try {
        for(const Commit* current = head; current; current = current->parent1){
            HistoryEntry entry;
            entry.commit = current->id;
            entry.tick = current->tick;
            entry.depth = current->depth;
            entry.operationCount = current->operations.size();
            entry.mergedParent = current->parent2 ? current->parent2->id : 0;
            entry.isRoot = current->parent1 == nullptr;
            HashMap<std::string,bool> authors;
            for(std::size_t i = 0; i < current->operations.size(); i++){
                const Operation& op = current->operations.get(i);
                const std::string& author = op.type() == OperationType::DeleteLine ? op.oldAuthor() : op.newAuthor();
                if(!author.empty() && !authors.contains(author)){
                    if(!authors.insert(author,true)){
                        result.status = StatusCode::CapacityExceeded;
                        result.entries.clear();
                        return result;
                    }
                    entry.authors.pushBack(author);
                }
            }
            result.entries.pushBack(entry);
        }
        result.status = StatusCode::Success;
    }
    catch(...){
        result.entries.clear();
        result.status = StatusCode::CapacityExceeded;
    }
    return result;
}

bool History::isOnFirstParentChain(const Commit* head,CommitID commit) const {
    for(const Commit* current = head; current; current = current->parent1){
        if(current->id == commit)
            return true;
    }
    return false;
}

ViewResult History::viewCommit(const Commit* head,CommitID commit,OrderStatisticAVL& output) const {
    ViewResult result;
    try {
        const Commit* current = head;
        while(current && current->id != commit)
            current = current->parent1;
        if(!current){
            result.status = StatusCode::OutsideHistory;
            return result;
        }
        Stack<const Commit*> chain;
        while(current){
            chain.push(current);
            current = current->parent1;
        }
        OrderStatisticAVL reconstructed;
        while(chain.pop(current)){
            for(std::size_t i = 0; i < current->operations.size(); i++){
                StatusCode status = replayOperation(reconstructed,current->operations.get(i));
                if(status != StatusCode::Success){
                    result.status = status;
                    return result;
                }
            }
        }
        for(std::size_t i = 1; i <= reconstructed.lineCount(); i++){
            LineData line;
            if(!reconstructed.getByPosition(i,line)){
                result.lines.clear();
                result.status = StatusCode::InternalError;
                return result;
            }
            result.lines.pushBack(line);
        }
        output.swapWith(reconstructed);
        result.status = StatusCode::Success;
    }
    catch(...){
        result.lines.clear();
        result.status = StatusCode::CapacityExceeded;
    }
    return result;
}
}
