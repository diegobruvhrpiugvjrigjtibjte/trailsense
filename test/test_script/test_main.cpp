/**
 * @file test_main.cpp
 * @brief Unit tests for the on-device script language (lexer + parser +
 *        interpreter), run end to end: source text in, a Value or an error
 *        message out. That is deliberate - these three modules only ever
 *        matter together (a script is source text, never a hand-built AST),
 *        so testing them as a pipeline catches integration mistakes a
 *        component-by-component test would miss.
 */

#include <unity.h>

#include <string>
#include <vector>

#include "script/ScriptInterpreter.h"
#include "script/ScriptLexer.h"
#include "script/ScriptParser.h"

using namespace ts::script;

void setUp(void) {}
void tearDown(void) {}

namespace {

/// Tokenizes + parses + runs @p source against a fresh Interpreter that has
/// no host functions registered unless the caller adds them first via
/// @p configure. Parse errors are surfaced as a script Error too, so a test
/// asserting "this script fails with message X" does not need to care
/// whether the failure was lexical, syntactic, or a runtime error.
Value runScript(const std::string& source, Interpreter& interp) {
    std::vector<Token> tokens = tokenize(source);
    Parser parser(std::move(tokens));
    NodePtr program = parser.parseProgram();
    if (!program) {
        return Value::ofError("parse error: " + parser.errorMessage());
    }
    return interp.run(*program);
}

Value runScript(const std::string& source) {
    Interpreter interp;
    return runScript(source, interp);
}

}  // namespace

// -----------------------------------------------------------------------------
// Arithmetic and variables
// -----------------------------------------------------------------------------

