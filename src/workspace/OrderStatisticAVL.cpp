#include "../../include/workspace/OrderStatisticAVL.hpp"

namespace papertrail {

using namespace std;

namespace {

StatusCode checkLine(const string& text, const string& author) {
    if (text.size() > 200) {
        return StatusCode::TextTooLong;
    }
    for (char character : text) {
        if (character == '\r' || character == '\n' || character == '\0') {
            return StatusCode::InvalidText;
        }
    }
    if (author.empty() || author.size() > 16) {
        return StatusCode::InvalidAuthor;
    }
    for (char character : author) {
        bool letter = (character >= 'A' && character <= 'Z') ||
                      (character >= 'a' && character <= 'z');
        bool digit = character >= '0' && character <= '9';
        if (!letter && !digit) {
            return StatusCode::InvalidAuthor;
        }
    }
    return StatusCode::Success;
}

} //namespace

struct OrderStatisticAVL::Node {
    LineData line;
    Node* left = nullptr;
    Node* right = nullptr;
    Node* parent = nullptr;
    int height = 1;
    int subtreeSize = 1;

    explicit Node(const LineData& data) : line(data) {}

    static int count(const Node* node) {
        if (node == nullptr) {
            return 0;
        }
        return node->subtreeSize;
    }

    static int getHeight(const Node* node) {
        if (node == nullptr) {
            return 0;
        }
        return node->height;
    }

    void update() {
        int tallerHeight = getHeight(left);
        if (getHeight(right) > tallerHeight) {
            tallerHeight = getHeight(right);
        }
        //height for balance, subtree size for line positions
        height = 1 + tallerHeight;
        subtreeSize = 1 + count(left) + count(right);
    }

    int balance() const {
        return getHeight(left) - getHeight(right);
    }

    void setLeft(Node* child) {
        left = child;
        if (child != nullptr) {
            child->parent = this;
        }
    }

    void setRight(Node* child) {
        right = child;
        if (child != nullptr) {
            child->parent = this;
        }
    }

    static Node* rotateLeft(Node* node) {
        Node* pivot = node->right;
        pivot->parent = node->parent;
        node->setRight(pivot->left);
        pivot->setLeft(node);
        //old root is a child now so update it before the pivot
        node->update();
        pivot->update();
        return pivot;
    }

    static Node* rotateRight(Node* node) {
        Node* pivot = node->left;
        pivot->parent = node->parent;
        node->setLeft(pivot->right);
        pivot->setRight(node);
        node->update();
        pivot->update();
        return pivot;
    }

    static Node* rebalance(Node* node) {
        node->update();
        if (node->balance() > 1) {
            if (node->left->balance() < 0) {
                node->setLeft(rotateLeft(node->left));
            }
            return rotateRight(node);
        }
        if (node->balance() < -1) {
            if (node->right->balance() > 0) {
                node->setRight(rotateRight(node->right));
            }
            return rotateLeft(node);
        }
        return node;
    }

    //use the left subtree size to pick which way to go
    static const Node* select(const Node* node, int position) {
        while (node != nullptr) {
            int currentPosition = count(node->left) + 1;
            if (position == currentPosition) {
                return node;
            }
            if (position < currentPosition) {
                node = node->left;
            } else {
                position -= currentPosition; //skip this node and the lines to its left
                node = node->right;
            }
        }
        return nullptr;
    }

    int position() const {
        int rank = count(left) + 1;
        const Node* current = this;
        while (current->parent != nullptr) {
            if (current == current->parent->right) {
                //came from the right so count the parent and its left side
                rank += count(current->parent->left) + 1;
            }
            current = current->parent;
        }
        return rank;
    }

    //insert before this position, size + 1 goes at the end
    static Node* insertAt(Node* node, int position, Node* inserted) {
        if (node == nullptr) {
            return inserted;
        }

        int currentPosition = count(node->left) + 1;
        if (position <= currentPosition) {
            node->setLeft(insertAt(node->left, position, inserted));
        } else {
            node->setRight(insertAt(node->right, position - currentPosition, inserted));
        }
        return rebalance(node);
    }

