// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include <QtTest>
#include <QMetaType>

#include "pdfparser.h"
#include "pdfconstants.h"
#include "pdfflatmap.h"
#include "pdfstreamfilters.h"
#include "pdffunction.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfjbig2decoder.h"

#include <QRandomGenerator>

#include <bit>
#include <cstdlib>
#include <array>
#include <regex>
#include <string>

#ifdef PDF4QT_COMPILER_MSVC
#pragma warning(push)
#pragma warning(disable:4125)
#endif

class LexicalAnalyzerTest : public QObject
{
    Q_OBJECT

public:
    explicit LexicalAnalyzerTest();
    virtual ~LexicalAnalyzerTest() override;

private slots:
    void test_null();
    void test_numbers();
    void test_real_numbers_exact_data();
    void test_real_numbers_exact();
    void test_real_numbers_random();
    void test_real_numbers_overflow();
    void test_strings();
    void test_string_end_of_line_data();
    void test_string_end_of_line();
    void test_string_end_of_line_at_buffer_end();
    void test_string_end_of_line_in_content_stream();
    void test_string_end_of_line_in_parser();
    void test_name();
    void test_bool();
    void test_ad();
    void test_command();
    void test_names_and_commands_reference_input();
    void test_parser_objects();
    void test_parser_scratch_stacks();
    void test_dictionary_lookup();
    void test_invalid_input();
    void test_header_regexp();
    void test_parser_nesting();
    void test_flat_map();
    void test_integer_range_iterator();
    void test_lzw_filter();
    void test_flate_filter_truncated();
    void test_sampled_function();
    void test_exponential_function();
    void test_stitching_function();
    void test_postscript_function();
    void test_jbig2_arithmetic_decoder();

private:
    void scanWholeStream(const char* stream);
    void testTokens(const char* stream, const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens);

    QString getStringFromTokens(const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens);
};

LexicalAnalyzerTest::LexicalAnalyzerTest()
{

}

LexicalAnalyzerTest::~LexicalAnalyzerTest()
{

}

void LexicalAnalyzerTest::test_null()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("null", { Token(Type::Null) });
    testTokens("  null  ", { Token(Type::Null), Token(Type::EndOfFile) });
    testTokens("%null\n null %comment", { Token(Type::Null), Token(Type::EndOfFile) });
    testTokens("  \n\t null\n", { Token(Type::Null), Token(Type::EndOfFile) });
    testTokens(" null %and null\n null", { Token(Type::Null), Token(Type::Null) });
    testTokens(" null %and null\n null ", { Token(Type::Null), Token(Type::Null), Token(Type::EndOfFile) });
}

void LexicalAnalyzerTest::test_numbers()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("1 +2 -3 +40 -55", { Token(Type::Integer, 1), Token(Type::Integer, 2), Token(Type::Integer, -3), Token(Type::Integer, 40), Token(Type::Integer, -55) });
    testTokens(".0 0.1 3.5 -4. +5.0 -6.58 7.478", { Token(Type::Real, 0.0),  Token(Type::Real, 0.1),  Token(Type::Real, 3.5),  Token(Type::Real, -4.0),  Token(Type::Real, 5.0),  Token(Type::Real, -6.58),  Token(Type::Real, 7.478) });
    testTokens("1000000000000000000000000000", { Token(Type::Real, 1e27) });

    // Minus sign in the middle of the number is ignored (issue #223)
    testTokens("0.00-90 12-34 -5-6 --7 8- -.5-5", { Token(Type::Real, 0.009), Token(Type::Integer, 1234), Token(Type::Integer, -56), Token(Type::Integer, -7), Token(Type::Integer, 8), Token(Type::Real, -0.55) });
}

void LexicalAnalyzerTest::test_real_numbers_exact_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<double>("value");

    // The value is the double closest to the text. The expected values are literals of the compiler, which are
    // the closest doubles by the C++ standard and IEEE 754. The forms of PDF Reference 1.7, chapter 3.2.2:
    QTest::newRow("34.5") << QByteArray("34.5") << 34.5;
    QTest::newRow("-3.62") << QByteArray("-3.62") << -3.62;
    QTest::newRow("+123.6") << QByteArray("+123.6") << 123.6;
    QTest::newRow("4.") << QByteArray("4.") << 4.0;
    QTest::newRow("-.002") << QByteArray("-.002") << -0.002;
    QTest::newRow("0.0") << QByteArray("0.0") << 0.0;
    QTest::newRow("-0.0") << QByteArray("-0.0") << -0.0;

    // Digits added one by one with a rounding error for each of them miss these values
    QTest::newRow("0.3") << QByteArray("0.3") << 0.3;
    QTest::newRow("0.7") << QByteArray("0.7") << 0.7;
    QTest::newRow("1.1") << QByteArray("1.1") << 1.1;
    QTest::newRow("0.00999451") << QByteArray("0.00999451") << 0.00999451;
    QTest::newRow("123456.789") << QByteArray("123456.789") << 123456.789;
    QTest::newRow("0.30000000000000004") << QByteArray("0.30000000000000004") << 0.30000000000000004;

    // More digits than one division converts exactly
    QTest::newRow("pi") << QByteArray("3.14159265358979323846264338327950288") << 3.14159265358979323846264338327950288;
    QTest::newRow("23 decimal places") << QByteArray("0.12345678901234567890123") << 0.12345678901234567890123;
    QTest::newRow("23 decimal places, no leading zero") << QByteArray("-.12345678901234567890123") << -0.12345678901234567890123;
    QTest::newRow("mantissa 2^53") << QByteArray("9007199254740992.0") << 9007199254740992.0;
    QTest::newRow("mantissa 2^53 + 1") << QByteArray("9007199254740993.0") << 9007199254740993.0;

    // The ends of one exact division. 2^53 + 3 as a double is rounded before the division, 10^23 has no exact double:
    // each of them alone gives another double than the closest one. An integer turns into the digits of a real.
    QTest::newRow("mantissa 2^53, a decimal place") << QByteArray("900719925474099.2") << 900719925474099.2;
    QTest::newRow("mantissa above 2^53, a decimal place") << QByteArray("900719925474099.5") << 900719925474099.5;
    QTest::newRow("22 decimal places, short") << QByteArray("0.0000000000000000000001") << 1e-22;
    QTest::newRow("23 decimal places, short") << QByteArray("0.00000000000000000000001") << 1e-23;
    QTest::newRow("largest integer, period") << QByteArray("92233720368547758.") << 92233720368547758.0;
    QTest::newRow("above the integers, period") << QByteArray("922337203685477590.5") << 922337203685477590.5;
    QTest::newRow("smallest single") << QByteArray("0.000000000000000000000000000000000000011754943508222875") << 1.1754943508222875e-38;
    QTest::newRow("1.175e-38") << QByteArray("0.00000000000000000000000000000000000001175") << 1.175e-38;

    // An integer exceeding the limit of integers is converted to a real object (3.2.2)
    QTest::newRow("above the integers") << QByteArray("92233720368547759") << 92233720368547759.0;
    QTest::newRow("30 digits") << QByteArray("123456789012345678901234567890") << 123456789012345678901234567890.0;
    QTest::newRow("30 digits, period") << QByteArray("123456789012345678901234567890.") << 123456789012345678901234567890.0;
    QTest::newRow("30 digits, fraction") << QByteArray("-123456789012345678901234567890.5") << -123456789012345678901234567890.5;

    // The minus sign in the middle of a long number is ignored too (issue #223)
    QTest::newRow("long with a minus") << QByteArray("1234567890123456789012-3456789.5") << 12345678901234567890123456789.5;

    // The ends of the range of a double, the text has the length it has without an exponent
    QTest::newRow("1e308") << QByteArray("1") + QByteArray(308, '0') << 1e308;
    QTest::newRow("largest") << QByteArray("17976931348623157") + QByteArray(292, '0') + ".0" << 1.7976931348623157e308;
    QTest::newRow("smallest normal") << QByteArray("0.") + QByteArray(307, '0') + "22250738585072014" << 2.2250738585072014e-308;
    QTest::newRow("denormal") << QByteArray("0.") + QByteArray(307, '0') + "2225" << 2.225e-308;
    QTest::newRow("smallest denormal") << QByteArray("0.") + QByteArray(323, '0') + "5" << 5e-324;
    QTest::newRow("negative denormal") << QByteArray("-0.") + QByteArray(323, '0') + "5" << -5e-324;

    // Closer to zero than any double: converted to zero (PDF Reference 1.7, Table C.1)
    QTest::newRow("below the denormals") << QByteArray("0.") + QByteArray(400, '0') + "1" << 0.0;
    QTest::newRow("400 digits") << QByteArray("0.") + QByteArray(400, '3') << 0.33333333333333333333;
    QTest::newRow("400 zeros") << QByteArray("1.") + QByteArray(400, '0') << 1.0;
}

