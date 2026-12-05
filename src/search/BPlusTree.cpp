#include "../../include/search/BPlusTree.hpp"
#include "../../include/shared/DynamicArray.hpp"
#include <cstring>
#include <string>
#include <utility>

using namespace std;

namespace papertrail {

    static_assert(BPlusTree::ORDER >= 3, "BPlusTree::ORDER must be at least 3");

    static constexpr size_t MAX_KEYS = BPlusTree::ORDER - 1;                    
    static constexpr size_t MIN_LEAF_KEYS = BPlusTree::ORDER / 2;               
    static constexpr size_t MIN_INTERNAL_KEYS = (BPlusTree::ORDER + 1) / 2 - 1; 


    static bool postingEqual(const Posting& a, const Posting& b) {
        return a.file == b.file && a.line == b.line;
    }

    static bool postingLess(const Posting& a, const Posting& b) {
        if (a.file != b.file) {
            return a.file < b.file;
        }
        return a.line < b.line;
    }

    static bool addPosting(DynamicArray<Posting>& list, const Posting& p) {
        for (int i = 0; i < list.size(); ++i) {
            if (postingEqual(list[i], p)) {
                return false;
            }
        }
        list.pushBack(p);
        size_t idx = list.size() - 1;
        while (idx > 0 && postingLess(list[idx], list[idx - 1])) {
            Posting tmp = list[idx - 1];
            list[idx - 1] = list[idx];
            list[idx] = tmp;
            --idx;
        }
        return true;
    }

    static bool erasePosting(DynamicArray<Posting>& list, const Posting& p) {
        for (int i = 0; i < list.size(); ++i) {
            if (postingEqual(list[i], p)) {
                for (int j = i; j + 1 < list.size(); ++j) {
                    list[j] = list[j + 1];
                }
                Posting removed{};
                list.popBack(removed);
                return true;
            }
        }
        return false;
    }

    struct BPlusTree::Node {
        bool isLeaf{ false };
        size_t numKeys{ 0 };
        string keys[BPlusTree::ORDER];
        Node* children[BPlusTree::ORDER + 1]{};
        DynamicArray<Posting> postings[BPlusTree::ORDER];
        Node* next{ nullptr };

        static size_t findChildIndex(const Node* node, const string& key) {
            size_t i = 0;
            while (i < node->numKeys && key >= node->keys[i]) {
                ++i;
            }
            return i;
        }

        static const Node* findLeaf(const Node* root, const string& key) {
            const Node* curr = root;
            while (curr != nullptr && !curr->isLeaf) {
                curr = curr->children[findChildIndex(curr, key)];
            }
            return curr;
        }

        static const string* leftmostKey(const Node* node) {
            while (node != nullptr && !node->isLeaf) {
                node = node->children[0];
            }
            if (node == nullptr || node->numKeys == 0) {
                return nullptr;
            }
            return &node->keys[0];
        }

        static void replaceRoutingKey(Node* node, const string& oldKey) {
            if (node == nullptr || node->isLeaf) {
                return;
            }
            for (size_t i = 0; i < node->numKeys; ++i) {
                if (node->keys[i] == oldKey) {
                    const string* replacement = leftmostKey(node->children[i + 1]);
                    if (replacement != nullptr) {
                        node->keys[i] = *replacement;
                    }
                    return;
                }
            }
            replaceRoutingKey(node->children[findChildIndex(node, oldKey)], oldKey);
        }

        static void destroySubtree(Node* node) {
            if (node == nullptr) {
                return;
            }
            if (!node->isLeaf) {
                for (size_t i = 0; i <= node->numKeys; ++i) {
                    destroySubtree(node->children[i]);
                }
            }
            delete node;
        }

        // Clone nodes without reinsertion and rebuild the leaf chain in order.
        static Node* cloneSubtree(const Node* source, Node*& previousLeaf) {
            if (!source) return nullptr;
            Node* copy = new Node{};
            copy->isLeaf = source->isLeaf;
            copy->numKeys = source->numKeys;
            try {
                for (size_t i = 0; i < source->numKeys; ++i) {
                    copy->keys[i] = source->keys[i];
                    if (source->isLeaf) copy->postings[i] = source->postings[i];
                }
                if (source->isLeaf) {
                    if (previousLeaf) previousLeaf->next = copy;
                    previousLeaf = copy;
                } else {
                    for (size_t i = 0; i <= source->numKeys; ++i)
                        copy->children[i] = cloneSubtree(source->children[i], previousLeaf);
                }
                return copy;
            } catch (...) {
                destroySubtree(copy);
                throw;
            }
        }

