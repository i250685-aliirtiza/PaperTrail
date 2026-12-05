#pragma once
#include <string>
#include "../shared/Types.hpp"
#include "OrderStatisticAVL.hpp"
namespace papertrail {
//workspace owns the document, it holds the working text
//version control keeps the current commit and staged edits
class Document {
public:
    //copy the name and start both timestamps at createdTick
    Document(FileID id, const std::string& name, Tick createdTick);
    //frees working text, version control frees history separately
    ~Document();
    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;
    Document(Document&&) = delete;
    Document& operator=(Document&&) = delete;
    //get the file id, it stays the same
    FileID getFileID() const;
    //read the stored name by reference
    const std::string& getName() const;
    //version control uses this reference to edit the working text
    OrderStatisticAVL& getText();
    //read the working text by reference
    const OrderStatisticAVL& getText() const;
    //line count comes from the avl root size
    int getLineCount() const;
    //sum the line bytes plus one newline per line
    int getSizeBytes() const;
    //tick when the doc was created
    Tick getCreatedTick() const;
    //tick from the last save or creation
    Tick getModifiedTick() const;
    //update this only after a save goes through
    void setModifiedTick(Tick tick);
    //star flag for the workspace listing
    bool isStarred() const;
    //workspace changes this after checking star or unstar
    void setStarred(bool starred);
    //true while the doc is in the bin
    bool isBinned() const;
    //workspace sets this when bin or restore goes through
    void setBinned(bool binned);
    //workspace updates the name along with the folder path
    void setName(const std::string& name);
private:
    FileID id_{};
    std::string name_;
    OrderStatisticAVL text_;
    Tick created_{},modified_{};
    bool starred_{},binned_{};
};
} //namespace papertrail
