/**
 * @file ScriptValue.h
 * @brief Runtime value type for the small on-device script language.
 *
 * Pure C++: covered by test/test_script.
 *
 * No exceptions anywhere in this module - matches the rest of the firmware
 * (grep the codebase: nothing uses throw/catch on real C++ code). Errors
 * are a Value like any other (type == Error) that every evaluation step
 * checks for and passes straight through, which is what lets a bad script
 * (bad syntax, unknown variable, wrong argument type, an infinite loop)
 * fail cleanly instead of ever being able to bring down the firmware that
 * loaded it - see ScriptInterpreter.h for the step-budget half of that
 * guarantee.
 */

#pragma once

#include <cstdint>
#include <string>

namespace ts {
namespace script {

enum class ValueType : uint8_t {
    Void,     ///< Result of a statement, or a host function with nothing to return.
    Number,
    Bool,
    String,
    Error,    ///< Carries a message in text; short-circuits the rest of the run.
};

struct Value {
    ValueType type = ValueType::Void;
    double number  = 0.0;
    bool boolean   = false;
    std::string text;   ///< String payload, or the message when type == Error.

    static Value ofVoid() { return Value{}; }

    static Value ofNumber(double v) {
        Value r;
        r.type   = ValueType::Number;
        r.number = v;
        return r;
    }

    static Value ofBool(bool v) {
        Value r;
        r.type    = ValueType::Bool;
        r.boolean = v;
        return r;
    }

    static Value ofString(std::string v) {
        Value r;
        r.type = ValueType::String;
        r.text = std::move(v);
        return r;
    }

    static Value ofError(std::string message) {
        Value r;
        r.type = ValueType::Error;
        r.text = std::move(message);
        return r;
    }

    bool isError() const { return type == ValueType::Error; }

    /// Truthiness for if/while conditions: numbers are true when non-zero,
    /// strings when non-empty, Void and Error are always false (an Error
    /// never reaches a condition check anyway - it short-circuits first).
    bool isTruthy() const {
        switch (type) {
            case ValueType::Bool:   return boolean;
            case ValueType::Number: return number != 0.0;
            case ValueType::String: return !text.empty();
            default:                return false;
        }
    }

    /// Human-readable form for error messages and any "print" style host
    /// binding - never used for script logic itself (no implicit
    /// string<->number coercion; see ScriptInterpreter's binary-op rules).
    std::string describe() const {
        switch (type) {
            case ValueType::Void:   return "void";
            case ValueType::Number: {
                // Integral values print without a trailing ".0" - scripts
                // dealing in pixel coordinates and sensor readings read
                // this far more often than they read fractional results.
                if (number == static_cast<double>(static_cast<int64_t>(number))) {
                    return std::to_string(static_cast<int64_t>(number));
                }
                return std::to_string(number);
            }
            case ValueType::Bool:   return boolean ? "true" : "false";
            case ValueType::String: return text;
            case ValueType::Error:  return "error: " + text;
        }
        return "?";
    }
};

}  // namespace script
}  // namespace ts
