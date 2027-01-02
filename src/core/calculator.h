// SPDX-FileCopyrightText: 2027 KFenetre contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// Calculates what someone types into KRunner, such as "2*(3+4)", "15% * 80", "sqrt(2)" or "0xFF + 1".
///
/// KDE uses libqalculate for that, which is not available for Windows. Whole numbers and fractions are exact here, so 0.1+0.2
/// is 0.3 and 2^100 has all its digits. Functions such as sin() use ordinary floating point numbers. Angles are in radians.
/// The text is UTF-8, the decimal separator is a point, and the arguments of a function are separated by a comma or a semicolon.
namespace kfenetre::calculator
{

/// A whole number of any size, without a sign
class Natural
{
public:
    Natural(std::uint64_t value = 0)
    {
        for (; value; value >>= 32) {
            m_parts.push_back(static_cast<std::uint32_t>(value));
        }
    }

    bool isZero() const
    {
        return m_parts.empty();
    }
    bool isOne() const
    {
        return m_parts.size() == 1 && m_parts[0] == 1;
    }
    bool isOdd() const
    {
        return !m_parts.empty() && (m_parts[0] & 1);
    }
    std::size_t bits() const
    {
        if (m_parts.empty()) {
            return 0;
        }
        std::size_t n = (m_parts.size() - 1) * 32;
        for (std::uint32_t top = m_parts.back(); top; top >>= 1) {
            ++n;
        }
        return n;
    }
    bool bit(std::size_t i) const
    {
        return i / 32 < m_parts.size() && (m_parts[i / 32] >> (i % 32) & 1);
    }
    /// The value if it fits, otherwise the largest one
    std::uint64_t toUint64() const
    {
        if (m_parts.size() > 2) {
            return UINT64_MAX;
        }
        return (m_parts.size() > 1 ? std::uint64_t(m_parts[1]) << 32 : 0) | (m_parts.empty() ? 0 : m_parts[0]);
    }

    int compare(const Natural &o) const
    {
        if (m_parts.size() != o.m_parts.size()) {
            return m_parts.size() < o.m_parts.size() ? -1 : 1;
        }
        for (std::size_t i = m_parts.size(); i-- > 0;) {
            if (m_parts[i] != o.m_parts[i]) {
                return m_parts[i] < o.m_parts[i] ? -1 : 1;
            }
        }
        return 0;
    }

    Natural operator+(const Natural &o) const
    {
        Natural r;
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < m_parts.size() || i < o.m_parts.size() || carry; ++i) {
            carry += (i < m_parts.size() ? m_parts[i] : 0ULL) + (i < o.m_parts.size() ? o.m_parts[i] : 0ULL);
            r.m_parts.push_back(static_cast<std::uint32_t>(carry));
            carry >>= 32;
        }
        return r;
    }
    /// Only for a smaller or equal `o`
    Natural operator-(const Natural &o) const
    {
        Natural r = *this;
        std::int64_t borrow = 0;
        for (std::size_t i = 0; i < r.m_parts.size(); ++i) {
            std::int64_t part = std::int64_t(r.m_parts[i]) - (i < o.m_parts.size() ? o.m_parts[i] : 0) - borrow;
            borrow = part < 0;
            r.m_parts[i] = static_cast<std::uint32_t>(part + (borrow << 32));
        }
        r.trim();
        return r;
    }
    Natural operator*(const Natural &o) const
    {
        Natural r;
        r.m_parts.assign(m_parts.size() + o.m_parts.size(), 0);
        for (std::size_t i = 0; i < m_parts.size(); ++i) {
            std::uint64_t carry = 0;
            for (std::size_t j = 0; j < o.m_parts.size() || carry; ++j) {
                carry += r.m_parts[i + j] + std::uint64_t(m_parts[i]) * (j < o.m_parts.size() ? o.m_parts[j] : 0);
                r.m_parts[i + j] = static_cast<std::uint32_t>(carry);
                carry >>= 32;
            }
        }
        r.trim();
        return r;
    }
    /// The quotient and the rest. `o` must not be zero.
    std::pair<Natural, Natural> divide(const Natural &o) const
    {
        Natural quotient;
        Natural rest;
        if (o.m_parts.size() == 1) {
            quotient.m_parts.assign(m_parts.size(), 0);
            std::uint64_t left = 0;
            for (std::size_t i = m_parts.size(); i-- > 0;) {
                left = left << 32 | m_parts[i];
                quotient.m_parts[i] = static_cast<std::uint32_t>(left / o.m_parts[0]);
                left %= o.m_parts[0];
            }
            quotient.trim();
            return {quotient, Natural(left)};
        }
        quotient.m_parts.assign(m_parts.size(), 0);
        for (std::size_t i = bits(); i-- > 0;) {
            rest.doubled(bit(i));
            if (rest.compare(o) >= 0) {
                rest = rest - o;
                quotient.m_parts[i / 32] |= 1U << (i % 32);
            }
        }
        quotient.trim();
        return {quotient, rest};
    }

