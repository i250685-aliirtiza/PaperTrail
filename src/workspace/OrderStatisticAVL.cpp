#include "../../include/workspace/OrderStatisticAVL.hpp"

namespace papertrail {

using namespace std;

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

    static const Node* select(const Node* node, int position) {
        while (node != nullptr) {
            int currentPosition = count(node->left) + 1;
            if (position == currentPosition) {
                return node;
            }
            if (position < currentPosition) {
                node = node->left;
            } else {
                position -= currentPosition;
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
                rank += count(current->parent->left) + 1;
            }
            current = current->parent;
        }
        return rank;
    }

    // The caller supplies a valid one-based position and a new, detached node.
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

    // Detach the first node and return the remaining subtree.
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

    // The caller supplies a valid one-based position in this subtree.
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
            // Move the successor node itself so surviving node addresses stay the same.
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

    static size_t sizeBytes(const Node* node) {
        if (node == nullptr) {
            return 0;
        }
        return sizeBytes(node->left) + node->line.text.size() + 1 + sizeBytes(node->right);
    }
};

OrderStatisticAVL::OrderStatisticAVL() {}

OrderStatisticAVL::~OrderStatisticAVL() {
    Node::destroy(root_);
}

size_t OrderStatisticAVL::lineCount() const {
    return static_cast<size_t>(Node::count(root_));
}

size_t OrderStatisticAVL::sizeBytes() const {
    return Node::sizeBytes(root_);
}

bool OrderStatisticAVL::getByPosition(size_t position, LineData& output) const {
    if (position == 0 || position > lineCount()) {
        return false;
    }

    const Node* node = Node::select(root_, static_cast<int>(position));
    output = node->line;
    return true;
}

} // namespace papertrail
