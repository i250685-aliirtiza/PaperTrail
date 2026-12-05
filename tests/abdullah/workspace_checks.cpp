#include "../../src/workspace/CommandInput.hpp"
#include "../../include/workspace/FolderTree.hpp"
#include <iostream>

using namespace std;
using namespace papertrail;
using namespace papertrail::command_input;

int failures = 0;

void check(bool passed, const char* description) {
    if (!passed) {
        cout << "FAIL: " << description << '\n';
        ++failures;
    }
}

void checkEdit(const char* command, StatusCode expected, int expectedPosition) {
    DynamicArray<Argument> arguments;
    if (!readArguments(command, arguments)) {
        check(false, command);
        return;
    }

    int position = 99;
    StatusCode status = readEditArguments(arguments, position);
    check(status == expected && position == expectedPosition, command);
}

void testCommandInput() {
    DynamicArray<Argument> blank;
    check(readArguments(" \t\r\n", blank) && blank.empty(), "blank input");
    check(*skipSpaces(" \t# comment") == '#', "comment after whitespace");

    DynamicArray<Argument> quoted;
    check(readArguments(R"(as ann add "A \"quote\" at C:\notes")", quoted) &&
          quoted.size() == 4 && quoted[3].quoted &&
          quoted[3].text == "A \"quote\" at C:\\notes", "escaped quotes and backslash");

    DynamicArray<Argument> invalid;
    check(!readArguments("as ann add \"unfinished", invalid), "unclosed quote");
    check(!readArguments("as ann add \"text\"extra", invalid), "missing space after quote");

    checkEdit("as ann add \"\"", StatusCode::Success, 0);
    checkEdit("as ann insert 2 \"new line\"", StatusCode::Success, 2);
    checkEdit("as ann delete 1", StatusCode::Success, 1);
    checkEdit("as ann add \"text\" extra", StatusCode::InvalidArgument, 99);
    checkEdit("as ann edit 2", StatusCode::InvalidArgument, 99);
    checkEdit("as ann add text", StatusCode::InvalidArgument, 99);
    checkEdit("as ann delete 0", StatusCode::InvalidPosition, 99);
    checkEdit("as ann delete -1", StatusCode::InvalidPosition, 99);
    checkEdit("as ann delete \"1\"", StatusCode::InvalidPosition, 99);
    checkEdit("as ann delete 2147483647", StatusCode::Success, 2147483647);
    checkEdit("as ann delete 2147483648", StatusCode::InvalidPosition, 99);
    checkEdit("as ann delete 18446744073709551616", StatusCode::InvalidPosition, 99);
}

void testFolderTree() {
    FolderTree tree;
    check(tree.createFolder("/", "notes") == StatusCode::Success, "create notes");
    check(tree.createFolder("/notes", "drafts") == StatusCode::Success, "create nested folder");
    check(tree.insertDocument("/notes", 10, "zebra.txt") == StatusCode::Success, "add zebra");
    check(tree.insertDocument("/notes", 11, "apple.TXT") == StatusCode::Success, "add apple");
    check(tree.findPath("/notes/drafts/../apple.TXT").file == 11, "resolve parent path");

    ExplorerListResult listing = tree.listChildren("/notes");
    check(listing.entries.size() == 3 && listing.entries[0].type == EntryType::Folder &&
          listing.entries[1].file == 11 && listing.entries[2].file == 10, "name sort");
    listing = tree.listChildren("/notes", SortKey::Extension, SortDirection::Descending);
    check(listing.entries.size() == 3 && listing.entries[1].file == 10 &&
          listing.entries[2].file == 11, "extension sort keeps creation order on ties");

    check(tree.moveToBin("/notes", 1).status == StatusCode::Success, "bin a folder");
    check(tree.findPath("/notes/apple.TXT").status == StatusCode::NotFound, "hide binned documents");
    check(tree.restoreFromBin(1, nullptr, nullptr).status == StatusCode::Success, "restore a folder");
    check(tree.findPath("/notes/apple.TXT").file == 11, "restore original document ID");
    check(tree.validate().status == StatusCode::Success, "validate restored tree");
}

void testPathIndex() {
    FolderTree tree;
    check(tree.findPath("/").resolvedPath == "/", "find root by its canonical path");
    check(tree.createFolder("/", "notes") == StatusCode::Success, "create indexed folder");
    check(tree.createFolder("/notes", "drafts") == StatusCode::Success, "create indexed child folder");
    check(tree.insertDocument("/notes/drafts", 10, "page.txt") == StatusCode::Success, "index nested document");
    check(tree.insertDocument("/notes/drafts", 11, "page.txt") == StatusCode::AlreadyExists, "reject duplicate path");
    check(tree.findPath("//notes/./drafts/../drafts/page.txt").resolvedPath == "/notes/drafts/page.txt",
          "normalize separators and dot segments");
    check(tree.findPath("notes/drafts/page.txt").file == 10, "resolve root-relative lookup");
    check(tree.findPath("/notes/missing/../drafts/page.txt").status == StatusCode::NotFound,
          "reject a missing intermediate folder");
    check(tree.findPath("/notes/drafts/page.txt/..").status == StatusCode::WrongEntryType,
          "reject traversal through a document");
    check(tree.findPath("/notes/drafts/PAGE.txt").status == StatusCode::NotFound, "preserve case sensitivity");

    check(tree.moveToBin("/notes", 1).status == StatusCode::Success, "unindex a binned subtree");
    check(tree.findPath("/notes/drafts/page.txt").status == StatusCode::NotFound, "hide binned descendants");
    check(tree.validate().status == StatusCode::Success, "validate the index with a binned subtree");
    check(tree.createFolder("/", "notes") == StatusCode::Success, "reuse a binned path");
    BinResult restored = tree.restoreFromBin(1, nullptr, nullptr);
    check(restored.status == StatusCode::Success && restored.nameCollisionResolved &&
          restored.resultingPath == "/notes_restored", "restore under a collision-safe name");
    check(tree.findPath("/notes_restored/drafts/page.txt").file == 10, "reindex renamed descendants");
    check(tree.findPath("/notes/drafts/page.txt").status == StatusCode::NotFound, "keep old paths clear");

    check(tree.moveToBin("/notes_restored/drafts", 2).status == StatusCode::Success, "bin a nested folder");
    restored = tree.restoreFromBin(2, "/notes", "moved");
    check(restored.status == StatusCode::Success && tree.findPath("/notes/moved/page.txt").file == 10,
          "reindex descendants under another parent");
    check(tree.removeEntry("/notes/moved") == StatusCode::Success, "remove an indexed subtree");
    check(tree.findPath("/notes/moved/page.txt").status == StatusCode::NotFound, "hide deleted descendants");

    for (int index = 0; index < 40; ++index) {
        string name = "folder" + to_string(index);
        check(tree.createFolder("/", name.c_str()) == StatusCode::Success, "add folder across hash table growth");
    }
    check(tree.findPath("/folder0").status == StatusCode::Success &&
          tree.findPath("/folder39").status == StatusCode::Success, "retain paths after hash table growth");
    check(tree.validate().status == StatusCode::Success, "validate final path index");
}

int main() {
    testCommandInput();
    testFolderTree();
    testPathIndex();

    if (failures != 0) {
        return 1;
    }
    cout << "Command input and folder tree checks passed.\n";
    return 0;
}
