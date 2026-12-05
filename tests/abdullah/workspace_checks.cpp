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

int main() {
    testCommandInput();
    testFolderTree();

    if (failures != 0) {
        return 1;
    }
    cout << "Command input and folder tree checks passed.\n";
    return 0;
}