void LexicalAnalyzerTest::test_real_numbers_exact()
{
    QFETCH(QByteArray, text);
    QFETCH(double, value);

    pdf::PDFLexicalAnalyzer analyzer(text.constData(), text.constData() + text.size());
    const pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
    QCOMPARE(token.type, pdf::PDFLexicalAnalyzer::TokenType::Real);
    QCOMPARE(std::bit_cast<quint64>(token.data.toDouble()), std::bit_cast<quint64>(value));
    QVERIFY(analyzer.isAtEnd());
}

void LexicalAnalyzerTest::test_real_numbers_random()
{
    // Random numbers of a program (one to 40 digits on each side of the period) against the conversion
    // of the C library, whose result is the closest double in the locale "C" of a process, which has not set any
    QRandomGenerator generator(20261102);

    for (int i = 0; i < 100000; ++i)
    {
        std::string text;
        for (int digits = generator.bounded(1, 41); digits > 0; --digits)
        {
            text.push_back(char('0' + generator.bounded(10)));
        }

        text.push_back('.');

        // Usually few decimal places, as real files have them
        for (int digits = generator.bounded(2) == 0 ? generator.bounded(1, 41) : generator.bounded(1, 9); digits > 0; --digits)
        {
            text.push_back(char('0' + generator.bounded(10)));
        }

        pdf::PDFLexicalAnalyzer analyzer(text.data(), text.data() + text.size());
        const pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
        QCOMPARE(token.type, pdf::PDFLexicalAnalyzer::TokenType::Real);
        QVERIFY2(std::bit_cast<quint64>(token.data.toDouble()) == std::bit_cast<quint64>(std::strtod(text.c_str(), nullptr)), text.c_str());
    }
}

void LexicalAnalyzerTest::test_real_numbers_overflow()
{
    // A value exceeding the implementation limit of real numbers is an error (PDF Reference 1.7, chapter 3.2.2), never an infinity
    const std::vector<QByteArray> texts = { QByteArray("1") + QByteArray(309, '0'),
                                            QByteArray("1") + QByteArray(309, '0') + ".5",
                                            QByteArray("-") + QByteArray(400, '9'),
                                            QByteArray(400, '1') + ".",
                                            QByteArray("17976931348623159") + QByteArray(292, '0') };

    for (const QByteArray& text : texts)
    {
        pdf::PDFLexicalAnalyzer analyzer(text.constData(), text.constData() + text.size());
        bool isError = false;
        try
        {
            analyzer.fetch();
        }
        catch (const pdf::PDFException&)
        {
            isError = true;
        }
        QVERIFY2(isError, text.constData());
    }
}