    static Natural gcd(Natural a, Natural b)
    {
        while (!b.isZero()) {
            Natural rest = a.divide(b).second;
            a = std::move(b);
            b = std::move(rest);
        }
        return a;
    }
    static Natural power(Natural base, std::uint64_t exponent)
    {
        Natural r(1);
        for (; exponent; exponent >>= 1) {
            if (exponent & 1) {
                r = r * base;
            }
            if (exponent > 1) {
                base = base * base;
            }
        }
        return r;
    }

    std::string text(unsigned base = 10) const
    {
        if (isZero()) {
            return "0";
        }
        std::string r;
        for (Natural left = *this; !left.isZero();) {
            auto [quotient, rest] = left.divide(Natural(base));
            r += "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[rest.toUint64()];
            left = std::move(quotient);
        }
        std::reverse(r.begin(), r.end());
        return r;
    }

private:
    void trim()
    {
        while (!m_parts.empty() && m_parts.back() == 0) {
            m_parts.pop_back();
        }
    }
    void doubled(bool plusOne)
    {
        std::uint32_t carry = plusOne;
        for (std::uint32_t &part : m_parts) {
            const std::uint32_t next = part >> 31;
            part = part << 1 | carry;
            carry = next;
        }
        if (carry) {
            m_parts.push_back(carry);
        }
    }

    std::vector<std::uint32_t> m_parts; ///< the lowest first, no zeros at the end
};

/// A number: an exact fraction, or a floating point number
struct Number {
    bool exact = true;
    bool negative = false;
    Natural top;
    Natural bottom{1};
    double approximate = 0;

    static constexpr std::size_t MaxBits = 4096; ///< larger ones become floating point numbers

    static Number fraction(bool negative, Natural top, Natural bottom)
    {
        Number n;
        const Natural common = Natural::gcd(top, bottom);
        n.top = common.isOne() ? std::move(top) : top.divide(common).first;
        n.bottom = common.isOne() ? std::move(bottom) : bottom.divide(common).first;
        n.negative = negative && !n.top.isZero();
        if (n.top.bits() > MaxBits || n.bottom.bits() > MaxBits) {
            return floating(n.toDouble());
        }
        return n;
    }
    static Number floating(double value)
    {
        Number n;
        if (std::fabs(value) < 1e15 && value == std::floor(value)) { // sqrt(4)
            n.negative = value < 0;
            n.top = Natural(static_cast<std::uint64_t>(std::fabs(value)));
            return n;
        }
        n.exact = false;
        n.negative = value < 0;
        n.approximate = value;
        return n;
    }

    bool isInteger() const
    {
        return exact && bottom.isOne();
    }
    bool isZero() const
    {
        return exact ? top.isZero() : approximate == 0;
    }
    double toDouble() const
    {
        if (!exact) {
            return approximate;
        }
        // 64 digits of each are enough, the rest is the exponent
        const auto split = [](const Natural &n, int *exponent) {
            const std::size_t bits = n.bits();
            const std::size_t skip = bits > 64 ? bits - 64 : 0;
            double value = 0;
            for (std::size_t i = bits; i-- > skip;) {
                value = value * 2 + n.bit(i);
            }
            *exponent = static_cast<int>(skip);
            return value;
        };
        int up = 0;
        int down = 0;
        const double value = split(top, &up) / split(bottom, &down);
        return std::ldexp(negative ? -value : value, up - down);
    }
};

/// What went wrong is of no interest: KRunner then shows nothing.
struct Error {
};

