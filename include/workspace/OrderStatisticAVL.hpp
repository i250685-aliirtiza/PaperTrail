#pragma once
#include "../shared/Types.hpp"
#include "../shared/Results.hpp"
#include "../shared/HashMap.hpp"
namespace papertrail {
class OrderStatisticAVL {
public:
    //start with an empty tree
    OrderStatisticAVL();
    //clean up the tree and line id map
    ~OrderStatisticAVL();
    OrderStatisticAVL(const OrderStatisticAVL&) = delete;
    OrderStatisticAVL& operator=(const OrderStatisticAVL&) = delete;
    OrderStatisticAVL(OrderStatisticAVL&&) = delete;
    OrderStatisticAVL& operator=(OrderStatisticAVL&&) = delete;
    //get the line count
    int lineCount() const;
    //find a line by its one based position
    bool getByPosition(int position,LineData& output) const;
    //look up the line id in the map
    bool getById(LineID id,LineData& output) const;
    //get the current position of a line id
    bool getPosition(LineID id,int& output) const;
    //get the previous line id or zero if its first
    bool getPreviousId(LineID id,LineID& output) const;
    //insert after the anchor, zero means start of the doc
    StatusCode insertAfter(LineID anchor,const LineData& line);
    //edit text and author, give back the old line
    StatusCode editById(LineID id,const char* text,const char* author,LineData& oldLine);
    //delete the line and give back the previous id
    StatusCode eraseById(LineID id,LineData& removed,LineID& previous);
    //copy the tree with the same line ids
    StatusCode cloneFrom(const OrderStatisticAVL& source);
    //swap roots and id maps together
    void swapWith(OrderStatisticAVL& other) noexcept;
    //clear all lines
    void clear();
    //check tree balance, sizes and the id map
    DiagnosticResult validateInvariants() const;

private:
    friend class Document;
    int sizeBytes() const;
    struct Node;
    Node* root_{};
    //the tree owns these nodes, the map just points to them
    HashMap<LineID,Node*> lineLookup_;
};
}