void LexicalAnalyzerTest::test_strings()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("(Simple string)", { Token(Type::String, QByteArray("Simple string")) });
    testTokens("(String with (brackets))", { Token(Type::String, QByteArray("String with (brackets)")) });
    testTokens("(String with \\( unbalanced brackets \\(\\))", { Token(Type::String, QByteArray("String with ( unbalanced brackets ()")) });
    testTokens("()", { Token(Type::String, QByteArray("")) });
    testTokens("(Text with special character: \\n)", { Token(Type::String, QByteArray("Text with special character: \n")) });
    testTokens("(Text with special character: \\r)", { Token(Type::String, QByteArray("Text with special character: \r")) });
    testTokens("(Text with special character: \\t)", { Token(Type::String, QByteArray("Text with special character: \t")) });
    testTokens("(Text with special character: \\b)", { Token(Type::String, QByteArray("Text with special character: \b")) });
    testTokens("(Text with special character: \\f)", { Token(Type::String, QByteArray("Text with special character: \f")) });
    testTokens("(Text with special character: \\()", { Token(Type::String, QByteArray("Text with special character: (")) });
    testTokens("(Text with special character: \\))", { Token(Type::String, QByteArray("Text with special character: )")) });
    testTokens("(Text with special character: \\\\)", { Token(Type::String, QByteArray("Text with special character: \\")) });
    testTokens("(\53)", { Token(Type::String, QByteArray("+")) });
    testTokens("(\376\377)", { Token(Type::String, QByteArray("\376\377")) });
    testTokens("(\0533)", { Token(Type::String, QByteArray("+3")) });
    testTokens("(\053)", { Token(Type::String, QByteArray("+")) });
    testTokens("(\053053)", { Token(Type::String, QByteArray("+053")) });
    testTokens("(\5)", { Token(Type::String, QByteArray("\5")) });
    testTokens("<901FA3>", { Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa3>", { Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa>", { Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<901FA>", { Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<>", { Token(Type::String, QByteArray("")) });

    testTokens("(Simple string)(Simple string)", { Token(Type::String, QByteArray("Simple string")), Token(Type::String, QByteArray("Simple string")) });
    testTokens("(String with (brackets))(String with (brackets))", { Token(Type::String, QByteArray("String with (brackets)")), Token(Type::String, QByteArray("String with (brackets)")) });
    testTokens("(String with \\( unbalanced brackets \\(\\))(String with \\( unbalanced brackets \\(\\))", { Token(Type::String, QByteArray("String with ( unbalanced brackets ()")), Token(Type::String, QByteArray("String with ( unbalanced brackets ()")) });
    testTokens("()()", { Token(Type::String, QByteArray("")), Token(Type::String, QByteArray("")) });
    testTokens("(Text with special character: \\n)(Text with special character: \\n)", { Token(Type::String, QByteArray("Text with special character: \n")), Token(Type::String, QByteArray("Text with special character: \n")) });
    testTokens("(Text with special character: \\r)(Text with special character: \\r)", { Token(Type::String, QByteArray("Text with special character: \r")), Token(Type::String, QByteArray("Text with special character: \r")) });
    testTokens("(Text with special character: \\t)(Text with special character: \\t)", { Token(Type::String, QByteArray("Text with special character: \t")), Token(Type::String, QByteArray("Text with special character: \t")) });
    testTokens("(Text with special character: \\b)(Text with special character: \\b)", { Token(Type::String, QByteArray("Text with special character: \b")), Token(Type::String, QByteArray("Text with special character: \b")) });
    testTokens("(Text with special character: \\f)(Text with special character: \\f)", { Token(Type::String, QByteArray("Text with special character: \f")), Token(Type::String, QByteArray("Text with special character: \f")) });
    testTokens("(Text with special character: \\()(Text with special character: \\()", { Token(Type::String, QByteArray("Text with special character: (")), Token(Type::String, QByteArray("Text with special character: (")) });
    testTokens("(Text with special character: \\))(Text with special character: \\))", { Token(Type::String, QByteArray("Text with special character: )")), Token(Type::String, QByteArray("Text with special character: )")) });
    testTokens("(Text with special character: \\\\)(Text with special character: \\\\)", { Token(Type::String, QByteArray("Text with special character: \\")), Token(Type::String, QByteArray("Text with special character: \\")) });
    testTokens("(\53)(\53)", { Token(Type::String, QByteArray("+")), Token(Type::String, QByteArray("+")) });
    testTokens("(\0533)(\0533)", { Token(Type::String, QByteArray("+3")), Token(Type::String, QByteArray("+3")) });
    testTokens("(\053)(\053)", { Token(Type::String, QByteArray("+")), Token(Type::String, QByteArray("+")) });
    testTokens("(\053053)(\053053)", { Token(Type::String, QByteArray("+053")), Token(Type::String, QByteArray("+053")) });
    testTokens("(\5)(\5)", { Token(Type::String, QByteArray("\5")), Token(Type::String, QByteArray("\5")) });
    testTokens("<901FA3><901FA3>", { Token(Type::String, QByteArray("\220\037\243")), Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa3><901fa3>", { Token(Type::String, QByteArray("\220\037\243")), Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa><901fa>", { Token(Type::String, QByteArray("\220\037\240")), Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<901FA><901FA>", { Token(Type::String, QByteArray("\220\037\240")), Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<><>", { Token(Type::String, QByteArray("")), Token(Type::String, QByteArray("")) });
}

void LexicalAnalyzerTest::test_string_end_of_line_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QByteArray>("expected");

    // PDF Reference 1.7, chapter 3.2.3, page 55: an end-of-line marker without a preceding backslash is
    // equivalent to \n, whether it was a carriage return, a line feed or both
    QTest::newRow("cr") << QByteArray("(a\rb)") << QByteArray("a\nb");
    QTest::newRow("crlf") << QByteArray("(a\r\nb)") << QByteArray("a\nb");
    QTest::newRow("lf") << QByteArray("(a\nb)") << QByteArray("a\nb");
    QTest::newRow("lf cr is two markers") << QByteArray("(a\n\rb)") << QByteArray("a\n\nb");
    QTest::newRow("cr cr is two markers") << QByteArray("(a\r\rb)") << QByteArray("a\n\nb");
    QTest::newRow("lf lf is two markers") << QByteArray("(a\n\nb)") << QByteArray("a\n\nb");
    QTest::newRow("crlf crlf is two markers") << QByteArray("(a\r\n\r\nb)") << QByteArray("a\n\nb");
    QTest::newRow("crlf cr is two markers") << QByteArray("(a\r\n\rb)") << QByteArray("a\n\nb");
    QTest::newRow("only cr") << QByteArray("(\r)") << QByteArray("\n");
    QTest::newRow("only crlf") << QByteArray("(\r\n)") << QByteArray("\n");
    QTest::newRow("first cr") << QByteArray("(\rb)") << QByteArray("\nb");
    QTest::newRow("cr before the end") << QByteArray("(a\r)") << QByteArray("a\n");
    QTest::newRow("crlf before the end") << QByteArray("(a\r\n)") << QByteArray("a\n");
    QTest::newRow("binary bytes around") << QByteArray("(\xFE\xFF\x01\r\x01\xFF)") << QByteArray("\xFE\xFF\x01\n\x01\xFF");

    // Nested parentheses
    QTest::newRow("nested cr") << QByteArray("(a(b\rc)d)") << QByteArray("a(b\nc)d");
    QTest::newRow("nested crlf") << QByteArray("(a(b\r\nc)d\r\n(e\r))") << QByteArray("a(b\nc)d\n(e\n)");

    // The escapes of Table 3.2 stay: the character itself is written by them
    QTest::newRow("escape r") << QByteArray("(a\\rb)") << QByteArray("a\rb");
    QTest::newRow("escape n") << QByteArray("(a\\nb)") << QByteArray("a\nb");
    QTest::newRow("escape r n") << QByteArray("(a\\r\\nb)") << QByteArray("a\r\nb");
    QTest::newRow("octal cr") << QByteArray("(a\\015b)") << QByteArray("a\rb");
    QTest::newRow("octal lf") << QByteArray("(a\\012b)") << QByteArray("a\nb");

    // A backslash before an end-of-line marker: the string continues, the marker is not a part of it
    QTest::newRow("backslash cr") << QByteArray("(a\\\rb)") << QByteArray("ab");
    QTest::newRow("backslash lf") << QByteArray("(a\\\nb)") << QByteArray("ab");
    QTest::newRow("backslash crlf") << QByteArray("(a\\\r\nb)") << QByteArray("ab");
    QTest::newRow("backslash lf and a cr marker") << QByteArray("(a\\\n\rb)") << QByteArray("a\nb");
    QTest::newRow("backslash cr and a cr marker") << QByteArray("(a\\\r\rb)") << QByteArray("a\nb");
    QTest::newRow("backslash crlf and a crlf marker") << QByteArray("(a\\\r\n\r\nb)") << QByteArray("a\nb");

    // An escaped backslash does not escape the marker behind it
    QTest::newRow("escaped backslash and cr") << QByteArray("(a\\\\\rb)") << QByteArray("a\\\nb");

    // Hexadecimal strings are not touched: white space is ignored, the bytes are given by the digits
    QTest::newRow("hex cr") << QByteArray("<610d62>") << QByteArray("a\rb");
    QTest::newRow("hex crlf") << QByteArray("<610d0a62>") << QByteArray("a\r\nb");
    QTest::newRow("hex with white space") << QByteArray("<61\r0d\r\n62>") << QByteArray("a\rb");
}

void LexicalAnalyzerTest::test_string_end_of_line()
{
    QFETCH(QByteArray, input);
    QFETCH(QByteArray, expected);

    pdf::PDFLexicalAnalyzer analyzer(input.constData(), input.constData() + input.size());
    const pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
    QCOMPARE(token.type, pdf::PDFLexicalAnalyzer::TokenType::String);
    QCOMPARE(token.data.toByteArray(), expected);
    QVERIFY(analyzer.isAtEnd());
}

void LexicalAnalyzerTest::test_string_end_of_line_at_buffer_end()
{
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    // The closing parenthesis is the last byte of the buffer, nothing behind it is read
    {
        const std::vector<char> data = { '(', 'a', '\r', ')' };
        pdf::PDFLexicalAnalyzer analyzer(data.data(), data.data() + data.size());
        const pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
        QCOMPARE(token.type, Type::String);
        QCOMPARE(token.data.toByteArray(), QByteArray("a\n"));
        QVERIFY(analyzer.isAtEnd());
        QCOMPARE(analyzer.fetch().type, Type::EndOfFile);
    }

    // A string without its end is an error also behind an end-of-line marker. The line feed behind
    // the end of the buffer does not belong to it.
    {
        const QByteArray data("(a\r\n)");
        pdf::PDFLexicalAnalyzer analyzer(data.constData(), data.constData() + 3);
        QVERIFY_THROWS_EXCEPTION(pdf::PDFException, analyzer.fetch());
    }

    {
        const std::vector<char> data = { '(', 'a', '\r' };
        pdf::PDFLexicalAnalyzer analyzer(data.data(), data.data() + data.size());
        QVERIFY_THROWS_EXCEPTION(pdf::PDFException, analyzer.fetch());
    }

    {
        const std::vector<char> data = { '(', 'a', '\r', '\n' };
        pdf::PDFLexicalAnalyzer analyzer(data.data(), data.data() + data.size());
        QVERIFY_THROWS_EXCEPTION(pdf::PDFException, analyzer.fetch());
    }

    // The tokens behind the string start where they should: a line feed of a marker is taken once
    {
        const QByteArray data("(a\r)5 (b\r\n)\r\n6(c\n\r)\r7");
        pdf::PDFLexicalAnalyzer analyzer(data.constData(), data.constData() + data.size());

        QCOMPARE(analyzer.fetch().data.toByteArray(), QByteArray("a\n"));
        QCOMPARE(analyzer.fetch().data.toLongLong(), 5);
        QCOMPARE(analyzer.fetch().data.toByteArray(), QByteArray("b\n"));
        QCOMPARE(analyzer.fetch().data.toLongLong(), 6);
        QCOMPARE(analyzer.fetch().data.toByteArray(), QByteArray("c\n\n"));
        QCOMPARE(analyzer.fetch().data.toLongLong(), 7);
        QCOMPARE(analyzer.fetch().type, Type::EndOfFile);
    }
}

void LexicalAnalyzerTest::test_string_end_of_line_in_content_stream()
{
    // The operands of the text operators are read as any other string: a raw CR of a text is the code 10.
    // A producer, which means the code 13, writes it by an escape or by a hexadecimal string.
    const QByteArray stream("BT /F1 12 Tf (a\rb) Tj [(c\r\nd) -5 (e\\rf) <0d>] TJ ET");
    pdf::PDFLexicalAnalyzer analyzer(stream.constData(), stream.constData() + stream.size());

    std::vector<QByteArray> strings;
    std::vector<QByteArray> commands;
    while (true)
    {
        const pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
        if (token.type == pdf::PDFLexicalAnalyzer::TokenType::EndOfFile)
        {
            break;
        }
        if (token.type == pdf::PDFLexicalAnalyzer::TokenType::String)
        {
            strings.push_back(token.data.toByteArray());
        }
        if (token.type == pdf::PDFLexicalAnalyzer::TokenType::Command)
        {
            commands.push_back(token.data.toByteArray());
        }
    }

    QCOMPARE(strings, (std::vector<QByteArray>{ "a\nb", "c\nd", "e\rf", "\r" }));
    QCOMPARE(commands, (std::vector<QByteArray>{ "BT", "Tf", "Tj", "TJ", "ET" }));
}

void LexicalAnalyzerTest::test_string_end_of_line_in_parser()
{
    // A whole object: strings of a dictionary and of an array, also a direct string in a nested dictionary
    const QByteArray data("<< /A (x\r\ny) /B [ (p\rq) (r\ns) (t\\ru) <0d0a> ] /C << /D (v\n\rw) >> /E (z\r) >>");
    pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
    const pdf::PDFObject object = parser.getObject();

    QVERIFY(object.isDictionary());
    const pdf::PDFDictionary* dictionary = object.getDictionary();
    QCOMPARE(dictionary->get("A").getString(), QByteArray("x\ny"));

    const pdf::PDFArray* array = dictionary->get("B").getArray();
    QCOMPARE(array->getCount(), size_t(4));
    QCOMPARE(array->getItem(0).getString(), QByteArray("p\nq"));
    QCOMPARE(array->getItem(1).getString(), QByteArray("r\ns"));
    QCOMPARE(array->getItem(2).getString(), QByteArray("t\ru"));
    QCOMPARE(array->getItem(3).getString(), QByteArray("\r\n"));

    QCOMPARE(dictionary->get("C").getDictionary()->get("D").getString(), QByteArray("v\n\nw"));
    QCOMPARE(dictionary->get("E").getString(), QByteArray("z\n"));
}

void LexicalAnalyzerTest::test_name()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("/Name123", { Token(Type::Name, QByteArray("Name123")) });
    testTokens("/VeryLongName", { Token(Type::Name, QByteArray("VeryLongName")) });
    testTokens("/A;Name_With^Various***Characters", { Token(Type::Name, QByteArray("A;Name_With^Various***Characters")) });
    testTokens("/1.2", { Token(Type::Name, QByteArray("1.2")) });
    testTokens("/$$", { Token(Type::Name, QByteArray("$$")) });
    testTokens("/@MatchedPattern", { Token(Type::Name, QByteArray("@MatchedPattern")) });
    testTokens("/.undefined", { Token(Type::Name, QByteArray(".undefined")) });
    testTokens("/The#20Major#20And#20The#20#23", { Token(Type::Name, QByteArray("The Major And The #")) });
    testTokens("/A#42", { Token(Type::Name, QByteArray("AB")) });
    testTokens("/#20", { Token(Type::Name, QByteArray(" ")) });
    testTokens("/#23#20#23/AB", { Token(Type::Name, QByteArray("# #")), Token(Type::Name, QByteArray("AB")) });

    testTokens("/Name123/Name123", { Token(Type::Name, QByteArray("Name123")), Token(Type::Name, QByteArray("Name123")) });
    testTokens("/VeryLongName/VeryLongName", { Token(Type::Name, QByteArray("VeryLongName")), Token(Type::Name, QByteArray("VeryLongName")) });
    testTokens("/A;Name_With^Various***Characters/A;Name_With^Various***Characters", { Token(Type::Name, QByteArray("A;Name_With^Various***Characters")), Token(Type::Name, QByteArray("A;Name_With^Various***Characters")) });
    testTokens("/1.2/1.2", { Token(Type::Name, QByteArray("1.2")), Token(Type::Name, QByteArray("1.2")) });
    testTokens("/$$/$$", { Token(Type::Name, QByteArray("$$")), Token(Type::Name, QByteArray("$$")) });
    testTokens("/@MatchedPattern/@MatchedPattern", { Token(Type::Name, QByteArray("@MatchedPattern")), Token(Type::Name, QByteArray("@MatchedPattern")) });
    testTokens("/.undefined/.undefined", { Token(Type::Name, QByteArray(".undefined")), Token(Type::Name, QByteArray(".undefined")) });
    testTokens("/The#20Major#20And#20The#20#23/The#20Major#20And#20The#20#23", { Token(Type::Name, QByteArray("The Major And The #")), Token(Type::Name, QByteArray("The Major And The #")) });
    testTokens("/A#42/A#42", { Token(Type::Name, QByteArray("AB")), Token(Type::Name, QByteArray("AB")) });
    testTokens("/#20/#20", { Token(Type::Name, QByteArray(" ")), Token(Type::Name, QByteArray(" ")) });
    testTokens("/#23#20#23/AB/#23#20#23/AB", { Token(Type::Name, QByteArray("# #")), Token(Type::Name, QByteArray("AB")), Token(Type::Name, QByteArray("# #")), Token(Type::Name, QByteArray("AB")) });
}

void LexicalAnalyzerTest::test_bool()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("true", { Token(Type::Boolean, true) });
    testTokens("false", { Token(Type::Boolean, false) });
    testTokens("true false true false", { Token(Type::Boolean, true), Token(Type::Boolean, false), Token(Type::Boolean, true), Token(Type::Boolean, false) });
}