        static bool insertRecursive(Node* node,const string& key,const Posting& posting,string& promotedKey,Node*& newRightChild,StatusCode& status) {
            if (node->isLeaf) {
                size_t pos = 0;
                while (pos < node->numKeys && node->keys[pos] < key) {
                    ++pos;
                }

                if (pos < node->numKeys&& node->keys[pos] == key) {
                    status = addPosting(node->postings[pos], posting)? StatusCode::Success: StatusCode::NoOp;
                    return false;
                }

                node->postings[node->numKeys].clear();
                for (size_t i = node->numKeys; i > pos; --i) {
                    node->keys[i] = move(node->keys[i - 1]);
                    node->postings[i].swapWith(node->postings[i - 1]);
                }
                node->keys[pos] = key;
                node->postings[pos].clear();
                node->postings[pos].pushBack(posting);
                ++node->numKeys;
                status = StatusCode::Success;

                if (node->numKeys <= MAX_KEYS) {
                    return false;
                }
                const size_t splitIdx = BPlusTree::ORDER / 2;
                Node* right = new Node{};
                right->isLeaf = true;

                for (size_t i = splitIdx; i < node->numKeys; ++i) {
                    const size_t rIdx = i - splitIdx;
                    right->keys[rIdx] = move(node->keys[i]);
                    right->postings[rIdx].swapWith(node->postings[i]);
                    node->postings[i].clear();
                }
                right->numKeys = node->numKeys - splitIdx;
                node->numKeys = splitIdx;

                right->next = node->next;
                node->next = right;
                promotedKey = right->keys[0];
                newRightChild = right;
                return true;
            }

            const size_t childIdx = findChildIndex(node, key);
            string childPromotedKey;
            Node* childNewRight = nullptr;

            const bool childSplit = insertRecursive(
                node->children[childIdx],
                key,
                posting,
                childPromotedKey,
                childNewRight,
                status
            );

            if (!childSplit) {
                return false;
            }

            for (size_t i = node->numKeys; i > childIdx; --i) {
                node->keys[i] = move(node->keys[i - 1]);
                node->children[i + 1] = node->children[i];
            }
            node->keys[childIdx] = move(childPromotedKey);
            node->children[childIdx + 1] = childNewRight;
            ++node->numKeys;

            if (node->numKeys <= MAX_KEYS) {
                return false;
            }
            const size_t mid = BPlusTree::ORDER / 2;
            promotedKey = move(node->keys[mid]);

            Node* right = new Node{};
            right->isLeaf = false;

            for (size_t i = mid + 1; i < node->numKeys; ++i) {
                right->keys[i - (mid + 1)] = move(node->keys[i]);
            }
            for (size_t i = mid + 1; i <= node->numKeys; ++i) {
                right->children[i - (mid + 1)] = node->children[i];
                node->children[i] = nullptr;
            }

            right->numKeys = node->numKeys - mid - 1;
            node->numKeys = mid;
            newRightChild = right;
            return true;
        }

        static void borrowFromLeft(Node* parent, size_t childIdx) {
            Node* child = parent->children[childIdx];
            Node* left = parent->children[childIdx - 1];

            if (child->isLeaf) {
                child->postings[child->numKeys].clear();
                for (size_t i = child->numKeys; i > 0; --i) {
                    child->keys[i] = move(child->keys[i - 1]);
                    child->postings[i].swapWith(child->postings[i - 1]);
                }
                child->keys[0] = move(left->keys[left->numKeys - 1]);
                child->postings[0].swapWith(left->postings[left->numKeys - 1]);
                left->postings[left->numKeys - 1].clear();
                --left->numKeys;
                ++child->numKeys;
                parent->keys[childIdx - 1] = child->keys[0];
            }
            else {
                for (size_t i = child->numKeys; i > 0; --i) {
                    child->keys[i] = move(child->keys[i - 1]);
                }
                for (size_t i = child->numKeys + 1; i > 0; --i) {
                    child->children[i] = child->children[i - 1];
                }
                child->keys[0] = move(parent->keys[childIdx - 1]);
                child->children[0] = left->children[left->numKeys];
                left->children[left->numKeys] = nullptr;

                parent->keys[childIdx - 1] = move(left->keys[left->numKeys - 1]);
                --left->numKeys;
                ++child->numKeys;
            }
        }