    //take out the first node and return whats left
    static Node* takeFirst(Node* node, Node*& first) {
        if (node->left == nullptr) {
            first = node;
            Node* remaining = node->right;
            if (remaining != nullptr) {
                remaining->parent = node->parent;
            }
            return remaining;
        }
        node->setLeft(takeFirst(node->left, first));
        return rebalance(node);
    }

    //position is one based and already checked
    static Node* eraseAt(Node* node, int position) {
        int currentPosition = count(node->left) + 1;
        if (position < currentPosition) {
            node->setLeft(eraseAt(node->left, position));
            return rebalance(node);
        }
        if (position > currentPosition) {
            node->setRight(eraseAt(node->right, position - currentPosition));
            return rebalance(node);
        }

        Node* replacement = node->left;
        if (node->left == nullptr) {
            replacement = node->right;
        } else if (node->right != nullptr) {
            //move the node itself so the line id still maps to the same address
            Node* remainingRight = takeFirst(node->right, replacement);
            replacement->parent = node->parent;
            replacement->setLeft(node->left);
            replacement->setRight(remainingRight);
            replacement = rebalance(replacement);
        }
        if (replacement != nullptr) {
            replacement->parent = node->parent;
        }
        delete node;
        return replacement;
    }

    static void destroy(Node* node) {
        if (node != nullptr) {
            destroy(node->left);
            destroy(node->right);
            delete node;
        }
    }

    static int sizeBytes(const Node* node) {
        if (node == nullptr) {
            return 0;
        }
        return sizeBytes(node->left) + static_cast<int>(node->line.text.size()) + 1 + sizeBytes(node->right);
    }

    static StatusCode copySubtree(const Node* source, Node*& copy, Node* parent,
                                  HashMap<LineID, Node*>& lookup) {
        if (source == nullptr) {
            return StatusCode::Success;
        }

        copy = new Node(source->line);
        copy->parent = parent;
        if (!lookup.insert(copy->line.id, copy)) {
            return StatusCode::InternalError;
        }
        StatusCode status = copySubtree(source->left, copy->left, copy, lookup);
        if (status != StatusCode::Success) {
            return status;
        }
        status = copySubtree(source->right, copy->right, copy, lookup);
        copy->update();
        return status;
    }

