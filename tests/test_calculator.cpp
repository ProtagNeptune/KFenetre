// SPDX-License-Identifier: GPL-2.0-or-later
#include "calculator.h"
#include "check.h"

#include <cstdio>

using namespace kfenetre::calculator;

namespace
{
bool is(const char *text, const char *expected, bool approximate = false, unsigned base = 10)
{
    const Result r = evaluate(text, base);
    if (r.text == expected && r.approximate == approximate) {
        return true;
    }
    std::fprintf(stderr, "%s = '%s'%s, expected '%s'\n", text, r.text.c_str(), r.approximate ? " (approximate)" : "", expected);
    return false;
}
} // namespace

int main()
{
    CHECK(is("1+1", "2"));
    CHECK(is("2-1", "1"));
    CHECK(is("2*2", "4"));
    CHECK(is("6/2", "3"));
    CHECK(is("2^3", "8"));
    CHECK(is("2**3", "8"));
    CHECK(is("5!", "120"));
    CHECK(is("6!!", "48"));
    CHECK(is("2\xC2\xB3", "8"));
    CHECK(is("7\xE2\x81\xB0", "1"));
    CHECK(is("10\xE2\x81\xBB\xC2\xB2", "0.01"));
    CHECK(is("2+3*4", "14"));
    CHECK(is("(2+3)*4", "20"));
    CHECK(is("-2^2", "-4"));
    CHECK(is("2^-2", "0.25"));
    CHECK(is("2^3^2", "512"));
    CHECK(is("2 - -3", "5"));
    CHECK(is("10-4-3", "3"));
    CHECK(is("100/10/5", "2"));
    CHECK(is("\xE2\x88\x92" "5+2", "-3"));
    CHECK(is("3\xC3\x97" "4\xC3\xB7" "2", "6"));

    // exact
    CHECK(is("0.1+0.2", "0.3"));
    CHECK(is("1/3*3", "1"));
    CHECK(is("2^100", "1267650600228229401496703205376"));
    CHECK(is("25!", "15511210043330985984000000"));
    CHECK(is("123456789012345678901234567890-1", "123456789012345678901234567889"));
    CHECK(is("1/8", "0.125"));
    CHECK(is("1e3+1.5e-1", "1000.15"));

    // rounded
    CHECK(is("1/3", "0.3333333333333333", true));
    CHECK(is("2/3", "0.6666666666666667", true));
    CHECK(is("1/0.0000003", "3333333.333333333", true));
    CHECK(is("1/3000000000", "3.333333333333333e-10", true));
    CHECK(is("2/3*100", "66.66666666666667", true));
    CHECK(is("99999999999999999/10", "10000000000000000", true));
    CHECK(is("sqrt(2)", "1.4142135623731", true));
    CHECK(is("pi", "3.14159265358979", true));
    CHECK(is("200!", "7.886578673647905e374", true));
    CHECK(is("2^0.5", "1.4142135623731", true));
    CHECK(is("1.5^100", "406561177535215200", true));

    // percentages and the rest of a division
    CHECK(is("15%", "0.15"));
    CHECK(is("15%*80", "12"));
    CHECK(is("80*15%", "12"));
    CHECK(is("80+15%", "92"));
    CHECK(is("80-25%", "60"));
    CHECK(is("80+(15%)", "80.15"));
    CHECK(is("80+2*15%", "80.3"));
    CHECK(is("17%5", "2"));
    CHECK(is("-17%5", "-2"));

    // functions and constants
    CHECK(is("sqrt(4)", "2"));
    CHECK(is("sqrt 4", "2"));
    CHECK(is("sqrt(1/4)", "0.5"));
    CHECK(is("\xE2\x88\x9A" "9+1", "4"));
    CHECK(is("1 + sqrt(4)", "3"));
    CHECK(is("cbrt(-27)", "-3"));
    CHECK(is("root(81;4)", "3"));
    CHECK(is("factorial2(4)", "8"));
    CHECK(is("SIN(0)", "0"));
    CHECK(is("sin(pi)", "0"));
    CHECK(is("cos(pi)", "-1"));
    CHECK(is("ln(e)", "1"));
    CHECK(is("log10(1000)", "3"));
    CHECK(is("log(8,2)", "3"));
    CHECK(is("max(1,7/2,2)", "3.5"));
    CHECK(is("min(1,-2)", "-2"));
    CHECK(is("gcd(12,18)+lcm(4,6)", "18"));
    CHECK(is("binomial(5,2)", "10"));
    CHECK(is("mod(-7,3)", "2"));
    CHECK(is("rem(-7,3)", "-1"));
    CHECK(is("floor(-2.5)+ceil(2.1)+round(2.5)+trunc(-1.9)", "2"));
    CHECK(is("abs(-3/4)", "0.75"));
    CHECK(is("2(3+4)", "14"));
    CHECK(is("(1+1)(2+2)", "8"));
    CHECK(is("2pi", "6.28318530717959", true));
    CHECK(is("2e", "5.43656365691809", true));

    // other bases
    CHECK(is("0xf", "15"));
    CHECK(is("0xF*0xF", "225"));
    CHECK(is("1+0x12", "19"));
    CHECK(is("0b101+0o17", "20"));
    CHECK(is("15+15", "0x1E", false, 16));
    CHECK(is("5", "0b101", false, 2));
    CHECK(is("-8", "-0o10", false, 8));
    CHECK(is("35", "Z", false, 36));
    CHECK(is("0.5", "", false, 16));

    // while someone types, or no calculation
    CHECK(is("2*(3+4", "14"));
    CHECK(is("2+", ""));
    CHECK(is("", ""));
    CHECK(is("()", ""));
    CHECK(is("2)", ""));
    CHECK(is("42", ""));
    CHECK(is("192.168.1.1", ""));
    CHECK(is("1.2.3+1", ""));
    CHECK(is("hello", ""));
    CHECK(is("SDL_VIDEODRIVER", ""));
    CHECK(is("1/0", ""));
    CHECK(is("0^-1", ""));
    CHECK(is("sqrt(-1)", ""));
    CHECK(is("ln(0)", ""));
    CHECK(is("0x", ""));
    CHECK(is("0b12", ""));
    CHECK(is("5^1234567", ""));
    CHECK(is("9^9^9^9^9", ""));
    CHECK(is("1e999999", ""));
    CHECK(is("501!", ""));
    CHECK(is("(-3)!", ""));
    CHECK(evaluate(std::string(1500, '(')).text.empty());
    CHECK(evaluate(std::string(1900, '-') + "1").text.empty());
    CHECK(evaluate(std::string(1900, '9')).text.empty());
    CHECK(Parser::isFunction("sqrt"));
    CHECK(!Parser::isFunction("setup"));
    return kfResult();
}