class Parser
{
public:
    explicit Parser(std::string_view text)
        : m_text(text)
    {
    }

    Number parse()
    {
        const Number n = sum();
        if (peek() != '\0' || m_at < m_text.size()) {
            throw Error{};
        }
        return n;
    }

    static bool isFunction(std::string_view name)
    {
        for (const std::string_view known :
             {"abs", "acos", "acosh", "arccos", "arcsin", "arctan", "asin", "asinh", "atan", "atan2", "atanh", "binomial", "cbrt", "ceil", "cos", "cosh",
              "exp", "factorial", "factorial2", "floor", "gcd", "hypot", "lcm", "ln", "log", "log10", "log2", "max", "min", "mod", "pow", "rem", "root",
              "round", "sgn", "sign", "sin", "sinh", "sqrt", "tan", "tanh", "trunc"}) {
            if (known == name) {
                return true;
            }
        }
        return false;
    }

    static Number add(const Number &a, const Number &b)
    {
        if (!a.exact || !b.exact) {
            return floating(a.toDouble() + b.toDouble());
        }
        const Natural left = a.top * b.bottom;
        const Natural right = b.top * a.bottom;
        const Natural bottom = a.bottom * b.bottom;
        if (a.negative == b.negative) {
            return Number::fraction(a.negative, left + right, bottom);
        }
        return left.compare(right) >= 0 ? Number::fraction(a.negative, left - right, bottom) : Number::fraction(b.negative, right - left, bottom);
    }
    static Number minus(Number n)
    {
        n.negative = !n.negative && !n.isZero();
        n.approximate = -n.approximate;
        return n;
    }
    static Number multiply(const Number &a, const Number &b)
    {
        if (!a.exact || !b.exact) {
            return floating(a.toDouble() * b.toDouble());
        }
        return Number::fraction(a.negative != b.negative, a.top * b.top, a.bottom * b.bottom);
    }
    static Number divide(const Number &a, const Number &b)
    {
        if (b.isZero()) {
            throw Error{};
        }
        if (!a.exact || !b.exact) {
            return floating(a.toDouble() / b.toDouble());
        }
        return Number::fraction(a.negative != b.negative, a.top * b.bottom, a.bottom * b.top);
    }
    static Number power(const Number &a, const Number &b)
    {
        if (a.exact && b.isInteger()) {
            if (a.isZero() && b.negative) {
                throw Error{};
            }
            const std::uint64_t n = b.top.toUint64();
            const bool negative = a.negative && b.top.isOdd();
            const std::size_t bits = std::max(a.top.bits(), a.bottom.bits());
            if (bits <= 1) { // 0, 1 and -1
                return n == 0 ? Number::fraction(false, 1, 1) : Number::fraction(negative, a.top, a.bottom);
            }
            if (n <= Number::MaxBits / bits) {
                Natural top = Natural::power(a.top, n);
                Natural bottom = Natural::power(a.bottom, n);
                return b.negative ? Number::fraction(negative, std::move(bottom), std::move(top)) : Number::fraction(negative, std::move(top), std::move(bottom));
            }
        }
        return floating(std::pow(a.toDouble(), b.toDouble()));
    }

private:
    static Number floating(double value)
    {
        if (!std::isfinite(value)) {
            throw Error{};
        }
        return Number::floating(value);
    }

    static Number whole(const Number &n, int direction) ///< -1 down, 1 up, 0 to zero
    {
        if (!n.exact) {
            return floating(direction < 0 ? std::floor(n.approximate) : direction > 0 ? std::ceil(n.approximate) : std::trunc(n.approximate));
        }
        auto [quotient, rest] = n.top.divide(n.bottom);
        if (!rest.isZero() && direction == (n.negative ? -1 : 1)) {
            quotient = quotient + Natural(1);
        }
        return Number::fraction(n.negative, quotient, 1);
    }
    static Number factorial(const Number &n, unsigned step)
    {
        if (!n.isInteger() || n.negative || n.top.toUint64() > 500) {
            throw Error{};
        }
        Natural r(1);
        for (std::uint64_t i = n.top.toUint64(); i > 1; i = i > step ? i - step : 0) {
            r = r * Natural(i);
        }
        return Number::fraction(false, r, 1);
    }
    static int compare(const Number &a, const Number &b)
    {
        const Number difference = add(a, minus(b));
        return difference.isZero() ? 0 : difference.negative ? -1 : 1;
    }
    static Number remainder(const Number &a, const Number &b, int direction)
    {
        return add(a, minus(multiply(b, whole(divide(a, b), direction))));
    }