        static void borrowFromRight(Node* parent, size_t childIdx) {
            Node* child = parent->children[childIdx];
            Node* right = parent->children[childIdx + 1];

            if (child->isLeaf) {
                child->keys[child->numKeys] = move(right->keys[0]);
                child->postings[child->numKeys].clear();
                child->postings[child->numKeys].swapWith(right->postings[0]);
                ++child->numKeys;

                for (size_t i = 0; i + 1 < right->numKeys; ++i) {
                    right->keys[i] = move(right->keys[i + 1]);
                    right->postings[i].swapWith(right->postings[i + 1]);
                }
                right->postings[right->numKeys - 1].clear();
                --right->numKeys;
                parent->keys[childIdx] = right->keys[0];
            }
            else {
                child->keys[child->numKeys] = move(parent->keys[childIdx]);
                child->children[child->numKeys + 1] = right->children[0];
                ++child->numKeys;

                parent->keys[childIdx] = move(right->keys[0]);
                for (size_t i = 0; i + 1 < right->numKeys; ++i) {
                    right->keys[i] = move(right->keys[i + 1]);
                }
                for (size_t i = 0; i < right->numKeys; ++i) {
                    right->children[i] = right->children[i + 1];
                }
                right->children[right->numKeys] = nullptr;
                --right->numKeys;
            }
        }

        static void mergeChildren(Node* parent, size_t sepIdx) {
            Node* left = parent->children[sepIdx];
            Node* right = parent->children[sepIdx + 1];

            if (left->isLeaf) {
                for (size_t i = 0; i < right->numKeys; ++i) {
                    left->keys[left->numKeys] = move(right->keys[i]);
                    left->postings[left->numKeys].clear();
                    left->postings[left->numKeys].swapWith(right->postings[i]);
                    ++left->numKeys;
                }
                left->next = right->next;
            }
            else {
                const size_t base = left->numKeys;
                left->keys[base] = move(parent->keys[sepIdx]);
                for (size_t i = 0; i < right->numKeys; ++i) {
                    left->keys[base + 1 + i] = move(right->keys[i]);
                }
                for (size_t i = 0; i <= right->numKeys; ++i) {
                    left->children[base + 1 + i] = right->children[i];
                    right->children[i] = nullptr;
                }
                left->numKeys = base + 1 + right->numKeys;
            }

            delete right;

            for (size_t i = sepIdx; i + 1 < parent->numKeys; ++i) {
                parent->keys[i] = move(parent->keys[i + 1]);
            }
            for (size_t i = sepIdx + 1; i < parent->numKeys; ++i) {
                parent->children[i] = parent->children[i + 1];
            }
            parent->children[parent->numKeys] = nullptr;
            --parent->numKeys;
        }

        static void removeRecursive(Node* node,const string& key,const Posting& posting,StatusCode& status,bool& keyRemoved) {
            if (node->isLeaf) {
                size_t pos = 0;
                while (pos < node->numKeys && node->keys[pos] < key) {
                    ++pos;
                }
                if (pos == node->numKeys || node->keys[pos] != key) {
                    status = StatusCode::NotFound;
                    return;
                }
                if (!erasePosting(node->postings[pos], posting)) {
                    status = StatusCode::NotFound;
                    return;
                }
                status = StatusCode::Success;

                if (!node->postings[pos].empty()) {
                    return;
                }

                for (size_t i = pos; i + 1 < node->numKeys; ++i) {
                    node->keys[i] = move(node->keys[i + 1]);
                    node->postings[i].swapWith(node->postings[i + 1]);
                }
                node->postings[node->numKeys - 1].clear();
                node->keys[node->numKeys - 1].clear();
                --node->numKeys;
                keyRemoved = true;
                return;
            }

            const size_t childIdx = findChildIndex(node, key);
            removeRecursive(node->children[childIdx], key, posting, status, keyRemoved);
            if (status != StatusCode::Success) {
                return;
            }

            Node* child = node->children[childIdx];
            const size_t minAllowed = child->isLeaf ? MIN_LEAF_KEYS : MIN_INTERNAL_KEYS;
            if (child->numKeys < minAllowed) {
                if (childIdx > 0 && node->children[childIdx - 1]->numKeys > minAllowed) {
                    borrowFromLeft(node, childIdx);
                }
                else if (childIdx < node->numKeys && node->children[childIdx + 1]->numKeys > minAllowed) {
                    borrowFromRight(node, childIdx);
                }
                else if (childIdx > 0) {
                    mergeChildren(node, childIdx - 1);
                }
                else {
                    mergeChildren(node, childIdx);
                }
            }
        }