    static const char* checkSubtree(const Node* node, const Node* parent,
                                    const HashMap<LineID, Node*>& lookup) {
        if (node == nullptr) {
            return nullptr;
        }
        if (node->parent != parent) {
            return "Incorrect AVL parent pointer";
        }
        Node* indexed = nullptr;
        if (node->line.id == 0 || !lookup.find(node->line.id, indexed) || indexed != node) {
            return "Incorrect LineID lookup";
        }
        if (node->subtreeSize != 1 + count(node->left) + count(node->right)) {
            return "Incorrect AVL subtree size";
        }
        int tallerHeight = getHeight(node->left);
        if (getHeight(node->right) > tallerHeight) {
            tallerHeight = getHeight(node->right);
        }
        int balance = node->balance();
        if (node->height != tallerHeight + 1 || balance < -1 || balance > 1) {
            return "Incorrect AVL height or balance";
        }

        const char* issue = checkSubtree(node->left, node, lookup);
        if (issue != nullptr) {
            return issue;
        }
        return checkSubtree(node->right, node, lookup);
    }
};

OrderStatisticAVL::OrderStatisticAVL() {}

OrderStatisticAVL::~OrderStatisticAVL() {
    Node::destroy(root_);
}

int OrderStatisticAVL::lineCount() const {
    return Node::count(root_);
}

int OrderStatisticAVL::sizeBytes() const {
    return Node::sizeBytes(root_);
}

bool OrderStatisticAVL::getByPosition(int position, LineData& output) const {
    if (position <= 0 || position > lineCount()) {
        return false;
    }

    const Node* node = Node::select(root_, position);
    output = node->line;
    return true;
}

bool OrderStatisticAVL::getById(LineID id, LineData& output) const {
    Node* node = nullptr;
    if (!lineLookup_.find(id, node)) {
        return false;
    }
    output = node->line;
    return true;
}

bool OrderStatisticAVL::getPosition(LineID id, int& output) const {
    Node* node = nullptr;
    if (!lineLookup_.find(id, node)) {
        return false;
    }
    output = node->position();
    return true;
}

bool OrderStatisticAVL::getPreviousId(LineID id, LineID& output) const {
    int position = 0;
    if (!getPosition(id, position)) {
        return false;
    }
    output = 0;
    if (position > 1) {
        output = Node::select(root_, position - 1)->line.id;
    }
    return true;
}

StatusCode OrderStatisticAVL::insertAfter(LineID anchor, const LineData& line) {
    if (line.id == 0) {
        return StatusCode::InvalidArgument;
    }
    if (lineCount() >= 5000) {
        return StatusCode::CapacityExceeded;
    }
    if (lineLookup_.contains(line.id)) {
        return StatusCode::AlreadyExists;
    }
    StatusCode status = checkLine(line.text, line.author);
    if (status != StatusCode::Success) {
        return status;
    }

    int position = 0;
    if (anchor != 0 && !getPosition(anchor, position)) {
        return StatusCode::NotFound;
    }

    //clean up the map and node if the insert fails
    struct PendingLine {
        HashMap<LineID, Node*>& lookup;
        Node* node;

        ~PendingLine() {
            if (node != nullptr) {
                lookup.erase(node->line.id);
                delete node;
            }
        }
    } pending{lineLookup_, new Node(line)};

    if (!lineLookup_.insert(line.id, pending.node)) {
        return StatusCode::InternalError;
    }
    root_ = Node::insertAt(root_, position + 1, pending.node);
    pending.node = nullptr;
    return StatusCode::Success;
}

StatusCode OrderStatisticAVL::editById(LineID id, const char* text, const char* author, LineData& oldLine) {
    Node* node = nullptr;
    if (!lineLookup_.find(id, node)) {
        return StatusCode::NotFound;
    }
    if (text == nullptr) {
        return StatusCode::InvalidText;
    }
    if (author == nullptr) {
        return StatusCode::InvalidAuthor;
    }

    string newText = text;
    string newAuthor = author;
    StatusCode status = checkLine(newText, newAuthor);
    if (status != StatusCode::Success) {
        return status;
    }
    oldLine = node->line;
    node->line.text.swap(newText);
    node->line.author.swap(newAuthor);
    return StatusCode::Success;
}

StatusCode OrderStatisticAVL::eraseById(LineID id, LineData& removed, LineID& previous) {
    Node* node = nullptr;
    if (!lineLookup_.find(id, node)) {
        return StatusCode::NotFound;
    }
    int position = node->position();
    LineID previousId = 0;
    if (position > 1) {
        previousId = Node::select(root_, position - 1)->line.id;
    }
    LineData oldLine = node->line;
    if (!lineLookup_.erase(id)) {
        return StatusCode::InternalError;
    }

    root_ = Node::eraseAt(root_, position);
    removed.id = oldLine.id;
    removed.text.swap(oldLine.text);
    removed.author.swap(oldLine.author);
    previous = previousId;
    return StatusCode::Success;
}

StatusCode OrderStatisticAVL::cloneFrom(const OrderStatisticAVL& source) {
    if (this == &source) {
        return StatusCode::Success;
    }
    OrderStatisticAVL copy;
    StatusCode status = Node::copySubtree(source.root_, copy.root_, nullptr, copy.lineLookup_);
    if (status == StatusCode::Success) {
        swapWith(copy);
    }
    return status;
}

void OrderStatisticAVL::swapWith(OrderStatisticAVL& other) noexcept {
    Node* oldRoot = root_;
    root_ = other.root_;
    other.root_ = oldRoot;
    lineLookup_.swapWith(other.lineLookup_);
}

void OrderStatisticAVL::clear() {
    lineLookup_.clear();
    Node::destroy(root_);
    root_ = nullptr;
}

DiagnosticResult OrderStatisticAVL::validateInvariants() const {
    const char* issue = Node::checkSubtree(root_, nullptr, lineLookup_);
    if (issue != nullptr) {
        return {StatusCode::InternalError, issue};
    }
    if (lineLookup_.size() != static_cast<unsigned int>(lineCount())) {
        return {StatusCode::InternalError, "Incorrect LineID lookup size"};
    }
    return {StatusCode::Success, ""};
}

} //namespace papertrail