    static Number call(std::string name, const std::vector<Number> &a)
    {
        const auto need = [&](std::size_t least, std::size_t most) {
            if (a.size() < least || a.size() > most) {
                throw Error{};
            }
        };
        if (name == "min" || name == "max") {
            need(1, SIZE_MAX);
            Number best = a[0];
            for (const Number &n : a) {
                if (compare(n, best) == (name == "min" ? -1 : 1)) {
                    best = n;
                }
            }
            return best;
        }
        if (name == "gcd" || name == "lcm") {
            need(2, 2);
            if (!a[0].isInteger() || !a[1].isInteger() || a[0].isZero() || a[1].isZero()) {
                throw Error{};
            }
            const Natural common = Natural::gcd(a[0].top, a[1].top);
            return Number::fraction(false, name == "gcd" ? common : a[0].top.divide(common).first * a[1].top, 1);
        }
        if (name == "binomial") {
            need(2, 2);
            if (compare(a[0], a[1]) < 0) {
                throw Error{};
            }
            return divide(factorial(a[0], 1), multiply(factorial(a[1], 1), factorial(add(a[0], minus(a[1])), 1)));
        }
        if (name == "mod" || name == "rem" || name == "pow" || name == "root" || name == "atan2" || name == "hypot" || (name == "log" && a.size() == 2)) {
            need(2, 2);
            const double x = a[0].toDouble();
            const double y = a[1].toDouble();
            return name == "mod"  ? remainder(a[0], a[1], -1)
                : name == "rem"   ? remainder(a[0], a[1], 0)
                : name == "pow"   ? power(a[0], a[1])
                : name == "atan2" ? floating(std::atan2(x, y))
                : name == "hypot" ? floating(std::hypot(x, y))
                : name == "log"   ? floating(logarithm(x, y))
                                  : root(a[0], a[1]);
        }
        need(1, 1);
        const Number &n = a[0];
        const double x = n.toDouble();
        if (name == "abs") {
            return n.negative ? minus(n) : n;
        }
        if (name == "sign" || name == "sgn") {
            return Number::fraction(n.negative, n.isZero() ? 0 : 1, 1);
        }
        if (name == "floor" || name == "ceil" || name == "trunc") {
            return whole(n, name == "floor" ? -1 : name == "ceil" ? 1 : 0);
        }
        if (name == "round") { // a half goes away from zero
            return whole(add(n, Number::fraction(n.negative, 1, 2)), 0);
        }
        if (name == "factorial" || name == "factorial2") {
            return factorial(n, name == "factorial" ? 1 : 2);
        }
        if (name == "sqrt" || name == "cbrt") {
            return root(n, Number::fraction(false, name == "sqrt" ? 2 : 3, 1));
        }
        if (name.compare(0, 3, "arc") == 0) {
            name.erase(1, 2);
        }
        struct Function {
            const char *name;
            double (*run)(double);
        };
        static constexpr Function functions[] = {
            {"sin", [](double v) { return std::sin(v); }},     {"cos", [](double v) { return std::cos(v); }},
            {"tan", [](double v) { return std::tan(v); }},     {"asin", [](double v) { return std::asin(v); }},
            {"acos", [](double v) { return std::acos(v); }},   {"atan", [](double v) { return std::atan(v); }},
            {"sinh", [](double v) { return std::sinh(v); }},   {"cosh", [](double v) { return std::cosh(v); }},
            {"tanh", [](double v) { return std::tanh(v); }},   {"asinh", [](double v) { return std::asinh(v); }},
            {"acosh", [](double v) { return std::acosh(v); }}, {"atanh", [](double v) { return std::atanh(v); }},
            {"exp", [](double v) { return std::exp(v); }},     {"ln", [](double v) { return std::log(v); }},
            {"log", [](double v) { return std::log(v); }},     {"log10", [](double v) { return std::log10(v); }},
            {"log2", [](double v) { return std::log2(v); }},
        };
        for (const Function &f : functions) {
            if (name == f.name) {
                const double value = f.run(x);
                // sin(pi) is 1.2e-16, because pi itself is rounded
                return floating(std::fabs(value) < 1e-15 && std::fabs(x) > 1e-10 && name != "exp" ? 0 : value);
            }
        }
        throw Error{};
    }
    static double logarithm(double x, double base)
    {
        const double value = std::log(x) / std::log(base);
        const double rounded = std::round(value);
        return std::fabs(value - rounded) < 1e-12 && std::pow(base, rounded) == x ? rounded : value;
    }
    /// Exact when the result is: sqrt(1/4), root(27, 3)
    static Number root(const Number &n, const Number &degree)
    {
        if (!degree.isInteger() || degree.isZero() || degree.negative || (n.negative && !degree.top.isOdd())) {
            throw Error{};
        }
        const double d = degree.toDouble();
        if (n.exact) {
            const auto guess = [d](const Natural &v) {
                return Number::floating(std::round(std::pow(Number::fraction(false, v, 1).toDouble(), 1 / d)));
            };
            const Number top = guess(n.top);
            const Number bottom = guess(n.bottom);
            if (top.exact && bottom.exact && !bottom.isZero()) {
                const Number result = Number::fraction(n.negative, top.top, bottom.top);
                if (compare(power(result, degree), n) == 0) {
                    return result;
                }
            }
        }
        const double x = n.toDouble();
        return floating(std::copysign(d == 2 ? std::sqrt(x) : std::pow(std::fabs(x), 1 / d), x));
    }

