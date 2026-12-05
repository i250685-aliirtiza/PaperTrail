#include "../../include/version/VersionControl.hpp"
#include "../../include/version/History.hpp"
#include "../../include/version/MergeEngine.hpp"
#include "../../include/version/OperationReplay.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/ContentServices.hpp"
#include <new>
#include <string>

namespace papertrail {
namespace {
bool asciiAlphaNum(char c){
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool validAuthor(const char* author){
    if(!author || !*author)
        return false;
    std::size_t length = 0;
    while(*author){
        if(!asciiAlphaNum(*author++) || ++length > 16)
            return false;
    }
    return true;
}

bool validName(const char* name){
    if(!name || !*name)
        return false;
    std::size_t length = 0;
    while(*name){
        char c = *name++;
        if((!asciiAlphaNum(c) && c != '.' && c != '_' && c != '-') || ++length > 32)
            return false;
    }
    return true;
}

StatusCode validateText(const char* text){
    if(!text)
        return StatusCode::InvalidText;
    std::size_t length = 0;
    while(*text){
        if(*text == '\r' || *text == '\n')
            return StatusCode::InvalidText;
        text++;
        if(++length > 200)
            return StatusCode::TextTooLong;
    }
    return StatusCode::Success;
}

// Reserve the reversible record before editing. On failure undo only the append.
// The AVL contract must itself guarantee no mutation on a failed operation.
StatusCode stageAndApply(StagingQueue& staging,OrderStatisticAVL& tree,const Operation& operation){
    StatusCode status = staging.stage(operation);
    if(status != StatusCode::Success)
        return status;
    try {
        status = replayOperation(tree,operation);
        if(status != StatusCode::Success)
            staging.discardLast();
        return status;
    }
    catch(...){
        staging.discardLast();
        return StatusCode::CapacityExceeded;
    }
}

StatusCode copyStaging(const StagingQueue& staging,RingQueue<Operation>& output){
    for(std::size_t i = 0; i < staging.count(); i++){
        Operation op;
        if(!staging.get(i,op))
            return StatusCode::InternalError;
        output.push(op);
    }
    return StatusCode::Success;
}

StatusCode prepareContent(ContentServices* content,FileID file,const OrderStatisticAVL& candidate,const RingQueue<Operation>& operations,PreparedContentUpdate*& prepared){
    if(!content)
        return StatusCode::InternalError;
    StatusCode status = content->validateEmbedChanges(file,candidate);
    if(status != StatusCode::Success)
        return status;
    return content->prepareSavedChanges(file,candidate,operations,prepared);
}
// Release both prepared objects if save or merge cannot be published.
void cancelPreparedUpdate(ContentServices* content,CommitDAG& dag,PreparedContentUpdate*& contentUpdate,Commit* prepared){
    if(content && contentUpdate) content->cancelPrepared(contentUpdate);
    if(prepared) dag.discardPreparedCommit(prepared);
}
}

VersionControl::VersionControl() = default;
VersionControl::~VersionControl(){ clearStates(); }

void VersionControl::bindServices(Workspace& workspace,ContentServices& content){
    workspace_ = &workspace;
    content_ = &content;
}

VersionControl::VersionState* VersionControl::stateFor(const Document& document) const {
    VersionState* state = nullptr;
    return states_.find(document.getFileID(),state) ? state : nullptr;
}

void VersionControl::clearStates(){
    for(HashMap<FileID,VersionState*>::Cursor cursor = states_.cursor(); cursor.valid(); cursor.advance()){
        VersionState* state = cursor.value();
        if(state){
            dag_.releaseHead(state->head);
            delete state;
        }
    }
    states_.clear();
}

StatusCode VersionControl::initializeHistory(Document& document,Tick tick){
    FileID file = document.getFileID();
    if(states_.contains(file))
        return StatusCode::AlreadyExists;
    Commit* root = dag_.prepareRootCommit(tick);
    if(!root)
        return StatusCode::CapacityExceeded;
    VersionState* state = nullptr;
    try {
        state = new VersionState;
        if(!states_.insert(file,state)){
            delete state;
            dag_.discardPreparedCommit(root);
            return StatusCode::CapacityExceeded;
        }
    }
    catch(...){
        delete state;
        dag_.discardPreparedCommit(root);
        return StatusCode::CapacityExceeded;
    }
    StatusCode status = dag_.registerPreparedCommit(root);
    if(status != StatusCode::Success){
        states_.erase(file);
        delete state;
        dag_.discardPreparedCommit(root);
        return status;
    }
    dag_.acquireHead(root);
    state->head = root;
    return StatusCode::Success;
}

StatusCode VersionControl::releaseHistory(Document& document){
    VersionState* state = stateFor(document);
    if(!state)
        return StatusCode::NotFound;
    states_.erase(document.getFileID());
    dag_.releaseHead(state->head);
    delete state;
    return StatusCode::Success;
}

EditResult VersionControl::addLine(Document& document,const char* author,const char* text){
    return insertLine(document,document.getLineCount() + 1,author,text);
}

EditResult VersionControl::insertLine(Document& document,std::size_t position,const char* author,const char* text){
    EditResult result;
    VersionState* state = stateFor(document);
    if(!state || document.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(!validAuthor(author)){ result.status = StatusCode::InvalidAuthor; return result; }
    result.status = validateText(text);
    if(result.status != StatusCode::Success) return result;
    if(position == 0 || position > static_cast<std::size_t>(document.getLineCount() + 1)){ result.status = StatusCode::InvalidPosition; return result; }
    if(document.getLineCount() >= 5000 || nextLineID_ == 0){ result.status = StatusCode::CapacityExceeded; return result; }
    try {
        LineID anchor = 0;
        if(position > 1){
            LineData previous;
            if(!document.getText().getByPosition(position - 1,previous)){ result.status = StatusCode::InternalError; return result; }
            anchor = previous.id;
        }
        LineID id = nextLineID_++;
        Operation operation = Operation::insert(id,anchor,text,author);
        if(content_){
            BlocklistResult warnings = content_->checkBlockedLine(text);
            if(warnings.status != StatusCode::Success){ result.status = warnings.status; return result; }
            result.blockedWords = warnings.matchedWords;
        }
        result.status = stageAndApply(state->staging,document.getText(),operation);
        if(result.status == StatusCode::Success)
            result.line = id;
        else
            result.blockedWords.clear();
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; }
    return result;
}

EditResult VersionControl::editLine(Document& document,std::size_t position,const char* author,const char* text){
    EditResult result;
    VersionState* state = stateFor(document);
    if(!state || document.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(!validAuthor(author)){ result.status = StatusCode::InvalidAuthor; return result; }
    result.status = validateText(text);
    if(result.status != StatusCode::Success) return result;
    if(position == 0 || position > static_cast<std::size_t>(document.getLineCount())){ result.status = StatusCode::InvalidPosition; return result; }
    try {
        LineData oldLine;
        if(!document.getText().getByPosition(position,oldLine)){ result.status = StatusCode::InternalError; return result; }
        Operation operation = Operation::edit(oldLine.id,oldLine.text,text,oldLine.author,author);
        if(content_){
            BlocklistResult warnings = content_->checkBlockedLine(text);
            if(warnings.status != StatusCode::Success){ result.status = warnings.status; return result; }
            result.blockedWords = warnings.matchedWords;
        }
        result.status = stageAndApply(state->staging,document.getText(),operation);
        if(result.status == StatusCode::Success)
            result.line = oldLine.id;
        else
            result.blockedWords.clear();
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; }
    return result;
}

EditResult VersionControl::deleteLine(Document& document,std::size_t position,const char* author){
    EditResult result;
    VersionState* state = stateFor(document);
    if(!state || document.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(!validAuthor(author)){ result.status = StatusCode::InvalidAuthor; return result; }
    if(position == 0 || position > static_cast<std::size_t>(document.getLineCount())){ result.status = StatusCode::InvalidPosition; return result; }
    try {
        LineData oldLine;
        LineID previous{};
        if(!document.getText().getByPosition(position,oldLine) || !document.getText().getPreviousId(oldLine.id,previous)){
            result.status = StatusCode::InternalError;
            return result;
        }
        Operation operation = Operation::remove(oldLine.id,previous,oldLine.text,oldLine.author);
        result.status = stageAndApply(state->staging,document.getText(),operation);
        if(result.status == StatusCode::Success)
            result.line = oldLine.id;
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; }
    return result;
}

EditResult VersionControl::embedLine(Document& document,const char* author,const char* targetName){
    EditResult result;
    if(!validAuthor(author)){ result.status = StatusCode::InvalidAuthor; return result; }
    if(!targetName || !*targetName){ result.status = StatusCode::InvalidName; return result; }
    if(!workspace_ || !content_){ result.status = StatusCode::InternalError; return result; }
    try {
        ExplorerResult target = workspace_->findDocument(targetName);
        if(target.status != StatusCode::Success){ result.status = target.status; return result; }
        result.status = content_->wouldCreateEmbedCycle(document.getFileID(),target.file);
        if(result.status != StatusCode::Success) return result;
        std::string text = "{{embed:";
        text += targetName;
        text += "}}";
        return addLine(document,author,text.c_str());
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; return result; }
}

SaveResult VersionControl::save(Document& document,Tick tick){
    SaveResult result;
    VersionState* state = stateFor(document);
    if(!state || document.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(state->staging.empty()){ result.status = StatusCode::NoOp; return result; }
    Commit* prepared = nullptr;
    PreparedContentUpdate* contentUpdate = nullptr;
    try {
        RingQueue<Operation> operations;
        result.status = copyStaging(state->staging,operations);
        if(result.status != StatusCode::Success) return result;
        prepared = dag_.prepareNormalCommit(state->head,operations,tick);
        if(!prepared){ result.status = StatusCode::CapacityExceeded; return result; }
        result.status = prepareContent(content_,document.getFileID(),document.getText(),operations,contentUpdate);
        if(result.status != StatusCode::Success){ cancelPreparedUpdate(content_,dag_,contentUpdate,prepared); return result; }
        result.status = dag_.registerPreparedCommit(prepared);
        if(result.status != StatusCode::Success){ cancelPreparedUpdate(content_,dag_,contentUpdate,prepared); return result; }
        // All fallible preparation is complete. The remaining publication is no-allocation.
        Commit* oldHead = state->head;
        dag_.acquireHead(prepared);
        state->head = prepared;
        result.commit = prepared->id;
        result.operationCount = operations.size();
        content_->publishPrepared(contentUpdate);
        document.setModifiedTick(tick);
        state->staging.clear();
        dag_.releaseHead(oldHead);
        prepared = nullptr;
        result.status = StatusCode::Success;
        return result;
    }
    catch(...){ cancelPreparedUpdate(content_,dag_,contentUpdate,prepared); result.status = StatusCode::CapacityExceeded; return result; }
}

DiscardResult VersionControl::discard(Document& document){
    DiscardResult result;
    VersionState* state = stateFor(document);
    if(!state || document.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(state->staging.empty()){ result.status = StatusCode::NoOp; return result; }
    try {
        // Use a disposable copy so a failed inverse cannot partially discard the live text.
        OrderStatisticAVL candidate;
        result.status = candidate.cloneFrom(document.getText());
        if(result.status != StatusCode::Success) return result;
        for(std::size_t i = state->staging.count(); i > 0; i--){
            Operation op;
            if(!state->staging.get(i - 1,op)){ result.status = StatusCode::InternalError; return result; }
            result.status = replayOperation(candidate,op.inverse());
            if(result.status != StatusCode::Success) return result;
        }
        result.operationCount = state->staging.count();
        document.getText().swapWith(candidate);
        state->staging.clear();
        result.status = StatusCode::Success;
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; }
    return result;
}

bool VersionControl::hasStagedChanges(const Document& document) const {
    VersionState* state = stateFor(document);
    return state && !state->staging.empty();
}

LogResult VersionControl::getLog(const Document& document) const {
    VersionState* state = stateFor(document);
    if(!state){ LogResult result; result.status = StatusCode::NotFound; return result; }
    return History().getLog(state->head);
}

ViewResult VersionControl::viewCommit(const Document& document,CommitID commit) const {
    VersionState* state = stateFor(document);
    if(!state){ ViewResult result; result.status = StatusCode::NotFound; return result; }
    OrderStatisticAVL output;
    return History().viewCommit(state->head,commit,output);
}

CommitID VersionControl::getHead(const Document& document) const {
    VersionState* state = stateFor(document);
    return state && state->head ? state->head->id : 0;
}

bool VersionControl::headMayContain(const Document& document,const char* token) const {
    VersionState* state = stateFor(document);
    return state && state->head && state->head->bloom.possiblyContains(token);
}

StatusResult VersionControl::getStatus(const Document& document) const {
    StatusResult result;
    VersionState* state = stateFor(document);
    if(!state){ result.status = StatusCode::NotFound; return result; }
    try {
        result.head = state->head->id;
        result.lines = document.getLineCount();
        result.staged = state->staging.count();
        if(content_ && !document.isBinned()){
            GraphResult out = content_->outgoingLinks(document.getFileID());
            GraphResult in = content_->backlinks(document.getFileID());
            if(out.status != StatusCode::Success){ result.status = out.status; return result; }
            if(in.status != StatusCode::Success){ result.status = in.status; return result; }
            for(int i = 0; i < out.records.size(); i++)
                if(out.records[i].resolved) result.linksOut++;
            result.backlinks = in.records.size();
            for(std::size_t i = 1; i <= result.lines; i++){
                LineData line;
                if(!document.getText().getByPosition(i,line)){ result.status = StatusCode::InternalError; return result; }
                BlocklistResult check = content_->checkBlockedLine(line.text.c_str());
                if(check.status != StatusCode::Success){ result.status = check.status; return result; }
                if(!check.matchedWords.empty()) result.blockedLines++;
            }
        }
        result.status = StatusCode::Success;
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; }
    return result;
}

ForkResult VersionControl::forkDocument(Document& source,Workspace& workspace,const char* newName,Tick tick){
    ForkResult result;
    VersionState* sourceState = stateFor(source);
    if(!sourceState || source.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(!sourceState->staging.empty()){ result.status = StatusCode::StagedChanges; return result; }
    if(!validName(newName)){ result.status = StatusCode::InvalidName; return result; }
    if(!content_){ result.status = StatusCode::InternalError; return result; }
    FileID destination = 0;
    VersionState* forkState = nullptr;
    bool inserted = false;
    bool acquired = false;
    PreparedContentUpdate* contentUpdate = nullptr;
    try {
        ExplorerResult creation = workspace.createForkDestination(source.getFileID(),newName,tick);
        if(creation.status != StatusCode::Success){ result.status = creation.status; return result; }
        destination = creation.file;
        Document* document = workspace.getDocumentByFileID(destination);
        if(!document || states_.contains(destination)){ result.status = StatusCode::InternalError; rollbackFork(workspace,destination,forkState,sourceState->head,inserted,acquired,contentUpdate); return result; }
        result.status = document->getText().cloneFrom(source.getText());
        if(result.status != StatusCode::Success){ rollbackFork(workspace,destination,forkState,sourceState->head,inserted,acquired,contentUpdate); return result; }
        forkState = new VersionState;
        forkState->head = sourceState->head;
        if(!states_.insert(destination,forkState)){ result.status = StatusCode::CapacityExceeded; rollbackFork(workspace,destination,forkState,sourceState->head,inserted,acquired,contentUpdate); return result; }
        inserted = true;
        dag_.acquireHead(sourceState->head);
        acquired = true;
        DynamicArray<FileID> affected;
        affected.pushBack(destination);
        result.status = content_->prepareLifecycle(ContentLifecycleKind::Forked,affected,source.getFileID(),destination,contentUpdate);
        if(result.status != StatusCode::Success){ rollbackFork(workspace,destination,forkState,sourceState->head,inserted,acquired,contentUpdate); return result; }
        content_->publishPrepared(contentUpdate);
        result.file = destination;
        result.inheritedHead = sourceState->head->id;
        result.status = StatusCode::Success;
        return result;
    }
    catch(...){ rollbackFork(workspace,destination,forkState,sourceState->head,inserted,acquired,contentUpdate); result.status = StatusCode::CapacityExceeded; return result; }
}

// Undo only the fork steps that completed before the failure.
void VersionControl::rollbackFork(Workspace& workspace,FileID destination,VersionState* forkState,Commit* sourceHead,bool inserted,bool acquired,PreparedContentUpdate*& contentUpdate){
    if(contentUpdate) content_->cancelPrepared(contentUpdate);
    if(inserted) states_.erase(destination);
    if(acquired) dag_.releaseHead(sourceHead);
    delete forkState;
    if(destination) workspace.rollbackForkDestination(destination);
}

CommonAncestorResult VersionControl::findCommonAncestor(const Document& first,const Document& second) const {
    VersionState* a = stateFor(first);
    VersionState* b = stateFor(second);
    if(!a || !b || first.isBinned() || second.isBinned()){
        CommonAncestorResult result;
        result.status = StatusCode::NotFound;
        return result;
    }
    return dag_.commonAncestor(a->head,b->head);
}

MergeResult VersionControl::mergeDocuments(Document& target,const Document& incoming,ConflictResolver& resolver,Tick tick){
    MergeResult result;
    VersionState* targetState = stateFor(target);
    VersionState* incomingState = stateFor(incoming);
    if(target.getFileID() == incoming.getFileID()){ result.status = StatusCode::SelfMerge; return result; }
    if(!targetState || !incomingState || target.isBinned() || incoming.isBinned()){ result.status = StatusCode::NotFound; return result; }
    if(!targetState->staging.empty() || !incomingState->staging.empty()){ result.status = StatusCode::StagedChanges; return result; }
    Commit* prepared = nullptr;
    PreparedContentUpdate* contentUpdate = nullptr;
    try {
        CommonAncestorResult common = dag_.commonAncestor(targetState->head,incomingState->head);
        if(common.status != StatusCode::Success){ result.status = common.status; return result; }
        if(dag_.isAncestor(incomingState->head,targetState->head)){ result.status = StatusCode::AlreadyUpToDate; return result; }
        OrderStatisticAVL candidate;
        RingQueue<Operation> applied;
        MergeEngine engine;
        result.status = engine.prepareMerge(targetState->head,incomingState->head,dag_.lookup(common.commit),target.getText(),candidate,resolver,applied,result);
        if(result.status != StatusCode::Success) return result;
        prepared = dag_.prepareMergeCommit(targetState->head,incomingState->head,applied,tick);
        if(!prepared){ result = MergeResult{}; result.status = StatusCode::CapacityExceeded; return result; }
        result.status = prepareContent(content_,target.getFileID(),candidate,applied,contentUpdate);
        if(result.status != StatusCode::Success){ StatusCode status = result.status; cancelPreparedUpdate(content_,dag_,contentUpdate,prepared); result = MergeResult{}; result.status = status; return result; }
        result.status = dag_.registerPreparedCommit(prepared);
        if(result.status != StatusCode::Success){ StatusCode status = result.status; cancelPreparedUpdate(content_,dag_,contentUpdate,prepared); result = MergeResult{}; result.status = status; return result; }
        Commit* oldHead = targetState->head;
        dag_.acquireHead(prepared);
        targetState->head = prepared;
        target.getText().swapWith(candidate);
        content_->publishPrepared(contentUpdate);
        target.setModifiedTick(tick);
        result.commit = prepared->id;
        dag_.releaseHead(oldHead);
        prepared = nullptr;
        result.status = StatusCode::Success;
    }
    catch(...){ cancelPreparedUpdate(content_,dag_,contentUpdate,prepared); result = MergeResult{}; result.status = StatusCode::CapacityExceeded; }
    return result;
}

DiagnosticResult VersionControl::validateHistory() const {
    DiagnosticResult result = dag_.validate();
    if(result.status != StatusCode::Success) return result;
    try {
        if(dag_.headReferenceCount() != states_.size()){
            result.status = StatusCode::InternalError;
            result.details = "Total HEAD reference count mismatch";
            return result;
        }
        HashMap<CommitID,std::size_t> heads;
        for(HashMap<FileID,VersionState*>::Cursor cursor = states_.cursor(); cursor.valid(); cursor.advance()){
            VersionState* state = cursor.value();
            if(!state || !state->head || dag_.lookup(state->head->id) != state->head){
                result.status = StatusCode::InternalError;
                result.details = "Invalid document HEAD";
                continue;
            }
            const Document* doc = workspace_ ? workspace_->getDocumentByFileID(cursor.key()) : nullptr;
            if(!doc) return {StatusCode::InternalError,"Missing document for version state"};
            DiagnosticResult avl = doc->getText().validateInvariants();
            if(avl.status != StatusCode::Success) return avl;
            std::size_t count = 0;
            heads.find(state->head->id,count);
            heads.insert(state->head->id,count + 1);
        }
        for(HashMap<CommitID,std::size_t>::Cursor cursor = heads.cursor(); cursor.valid(); cursor.advance()){
            CommitID id = cursor.key();
            std::size_t count = cursor.value();
            Commit* commit = dag_.lookup(id);
            if(!commit || commit->headReferences != count){
                result.status = StatusCode::InternalError;
                result.details = "HEAD reference count mismatch";
            }
        }
        return result;
    }
    catch(...){ result.status = StatusCode::CapacityExceeded; result.details = "History validation failed"; return result; }
}

StatusCode VersionControl::resetForFuzz(){
    clearStates();
    // Fuzz starts a new logical engine, matching a replay in a fresh process.
    dag_.resetEmptyIdentity();
    nextLineID_ = 1;
    return StatusCode::Success;
}
}
