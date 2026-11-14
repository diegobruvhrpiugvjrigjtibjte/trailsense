/**
 * @file ScriptLexer.h
 * @brief Tokeniser for the on-device script language.
 *
 * Pure C++: covered by test/test_script.
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ts {
namespace script {

enum class TokenType : uint8_t {
    Number,
    String,
    Identifier,
    // Keywords
    KwVar,
    KwIf,
    KwElse,
    KwWhile,
    KwAnd,
    KwOr,
    KwNot,
    KwTrue,
    KwFalse,
    // Punctuation / operators
    Plus,
    Minus,
    Star,
    Slash,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    EqualEqual,
    BangEqual,
    Equal,
    LParen,
    RParen,
    LBrace,
    RBrace,
    Comma,
    Semicolon,
    Eof,
    // A malformed token (unterminated string, stray character). The parser
    // turns this into a script Error rather than the lexer ever aborting -
    // see the module comment in ScriptValue.h on why nothing here throws.
    Invalid,
};

struct Token {
    TokenType type = TokenType::Eof;
    std::string text;    ///< Raw lexeme for Identifier; unescaped contents for String.
    double number = 0.0;  ///< Populated for Number.
    int line = 1;
};

/**
 * @brief Tokenises the full source in one pass.
 *
 * Always returns a complete token list ending in Eof, never partial - a
 * lexical error becomes a single Invalid token with the offending line, and
 * scanning continues from the next character so one bad token does not
 * suppress every other diagnostic in the script.
 */
std::vector<Token> tokenize(const std::string& source);

}  // namespace script
}  // namespace ts