        static bool validateNode(const Node* node,bool isRoot,size_t depth,size_t& expectedLeafDepth,const string* lowerBound,const string* upperBound,const Node*& prevLeaf,string& error) {
            if (node == nullptr) {
                error = "Encountered null child pointer.";
                return false;
            }

            const size_t minAllowed = isRoot
                ? 1
                : (node->isLeaf ? MIN_LEAF_KEYS : MIN_INTERNAL_KEYS);

            if (node->numKeys < minAllowed || node->numKeys > MAX_KEYS) {
                error = "Node key count out of bounds.";
                return false;
            }

            for (size_t i = 1; i < node->numKeys; ++i) {
                if (!(node->keys[i - 1] < node->keys[i])) {
                    error = "Keys inside node are not strictly sorted.";
                    return false;
                }
            }

            if (lowerBound != nullptr && node->keys[0] < *lowerBound) {
                error = "Node key violates lower routing bound.";
                return false;
            }
            if (upperBound != nullptr && !(node->keys[node->numKeys - 1] < *upperBound)) {
                error = "Node key violates upper routing bound.";
                return false;
            }

            if (node->isLeaf) {
                if (expectedLeafDepth == 0) {
                    expectedLeafDepth = depth;
                }
                else if (depth != expectedLeafDepth) {
                    error = "Leaf nodes are not all at the same depth.";
                    return false;
                }

                for (size_t i = 0; i < node->numKeys; ++i) {
                    const DynamicArray<Posting>& list = node->postings[i];
                    if (list.empty()) {
                        error = "Leaf key has an empty posting list.";
                        return false;
                    }
                    for (int j = 1; j < list.size(); ++j) {
                        if (!postingLess(list[j - 1], list[j])) {
                            error = "Posting list is not strictly sorted or contains duplicates.";
                            return false;
                        }
                    }
                }

                if (prevLeaf != nullptr) {
                    if (prevLeaf->next != node) {
                        error = "Broken leaf next pointer chain.";
                        return false;
                    }
                    if (!(prevLeaf->keys[prevLeaf->numKeys - 1] < node->keys[0])) {
                        error = "Leaf chain is not strictly increasing.";
                        return false;
                    }
                }
                prevLeaf = node;
                return true;
            }

            for (size_t i = 0; i <= node->numKeys; ++i) {
                const string* childLow = (i == 0) ? lowerBound : &node->keys[i - 1];
                const string* childHigh = (i == node->numKeys) ? upperBound : &node->keys[i];
                if (!validateNode(
                    node->children[i],
                    false,
                    depth + 1,
                    expectedLeafDepth,
                    childLow,
                    childHigh,
                    prevLeaf,
                    error)) {
                    return false;
                }
            }
            return true;
        }
    };

    BPlusTree::BPlusTree() : root_(nullptr) {}

    BPlusTree::~BPlusTree() {
        clear();
    }

    void BPlusTree::clear() {
        Node::destroySubtree(root_);
        root_ = nullptr;
    }

    void BPlusTree::cloneFrom(const BPlusTree& source) {
        if (this == &source) return;
        Node* previous = nullptr;
        Node* copy = Node::cloneSubtree(source.root_, previous);
        clear();
        root_ = copy;
    }

    StatusCode BPlusTree::insert(const char* token, Posting posting) {
        if (token == nullptr || token[0] == '\0') {
            return StatusCode::InvalidArgument;
        }

        string key(token);
        if (root_ == nullptr) {
            root_ = new Node{};
            root_->isLeaf = true;
            root_->numKeys = 1;
            root_->keys[0] = move(key);
            root_->postings[0].pushBack(posting);
            return StatusCode::Success;
        }

        string promotedKey;
        Node* newRightChild = nullptr;
        StatusCode status = StatusCode::Success;

        const bool rootSplit = Node::insertRecursive(root_, key, posting, promotedKey, newRightChild, status);
        if (rootSplit) {
            Node* newRoot = new Node{};
            newRoot->isLeaf = false;
            newRoot->numKeys = 1;
            newRoot->keys[0] = move(promotedKey);
            newRoot->children[0] = root_;
            newRoot->children[1] = newRightChild;
            root_ = newRoot;
        }
        return status;
    }