void LexicalAnalyzerTest::test_ad()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("<<", { Token(Type::DictionaryStart) });
    testTokens("%comment\n<<", { Token(Type::DictionaryStart) });
    testTokens(">>", { Token(Type::DictionaryEnd) });
    testTokens("[", { Token(Type::ArrayStart) });
    testTokens("]", { Token(Type::ArrayEnd) });
}

void LexicalAnalyzerTest::test_command()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("command", { Token(Type::Command, QByteArray("command")) });
    testTokens("command1 command2", { Token(Type::Command, QByteArray("command1")), Token(Type::Command, QByteArray("command2")) });
    testTokens("command/Name", { Token(Type::Command, QByteArray("command")), Token(Type::Name, QByteArray("Name")) });
}

void LexicalAnalyzerTest::test_names_and_commands_reference_input()
{
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    const char* stream = "/ /Name /AB#41 /VeryLongNameOfTheObject R true null";
    pdf::PDFLexicalAnalyzer analyzer(stream, stream + strlen(stream));
    analyzer.setNamesAndCommandsReferenceInput();

    auto checkToken = [&analyzer](Type type, const QByteArray& data)
    {
        pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
        QCOMPARE(token.type, type);
        QCOMPARE(token.data.toByteArray(), data);
    };

    checkToken(Type::Name, QByteArray(""));
    checkToken(Type::Name, QByteArray("Name"));
    checkToken(Type::Name, QByteArray("ABA"));
    checkToken(Type::Name, QByteArray("VeryLongNameOfTheObject"));
    checkToken(Type::Command, QByteArray("R"));

    pdf::PDFLexicalAnalyzer::Token trueToken = analyzer.fetch();
    QCOMPARE(trueToken.type, Type::Boolean);
    QCOMPARE(trueToken.data.toBool(), true);

    QCOMPARE(analyzer.fetch().type, Type::Null);
    QCOMPARE(analyzer.fetch().type, Type::EndOfFile);
}

void LexicalAnalyzerTest::test_parser_objects()
{
    pdf::PDFObject object;

    {
        // Names longer than inplace strings must not refer to the parsed data,
        // so the data are overwritten, when the object is parsed.
        QByteArray data("<< /Type /Page /VeryLongKeyOfTheDictionary /VeryLongValueOfTheName /Esc#20aped /N#41me "
                        "/Kids [1 0 R 2 0 R [3 [4.5]] << /A true >> (text) null] /Empty [] /EmptyDictionary << >> / 7 >>");
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        object = parser.getObject();
        data.fill('X');
    }

    QVERIFY(object.isDictionary());
    const pdf::PDFDictionary* dictionary = object.getDictionary();
    QCOMPARE(dictionary->getCount(), size_t(7));
    QCOMPARE(dictionary->getCount(), size_t(7));
    QCOMPARE(dictionary->get("Type").getString(), QByteArray("Page"));
    QCOMPARE(dictionary->get("VeryLongKeyOfTheDictionary").getString(), QByteArray("VeryLongValueOfTheName"));
    QVERIFY(!dictionary->getKey(1).isInplace());
    QCOMPARE(dictionary->get("Esc aped").getString(), QByteArray("NAme"));
    QCOMPARE(dictionary->get("").getInteger(), pdf::PDFInteger(7));

    const pdf::PDFObject& kidsObject = dictionary->get("Kids");
    QVERIFY(kidsObject.isArray());
    const pdf::PDFArray* kids = kidsObject.getArray();
    QCOMPARE(kids->getCount(), size_t(6));
    QCOMPARE(kids->getCount(), size_t(6));
    QCOMPARE(kids->getItem(0).getReference(), pdf::PDFObjectReference(1, 0));
    QCOMPARE(kids->getItem(1).getReference(), pdf::PDFObjectReference(2, 0));

    const pdf::PDFArray* nested = kids->getItem(2).getArray();
    QCOMPARE(nested->getCount(), size_t(2));
    QCOMPARE(nested->getItem(0).getInteger(), pdf::PDFInteger(3));
    QCOMPARE(nested->getItem(1).getArray()->getCount(), size_t(1));
    QCOMPARE(nested->getItem(1).getArray()->getItem(0).getReal(), 4.5);

    QCOMPARE(kids->getItem(3).getDictionary()->get("A").getBool(), true);
    QCOMPARE(kids->getItem(4).getString(), QByteArray("text"));
    QVERIFY(kids->getItem(5).isNull());

    QCOMPARE(dictionary->get("Empty").getArray()->getCount(), size_t(0));
    QVERIFY(dictionary->get("EmptyDictionary").getDictionary()->isEmpty());
}