    // ---- reading ----
    char peek()
    {
        while (m_at < m_text.size() && m_text[m_at] == ' ') {
            ++m_at;
        }
        return m_at < m_text.size() ? m_text[m_at] : '\0';
    }
    bool take(std::string_view what)
    {
        peek();
        if (m_text.substr(m_at, what.size()) != what) {
            return false;
        }
        m_at += what.size();
        return true;
    }
    bool takeMinus()
    {
        return take("-") || take("\xE2\x88\x92");
    }

    struct Depth { // so that a long row of brackets cannot use up the stack
        explicit Depth(int &value)
            : depth(value)
        {
            if (++depth > 100) {
                throw Error{};
            }
        }
        ~Depth()
        {
            --depth;
        }
        int &depth;
    };

    Number sum()
    {
        const Depth depth(m_depth);
        Number left = product();
        for (;;) {
            const bool subtract = takeMinus();
            if (!subtract && !take("+")) {
                return left;
            }
            m_percent = false;
            Number right = product();
            if (m_percent) { // 80 + 15% is 92
                right = multiply(left, right);
            }
            left = add(left, subtract ? minus(right) : right);
        }
    }

    Number product()
    {
        Number left = sign();
        for (;;) {
            const bool percent = m_percent;
            m_percent = false;
            if (take("*") || take("\xC3\x97") || take("\xC2\xB7") || take("\xE2\x8B\x85")) {
                left = multiply(left, sign());
            } else if (take("/") || take("\xC3\xB7") || take(":")) {
                left = divide(left, sign());
            } else if (startsOperand(false)) { // 2(3+4), 2pi, but not 192.168.1.1
                left = multiply(left, raised());
            } else {
                m_percent = percent;
                return left;
            }
            m_percent = false;
        }
    }

    Number sign()
    {
        const Depth depth(m_depth);
        if (takeMinus()) {
            return minus(sign());
        }
        if (take("+")) {
            return sign();
        }
        return raised();
    }

    Number raised()
    {
        Number base = operand();
        int exponent = 0;
        for (;;) {
            if (take("!")) {
                base = factorial(base, take("!") ? 2 : 1);
            } else if (superscript(&exponent)) {
                base = power(base, Number::fraction(exponent < 0, static_cast<std::uint64_t>(std::abs(exponent)), 1));
            } else if (take("%")) {
                if (startsOperand(true)) { // 17%5, the rest of the division
                    base = remainder(base, operand(), -1);
                } else {
                    base = divide(base, Number::fraction(false, 100, 1));
                    m_percent = true;
                }
            } else {
                break;
            }
        }
        if (take("^") || take("**")) {
            m_percent = false;
            base = power(base, sign()); // from the right: 2^3^2 is 2^9
        }
        return base;
    }

