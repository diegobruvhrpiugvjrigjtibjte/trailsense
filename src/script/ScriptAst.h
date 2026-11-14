/**
 * @file ScriptAst.h
 * @brief Syntax tree for the on-device script language.
 *
 * Pure C++: covered by test/test_script.
 *
 * One Node struct for every kind rather than a class per kind with virtual
 * eval(): there is no polymorphism to pay for (vtable per node, one
 * allocation per subtype) and the whole tree is small and short-lived (one
 * script, evaluated a statement at a time, not thousands of nodes). What
 * each `children` slot means is documented per NodeKind below rather than
 * given its own named field, precisely because most kinds only use one or
 * two of them - see ScriptInterpreter.cpp for how each kind is evaluated.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "script/ScriptLexer.h"

namespace ts {
namespace script {

enum class NodeKind : uint8_t {
    Program,        // children = top-level statements
    Block,          // children = statements
    VarDecl,        // text = name; children[0] = initializer expr
    Assign,         // text = name; children[0] = value expr
    If,             // children[0] = condition, [1] = then-block, [2] = else-block (optional)
    While,          // children[0] = condition, [1] = body block
    ExprStmt,       // children[0] = expr, its value discarded
    Or,             // children[0], [1] = left, right
    And,            // children[0], [1] = left, right
    BinaryOp,       // op = operator token; children[0], [1] = left, right
    UnaryOp,        // op = operator token; children[0] = operand
    Call,           // text = function name; children = arguments
    NumberLiteral,  // number
    StringLiteral,  // text
    BoolLiteral,    // boolean
    Identifier,     // text = variable name
};

struct Node {
    NodeKind kind;
    int line = 0;

    double number = 0.0;
    bool boolean = false;
    std::string text;
    TokenType op = TokenType::Eof;

    std::vector<std::unique_ptr<Node>> children;

    explicit Node(NodeKind k, int sourceLine = 0) : kind(k), line(sourceLine) {}
};

using NodePtr = std::unique_ptr<Node>;

}  // namespace script
}  // namespace ts
