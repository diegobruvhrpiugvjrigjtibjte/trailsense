#include "script/ScriptInterpreter.h"

namespace ts {
namespace script {

Interpreter::Interpreter(int maxSteps) : maxSteps_(maxSteps) {}

void Interpreter::registerFunction(const std::string& name, HostFunction fn) {
    functions_[name] = std::move(fn);
}

Value Interpreter::variable(const std::string& name) const {
    auto it = variables_.find(name);
    return it == variables_.end() ? Value::ofVoid() : it->second;
}

bool Interpreter::consumeStep() {
    if (stepsLeft_ <= 0) {
        return false;
    }
    --stepsLeft_;
    return true;
}

Value Interpreter::run(const Node& program) {
    variables_.clear();
    stepsLeft_ = maxSteps_;
    return execList(program.children);
}

Value Interpreter::execList(const std::vector<NodePtr>& statements) {
    for (const auto& stmt : statements) {
        Value result = execStmt(*stmt);
        if (result.isError()) {
            return result;
        }
    }
    return Value::ofVoid();
}

Value Interpreter::execStmt(const Node& node) {
    if (!consumeStep()) {
        return Value::ofError("script exceeded its step budget (likely an infinite loop)");
    }

    switch (node.kind) {
        case NodeKind::Program:
        case NodeKind::Block:
            return execList(node.children);

        case NodeKind::VarDecl: {
            Value value = evalExpr(*node.children[0]);
            if (value.isError()) return value;
            variables_[node.text] = value;
            return Value::ofVoid();
        }

        case NodeKind::Assign: {
            if (variables_.find(node.text) == variables_.end()) {
                return Value::ofError("assignment to undeclared variable '" + node.text + "'");
            }
            Value value = evalExpr(*node.children[0]);
            if (value.isError()) return value;
            variables_[node.text] = value;
            return Value::ofVoid();
        }

        case NodeKind::If: {
            Value cond = evalExpr(*node.children[0]);
            if (cond.isError()) return cond;
            if (cond.isTruthy()) {
                return execStmt(*node.children[1]);
            }
            if (node.children.size() > 2) {
                return execStmt(*node.children[2]);
            }
            return Value::ofVoid();
        }

        case NodeKind::While: {
            for (;;) {
                Value cond = evalExpr(*node.children[0]);
                if (cond.isError()) return cond;
                if (!cond.isTruthy()) break;
                Value bodyResult = execStmt(*node.children[1]);
                if (bodyResult.isError()) return bodyResult;
            }
            return Value::ofVoid();
        }

        case NodeKind::ExprStmt: {
            Value result = evalExpr(*node.children[0]);
            if (result.isError()) return result;
            return Value::ofVoid();
        }

        default:
            return Value::ofError("internal error: expression node used as a statement");
    }
}

Value Interpreter::evalExpr(const Node& node) {
    switch (node.kind) {
        case NodeKind::NumberLiteral:
            return Value::ofNumber(node.number);
        case NodeKind::StringLiteral:
            return Value::ofString(node.text);
        case NodeKind::BoolLiteral:
            return Value::ofBool(node.boolean);

        case NodeKind::Identifier: {
            auto it = variables_.find(node.text);
            if (it == variables_.end()) {
                return Value::ofError("unknown variable '" + node.text + "'");
            }
            return it->second;
        }

        case NodeKind::Or: {
            Value left = evalExpr(*node.children[0]);
            if (left.isError()) return left;
            if (left.isTruthy()) return Value::ofBool(true);
            Value right = evalExpr(*node.children[1]);
            if (right.isError()) return right;
            return Value::ofBool(right.isTruthy());
        }

        case NodeKind::And: {
            Value left = evalExpr(*node.children[0]);
            if (left.isError()) return left;
            if (!left.isTruthy()) return Value::ofBool(false);
            Value right = evalExpr(*node.children[1]);
            if (right.isError()) return right;
            return Value::ofBool(right.isTruthy());
        }

        case NodeKind::UnaryOp: {
            Value operand = evalExpr(*node.children[0]);
            if (operand.isError()) return operand;
            if (node.op == TokenType::KwNot) {
                return Value::ofBool(!operand.isTruthy());
            }
            // Minus.
            if (operand.type != ValueType::Number) {
                return Value::ofError("'-' needs a number, got " + operand.describe());
            }
            return Value::ofNumber(-operand.number);
        }

        case NodeKind::BinaryOp: {
            Value left = evalExpr(*node.children[0]);
            if (left.isError()) return left;
            Value right = evalExpr(*node.children[1]);
            if (right.isError()) return right;
            return evalBinaryOp(node, left, right);
        }

        case NodeKind::Call: {
            auto it = functions_.find(node.text);
            if (it == functions_.end()) {
                return Value::ofError("unknown function '" + node.text + "'");
            }
            std::vector<Value> args;
            args.reserve(node.children.size());
            for (const auto& argNode : node.children) {
                Value argValue = evalExpr(*argNode);
                if (argValue.isError()) return argValue;
                args.push_back(std::move(argValue));
            }
            return it->second(args);
        }

        default:
            return Value::ofError("internal error: statement node used as an expression");
    }
}

Value Interpreter::evalBinaryOp(const Node& node, const Value& left, const Value& right) {
    switch (node.op) {
        case TokenType::Plus:
            if (left.type == ValueType::Number && right.type == ValueType::Number) {
                return Value::ofNumber(left.number + right.number);
            }
            if (left.type == ValueType::String && right.type == ValueType::String) {
                return Value::ofString(left.text + right.text);
            }
            return Value::ofError("'+' needs two numbers or two strings, got " + left.describe() +
                                  " + " + right.describe());

        case TokenType::Minus:
        case TokenType::Star:
        case TokenType::Slash: {
            if (left.type != ValueType::Number || right.type != ValueType::Number) {
                return Value::ofError("arithmetic needs numbers, got " + left.describe() + " and " +
                                      right.describe());
            }
            if (node.op == TokenType::Minus) return Value::ofNumber(left.number - right.number);
            if (node.op == TokenType::Star) return Value::ofNumber(left.number * right.number);
            if (right.number == 0.0) return Value::ofError("division by zero");
            return Value::ofNumber(left.number / right.number);
        }

        case TokenType::Less:
        case TokenType::LessEqual:
        case TokenType::Greater:
        case TokenType::GreaterEqual: {
            if (left.type != ValueType::Number || right.type != ValueType::Number) {
                return Value::ofError("comparison needs numbers, got " + left.describe() + " and " +
                                      right.describe());
            }
            switch (node.op) {
                case TokenType::Less:         return Value::ofBool(left.number < right.number);
                case TokenType::LessEqual:    return Value::ofBool(left.number <= right.number);
                case TokenType::Greater:      return Value::ofBool(left.number > right.number);
                default:                      return Value::ofBool(left.number >= right.number);
            }
        }

        case TokenType::EqualEqual:
        case TokenType::BangEqual: {
            bool equal;
            if (left.type != right.type) {
                equal = false;  // total equality: different types are simply never equal
            } else {
                switch (left.type) {
                    case ValueType::Number: equal = left.number == right.number; break;
                    case ValueType::Bool:   equal = left.boolean == right.boolean; break;
                    case ValueType::String: equal = left.text == right.text; break;
                    default:                equal = true;  // Void == Void
                }
            }
            return Value::ofBool(node.op == TokenType::EqualEqual ? equal : !equal);
        }

        default:
            return Value::ofError("internal error: unhandled operator");
    }
}

}  // namespace script
}  // namespace ts