    bool superscript(int *exponent)
    {
        static constexpr std::string_view digits[] = {"\xE2\x81\xB0", "\xC2\xB9", "\xC2\xB2", "\xC2\xB3", "\xE2\x81\xB4",
                                                      "\xE2\x81\xB5", "\xE2\x81\xB6", "\xE2\x81\xB7", "\xE2\x81\xB8", "\xE2\x81\xB9"};
        const bool negative = take("\xE2\x81\xBB");
        int value = 0;
        bool any = false;
        for (bool more = true; more && value < 1000;) {
            more = false;
            for (int i = 0; i < 10; ++i) {
                if (take(digits[i])) {
                    value = value * 10 + i;
                    more = any = true;
                }
            }
        }
        *exponent = negative ? -value : value;
        return any;
    }

    bool startsOperand(bool number)
    {
        const unsigned char c = static_cast<unsigned char>(peek());
        return std::isalpha(c) || (number && (std::isdigit(c) || c == '.')) || c == '(' || m_text.substr(m_at, 2) == "\xCF\x80" || m_text.substr(m_at, 3) == "\xE2\x88\x9A";
    }

    Number operand()
    {
        const Depth depth(m_depth);
        if (take("(")) {
            const Number n = sum();
            if (!take(")") && peek() != '\0') { // the last brackets may be missing while someone types
                throw Error{};
            }
            m_percent = false;
            return n;
        }
        if (take("\xCF\x80")) {
            return Number::floating(3.14159265358979323846);
        }
        if (take("\xE2\x88\x9A")) {
            return call("sqrt", {operand()});
        }
        const unsigned char c = static_cast<unsigned char>(peek());
        if (std::isdigit(c) || c == '.') {
            return number();
        }
        std::string name;
        while (m_at < m_text.size() && std::isalnum(static_cast<unsigned char>(m_text[m_at]))) {
            name += static_cast<char>(std::tolower(static_cast<unsigned char>(m_text[m_at++])));
        }
        if (name == "pi") {
            return Number::floating(3.14159265358979323846);
        }
        if (name == "e") {
            return Number::floating(2.71828182845904523536);
        }
        if (!isFunction(name)) {
            throw Error{};
        }
        std::vector<Number> arguments;
        if (take("(")) {
            do {
                arguments.push_back(sum());
            } while (take(",") || take(";"));
            if (!take(")") && peek() != '\0') {
                throw Error{};
            }
        } else {
            arguments.push_back(operand()); // sqrt 4
        }
        m_percent = false;
        return call(name, arguments);
    }

    Number number()
    {
        if (m_text[m_at] == '0' && m_at + 1 < m_text.size()) {
            const char kind = static_cast<char>(std::tolower(static_cast<unsigned char>(m_text[m_at + 1])));
            const unsigned base = kind == 'x' ? 16 : kind == 'b' ? 2 : kind == 'o' ? 8 : 0;
            if (base) {
                m_at += 2;
                return digits(base, nullptr);
            }
        }
        std::size_t after = 0;
        Number n = digits(10, &after);
        // 1.5e3, but not 2e (2 times the number e) and not 2exp(1)
        std::size_t at = m_at;
        if (at < m_text.size() && (m_text[at] == 'e' || m_text[at] == 'E')) {
            ++at;
            const bool negative = at < m_text.size() && m_text[at] == '-';
            at += at < m_text.size() && (m_text[at] == '-' || m_text[at] == '+');
            if (at < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[at]))) {
                std::uint64_t exponent = 0;
                for (; at < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[at])) && exponent < 100000; ++at) {
                    exponent = exponent * 10 + static_cast<unsigned>(m_text[at] - '0');
                }
                m_at = at;
                n = multiply(n, power(Number::fraction(false, 10, 1), Number::fraction(negative, exponent, 1)));
            }
        }
        return n;
    }

    Number digits(unsigned base, std::size_t *after)
    {
        Natural value;
        Natural scale(1);
        bool any = false;
        bool point = false;
        for (; m_at < m_text.size(); ++m_at) {
            const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(m_text[m_at])));
            if (c == '.' && after && !point) {
                point = true;
                continue;
            }
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' && base == 16 ? c - 'a' + 10 : -1;
            if (digit < 0) {
                break;
            }
            if (digit >= static_cast<int>(base) || value.bits() > Number::MaxBits || scale.bits() > Number::MaxBits) {
                throw Error{};
            }
            any = true;
            value = value * Natural(base) + Natural(static_cast<std::uint64_t>(digit));
            if (point) {
                scale = scale * Natural(base);
                ++*after;
            }
        }
        if (!any) {
            throw Error{};
        }
        return Number::fraction(false, value, scale);
    }

    std::string_view m_text;
    std::size_t m_at = 0;
    int m_depth = 0;
    bool m_percent = false; ///< the last operand was a percentage
};

