#include "script/ScriptLexer.h"

#include <cctype>
#include <cstdlib>
#include <unordered_map>

namespace ts {
namespace script {
namespace {

const std::unordered_map<std::string, TokenType>& keywords() {
    static const std::unordered_map<std::string, TokenType> table = {
        {"var", TokenType::KwVar},     {"if", TokenType::KwIf},
        {"else", TokenType::KwElse},   {"while", TokenType::KwWhile},
        {"and", TokenType::KwAnd},     {"or", TokenType::KwOr},
        {"not", TokenType::KwNot},     {"true", TokenType::KwTrue},
        {"false", TokenType::KwFalse},
    };
    return table;
}

class Scanner {
public:
    explicit Scanner(const std::string& source) : src_(source) {}

    std::vector<Token> run() {
        std::vector<Token> tokens;
        for (;;) {
            skipWhitespaceAndComments();
            if (atEnd()) {
                tokens.push_back({TokenType::Eof, "", 0.0, line_});
                break;
            }
            tokens.push_back(nextToken());
        }
        return tokens;
    }

private:
    const std::string& src_;
    size_t pos_ = 0;
    int line_ = 1;

    bool atEnd() const { return pos_ >= src_.size(); }
    char peek() const { return atEnd() ? '\0' : src_[pos_]; }
    char peekNext() const { return (pos_ + 1 >= src_.size()) ? '\0' : src_[pos_ + 1]; }

    char advance() {
        char c = src_[pos_++];
        if (c == '\n') {
            ++line_;
        }
        return c;
    }

    bool match(char expected) {
        if (atEnd() || src_[pos_] != expected) {
            return false;
        }
        advance();
        return true;
    }

    void skipWhitespaceAndComments() {
        for (;;) {
            if (atEnd()) return;
            char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                advance();
            } else if (c == '/' && peekNext() == '/') {
                while (!atEnd() && peek() != '\n') advance();
            } else {
                return;
            }
        }
    }

    Token nextToken() {
        int startLine = line_;
        char c = advance();

        if (std::isdigit(static_cast<unsigned char>(c))) {
            return number(startLine, c);
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            return identifierOrKeyword(startLine, c);
        }
        if (c == '"') {
            return string(startLine);
        }

        switch (c) {
            case '+': return {TokenType::Plus, "+", 0.0, startLine};
            case '-': return {TokenType::Minus, "-", 0.0, startLine};
            case '*': return {TokenType::Star, "*", 0.0, startLine};
            case '/': return {TokenType::Slash, "/", 0.0, startLine};
            case '(': return {TokenType::LParen, "(", 0.0, startLine};
            case ')': return {TokenType::RParen, ")", 0.0, startLine};
            case '{': return {TokenType::LBrace, "{", 0.0, startLine};
            case '}': return {TokenType::RBrace, "}", 0.0, startLine};
            case ',': return {TokenType::Comma, ",", 0.0, startLine};
            case ';': return {TokenType::Semicolon, ";", 0.0, startLine};
            case '<':
                return match('=') ? Token{TokenType::LessEqual, "<=", 0.0, startLine}
                                   : Token{TokenType::Less, "<", 0.0, startLine};
            case '>':
                return match('=') ? Token{TokenType::GreaterEqual, ">=", 0.0, startLine}
                                   : Token{TokenType::Greater, ">", 0.0, startLine};
            case '=':
                return match('=') ? Token{TokenType::EqualEqual, "==", 0.0, startLine}
                                   : Token{TokenType::Equal, "=", 0.0, startLine};
            case '!':
                if (match('=')) {
                    return {TokenType::BangEqual, "!=", 0.0, startLine};
                }
                return {TokenType::Invalid, "!", 0.0, startLine};
            default:
                return {TokenType::Invalid, std::string(1, c), 0.0, startLine};
        }
    }

    Token number(int startLine, char first) {
        std::string lexeme(1, first);
        while (std::isdigit(static_cast<unsigned char>(peek()))) {
            lexeme += advance();
        }
        if (peek() == '.' && std::isdigit(static_cast<unsigned char>(peekNext()))) {
            lexeme += advance();  // '.'
            while (std::isdigit(static_cast<unsigned char>(peek()))) {
                lexeme += advance();
            }
        }
        Token t{TokenType::Number, lexeme, std::strtod(lexeme.c_str(), nullptr), startLine};
        return t;
    }

    Token identifierOrKeyword(int startLine, char first) {
        std::string lexeme(1, first);
        while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
            lexeme += advance();
        }
        auto it = keywords().find(lexeme);
        if (it != keywords().end()) {
            return {it->second, lexeme, 0.0, startLine};
        }
        return {TokenType::Identifier, lexeme, 0.0, startLine};
    }

    Token string(int startLine) {
        std::string value;
        while (!atEnd() && peek() != '"') {
            char c = advance();
            if (c == '\\' && !atEnd()) {
                char esc = advance();
                switch (esc) {
                    case 'n':  value += '\n'; break;
                    case 't':  value += '\t'; break;
                    case '"':  value += '"';  break;
                    case '\\': value += '\\'; break;
                    default:   value += esc;  break;
                }
            } else {
                value += c;
            }
        }
        if (atEnd()) {
            // Unterminated string: report it where it started, not at EOF.
            return {TokenType::Invalid, "unterminated string", 0.0, startLine};
        }
        advance();  // closing quote
        return {TokenType::String, value, 0.0, startLine};
    }
};

}  // namespace

std::vector<Token> tokenize(const std::string& source) {
    Scanner scanner(source);
    return scanner.run();
}

}  // namespace script
}  // namespace ts
