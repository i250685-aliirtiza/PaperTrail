
#include "../../include/version/Operation.hpp"

namespace papertrail {

Operation::Operation(){}

Operation Operation::insert(LineID newLine,LineID anchor,const string& text,const string& author){
    Operation op;
    op.type_ = OperationType::InsertLine;
    op.line_ = newLine;
    op.related_ = anchor;
    op.newText_ = text;
    op.newAuthor_ = author;
    return op;
}

Operation Operation::remove(LineID line,LineID previous,const string& oldText,const string& oldAuthor){
    Operation op;
    op.type_ = OperationType::DeleteLine;
    op.line_ = line;
    op.related_ = previous;
    op.oldText_ = oldText;
    op.oldAuthor_ = oldAuthor;
    return op;
}

Operation Operation::edit(LineID line,const string& oldText,const string& newText,const string& oldAuthor,const string& newAuthor){
    Operation op;
    op.type_ = OperationType::EditLine;
    op.line_ = line;
    op.oldText_ = oldText;
    op.newText_ = newText;
    op.oldAuthor_ = oldAuthor;
    op.newAuthor_ = newAuthor;
    return op;
}

OperationType Operation::type() const {
    return type_;
}

LineID Operation::lineID() const {
    return line_;
}

LineID Operation::relatedLineID() const {
    return related_;
}

const string& Operation::oldText() const {
    return oldText_;
}

const string& Operation::newText() const {
    return newText_;
}

const string& Operation::oldAuthor() const {
    return oldAuthor_;
}

const string& Operation::newAuthor() const {
    return newAuthor_;
}

Operation Operation::inverse() const {
    if(type_ == OperationType::InsertLine){
        return remove(line_,related_,newText_,newAuthor_);
    }

    if(type_ == OperationType::DeleteLine){
        return insert(line_,related_,oldText_,oldAuthor_);
    }

    return edit(line_,newText_,oldText_,newAuthor_,oldAuthor_);
}

}
