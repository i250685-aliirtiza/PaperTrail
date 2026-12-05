#pragma once

#include "../../include/shared/DynamicArray.hpp"
#include "../../include/shared/Types.hpp"

namespace papertrail {
namespace command_input {

using namespace std;

struct Argument {
    string text;
    bool quoted = false;
};

inline bool isSpace(char character) {
    return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

inline const char* skipSpaces(const char* text) {
    while (isSpace(*text)) {
        ++text;
    }
    return text;
}

inline bool readArguments(const char* text, DynamicArray<Argument>& arguments) {
    if (text == nullptr) {
        return false;
    }
    text = skipSpaces(text);
    while (*text != '\0') {
        Argument argument;
        if (*text == '"') {
            argument.quoted = true;
            ++text;
            while (*text != '\0' && *text != '"') {
                //keep the quote when theres a backslash before it
                if (*text == '\\' && text[1] == '"') {
                    ++text;
                }
                argument.text += *text++;
            }
            if (*text != '"') {
                return false;
            }
            ++text;
            if (*text != '\0' && !isSpace(*text)) {
                return false;
            }
        } else {
            while (*text != '\0' && !isSpace(*text)) {
                if (*text == '"') {
                    return false;
                }
                argument.text += *text++;
            }
        }
        arguments.pushBack(argument);
        text = skipSpaces(text);
    }
    return true;
}

inline bool readNumber(const string& text, uint64_t& result) {
    if (text.empty()) {
        return false;
    }
    const uint64_t limit = static_cast<uint64_t>(-1);
    uint64_t value = 0;
    for (char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        int digit = character - '0';
        //check for overflow before adding the next digit
        if (value > (limit - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    result = value;
    return true;
}

inline StatusCode readEditArguments(const DynamicArray<Argument>& arguments, int& position) {
    if (arguments.size() < 4 || arguments[1].quoted || arguments[2].quoted) {
        return StatusCode::InvalidArgument;
    }
    const string& action = arguments[2].text;
    bool usesPosition = action == "insert" || action == "edit" || action == "delete";
    int expected = 4;
    if (action == "insert" || action == "edit") {
        expected = 5;
    }
    if (arguments.size() != expected || (!usesPosition && action != "add" && action != "embed")) {
        return StatusCode::InvalidArgument;
    }
    bool usesText = action == "add" || action == "insert" || action == "edit";
    if (usesText && !arguments[expected - 1].quoted) {
        return StatusCode::InvalidArgument;
    }
    if (action == "embed" && arguments[3].quoted) {
        return StatusCode::InvalidArgument;
    }
    const unsigned int maxPosition = static_cast<unsigned int>(-1) / 2;
    uint64_t number = 0;
    if (usesPosition && (arguments[3].quoted || !readNumber(arguments[3].text, number) ||
                         number == 0 || number > maxPosition)) {
        return StatusCode::InvalidPosition;
    }
    position = static_cast<int>(number);
    return StatusCode::Success;
}

} //namespace command_input
} //namespace papertrail
