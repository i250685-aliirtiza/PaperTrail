#pragma once
#include "Operation.hpp"
#include "../workspace/OrderStatisticAVL.hpp"

namespace papertrail {
// Applies an already validated record to a tree. No history/index publication.
inline StatusCode replayOperation(OrderStatisticAVL& tree,const Operation& op){
    LineData oldLine;
    LineID previous{};
    switch(op.type()){
    case OperationType::InsertLine: {
        LineData line{op.lineID(),op.newText(),op.newAuthor()};
        return tree.insertAfter(op.relatedLineID(),line);
    }
    case OperationType::DeleteLine:
        return tree.eraseById(op.lineID(),oldLine,previous);
    case OperationType::EditLine:
        return tree.editById(op.lineID(),op.newText().c_str(),op.newAuthor().c_str(),oldLine);
    }
    return StatusCode::InternalError;
}
}