    StatusCode BPlusTree::remove(const char* token, Posting posting) {
        if (token == nullptr || token[0] == '\0') {
            return StatusCode::InvalidArgument;
        }
        if (root_ == nullptr) {
            return StatusCode::NotFound;
        }

        string key(token);
        StatusCode status = StatusCode::Success;
        bool keyRemoved = false;

        Node::removeRecursive(root_, key, posting, status, keyRemoved);
        if (status != StatusCode::Success) {
            return status;
        }

        if (root_->numKeys == 0) {
            if (root_->isLeaf) {
                delete root_;
                root_ = nullptr;
            }
            else {
                Node* oldRoot = root_;
                root_ = root_->children[0];
                delete oldRoot;
            }
        }

        if (keyRemoved && root_ != nullptr) {
            Node::replaceRoutingKey(root_, key);
        }
        return StatusCode::Success;
    }

    PostingResult BPlusTree::findExact(const char* token) const {
        PostingResult result{};
        if (token == nullptr || token[0] == '\0') {
            result.status = StatusCode::InvalidArgument;
            return result;
        }
        if (root_ == nullptr) {
            result.status = StatusCode::NotFound;
            return result;
        }

        string key(token);
        const Node* leaf = Node::findLeaf(root_, key);
        if (leaf == nullptr) {
            result.status = StatusCode::NotFound;
            return result;
        }

        for (size_t i = 0; i < leaf->numKeys; ++i) {
            if (leaf->keys[i] == key) {
                const DynamicArray<Posting>& src = leaf->postings[i];
                result.postings.reserve(src.size());
                for (int j = 0; j < src.size(); ++j) {
                    result.postings.pushBack(src[j]);
                }
                result.status = StatusCode::Success;
                return result;
            }
        }

        result.status = StatusCode::NotFound;
        return result;
    }

    PostingResult BPlusTree::scanPrefix(const char* prefix) const {
        PostingResult result{};
        if (prefix == nullptr || prefix[0] == '\0') {
            result.status = StatusCode::InvalidArgument;
            return result;
        }
        if (root_ == nullptr) {
            result.status = StatusCode::NotFound;
            return result;
        }

        string prefixStr(prefix);
        const size_t prefixLen = prefixStr.size();
        const Node* leaf = Node::findLeaf(root_, prefixStr);

        while (leaf != nullptr) {
            for (size_t i = 0; i < leaf->numKeys; ++i) {
                const int cmp = strncmp(leaf->keys[i].c_str(), prefix, prefixLen);
                if (cmp < 0) {
                    continue;
                }
                if (cmp > 0) {
                    result.status = result.postings.empty() ? StatusCode::NotFound : StatusCode::Success;
                    return result;
                }
                const DynamicArray<Posting>& src = leaf->postings[i];
                for (int j = 0; j < src.size(); ++j) {
                    addPosting(result.postings, src[j]);
                }
            }
            leaf = leaf->next;
        }

        result.status = result.postings.empty() ? StatusCode::NotFound : StatusCode::Success;
        return result;
    }

    size_t BPlusTree::postingCount() const {
        const Node* leaf = root_;
        while (leaf && !leaf->isLeaf) leaf = leaf->children[0];
        size_t count = 0;
        for (; leaf; leaf = leaf->next)
            for (size_t i = 0; i < leaf->numKeys; ++i) count += leaf->postings[i].size();
        return count;
    }

    DiagnosticResult BPlusTree::validate() const {
        DiagnosticResult diag{};
        if (root_ == nullptr) {
            diag.status = StatusCode::Success;
            diag.details = "Empty B+ tree is valid.";
            return diag;
        }

        size_t expectedLeafDepth = 0;
        const Node* prevLeaf = nullptr;
        string error;

        if (!Node::validateNode(root_, true, 1, expectedLeafDepth, nullptr, nullptr, prevLeaf, error)) {
            diag.status = StatusCode::InternalError;
            diag.details = error;
            return diag;
        }
        if (prevLeaf != nullptr && prevLeaf->next != nullptr) {
            diag.status = StatusCode::InternalError;
            diag.details = "Last leaf next pointer is not null.";
            return diag;
        }

        diag.status = StatusCode::Success;
        diag.details = "B+ tree invariants verified.";
        return diag;
    }

} 
