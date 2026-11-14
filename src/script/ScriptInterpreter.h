/**
 * @file ScriptInterpreter.h
 * @brief Tree-walking evaluator for the on-device script language.
 *
 * Pure C++: covered by test/test_script.
 *
 * Deliberate scope, given the intended use ("small screen tweaks and
 * refinements, no new library"), not laziness:
 *
 *  - No user-defined functions, no recursion, no closures. A script only
 *    ever calls host-registered builtins (draw a shape, read a sensor,
 *    ...). That removes the entire "how deep can a script recurse before
 *    it blows the caller's stack" question outright, rather than needing a
 *    runtime call-depth guard for it.
 *  - One flat variable table for the whole run, no block scoping. A
 *    variable declared inside an if/while body is visible everywhere else
 *    in the script too. Simpler to implement and to reason about than
 *    lexical scoping, and a "small tweak" script has no real use for
 *    shadowing.
 *  - Every run() starts from a fresh variable table - no state persists
 *    between calls. If a script is re-run every screen tick, it recomputes
 *    everything from current sensor values each time, like a pure render
 *    function; it cannot accumulate a frame counter across ticks. That is
 *    a real limitation, not an oversight - persistent script-side state
 *    is a reasonable future extension once something actually needs it,
 *    not before.
 *  - Strict, non-coercing types: '+' requires Number+Number or
 *    String+String, never a silent Number-to-String or String-to-Number
 *    conversion. Comparison operators (<, <=, >, >=) require Number on
 *    both sides. Equality (==, !=) is total: comparing across types never
 *    errors, it is simply never equal.
 *
 * No exceptions (see ScriptValue.h). Every evaluation step returns a Value
 * that is checked for Error immediately by its caller and passed straight
 * up if so - the same short-circuit-on-Error discipline the parser uses
 * for parse errors.
 *
 * The interpreter cannot hang the caller: run() decrements a step budget on
 * every statement executed and fails the script with an Error rather than
 * looping forever - see the constructor's maxSteps parameter. This is the
 * only bound needed because the language has no recursion (see above) - a
 * runaway script can only be a `while` loop, and every iteration executes
 * at least one statement.
 */

#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "script/ScriptAst.h"
#include "script/ScriptValue.h"

namespace ts {
namespace script {

class Interpreter {
public:
    using HostFunction = std::function<Value(const std::vector<Value>& args)>;

    /// @param maxSteps Statements a single run() may execute before it is
    ///        aborted with an Error. 20000 is generous for a screen-tweak
    ///        script (thousands of loop iterations) while still returning
    ///        control in well under a UI frame budget on this hardware.
    explicit Interpreter(int maxSteps = 20000);

    /// Last registration for a given name wins - lets a host reconfigure
    /// bindings (e.g. swap in a mock for a test) without needing a new
    /// Interpreter instance.
    void registerFunction(const std::string& name, HostFunction fn);

    /// Runs @p program from a fresh variable table (see the file comment).
    /// Returns Value::ofVoid() on a clean run, or the first Error
    /// encountered - a parse error is a separate, earlier concern (see
    /// ScriptParser) and never reaches here.
    Value run(const Node& program);

    /// Reads a variable's value after run() returns - mainly for tests to
    /// check what a script computed. Value::ofVoid() if never declared.
    Value variable(const std::string& name) const;

private:
    Value execList(const std::vector<NodePtr>& statements);
    Value execStmt(const Node& node);
    Value evalExpr(const Node& node);
    Value evalBinaryOp(const Node& node, const Value& left, const Value& right);

    /// Returns false (budget exhausted) exactly once per run - every call
    /// after that keeps returning false until the next run() resets it, so
    /// a caller that forgets to check on one path still can't loop forever
    /// once *any* path has noticed.
    bool consumeStep();

    std::unordered_map<std::string, Value> variables_;
    std::unordered_map<std::string, HostFunction> functions_;
    int maxSteps_;
    int stepsLeft_ = 0;
};

}  // namespace script
}  // namespace ts