void LexicalAnalyzerTest::test_parser_scratch_stacks()
{
    auto parse = [](const QByteArray& data, pdf::PDFParsingContext* context)
    {
        pdf::PDFParser parser(data, context, pdf::PDFParser::AllowStreams);
        return parser.getObject();
    };

    // Unfinished array and dictionary - items, which were collected before the
    // exception, must be removed from the scratch stacks.
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse("[1 2 [3 4", nullptr));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse("<< /A [1 2] /B << /C 3", nullptr));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse("[1 << /A 2 3 >>]", nullptr));

    pdf::PDFObject array = parse("[5 6]", nullptr);
    QCOMPARE(array.getArray()->getCount(), size_t(2));
    QCOMPARE(array.getArray()->getItem(0).getInteger(), pdf::PDFInteger(5));

    pdf::PDFObject dictionary = parse("<< /A 1 >>", nullptr);
    QCOMPARE(dictionary.getDictionary()->getCount(), size_t(1));

    // Large array exceeds the inline capacity of the scratch stack
    QByteArray largeArrayData("[");
    for (int i = 0; i < 5000; ++i)
    {
        largeArrayData += QByteArray::number(i) + ' ';
    }
    largeArrayData += "]";

    pdf::PDFObject largeArray = parse(largeArrayData, nullptr);
    QCOMPARE(largeArray.getArray()->getCount(), size_t(5000));
    QCOMPARE(largeArray.getArray()->getItem(4999).getInteger(), pdf::PDFInteger(4999));

    // Nested array and dictionary exceed the inline capacity of the scratch stacks
    // (64 items, 32 entries), while the outer array has its items on the stack, so
    // the stack is moved from the inline buffer to the heap under the outer array.
    QByteArray nestedData("[");
    for (int i = 0; i < 60; ++i)
    {
        nestedData += QByteArray::number(i) + ' ';
    }
    nestedData += "[";
    for (int i = 0; i < 10; ++i)
    {
        nestedData += QByteArray::number(100 + i) + ' ';
    }
    nestedData += "] <<";
    for (int i = 0; i < 40; ++i)
    {
        nestedData += " /K" + QByteArray::number(i) + " [" + QByteArray::number(i) + " << /V " + QByteArray::number(i) + " >>]";
    }
    nestedData += " >> 60]";

    pdf::PDFObject nested = parse(nestedData, nullptr);
    const pdf::PDFArray* nestedItems = nested.getArray();
    QCOMPARE(nestedItems->getCount(), size_t(63));
    for (int i = 0; i < 60; ++i)
    {
        QCOMPARE(nestedItems->getItem(i).getInteger(), pdf::PDFInteger(i));
    }
    const pdf::PDFArray* innerArray = nestedItems->getItem(60).getArray();
    QCOMPARE(innerArray->getCount(), size_t(10));
    QCOMPARE(innerArray->getItem(0).getInteger(), pdf::PDFInteger(100));
    QCOMPARE(innerArray->getItem(9).getInteger(), pdf::PDFInteger(109));
    const pdf::PDFDictionary* innerDictionary = nestedItems->getItem(61).getDictionary();
    QCOMPARE(innerDictionary->getCount(), size_t(40));
    for (int i = 0; i < 40; ++i)
    {
        QCOMPARE(innerDictionary->getKey(i).getString(), "K" + QByteArray::number(i));
        const pdf::PDFArray* value = innerDictionary->getValue(i).getArray();
        QCOMPARE(value->getCount(), size_t(2));
        QCOMPARE(value->getItem(0).getInteger(), pdf::PDFInteger(i));
        QCOMPARE(value->getItem(1).getDictionary()->get("V").getInteger(), pdf::PDFInteger(i));
    }
    QCOMPARE(nestedItems->getItem(62).getInteger(), pdf::PDFInteger(60));

    // Nested parser (length of the stream is an indirect object) has its own scratch
    // stacks, while the outer array has its items on the stack of the outer parser.
    pdf::PDFParsingContext context([&parse](pdf::PDFParsingContext*, pdf::PDFObjectReference reference)
    {
        // If nested array is wrong, stream length is zero and the test fails
        pdf::PDFObject nestedArray = parse("[9 9 [9] << /Nested 9 >>]", nullptr);
        const bool isNestedArrayValid = nestedArray.getArray()->getCount() == 4 && nestedArray.getArray()->getItem(3).getDictionary()->get("Nested").getInteger() == 9;
        return pdf::PDFObject::createInteger(isNestedArrayValid ? reference.objectNumber : 0);
    });

    pdf::PDFObject arrayWithStream = parse("[1 << /Key 2 >> << /Length 3 0 R >>\nstream\nabc\nendstream 4]", &context);
    const pdf::PDFArray* items = arrayWithStream.getArray();
    QCOMPARE(items->getCount(), size_t(4));
    QCOMPARE(items->getItem(0).getInteger(), pdf::PDFInteger(1));
    QCOMPARE(items->getItem(1).getDictionary()->get("Key").getInteger(), pdf::PDFInteger(2));
    QVERIFY(items->getItem(2).isStream());
    QCOMPARE(*items->getItem(2).getStream()->getContent(), QByteArray("abc"));
    QCOMPARE(items->getItem(3).getInteger(), pdf::PDFInteger(4));
}

void LexicalAnalyzerTest::test_dictionary_lookup()
{
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("Page"));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Typ"), pdf::PDFObject::createInteger(1));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Types"), pdf::PDFObject::createInteger(2));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("FourteenCharsK"), pdf::PDFObject::createInteger(15));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("FifteenCharsKey"), pdf::PDFObject::createInteger(16));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString(""), pdf::PDFObject::createInteger(0));

    QVERIFY(dictionary.getKey(3).isInplace());
    QVERIFY(!dictionary.getKey(4).isInplace());

    QCOMPARE(dictionary.get("Type").getString(), QByteArray("Page"));
    QCOMPARE(dictionary.get("Typ").getInteger(), pdf::PDFInteger(1));
    QCOMPARE(dictionary.get("Types").getInteger(), pdf::PDFInteger(2));
    QCOMPARE(dictionary.get("FourteenCharsK").getInteger(), pdf::PDFInteger(15));
    QCOMPARE(dictionary.get("FifteenCharsKey").getInteger(), pdf::PDFInteger(16));
    QCOMPARE(dictionary.get("").getInteger(), pdf::PDFInteger(0));
    QCOMPARE(dictionary.get(QByteArray("Types")).getInteger(), pdf::PDFInteger(2));
    QCOMPARE(dictionary.get(QByteArray("FifteenCharsKey")).getInteger(), pdf::PDFInteger(16));
    QCOMPARE(dictionary.get(pdf::PDFInplaceOrMemoryString("Typ")).getInteger(), pdf::PDFInteger(1));
    QCOMPARE(dictionary.get(pdf::PDFInplaceOrMemoryString("FifteenCharsKey")).getInteger(), pdf::PDFInteger(16));

    QVERIFY(dictionary.get("Ty").isNull());
    QVERIFY(dictionary.get("FourteenCharsX").isNull());
    QVERIFY(dictionary.get("FifteenCharsKeY").isNull());
    QVERIFY(dictionary.get(QByteArray("Missing")).isNull());
    QVERIFY(dictionary.hasKey("Typ"));
    QVERIFY(!dictionary.hasKey("T"));
    QVERIFY(dictionary.hasKey(QByteArray("FifteenCharsKey")));

    dictionary.setEntry(pdf::PDFInplaceOrMemoryString("Typ"), pdf::PDFObject::createInteger(3));
    dictionary.setEntry(pdf::PDFInplaceOrMemoryString("FifteenCharsKey"), pdf::PDFObject::createInteger(17));
    dictionary.setEntry(pdf::PDFInplaceOrMemoryString("New"), pdf::PDFObject::createInteger(4));
    QCOMPARE(dictionary.getCount(), size_t(7));
    QCOMPARE(dictionary.get("Typ").getInteger(), pdf::PDFInteger(3));
    QCOMPARE(dictionary.get("FifteenCharsKey").getInteger(), pdf::PDFInteger(17));
    QCOMPARE(dictionary.get("New").getInteger(), pdf::PDFInteger(4));

    dictionary.removeEntry("Type");
    dictionary.removeEntry("FifteenCharsKey");
    dictionary.removeEntry("Missing");
    QCOMPARE(dictionary.getCount(), size_t(5));
    QVERIFY(!dictionary.hasKey("Type"));
    QVERIFY(!dictionary.hasKey("FifteenCharsKey"));
    QCOMPARE(dictionary.get("Types").getInteger(), pdf::PDFInteger(2));

    // Comparison of inplace strings
    QVERIFY(pdf::PDFObject::createName("Abc") == pdf::PDFObject::createName(QByteArray("Abc")));
    QVERIFY(pdf::PDFObject::createName("Abc") != pdf::PDFObject::createName("Abd"));
    QVERIFY(pdf::PDFObject::createName("Abc") != pdf::PDFObject::createName("Ab"));
    QVERIFY(pdf::PDFObject::createName("Abc") != pdf::PDFObject::createString("Abc"));
    QVERIFY(pdf::PDFObject::createName("") == pdf::PDFObject::createName(QByteArray()));
    QVERIFY(pdf::PDFObject::createString("FifteenCharsKey") == pdf::PDFObject::createString("FifteenCharsKey"));
    QVERIFY(pdf::PDFObject::createString("FifteenCharsKey") != pdf::PDFObject::createString("FifteenCharsKeY"));
}

