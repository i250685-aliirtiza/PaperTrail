#include "../../include/workspace/Document.hpp"

namespace papertrail {

using namespace std;

Document::Document(FileID id, const string& name, Tick createdTick)
    : id_(id), name_(name), created_(createdTick), modified_(createdTick) {}

Document::~Document() {}

FileID Document::getFileID() const { return id_; }

const string& Document::getName() const { return name_; }

OrderStatisticAVL& Document::getText() { return text_; }

const OrderStatisticAVL& Document::getText() const { return text_; }

size_t Document::getLineCount() const { return text_.lineCount(); }

size_t Document::getSizeBytes() const { return text_.sizeBytes(); }

Tick Document::getCreatedTick() const { return created_; }

Tick Document::getModifiedTick() const { return modified_; }

void Document::setModifiedTick(Tick tick) { modified_ = tick; }

bool Document::isStarred() const { return starred_; }

void Document::setStarred(bool starred) { starred_ = starred; }

bool Document::isBinned() const { return binned_; }

void Document::setBinned(bool binned) { binned_ = binned; }

void Document::setName(const string& name) { name_ = name; }

} // namespace papertrail
