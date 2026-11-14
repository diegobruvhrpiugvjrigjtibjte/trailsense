#include "script/ScriptParser.h"

namespace ts {
namespace script {

Parser::Parser(std::vector<Token> tokens, int maxExpressionDepth)
    : tokens_(std::move(tokens)), maxDepth_(maxExpressionDepth) {}

bool Parser::expect(TokenType type, const char* context) {
    if (check(type)) {
        advance();
        return true;
    }
    fail(std::string("expected ") + context, peek().line);
    return false;
}

void Parser::fail(const std::string& message, int line) {
    if (hasError_) return;  // keep the first error - cascades are just noise
    hasError_ = true;
    errorMessage_ = message;
    errorLine_ = line;
}

NodePtr Parser::parseProgram() {
    auto program = std::make_unique<Node>(NodeKind::Program, 0);
    while (!isAtEnd() && !hasError_) {
        // A stray Invalid token from the lexer (bad character, unterminated
        // string) surfaces here as a parse error rather than an infinite
        // loop that never advances past it.
        if (check(TokenType::Invalid)) {
            fail("invalid token: " + peek().text, peek().line);
            break;
        }
        auto stmt = statement();
        if (hasError_) break;
        if (stmt) program->children.push_back(std::move(stmt));
    }
    if (hasError_) {
        return nullptr;
    }
    return program;
}

NodePtr Parser::statement() {
    if (check(TokenType::KwVar)) return varDecl();
    if (check(TokenType::KwIf)) return ifStmt();
    if (check(TokenType::KwWhile)) return whileStmt();
    return assignOrExprStmt();
}

NodePtr Parser::varDecl() {
    int line = peek().line;
    advance();  // 'var'
    if (!check(TokenType::Identifier)) {
        fail("expected variable name after 'var'", peek().line);
        return nullptr;
    }
    std::string name = advance().text;
    if (!expect(TokenType::Equal, "'=' in variable declaration")) return nullptr;
    auto init = expression();
    if (hasError_) return nullptr;
    if (!expect(TokenType::Semicolon, "';' after variable declaration")) return nullptr;

    auto node = std::make_unique<Node>(NodeKind::VarDecl, line);
    node->text = std::move(name);
    node->children.push_back(std::move(init));
    return node;
}

NodePtr Parser::assignOrExprStmt() {
    int line = peek().line;
    // Telling an assignment ("IDENT = expr ;") apart from an expression
    // statement needs one token of lookahead past a bare identifier -
    // checked directly here rather than parsing speculatively and backing
    // out, which would be the only other option without exceptions.
    if (check(TokenType::Identifier) && pos_ + 1 < tokens_.size() &&
        tokens_[pos_ + 1].type == TokenType::Equal) {
        std::string name = advance().text;
        advance();  // '='
        auto value = expression();
        if (hasError_) return nullptr;
        if (!expect(TokenType::Semicolon, "';' after assignment")) return nullptr;

        auto node = std::make_unique<Node>(NodeKind::Assign, line);
        node->text = std::move(name);
        node->children.push_back(std::move(value));
        return node;
    }

    auto expr = expression();
    if (hasError_) return nullptr;
    if (!expect(TokenType::Semicolon, "';' after expression")) return nullptr;

    auto node = std::make_unique<Node>(NodeKind::ExprStmt, line);
    node->children.push_back(std::move(expr));
    return node;
}

NodePtr Parser::ifStmt() {
    int line = peek().line;
    advance();  // 'if'
    if (!expect(TokenType::LParen, "'(' after 'if'")) return nullptr;
    auto condition = expression();
    if (hasError_) return nullptr;
    if (!expect(TokenType::RParen, "')' after if condition")) return nullptr;
    auto thenBlock = block();
    if (hasError_) return nullptr;

    auto node = std::make_unique<Node>(NodeKind::If, line);
    node->children.push_back(std::move(condition));
    node->children.push_back(std::move(thenBlock));

    if (match(TokenType::KwElse)) {
        auto elseBlock = block();
        if (hasError_) return nullptr;
        node->children.push_back(std::move(elseBlock));
    }
    return node;
}

NodePtr Parser::whileStmt() {
    int line = peek().line;
    advance();  // 'while'
    if (!expect(TokenType::LParen, "'(' after 'while'")) return nullptr;
    auto condition = expression();
    if (hasError_) return nullptr;
    if (!expect(TokenType::RParen, "')' after while condition")) return nullptr;
    auto body = block();
    if (hasError_) return nullptr;

    auto node = std::make_unique<Node>(NodeKind::While, line);
    node->children.push_back(std::move(condition));
    node->children.push_back(std::move(body));
    return node;
}

NodePtr Parser::block() {
    int line = peek().line;
    if (!expect(TokenType::LBrace, "'{' to start a block")) return nullptr;
    auto node = std::make_unique<Node>(NodeKind::Block, line);
    while (!check(TokenType::RBrace) && !isAtEnd() && !hasError_) {
        auto stmt = statement();
        if (hasError_) return nullptr;
        if (stmt) node->children.push_back(std::move(stmt));
    }
    if (!expect(TokenType::RBrace, "'}' to close a block")) return nullptr;
    return node;
}

NodePtr Parser::expression() {
    DepthGuard guard(this);
    if (depth_ > maxDepth_) {
        fail("expression nested too deeply", peek().line);
        return nullptr;
    }
    return orExpr();
}

NodePtr Parser::orExpr() {
    auto left = andExpr();
    if (hasError_) return nullptr;
    while (match(TokenType::KwOr)) {
        int line = previous().line;
        auto right = andExpr();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::Or, line);
        node->children.push_back(std::move(left));
        node->children.push_back(std::move(right));
        left = std::move(node);
    }
    return left;
}

NodePtr Parser::andExpr() {
    auto left = equality();
    if (hasError_) return nullptr;
    while (match(TokenType::KwAnd)) {
        int line = previous().line;
        auto right = equality();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::And, line);
        node->children.push_back(std::move(left));
        node->children.push_back(std::move(right));
        left = std::move(node);
    }
    return left;
}

