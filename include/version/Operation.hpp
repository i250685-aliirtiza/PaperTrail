
#pragma once
#include <string>
#include "../shared/Types.hpp"
using namespace std;

namespace papertrail {
class Operation {
private:
    OperationType type_{};
    LineID line_{};
    LineID related_{};

    string oldText_, newText_;
    string oldAuthor_, newAuthor_;

public:
    Operation();

    static Operation insert(LineID newLine,LineID anchor,const string& text,const string& author);
    static Operation remove(LineID line,LineID previous,const string& oldText,const string& oldAuthor);
    static Operation edit(LineID line,const string& oldText,const string& newText,const string& oldAuthor,const string& newAuthor);

    OperationType type() const;
    LineID lineID() const;
    LineID relatedLineID() const;

    const string& oldText() const;
    const string& newText() const;
    const string& oldAuthor() const;
    const string& newAuthor() const;

    Operation inverse() const;
};
}
