#include "../../include/version/MergeEngine.hpp"
#include "../../include/shared/Stack.hpp"
#include <new>

namespace papertrail {
namespace {
struct Touch {
    bool edited{};
    bool deleted{};
    LineID previous{};
};

// Both-parent reachability. Mark before enqueuing to avoid duplicate visits.
void collectReachable(const Commit* head,HashMap<CommitID,bool>& reachable){
    RingQueue<const Commit*> pending;
    if(head){
        if(!reachable.insert(head->id,true))
            throw std::bad_alloc();
        pending.push(head);
    }
    const Commit* current = nullptr;
    while(pending.pop(current)){
        const Commit* parents[2] = {current->parent1,current->parent2};
        for(int i = 0; i < 2; i++){
            const Commit* parent = parents[i];
            if(!parent || reachable.contains(parent->id))
                continue;
            if(!reachable.insert(parent->id,true))
                throw std::bad_alloc();
            pending.push(parent);
        }
    }
}

bool lastLineID(const OrderStatisticAVL& tree,LineID& anchor){
    anchor = 0;
    if(tree.lineCount() == 0)
        return true;
    LineData last;
    if(!tree.getByPosition(tree.lineCount(),last))
        return false;
    anchor = last.id;
    return true;
}

bool resolveAnchor(const OrderStatisticAVL& tree,LineID requested,LineID& actual){
    LineData line;
    actual = requested;
    if(requested == 0 || tree.getById(requested,line))
        return true;
    return lastLineID(tree,actual);
}
// Reset the result on a failed merge without publishing the candidate.
StatusCode failMerge(MergeResult& outcome,StatusCode status){
    outcome = MergeResult{};
    outcome.status = status;
    return status;
}
}

ConflictResolver::~ConflictResolver() = default;

StatusCode MergeEngine::prepareMerge(const Commit* target,const Commit* incoming,const Commit* ancestor,const OrderStatisticAVL& targetText,OrderStatisticAVL& candidate,ConflictResolver& resolver,RingQueue<Operation>& applied,MergeResult& outcome) const {
    outcome = MergeResult{};
    if(!target || !incoming || !ancestor)
        return failMerge(outcome,StatusCode::InvalidArgument);
    try {
        HashMap<CommitID,bool> targetReachable,incomingReachable;
        collectReachable(target,targetReachable);
        collectReachable(incoming,incomingReachable);
        if(!targetReachable.contains(ancestor->id) || !incomingReachable.contains(ancestor->id))
            return failMerge(outcome,StatusCode::UnrelatedHistory);
        if(targetReachable.contains(incoming->id))
            return failMerge(outcome,StatusCode::AlreadyUpToDate);

        Stack<const Commit*> incomingStack,targetStack;
        for(const Commit* current = incoming; current && !targetReachable.contains(current->id); current = current->parent1)
            incomingStack.push(current);
        for(const Commit* current = target; current && !incomingReachable.contains(current->id); current = current->parent1)
            targetStack.push(current);

        HashMap<LineID,Touch> touched;
        const Commit* current = nullptr;
        // Oldest first, so the most recent deletion supplies the restore anchor.
        while(targetStack.pop(current)){
            for(std::size_t i = 0; i < current->operations.size(); i++){
                const Operation& op = current->operations.get(i);
                Touch record;
                bool existing = touched.find(op.lineID(),record);
                if(op.type() == OperationType::EditLine){
                    record.edited = true;
                    record.deleted = false;
                }
                else if(op.type() == OperationType::DeleteLine){
                    record.deleted = true;
                    record.previous = op.relatedLineID();
                }
                else if(existing){
                    // A restored line exists again, but its earlier overlap remains relevant.
                    record.deleted = false;
                }
                else {
                    continue;
                }
                touched.insert(op.lineID(),record);
            }
        }

        OrderStatisticAVL working;
        StatusCode status = working.cloneFrom(targetText);
        if(status != StatusCode::Success)
            return failMerge(outcome,status);
        RingQueue<Operation> appliedLocal;
        MergeResult report;
        HashMap<LineID,ConflictChoice> decisions;

        while(incomingStack.pop(current)){
            for(std::size_t i = 0; i < current->operations.size(); i++){
                const Operation& op = current->operations.get(i);
                LineID id = op.lineID();
                LineData actual;
                bool exists = working.getById(id,actual);
                Touch record;
                bool hasTouch = touched.find(id,record);
                ConflictChoice choice{};
                bool decided = decisions.find(id,choice);
                if(decided && choice == ConflictChoice::Keep){
                    report.kept++;
                    continue;
                }

                if(op.type() == OperationType::InsertLine){
                    if(exists){
                        report.skipped++;
                        continue;
                    }
                    LineID anchor;
                    if(!resolveAnchor(working,op.relatedLineID(),anchor))
                        return failMerge(outcome,StatusCode::InternalError);
                    if(anchor != op.relatedLineID()){
                        MissingAnchorNote note{id,op.relatedLineID()};
                        report.notes.pushBack(note);
                        report.noted++;
                    }
                    LineData line{id,op.newText(),op.newAuthor()};
                    status = working.insertAfter(anchor,line);
                    if(status != StatusCode::Success)
                        return failMerge(outcome,status);
                    appliedLocal.push(Operation::insert(id,anchor,line.text,line.author));
                    int position = 0;
                    if(!working.getPosition(id,position)) return failMerge(outcome,StatusCode::InternalError);
                    report.appliedLines.pushBack({static_cast<std::size_t>(position),line.text});
                    report.applied++;
                    continue;
                }

                bool deleting = op.type() == OperationType::DeleteLine;
                if(deleting && !exists){
                    report.skipped++;
                    continue;
                }
                if(!deleting && exists && actual.text == op.newText()){
                    report.skipped++;
                    continue;
                }
                if(!deleting && !exists && !hasTouch){
                    report.skipped++;
                    continue;
                }
                bool conflict = deleting ? record.edited : (!exists || record.edited);
                if(conflict && !decided){
                    ConflictInfo info;
                    info.line = id;
                    info.currentDeleted = !exists;
                    info.incomingDeleted = deleting;
                    info.currentText = exists ? actual.text.c_str() : nullptr;
                    info.incomingText = deleting ? nullptr : op.newText().c_str();
                    info.kind = deleting ? ConflictKind::DeleteEdit : (!exists ? ConflictKind::EditDelete : ConflictKind::EditEdit);
                    choice = resolver.resolve(info);
                    if(choice == ConflictChoice::Abort)
                        return failMerge(outcome,StatusCode::Aborted);
                    if(choice != ConflictChoice::Keep && choice != ConflictChoice::Take)
                        return failMerge(outcome,StatusCode::Aborted);
                    if(!decisions.insert(id,choice))
                        return failMerge(outcome,StatusCode::CapacityExceeded);
                    if(choice == ConflictChoice::Keep){
                        report.kept++;
                        continue;
                    }
                }
                if(deleting){
                    LineData removed;
                    LineID previous{};
                    status = working.eraseById(id,removed,previous);
                    if(status != StatusCode::Success)
                        return failMerge(outcome,status);
                    appliedLocal.push(Operation::remove(id,previous,removed.text,removed.author));
                }
                else if(exists){
                    LineData oldLine;
                    status = working.editById(id,op.newText().c_str(),op.newAuthor().c_str(),oldLine);
                    if(status != StatusCode::Success)
                        return failMerge(outcome,status);
                    appliedLocal.push(Operation::edit(id,oldLine.text,op.newText(),oldLine.author,op.newAuthor()));
                }
                else {
                    LineID anchor;
                    if(!resolveAnchor(working,record.previous,anchor))
                        return failMerge(outcome,StatusCode::InternalError);
                    LineData line{id,op.newText(),op.newAuthor()};
                    status = working.insertAfter(anchor,line);
                    if(status != StatusCode::Success)
                        return failMerge(outcome,status);
                    appliedLocal.push(Operation::insert(id,anchor,line.text,line.author));
                }
                if(!deleting){
                    int position = 0;
                    if(!working.getPosition(id,position)) return failMerge(outcome,StatusCode::InternalError);
                    report.appliedLines.pushBack({static_cast<std::size_t>(position),op.newText()});
                }
                report.applied++;
            }
        }
        if(working.lineCount() > 5000)
            return failMerge(outcome,StatusCode::CapacityExceeded);
        report.status = StatusCode::Success;
        outcome = report;
        candidate.swapWith(working);
        applied.swapWith(appliedLocal);
        return StatusCode::Success;
    }
    catch(...){
        return failMerge(outcome,StatusCode::CapacityExceeded);
    }
}
}