NodePtr Parser::equality() {
    auto left = comparison();
    if (hasError_) return nullptr;
    while (check(TokenType::EqualEqual) || check(TokenType::BangEqual)) {
        TokenType op = advance().type;
        int line = previous().line;
        auto right = comparison();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::BinaryOp, line);
        node->op = op;
        node->children.push_back(std::move(left));
        node->children.push_back(std::move(right));
        left = std::move(node);
    }
    return left;
}

NodePtr Parser::comparison() {
    auto left = term();
    if (hasError_) return nullptr;
    while (check(TokenType::Less) || check(TokenType::LessEqual) || check(TokenType::Greater) ||
           check(TokenType::GreaterEqual)) {
        TokenType op = advance().type;
        int line = previous().line;
        auto right = term();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::BinaryOp, line);
        node->op = op;
        node->children.push_back(std::move(left));
        node->children.push_back(std::move(right));
        left = std::move(node);
    }
    return left;
}

NodePtr Parser::term() {
    auto left = factor();
    if (hasError_) return nullptr;
    while (check(TokenType::Plus) || check(TokenType::Minus)) {
        TokenType op = advance().type;
        int line = previous().line;
        auto right = factor();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::BinaryOp, line);
        node->op = op;
        node->children.push_back(std::move(left));
        node->children.push_back(std::move(right));
        left = std::move(node);
    }
    return left;
}

NodePtr Parser::factor() {
    auto left = unary();
    if (hasError_) return nullptr;
    while (check(TokenType::Star) || check(TokenType::Slash)) {
        TokenType op = advance().type;
        int line = previous().line;
        auto right = unary();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::BinaryOp, line);
        node->op = op;
        node->children.push_back(std::move(left));
        node->children.push_back(std::move(right));
        left = std::move(node);
    }
    return left;
}

NodePtr Parser::unary() {
    if (check(TokenType::Minus) || check(TokenType::KwNot)) {
        DepthGuard guard(this);
        if (depth_ > maxDepth_) {
            fail("expression nested too deeply", peek().line);
            return nullptr;
        }
        TokenType op = advance().type;
        int line = previous().line;
        auto operand = unary();
        if (hasError_) return nullptr;
        auto node = std::make_unique<Node>(NodeKind::UnaryOp, line);
        node->op = op;
        node->children.push_back(std::move(operand));
        return node;
    }
    return call();
}

NodePtr Parser::call() {
    auto expr = primary();
    if (hasError_) return nullptr;

    if (expr && expr->kind == NodeKind::Identifier && check(TokenType::LParen)) {
        int line = peek().line;
        advance();  // '('
        auto node = std::make_unique<Node>(NodeKind::Call, line);
        node->text = expr->text;
        if (!check(TokenType::RParen)) {
            for (;;) {
                auto arg = expression();
                if (hasError_) return nullptr;
                node->children.push_back(std::move(arg));
                if (!match(TokenType::Comma)) break;
            }
        }
        if (!expect(TokenType::RParen, "')' after call arguments")) return nullptr;
        return node;
    }
    return expr;
}

NodePtr Parser::primary() {
    int line = peek().line;

    if (check(TokenType::Number)) {
        auto node = std::make_unique<Node>(NodeKind::NumberLiteral, line);
        node->number = advance().number;
        return node;
    }
    if (check(TokenType::String)) {
        auto node = std::make_unique<Node>(NodeKind::StringLiteral, line);
        node->text = advance().text;
        return node;
    }
    if (check(TokenType::KwTrue)) {
        advance();
        auto node = std::make_unique<Node>(NodeKind::BoolLiteral, line);
        node->boolean = true;
        return node;
    }
    if (check(TokenType::KwFalse)) {
        advance();
        auto node = std::make_unique<Node>(NodeKind::BoolLiteral, line);
        node->boolean = false;
        return node;
    }
    if (check(TokenType::Identifier)) {
        auto node = std::make_unique<Node>(NodeKind::Identifier, line);
        node->text = advance().text;
        return node;
    }
    if (match(TokenType::LParen)) {
        auto expr = expression();
        if (hasError_) return nullptr;
        if (!expect(TokenType::RParen, "')' to close expression")) return nullptr;
        return expr;
    }

    fail("expected an expression", line);
    return nullptr;
}

}  // namespace script
}  // namespace ts