void LexicalAnalyzerTest::test_invalid_input()
{
    QByteArray bigNumber(500, '0');
    bigNumber.front() = '1';
    bigNumber.back() = 0;

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("(\\)"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 +4+5"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 +-5"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 -+5"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 4.5.6"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 -"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 +"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 + 45"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream(bigNumber.constData()));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("/#Q1FF"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("/#1QFF"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("/# "));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("<A bad hexadecimal string>"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("<1FA3"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("<1FA"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("> albatros"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream(")"));
}

void LexicalAnalyzerTest::test_header_regexp()
{
    std::regex regex(pdf::PDF_FILE_HEADER_REGEXP);

    for (const char* string : { "%PDF-1.4", "   %PDF-1.4abs", "%PDF-1.4", "%test %PDF %PDF-1.4", "%!PS-Adobe-3.0 PDF-1.4"})
    {
        std::cmatch cmatch;
        const bool matched = std::regex_search(string, string + strlen(string), cmatch, regex);
        QVERIFY(matched);

        if (matched)
        {
            QVERIFY(cmatch.size() == 3);
            QVERIFY(cmatch[1].matched || cmatch[2].matched);
        }
    }
}

void LexicalAnalyzerTest::test_parser_nesting()
{
    // Each array or dictionary inside of another one takes a part of the stack of the reading thread:
    // a deep object is an error of the object, a small hostile file does not end the application
    const auto parse = [](const QByteArray& data)
    {
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        return parser.getObject();
    };
    const auto isRefused = [&parse](const QByteArray& data)
    {
        try
        {
            parse(data);
            return false;
        }
        catch (const pdf::PDFException&)
        {
            return true;
        }
    };

    constexpr int LIMIT = pdf::PDFParser::MAXIMUM_NESTING;
    pdf::PDFObject object = parse(QByteArray("[").repeated(LIMIT) + "7" + QByteArray("]").repeated(LIMIT));
    for (int i = 0; i < LIMIT; ++i)
    {
        QVERIFY(object.isArray());
        QCOMPARE(object.getArray()->getCount(), size_t(1));
        const pdf::PDFObject item = object.getArray()->getItem(0);
        object = item;
    }
    QCOMPARE(object.getInteger(), pdf::PDFInteger(7));

    // Two siblings at the limit: the depth goes down again
    const QByteArray deep = QByteArray("[").repeated(LIMIT - 1) + QByteArray("]").repeated(LIMIT - 1);
    QVERIFY(!isRefused("[ " + deep + " " + deep + " ]"));

    QVERIFY(isRefused(QByteArray("[").repeated(LIMIT + 1) + QByteArray("]").repeated(LIMIT + 1)));
    QVERIFY(isRefused(QByteArray("<</a").repeated(LIMIT + 1) + " 1" + QByteArray(">>").repeated(LIMIT + 1)));
    QVERIFY(!isRefused(QByteArray("<</a").repeated(LIMIT) + " 1" + QByteArray(">>").repeated(LIMIT)));
    QVERIFY(isRefused(QByteArray("[<</a").repeated(LIMIT / 2 + 1)));

    // Far behind the limit, as in a file of a few megabytes
    QVERIFY(isRefused(QByteArray("[").repeated(4 * 1024 * 1024)));
    QVERIFY(isRefused(QByteArray("<</a").repeated(1024 * 1024)));
}

void LexicalAnalyzerTest::test_flat_map()
{
    using Map = pdf::PDFFlatMap<int, 2>;

    struct Item
    {
        int order;
        int number;
        bool erase;

        bool operator<(const Item& other) const { return order < other.order; }
    };

    for (int count = 1; count < 5; ++count)
    {
        std::vector<Item> items;
        items.reserve(2 * count);

        int order = 0;
        for (int i = 0; i < count; ++i)
        {
            items.emplace_back(Item{order++, i, false});
            items.emplace_back(Item{order++, i, true});
        }

        do
        {
            std::set<int> testSet;
            Map testFlatMap;

            for (const Item& item : items)
            {
                if (!item.erase)
                {
                    testSet.insert(item.number);
                    testFlatMap.insert(item.number);
                }
                else
                {
                    testSet.erase(item.number);
                    testFlatMap.erase(item.number);
                }

                QCOMPARE(testSet.size(), testFlatMap.size());
                QCOMPARE(testSet.empty(), testFlatMap.empty());

                for (const int testInteger : testSet)
                {
                    QVERIFY(testFlatMap.search(testInteger));
                }
            }

        } while (std::next_permutation(items.begin(), items.end()));
    }
}

void LexicalAnalyzerTest::test_integer_range_iterator()
{
    // The operations of a random access iterator (C++20, [random.access.iterators]), which the parallel algorithms of
    // the standard libraries may use; nothing in the code of PDF4QT calls all of them
    const pdf::PDFIntegerRange<int> range(3, 10);
    const auto begin = range.begin();
    const auto end = range.end();

    QCOMPARE(end - begin, std::ptrdiff_t(7));
    QCOMPARE(*(2 + begin), 5);
    QVERIFY(2 + begin == begin + 2);
    QCOMPARE(*(end - 1), 9);
    QCOMPARE(begin[4], 7);
    QVERIFY(begin < end && end > begin && begin <= begin && end >= end);
}

void LexicalAnalyzerTest::test_lzw_filter()
{
    // This example is from PDF 1.7 Reference
    QByteArray byteArray = QByteArray::fromHex("800B6050220C0C8501");
    pdf::PDFLzwDecodeFilter filter;
    QByteArray decoded = filter.apply(byteArray, [](const pdf::PDFObject& object) -> const pdf::PDFObject& { return object; }, pdf::PDFObject(), nullptr);
    QByteArray valid = "-----A---B";

    QCOMPARE(decoded, valid);
}

void LexicalAnalyzerTest::test_flate_filter_truncated()
{
    QByteArray valid = "Sample text, which is compressed by flate method, and then truncated.";
    QByteArray compressed = pdf::PDFFlateDecodeFilter::compress(valid);

    // Truncate the Adler-32 checksum (last 4 bytes of the zlib stream). Some
    // producers write streams without the checksum, we must tolerate this.
    QByteArray truncated = compressed.left(compressed.size() - 4);

    pdf::PDFFlateDecodeFilter filter;
    auto objectFetcher = [](const pdf::PDFObject& object) -> const pdf::PDFObject& { return object; };

    QByteArray decodedComplete = filter.apply(compressed, objectFetcher, pdf::PDFObject(), nullptr);
    QCOMPARE(decodedComplete, valid);

    QByteArray decodedTruncated = filter.apply(truncated, objectFetcher, pdf::PDFObject(), nullptr);
    QCOMPARE(decodedTruncated, valid);
}

void LexicalAnalyzerTest::test_sampled_function()
{
    {
        // Positions in stream: f(0, 0) =    0  =   0   = 0.00
        //                      f(1, 0) = \377  = 255   = 1.00
        //                      f(0, 1) = \200  = 128   = 0.50
        //                      f(1, 1) = \300  = 192   = 0.75

        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);

        auto apply = [&function](pdf::PDFReal x, pdf::PDFReal y) -> pdf::PDFReal
        {
            pdf::PDFReal values[2] = {x, y};
            pdf::PDFReal output = -1.0;
            function->apply(values, values + std::size(values), &output, &output + 1);
            return output;
        };

        auto bilinear = [](pdf::PDFReal x, pdf::PDFReal y)
        {
            // See https://en.wikipedia.org/wiki/Bilinear_interpolation - formulas are taken from here.
            // We are interpolating on unit square.
            const pdf::PDFReal f00 = 0.00;
            const pdf::PDFReal f10 = 1.00;
            const pdf::PDFReal f01 = 0.50;
            const pdf::PDFReal f11 = 0.75;

            const pdf::PDFReal a00 = f00;
            const pdf::PDFReal a10 = f10 - f00;
            const pdf::PDFReal a01 = f01 - f00;
            const pdf::PDFReal a11 = f11 + f00 - f10 - f01;

            return a00 + a10 * x + a01 * y + a11 * x * y;
        };

        auto compare = [](pdf::PDFReal x, pdf::PDFReal y)
        {
            // We are using 8 bits, so we need 2-digit accuracy
            return std::abs(x - y) < 0.01;
        };

        QVERIFY(compare(apply(0.0, 0.0), 0.00));
        QVERIFY(compare(apply(1.0, 0.0), 1.00));
        QVERIFY(compare(apply(0.0, 1.0), 0.50));
        QVERIFY(compare(apply(1.0, 1.0), 0.75));

        for (pdf::PDFReal x = 0.0; x <= 1.0; x += 0.01)
        {
            for (pdf::PDFReal y = 0.0; y <= 1.0; y += 0.01)
            {
                const pdf::PDFReal actual = apply(x, y);
                const pdf::PDFReal expected = bilinear(x, y);
                QVERIFY(compare(actual, expected));
            }
        }
    }

    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 2 "
                            " >> "
                            " stream\n\377\000 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        auto apply = [&function](pdf::PDFReal x) -> pdf::PDFReal
        {
            pdf::PDFReal output = -1.0;
            function->apply(&x, &x + 1, &output, &output + 1);
            return output;
        };

        auto compare = [&apply](pdf::PDFReal x)
        {
            const pdf::PDFReal actual = apply(x);
            const pdf::PDFReal expected = 1.0 - x;
            return qFuzzyCompare(actual, expected);
        };

        for (pdf::PDFReal x = 0.0; x <= 1.0; x += 0.01)
        {
            QVERIFY(compare(x));
        }

        QVERIFY(qFuzzyCompare(apply(-1.0), 1.0));
        QVERIFY(qFuzzyCompare(apply(2.0), 0.0));
    }

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 2 "
                            " >> "
                            " stream\n\000\377 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample -5 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /Encode [ 1 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Decode [ 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });
}

