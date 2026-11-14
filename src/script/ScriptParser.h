/**
 * @file ScriptParser.h
 * @brief Recursive-descent parser for the on-device script language.
 *
 * Pure C++: covered by test/test_script.
 *
 * Grammar (informal):
 *   program    := statement*
 *   statement  := varDecl | assign | ifStmt | whileStmt | exprStmt
 *   varDecl    := "var" IDENT "=" expr ";"
 *   assign     := IDENT "=" expr ";"
 *   ifStmt     := "if" "(" expr ")" block ("else" block)?
 *   whileStmt  := "while" "(" expr ")" block
 *   exprStmt   := expr ";"                 (in practice: a host function call)
 *   block      := "{" statement* "}"
 *   expr       := orExpr
 *   orExpr     := andExpr ("or" andExpr)*
 *   andExpr    := equality ("and" equality)*
 *   equality   := comparison (("==" | "!=") comparison)*
 *   comparison := term (("<" | ">" | "<=" | ">=") term)*
 *   term       := factor (("+" | "-") factor)*
 *   factor     := unary (("*" | "/") unary)*
 *   unary      := ("-" | "not") unary | call
 *   call       := primary ("(" args ")")?
 *   primary    := NUMBER | STRING | "true" | "false" | IDENT | "(" expr ")"
 *   args       := (expr ("," expr)*)?
 *
 * Deliberately absent: user-defined functions, arrays, block-local scoping.
 * A script can only call host-registered builtins, and every variable lives
 * in one flat table for the whole run - see ScriptInterpreter.h for why
 * that is the right amount of language for "small screen tweaks", not a
 * corner cut for lack of time.
 */

#pragma once

#include <string>
#include <vector>

#include "script/ScriptAst.h"
#include "script/ScriptLexer.h"

namespace ts {
namespace script {

class Parser {
public:
    /// @param maxExpressionDepth Caps recursive-descent nesting (an
    ///        expression like "((((((1))))))" or a deeply chained "a and b
    ///        and c and ...") so a malicious or just-too-clever script
    ///        can't blow the caller's stack. 64 is far beyond anything a
    ///        "small screen tweak" script would ever need on purpose.
    explicit Parser(std::vector<Token> tokens, int maxExpressionDepth = 64);

    /// Returns the Program node, or nullptr on a parse error - check
    /// hasError()/errorMessage()/errorLine() when it does.
    NodePtr parseProgram();

    bool hasError() const { return hasError_; }
    const std::string& errorMessage() const { return errorMessage_; }
    int errorLine() const { return errorLine_; }

private:
    std::vector<Token> tokens_;
    size_t pos_ = 0;
    int depth_ = 0;
    int maxDepth_;

    bool hasError_ = false;
    std::string errorMessage_;
    int errorLine_ = 0;

    struct DepthGuard {
        Parser* self;
        explicit DepthGuard(Parser* p) : self(p) { ++self->depth_; }
        ~DepthGuard() { --self->depth_; }
    };

    const Token& peek() const { return tokens_[pos_]; }
    const Token& previous() const { return tokens_[pos_ - 1]; }
    bool isAtEnd() const { return peek().type == TokenType::Eof; }
    bool check(TokenType type) const { return !isAtEnd() && peek().type == type; }

    const Token& advance() {
        if (!isAtEnd()) ++pos_;
        return previous();
    }

    bool match(TokenType type) {
        if (!check(type)) return false;
        advance();
        return true;
    }

    /// Consumes @p type or sets a parse error naming @p context.
    bool expect(TokenType type, const char* context);
    void fail(const std::string& message, int line);

    NodePtr statement();
    NodePtr varDecl();
    NodePtr assignOrExprStmt();
    NodePtr ifStmt();
    NodePtr whileStmt();
    NodePtr block();

    NodePtr expression();
    NodePtr orExpr();
    NodePtr andExpr();
    NodePtr equality();
    NodePtr comparison();
    NodePtr term();
    NodePtr factor();
    NodePtr unary();
    NodePtr call();
    NodePtr primary();
};

}  // namespace script
}  // namespace ts