struct Result {
    std::string text; ///< empty if the text is no calculation
    bool approximate = false;
};

/// 16 digits at most after the first one that is not zero. Large whole numbers have up to 60 digits.
inline std::string decimalText(const Number &n, bool *approximate)
{
    constexpr int Digits = 16;
    std::string digits;
    int exponent = 0; // of the first digit
    if (n.exact) {
        if (n.isInteger()) {
            const std::string text = n.top.text();
            if (text.size() <= 60) {
                return (n.negative ? "-" : "") + text;
            }
        }
        // top / bottom = 0.ddd * 10^shift
        int shift = static_cast<int>(n.top.text().size()) - static_cast<int>(n.bottom.text().size()) + 1;
        const int scale = Digits + 2 - shift; // at least one digit more, for rounding
        const Natural ten = Natural::power(Natural(10), static_cast<std::uint64_t>(std::abs(scale)));
        auto [quotient, rest] = scale >= 0 ? (n.top * ten).divide(n.bottom) : n.top.divide(n.bottom * ten);
        digits = quotient.text();
        *approximate = !rest.isZero();
        exponent = static_cast<int>(digits.size()) - 1 - scale;
    } else if (!std::isfinite(n.approximate)) {
        throw Error{};
    } else {
        char buffer[40];
        std::snprintf(buffer, sizeof(buffer), "%.14e", std::fabs(n.approximate));
        digits = std::string(1, buffer[0]) + std::string(buffer + 2, 14);
        exponent = std::atoi(buffer + 17);
        *approximate = true;
    }
    if (digits.size() > Digits) {
        const bool up = digits[Digits] >= '5';
        *approximate = *approximate || digits.find_first_not_of('0', Digits) != std::string::npos;
        digits.resize(Digits);
        if (up) {
            std::size_t i = Digits;
            while (i > 0 && digits[i - 1] == '9') {
                digits[--i] = '0';
            }
            if (i > 0) {
                ++digits[i - 1];
            } else {
                digits.insert(0, 1, '1');
                ++exponent;
            }
        }
    }
    while (digits.size() > 1 && digits.back() == '0') {
        digits.pop_back();
    }
    std::string text;
    if (exponent < -6 || exponent > 20) {
        text = digits.substr(0, 1) + (digits.size() > 1 ? "." + digits.substr(1) : "") + "e" + std::to_string(exponent);
    } else if (exponent < 0) {
        text = "0." + std::string(static_cast<std::size_t>(-exponent - 1), '0') + digits;
    } else {
        const std::size_t whole = static_cast<std::size_t>(exponent) + 1;
        digits.resize(std::max(whole, digits.size()), '0');
        text = digits.substr(0, whole) + (digits.size() > whole ? "." + digits.substr(whole) : "");
    }
    return (n.negative ? "-" : "") + text;
}

/// In another base only for whole numbers
inline std::string wholeText(const Number &n, unsigned base)
{
    if (!n.isInteger()) {
        return {};
    }
    const char *prefix = base == 16 ? "0x" : base == 8 ? "0o" : base == 2 ? "0b" : "";
    return std::string(n.negative ? "-" : "") + prefix + n.top.text(base);
}

inline Result evaluate(std::string_view text, unsigned base = 10)
{
    Result result;
    if (text.size() > 2000 || base < 2 || base > 36) {
        return result;
    }
    if (base == 10 && text.find_first_not_of("0123456789. ") == std::string_view::npos) {
        return result; // just a number
    }
    try {
        const Number n = Parser(text).parse();
        result.text = base == 10 ? decimalText(n, &result.approximate) : wholeText(n, base);
    } catch (const Error &) {
        // not a calculation, or not one that has a result
    }
    return result;
}

} // namespace kfenetre::calculator
