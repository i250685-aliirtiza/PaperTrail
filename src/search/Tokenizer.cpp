#include "../../include/search/Tokenizer.hpp"
#include "../../include/shared/HashMap.hpp"
using namespace std;


namespace papertrail {    
    static bool isAlphaNumeric(char character) {
            return (character >= 'A' && character <= 'Z') ||(character >= 'a' && character <= 'z') ||(character >= '0' && character <= '9');
        }

    static char toLowerAscii(char character) {
            if (character >= 'A' && character <= 'Z') {
                return static_cast<char>(character - 'A' + 'a');
            }
            return character;
        }
    
   

    StatusCode Tokenizer::tokenizeLine(const char* line, DynamicArray<string>& output) {
        if (line == nullptr) {
            return StatusCode::InvalidArgument;
        }

        output.clear();
        string current;

        for (size_t index = 0; line[index] != '\0'; ++index) {
            char character = line[index];
            if (isAlphaNumeric(character)) {
                current += toLowerAscii(character);
            }
            else if (!current.empty()) {
                output.pushBack(current);
                current.clear();
            }
        }

        if (!current.empty()) {
            output.pushBack(current);
        }
        return StatusCode::Success;
    }

    StatusCode Tokenizer::tokenizeDocument(const DynamicArray<string>& lines, DynamicArray<string>& output) {
        output.clear();
        DynamicArray<string> lineTokens;

        for (size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
            StatusCode status = tokenizeLine(lines[lineIndex].c_str(), lineTokens);
            if (status != StatusCode::Success) {
                return status;
            }
            for (size_t tokenIndex = 0; tokenIndex < lineTokens.size(); ++tokenIndex) {
                output.pushBack(lineTokens[tokenIndex]);
            }
        }
        return StatusCode::Success;
    }

    bool Tokenizer::normalize(const char* input, string& output) {
        output.clear();
        if (input == nullptr || input[0] == '\0') {
            return false;
        }

        for (size_t index = 0; input[index] != '\0'; ++index) {
            char character = input[index];
            if (!isAlphaNumeric(character)) {
                output.clear();
                return false;
            }
            output += toLowerAscii(character);
        }
        return true;
    }

    StatusCode Tokenizer::uniqueTokens(const DynamicArray<string>& input, DynamicArray<string>& output) {
        output.clear();
        HashMap<string, bool> seen;

        for (size_t index = 0; index < input.size(); ++index) {
            const string& token = input[index];
            if (!seen.contains(token)) {
                seen.insert(token, true);
                output.pushBack(token);
            }
        }
        return StatusCode::Success;
    }

}