static void test_arithmetic_precedence(void) {
    Interpreter interp;
    Value result = runScript("var x = 2 + 3 * 4;", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(14.0, interp.variable("x").number);
}

static void test_parentheses_override_precedence(void) {
    Interpreter interp;
    Value result = runScript("var x = (2 + 3) * 4;", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(20.0, interp.variable("x").number);
}

static void test_reassignment(void) {
    Interpreter interp;
    Value result = runScript("var x = 1; x = x + 41;", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(42.0, interp.variable("x").number);
}

static void test_unary_minus_and_not(void) {
    Interpreter interp;
    Value result = runScript("var a = -5; var b = not false;", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(-5.0, interp.variable("a").number);
    TEST_ASSERT_TRUE(interp.variable("b").boolean);
}

// -----------------------------------------------------------------------------
// Strings
// -----------------------------------------------------------------------------

static void test_string_concatenation(void) {
    Interpreter interp;
    Value result = runScript("var s = \"Trail\" + \"Sense\";", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_STRING("TrailSense", interp.variable("s").text.c_str());
}

static void test_mismatched_plus_types_is_an_error(void) {
    // Deliberate: no implicit number<->string coercion - see
    // ScriptInterpreter.h. If this ever starts passing, that rule was
    // silently relaxed and every script author's assumption about '+' was
    // relaxed along with it.
    Value result = runScript("var s = \"x\" + 1;");
    TEST_ASSERT_TRUE(result.isError());
}

// -----------------------------------------------------------------------------
// Control flow
// -----------------------------------------------------------------------------

static void test_if_else_takes_correct_branch(void) {
    Interpreter interp;
    Value result = runScript("var x = 0; if (1 < 2) { x = 10; } else { x = 20; }", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(10.0, interp.variable("x").number);

    Interpreter interp2;
    Value result2 = runScript("var x = 0; if (2 < 1) { x = 10; } else { x = 20; }", interp2);
    TEST_ASSERT_FALSE(result2.isError());
    TEST_ASSERT_EQUAL_FLOAT(20.0, interp2.variable("x").number);
}

static void test_while_loop_sums_one_to_ten(void) {
    Interpreter interp;
    Value result = runScript(
        "var i = 1; var sum = 0; while (i <= 10) { sum = sum + i; i = i + 1; }", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(55.0, interp.variable("sum").number);
}

static void test_and_or_short_circuit_and_are_correct(void) {
    Interpreter interp;
    Value result = runScript(
        "var a = true and false; var b = false or true; var c = false and true;", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_FALSE(interp.variable("a").boolean);
    TEST_ASSERT_TRUE(interp.variable("b").boolean);
    TEST_ASSERT_FALSE(interp.variable("c").boolean);
}

// -----------------------------------------------------------------------------
// Host function calls - this is the whole point of the language: a script
// only ever does anything observable by calling into the firmware.
// -----------------------------------------------------------------------------

static void test_host_function_receives_correct_arguments_in_order(void) {
    Interpreter interp;
    std::vector<std::vector<Value>> calls;
    interp.registerFunction("draw_text", [&calls](const std::vector<Value>& args) {
        calls.push_back(args);
        return Value::ofVoid();
    });

    Value result = runScript("draw_text(10, 20, \"hello\");", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_size_t(1, calls.size());
    TEST_ASSERT_EQUAL_size_t(3, calls[0].size());
    TEST_ASSERT_EQUAL_FLOAT(10.0, calls[0][0].number);
    TEST_ASSERT_EQUAL_FLOAT(20.0, calls[0][1].number);
    TEST_ASSERT_EQUAL_STRING("hello", calls[0][2].text.c_str());
}

static void test_host_function_can_return_a_value_used_by_the_script(void) {
    Interpreter interp;
    interp.registerFunction("sensor_temp", [](const std::vector<Value>&) {
        return Value::ofNumber(21.5);
    });

    Value result = runScript("var t = sensor_temp();", interp);
    TEST_ASSERT_FALSE(result.isError());
    TEST_ASSERT_EQUAL_FLOAT(21.5, interp.variable("t").number);
}

static void test_host_function_error_aborts_the_script(void) {
    Interpreter interp;
    interp.registerFunction("draw_text", [](const std::vector<Value>&) {
        return Value::ofError("x out of screen bounds");
    });

    Value result = runScript("draw_text(999, 0, \"oops\"); var reached = 1;", interp);
    TEST_ASSERT_TRUE(result.isError());
    // The statement after the failing call must never have run.
    TEST_ASSERT_EQUAL(ts::script::ValueType::Void, interp.variable("reached").type);
}

// -----------------------------------------------------------------------------
// Error handling - a bad script must fail cleanly, never crash the process
// (and, on-device, never the firmware that loaded it).
// -----------------------------------------------------------------------------

static void test_unknown_variable_is_an_error(void) {
    Value result = runScript("var x = y + 1;");
    TEST_ASSERT_TRUE(result.isError());
}

static void test_unknown_function_is_an_error(void) {
    Value result = runScript("unknown_builtin(1, 2);");
    TEST_ASSERT_TRUE(result.isError());
}

static void test_assignment_to_undeclared_variable_is_an_error(void) {
    Value result = runScript("x = 5;");
    TEST_ASSERT_TRUE(result.isError());
}

static void test_division_by_zero_is_an_error(void) {
    Value result = runScript("var x = 1 / 0;");
    TEST_ASSERT_TRUE(result.isError());
}

static void test_syntax_error_is_reported_not_crashed(void) {
    Value result = runScript("var x = ;");
    TEST_ASSERT_TRUE(result.isError());
}

static void test_unterminated_string_is_reported_not_crashed(void) {
    Value result = runScript("var x = \"never closed;");
    TEST_ASSERT_TRUE(result.isError());
}

/// The safety property the whole step-budget mechanism exists for: this
/// script would spin forever on a real device (i is never incremented) -
/// the test itself must still return in well under a second.
static void test_infinite_loop_is_aborted_by_step_budget(void) {
    Interpreter interp(500);  // low budget so the test is fast, not because 500 is the real default
    Value result = runScript("var i = 0; while (true) { i = i + 1; }", interp);
    TEST_ASSERT_TRUE(result.isError());
}

static void test_deeply_nested_parentheses_are_rejected_not_stack_overflowed(void) {
    std::string source = "var x = ";
    for (int i = 0; i < 500; ++i) source += "(";
    source += "1";
    for (int i = 0; i < 500; ++i) source += ")";
    source += ";";

    Value result = runScript(source);
    TEST_ASSERT_TRUE(result.isError());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_arithmetic_precedence);
    RUN_TEST(test_parentheses_override_precedence);
    RUN_TEST(test_reassignment);
    RUN_TEST(test_unary_minus_and_not);
    RUN_TEST(test_string_concatenation);
    RUN_TEST(test_mismatched_plus_types_is_an_error);
    RUN_TEST(test_if_else_takes_correct_branch);
    RUN_TEST(test_while_loop_sums_one_to_ten);
    RUN_TEST(test_and_or_short_circuit_and_are_correct);
    RUN_TEST(test_host_function_receives_correct_arguments_in_order);
    RUN_TEST(test_host_function_can_return_a_value_used_by_the_script);
    RUN_TEST(test_host_function_error_aborts_the_script);
    RUN_TEST(test_unknown_variable_is_an_error);
    RUN_TEST(test_unknown_function_is_an_error);
    RUN_TEST(test_assignment_to_undeclared_variable_is_an_error);
    RUN_TEST(test_division_by_zero_is_an_error);
    RUN_TEST(test_syntax_error_is_reported_not_crashed);
    RUN_TEST(test_unterminated_string_is_reported_not_crashed);
    RUN_TEST(test_infinite_loop_is_aborted_by_step_budget);
    RUN_TEST(test_deeply_nested_parentheses_are_rejected_not_stack_overflowed);
    return UNITY_END();
}