void LexicalAnalyzerTest::test_exponential_function()
{
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ 0 2 ] "
                          "     /N 1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected = qBound(0.0, value, 2.0);

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ 0 4 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected = std::pow(qBound(0.0, value, 2.0), 2.0);

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ -4 4 ] "
                          "     /C0 [ 1.0 ] "
                          "     /C1 [ 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected = qBound(-4.0, 1.0 - std::pow(qBound(0.0, value, 2.0), 2.0), 4.0);

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ 0 4 -4 4 ] "
                          "     /C0 [ 0.0 1.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected1 = std::pow(qBound(0.0, value, 2.0), 2.0);
            const double expected2 = qBound(-4.0, 1.0 - std::pow(qBound(0.0, value, 2.0), 2.0), 4.0);

            double actual[2] = { };
            QVERIFY(function->apply(&value, &value + 1, actual, actual + std::size(actual)));
            QVERIFY(qFuzzyCompare(expected1, actual[0]));
            QVERIFY(qFuzzyCompare(expected2, actual[1]));
        }
    }

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 ] "
                          "     /Range [ 0 2 ] "
                          "     /N 1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ -1 2 ] "
                          "     /N -1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /N -1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ -1 2 ] "
                          "     /N 3.4 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 2 0] "
                          "     /Range [ 0 4 -4 4 ] "
                          "     /C0 [ 0.0 1.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                                      " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /C0 [ 0.0 1.0 3.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /C0 [ 0.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain /Something "
                          "     /C0 [ 0.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });
}

void LexicalAnalyzerTest::test_stitching_function()
{
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double clampedValue = qBound(0.0, value, 1.0);
            const double expected = clampedValue < 0.5 ? clampedValue : clampedValue * clampedValue;

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
                });
}

void LexicalAnalyzerTest::test_postscript_function()
{
    auto makeStream = [](pdf::PDFReal xMin, pdf::PDFReal xMax, pdf::PDFReal yMin, pdf::PDFReal yMax, const char* stream) -> QByteArray
    {
        QByteArray result;
        QDataStream dataStream(&result, QIODevice::WriteOnly);

        QByteArray dictionaryData = (QString(" << /FunctionType 4 ") +
                                    QString(" /Domain [ %1 %2 ] ").arg(xMin).arg(xMax) +
                                    QString(" /Range [ %1 %2 ] ").arg(yMin).arg(yMax) +
                                    QString(" /Length %1 ").arg(std::strlen(stream)) +
                                    QString(">> stream\n")).toLocal8Bit();
        QByteArray remainder = " endstream";

        dataStream.writeRawData(dictionaryData.constBegin(), dictionaryData.size());
        dataStream.writeRawData(stream, int(std::strlen(stream)));
        dataStream.writeRawData(remainder, remainder.size());
        return result;
    };

    auto test01 = [&](const char* program, auto verifyFunction)
    {
        QByteArray data = makeStream(0, 1, 0, 1, program);

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double clampedValue = qBound(0.0, value, 1.0);
            const double expected = verifyFunction(clampedValue);

            double actual = 0.0;
            pdf::PDFFunction::FunctionResult functionResult = function->apply(&value, &value + 1, &actual, &actual + 1);

            if (!functionResult)
            {
                qInfo() << qPrintable(QString("Program: %1").arg(QString::fromLatin1(program)));
                qInfo() << qPrintable(QString("Program execution failed: %1").arg(functionResult.errorMessage));
                QVERIFY(false);
            }
            else
            {
                bool isSame = std::abs(expected - actual) < 1e-10;
                if (!isSame)
                {
                    qInfo() << qPrintable(QString("Program: %1").arg(QString::fromLatin1(program)));
                    qInfo() << qPrintable(QString("    Expected: %1, Actual: %2, input value was: %3").arg(expected).arg(actual).arg(value));
                }

                QVERIFY(isSame);
            }
        }
    };

    test01("dup mul", [](double x) { return x * x; });
    test01("1.0 exch sub", [](double x) { return 1.0 - x; });
    test01("dup add", [](double x) { return qBound(0.0, x + x, 1.0); });
    test01("dup 1.0 add div", [](double x) { return x / (1.0 + x); });
    test01("100.0 mul cvi 10 idiv cvr 10.0 div", [](double x) { return static_cast<double>(static_cast<int>(x * 100.0) / 10) / 10.0; });
    test01("100.0 mul cvi 2 mod cvr 0.5 mul", [](double x) { return (static_cast<int>(x * 100.0) % 2) * 0.5; });
    test01("neg 1.0 exch add", [](double x) { return 1.0 - x; });
    test01("neg 0.5 add abs", [](double x) { return std::abs(0.5 - x); });
    test01("10.0 mul ceiling 10.0 div", [](double x) { return std::ceil(10.0 * x) / 10.0; });
    test01("10.0 mul floor 10.0 div", [](double x) { return std::floor(10.0 * x) / 10.0; });
    test01("10.0 mul round 10.0 div", [](double x) { return std::round(10.0 * x) / 10.0; });
    test01("10.0 mul truncate 10.0 div", [](double x) { return std::trunc(10.0 * x) / 10.0; });
    test01("sqrt", [](double x) { return std::sqrt(x); });
    test01("360.0 mul sin 2 div 0.5 add", [](double x) { return std::sin(qDegreesToRadians(360.0 * x)) / 2.0 + 0.5; });
    test01("360.0 mul cos 2 div 0.5 add", [](double x) { return std::cos(qDegreesToRadians(360.0 * x)) / 2.0 + 0.5; });
    test01("0.2 atan 360.0 div", [](double x) { return qBound(0.0, qRadiansToDegrees(qAtan2(x, 0.2)) / 360.0, 1.0); });
    test01("0.5 exp", [](double x) { return std::sqrt(x); });
    test01("2 exp", [](double x) { return x * x; });
    test01("1 add ln", [](double x) { return std::log(1 + x); });
    test01("1 add log", [](double x) { return std::log10(1 + x); });
    test01("dup 0.5 gt { 1.0 exch sub } if", [](double x) { return (x > 0.5) ? (1.0 - x) : x; });
    test01("dup 0.5 gt { 1.0 exch sub } { 2.0 mul } ifelse", [](double x) { return (x > 0.5) ? (1.0 - x) : (2.0 * x); });
    test01("0.0 eq { 1.0 } { 0.0 } ifelse", [](double x) { return (x == 0.0) ? 1.0 : 0.0; });
    test01("0.0 ne { 1.0 } { 0.0 } ifelse", [](double x) { return (x != 0.0) ? 1.0 : 0.0; });
    test01("0.5 ge { 1.0 } { 0.0 } ifelse", [](double x) { return (x >= 0.5) ? 1.0 : 0.0; });
    test01("0.5 gt { 1.0 } { 0.0 } ifelse", [](double x) { return (x > 0.5) ? 1.0 : 0.0; });
    test01("0.5 le { 1.0 } { 0.0 } ifelse", [](double x) { return (x <= 0.5) ? 1.0 : 0.0; });
    test01("0.5 lt { 1.0 } { 0.0 } ifelse", [](double x) { return (x < 0.5) ? 1.0 : 0.0; });
    test01("dup 0.25 gt exch 0.75 lt and { 1.0 } { 0.0 } ifelse", [](double x) { return (x > 0.25 && x < 0.75) ? 1.0 : 0.0; });
    test01("dup 0.25 le exch 0.75 ge or { 1.0 } { 0.0 } ifelse", [](double x) { return !(x > 0.25 && x < 0.75) ? 1.0 : 0.0; });
    test01("pop true false xor { 1.0 } { 0.0 } ifelse", [](double) { return 1.0; });
    test01("pop true false xor not { 0.0 } { 1.0 } ifelse", [](double) { return 1.0; });
    test01("1 2 bitshift cvr div", [](double x) { return x / 4.0; });
    test01("16 -2 bitshift cvr div", [](double x) { return x / 4.0; });
    test01("pop 4 3 2 1   3 1 roll 2 eq { 3 eq { 1 eq { 4 eq { 1.0 } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse", [](double) { return 1.0; }); // we should have 4 1 3 2
    test01("pop 4 3 2 1   3 -1 roll 3 eq { 1 eq { 2 eq { 4 eq { 1.0 } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse", [](double) { return 1.0; }); // we should have 4 2 1 3
    test01("2.0 2 copy div 3 1 roll exp add", [](double x) { return qBound(0.0, 0.5 * x + std::pow(x, 2.0), 1.0); });
    test01("2.0 1 index exch div exch pop", [](double x) { return x / 2.0; });

    // More operands than those kept without an allocation: the order of 40 numbers after a roll, each one has another weight in the result
    QByteArray numbers;
    for (int i = 0; i < 40; ++i)
    {
        numbers += " " + QByteArray::number(i);
    }
    for (const int count : { 40, 33 })
    {
        for (const int shift : { 7, -7, 0, 32, -32, 40, -73 })
        {
            // The number at the position i goes to the position i + shift, from the last one again to the first one
            std::array<double, 40> order = { };
            for (int i = 0; i < 40; ++i)
            {
                const int first = 40 - count;
                order[size_t(i < first ? i : first + ((i - first + shift) % count + count) % count)] = i;
            }
            double expected = order.back();
            for (size_t i = order.size() - 1; i > 0; --i)
            {
                expected = 0.9 * expected + order[i - 1];
            }
            test01("pop" + numbers + " " + QByteArray::number(count) + " " + QByteArray::number(shift) + " roll" + QByteArray(" 0.9 mul add").repeated(39) + " 1000 div", [expected](double) { return expected / 1000.0; });
        }
    }

    // Twenty nested blocks
    test01("0 exch " + QByteArray("true { ").repeated(20) + "0.5 mul" + QByteArray(" exch 0.02 add exch } if").repeated(20) + " add", [](double x) { return 0.5 * x + 0.4; });
}

void LexicalAnalyzerTest::test_jbig2_arithmetic_decoder()
{
    std::vector<uint8_t> compressed = { 0x84, 0xC7, 0x3B, 0xFC, 0xE1, 0xA1, 0x43, 0x04, 0x02, 0x20, 0x00, 0x00, 0x41, 0x0D, 0xBB, 0x86, 0xF4, 0x31, 0x7F, 0xFF, 0x88, 0xFF, 0x37, 0x47, 0x1A, 0xDB, 0x6A, 0xDF, 0xFF, 0xAC };
    std::vector<uint8_t> decompressed = { 0x00, 0x02, 0x00, 0x51, 0x00, 0x00, 0x00, 0xC0, 0x03, 0x52, 0x87, 0x2A, 0xAA, 0xAA, 0xAA, 0xAA, 0x82, 0xC0, 0x20, 0x00, 0xFC, 0xD7, 0x9E, 0xF6, 0xBF, 0x7F, 0xED, 0x90, 0x4F, 0x46, 0xA3, 0xBF };

    QByteArray input;
    input.append(reinterpret_cast<char*>(compressed.data()), static_cast<int>(compressed.size()));

    pdf::PDFBitReader reader(&input, 1);
    pdf::PDFJBIG2ArithmeticDecoder decoder(&reader);
    decoder.initialize();

    pdf::PDFJBIG2ArithmeticDecoderState state;
    state.reset(1);
    std::vector<uint8_t> decompressedByAD;
    decompressedByAD.reserve(decompressed.size());
/*
    for (size_t i = 0; i < decompressed.size() * 8; ++i)
    {
        uint32_t Qe = state.getQe(0);
        uint8_t MPS = state.getMPS(0);
        qDebug() << (i - 1) << ", Qe = " << qPrintable(QString("0x%1").arg(Qe, 8, 16, QChar(' '))) << ", MPS = " << MPS <<
                    ", A = " << qPrintable(QString("0x%1").arg(decoder.getRegisterA(), 8, 16, QChar(' '))) << ", CT = " << decoder.getRegisterCT() <<
                    ", C = " <<  qPrintable(QString("0x%1").arg(decoder.getRegisterC(), 8, 16, QChar(' '))) ;
        decoder.readBit(0, &state);
    }

    reader.seek(0);
    state.reset(1);
    decoder.initialize();*/

    for (size_t i = 0; i < decompressed.size(); ++i)
    {
        decompressedByAD.push_back(decoder.readByte(0, &state));
    }

    QVERIFY(decompressed == decompressedByAD);
}

void LexicalAnalyzerTest::scanWholeStream(const char* stream)
{
    pdf::PDFLexicalAnalyzer analyzer(stream, stream + strlen(stream));

    // Scan whole stream
    while (!analyzer.isAtEnd())
    {
        analyzer.fetch();
    }
}

void LexicalAnalyzerTest::testTokens(const char* stream, const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens)
{
    pdf::PDFLexicalAnalyzer analyzer(stream, stream + strlen(stream));

    std::vector<pdf::PDFLexicalAnalyzer::Token> scanned;
    scanned.reserve(tokens.size());

    // Scan whole stream
    while (!analyzer.isAtEnd())
    {
        scanned.emplace_back(analyzer.fetch());
    }

    QVERIFY(scanned.size() == tokens.size());

    for (size_t i = 0; i < scanned.size(); ++i)
    {
        const pdf::PDFLexicalAnalyzer::Token& scannedItem = scanned[i];
        const pdf::PDFLexicalAnalyzer::Token& tokenItem = tokens[i];

        if (scannedItem == tokenItem)
        {
            continue;
        }

        if (scannedItem.type == tokenItem.type && scannedItem.type == pdf::PDFLexicalAnalyzer::TokenType::Real)
        {
            if (qFuzzyCompare(scannedItem.data.toDouble(), tokenItem.data.toDouble()))
            {
                continue;
            }
        }

        // Now, compare scanned tokens
        QString actual = getStringFromTokens({ scannedItem });
        QString expected = getStringFromTokens({ tokenItem });
        QVERIFY2(scannedItem == tokenItem, qPrintable(QString("stream: %1, actual = %2, expected = %3").arg(QString(stream), actual, expected)));
    }
}

QString LexicalAnalyzerTest::getStringFromTokens(const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens)
{
    QStringList stringTokens;

    QMetaEnum metaEnum = QMetaEnum::fromType<pdf::PDFLexicalAnalyzer::TokenType>();
    Q_ASSERT(metaEnum.isValid());

    for (const pdf::PDFLexicalAnalyzer::Token& token : tokens)
    {
        QString tokenTypeAsString = metaEnum.valueToKey(static_cast<int>(token.type));

        if (!token.data.isValid())
        {
            stringTokens << tokenTypeAsString;
        }
        else if (token.data.typeId() == QMetaType::Double)
        {
            const double value = token.data.toDouble();
            stringTokens << QString("%1(%2)").arg(tokenTypeAsString, QString::number(value));
        }
        else
        {
            stringTokens << QString("%1(%2)").arg(tokenTypeAsString, token.data.toString());
        }
    }

    return QString("{ %1 }").arg(stringTokens.join(", "));
}

#ifdef PDF4QT_COMPILER_MSVC
#pragma warning(pop)
#endif

QTEST_APPLESS_MAIN(LexicalAnalyzerTest)

#include "tst_lexicalanalyzertest.moc"
