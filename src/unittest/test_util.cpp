#include <util.h>
#include <pywrapper.h>

#include <alarm.h>
#include <dbCommon.h>
#include <epicsTime.h>
#include <epicsUnitTest.h>
#include <testMain.h>

#include <algorithm>
#include <map>
#include <string>

struct TestEscape {
    static void newLine()
    {
        testOk1(Util::escape("new\nline") == "new\\nline");
        testOk1(Util::escape("one\ntwo\nthree") == "one\\ntwo\\nthree");
    }

    static void singleQuote()
    {
        testOk1(Util::escape("single ' quote") == "single \\' quote");
        testOk1(Util::escape("embedded 'string'") == "embedded \\'string\\'");
        testOk1(Util::escape("h'ello") == "h\\'ello");
    }
};

struct TestJoin {
    static void simple()
    {
        testOk1(Util::join({"Hello","World","!"}, " ") == "Hello World !");
        testOk1(Util::join({"a","b","c"}, "") == "abc");
        testOk1(Util::join({"a","b","c"}, "__") == "a__b__c");
    }
};

struct TestReplace {
    static void basic()
    {
        testOk1(Util::replaceMacro("test string %VAL%", "%VAL%", "hello") == "test string hello");
        testOk1(Util::replaceMacro("%VAL%", "%VAL%", "hello") == "hello");
        testOk1(Util::replaceMacro("'%VAL%'", "%VAL%", "hello") == "'hello'");
    }

    static void multipleInstances()
    {
        testOk1(Util::replaceMacro("%VAL% %VAL%", "%VAL%", "hello") == "hello hello");
        testOk1(Util::replaceMacro("%VAL%,%VAL%", "%VAL%", "hello") == "hello,hello");
        testOk1(Util::replaceMacro("%VAL%/%VAL%/%VAL%", "%VAL%", "hello") == "hello/hello/hello");
    }

    static void singleChar()
    {
        testOk1(Util::replaceMacro("A", "A", "B") == "B");
        testOk1(Util::replaceMacro("AAA", "A", "B") == "AAA");
        testOk1(Util::replaceMacro("ABA", "B", "C") == "ABA");
    }

    static void injectDelimiter()
    {
        testOk1(Util::replaceMacro("%VAL% VAL", "VAL", "hello") == "hello hello");
        testOk1(Util::replaceMacro("%VAL%,VAL", "VAL", "hello") == "hello,hello");
        testOk1(Util::replaceMacro("This is a test: VAL", "VAL", "hello") == "This is a test: hello");
        testOk1(Util::replaceMacro("This is a test: %VAL%", "VAL", "hello") == "This is a test: hello");
        testOk1(Util::replaceMacro("This is a test: %VAL", "VAL", "hello") == "This is a test: %hello");
    }

    static int _countInVector(const std::vector<std::string>& v, const std::string& token) {
        return std::count(v.begin(), v.end(), token);
    }

    static void inTheMiddleOfText()
    {
        testOk1(Util::replaceMacro("ThisIs VAL test", "VAL", "Hello") == "ThisIs Hello test");
        testOk1(Util::replaceMacro("ThisIsVALtest", "VAL", "Hello") == "ThisIsVALtest");
        testOk1(Util::replaceMacro("ThisIs%VAL%test", "VAL", "Hello") == "ThisIsHellotest");
        testOk1(Util::replaceMacro("Hello%A%", "A", "ValA") == "HelloValA");
        testOk1(Util::getMacros("NAME").size() == 1);
        testOk1(Util::getMacros("    NAME").size() == 1);
        testOk1(Util::getMacros("NAME\t").size() == 1);
        testOk1(Util::getMacros("a,NAME").size() == 1);
        testOk1(Util::getMacros("NAME a").size() == 1);
        testOk1(Util::getMacros("Name").size() == 0);
        testOk1(Util::getMacros("name").size() == 0);
        testOk1(Util::getMacros("NAMEA").size() == 0);
        testOk1(Util::getMacros("aVAL").size() == 0);
        testOk1(Util::getMacros("VALa").size() == 0);
        testOk1(Util::getMacros("...NAMEa").size() == 0);
        testOk1(Util::getMacros("...aNAME!").size() == 0);
        testOk1(Util::getMacros("function(NAME)").size() == 1);
        testOk1(Util::getMacros("function(NAME,A)").size() == 2);
        testOk1(_countInVector(Util::getMacros("function(NAME,A)"), "NAME") == 1);
        testOk1(_countInVector(Util::getMacros("function(NAME,A)"), "A") == 1);
        testOk1(_countInVector(Util::getMacros("function(NAME,A,A)"), "A") == 2);

        testOk1(Util::getMacros("%NAME%").size() == 1);
        testOk1(Util::getMacros("a%NAME%").size() == 1);
        testOk1(Util::getMacros("%NAME%a").size() == 1);
        testOk1(Util::getMacros("%Name%").size() == 0);
        testOk1(Util::getMacros("%name%").size() == 0);
        testOk1(Util::getMacros("%NAMEA%").size() == 0);
        testOk1(Util::getMacros("...%NAME%a").size() == 1);

        testOk1(Util::getMacros("%VAL%%A%").size() == 2);
        testOk1(Util::getMacros("%VAL%A%").size() == 2); // %VAL%, A and a leftover %
        testOk1(Util::getMacros("VAL%A%").size() == 2);
    }

    static void pythonStrings()
    {
        // Plain strings: bare macro names inside quotes should not be matched or replaced
        testOk1(Util::getMacros("print('this is a string with VAL')").empty());
        testOk1(Util::replaceMacro("print('this is a string with VAL')", "VAL", "pydevVAL") == "print('this is a string with VAL')");
        testOk1(Util::replaceMacro("print(\"VAL\")", "VAL", "pydevVAL") == "print(\"VAL\")");
        testOk1(Util::replaceMacro("'''VAL''' + VAL", "VAL", "pydevVAL") == "'''VAL''' + pydevVAL");
        testOk1(Util::replaceMacro("\"\"\"VAL\"\"\" + VAL", "VAL", "pydevVAL") == "\"\"\"VAL\"\"\" + pydevVAL");
        testOk1(Util::replaceMacro("'escaped \\' VAL\\\\' + VAL", "VAL", "pydevVAL") == "'escaped \\' VAL\\\\' + pydevVAL");
        testOk1(Util::replaceMacro("r'raw VAL' + VAL", "VAL", "pydevVAL") == "r'raw VAL' + pydevVAL");

        // Dict literal: key 'VAL' untouched, value VAL replaced
        testOk1(Util::getMacros("{'VAL': VAL + 1, 'TIME': 1}").size() == 1);
        testOk1(Util::replaceMacro("{'VAL': VAL + 1, 'TIME': 1}", "VAL", "pydevVAL") == "{'VAL': pydevVAL + 1, 'TIME': 1}");

        // f-strings: replace inside {}, ignore outside {} and in {{}} or nested strings
        testOk1(Util::getMacros("f'This should print {VAL}'").size() == 1);
        testOk1(Util::replaceMacro("f'This should print {VAL}'", "VAL", "pydevVAL") == "f'This should print {pydevVAL}'");
        testOk1(Util::replaceMacro("F\"VAL is {VAL:.2f}\"", "VAL", "pydevVAL") == "F\"VAL is {pydevVAL:.2f}\"");
        testOk1(Util::replaceMacro("rf'{{VAL}} and {VAL}'", "VAL", "pydevVAL") == "rf'{{VAL}} and {pydevVAL}'");
        testOk1(Util::replaceMacro("f\"{{VAL}} and { {'VAL': VAL} }\"", "VAL", "pydevVAL") == "f\"{{VAL}} and { {'VAL': pydevVAL} }\"");
    }

    static void edgeCases()
    {
        // Empty strings and quotes inside opposite quotes
        testOk1(Util::replaceMacro("'' + VAL", "VAL", "pydevVAL") == "'' + pydevVAL");
        testOk1(Util::replaceMacro("\"\" + VAL", "VAL", "pydevVAL") == "\"\" + pydevVAL");
        testOk1(Util::replaceMacro("\"it's VAL\" + VAL", "VAL", "pydevVAL") == "\"it's VAL\" + pydevVAL");
        testOk1(Util::replaceMacro("'say \"VAL\"' + VAL", "VAL", "pydevVAL") == "'say \"VAL\"' + pydevVAL");

        // Comments: # outside strings is a comment, # inside strings is literal
        testOk1(Util::replaceMacro("# VAL in comment\nVAL", "VAL", "pydevVAL") == "# VAL in comment\npydevVAL");
        testOk1(Util::replaceMacro("'# not a comment' + VAL", "VAL", "pydevVAL") == "'# not a comment' + pydevVAL");
        testOk1(Util::getMacros("# VAL\nNAME").size() == 1);

        // Real pydevtest.db patterns
        testOk1(Util::replaceMacro("print(f'NAME: val={VAL}')", "NAME", "pydevNAME") == "print(f'NAME: val={VAL}')");
        testOk1(Util::replaceMacro("print(f'NAME: val={VAL}')", "VAL", "pydevVAL") == "print(f'NAME: val={pydevVAL}')");
        testOk1(Util::replaceMacro("[v.upper() for v in %VAL%]", "VAL", "pydevVAL") == "[v.upper() for v in pydevVAL]");
        testOk1(Util::replaceMacro("ThisIsRecord%VAL%", "VAL", "pydevVAL") == "ThisIsRecordpydevVAL");

        // f-string conversions, nested lookups, and escaped braces
        testOk1(Util::replaceMacro("f'{VAL!r}'", "VAL", "pydevVAL") == "f'{pydevVAL!r}'");
        testOk1(Util::replaceMacro("f\"{d['VAL'] + VAL}\"", "VAL", "pydevVAL") == "f\"{d['VAL'] + pydevVAL}\"");
        testOk1(Util::replaceMacro("f'}} {VAL} {{'", "VAL", "pydevVAL") == "f'}} {pydevVAL} {{'");

        // Sequential multi-macro replacement
        std::string s = "func(VAL, 'VAL', A, \"A\", B)";
        s = Util::replaceMacro(s, "VAL", "pydevVAL");
        s = Util::replaceMacro(s, "A", "pydevA");
        s = Util::replaceMacro(s, "B", "pydevB");
        testOk1(s == "func(pydevVAL, 'VAL', pydevA, \"A\", pydevB)");

        // Malformed / unclosed quotes and trailing backslash must not crash or read OOB
        testOk1(Util::replaceMacro("'unclosed VAL", "VAL", "pydevVAL") == "'unclosed VAL");
        testOk1(Util::replaceMacro("VAL + 'unclosed\\", "VAL", "pydevVAL") == "pydevVAL + 'unclosed\\");
    }
};

struct TestRecordFields {
    static void handleFields()
    {
        dbCommon rec{};
        rec.time.secPastEpoch = 10;
        rec.time.nsec = 20;

        // Non-map passes through unchanged
        Variant scalar(42LL);
        testOk1(Util::handleCommonRecordFields(&rec, scalar).get_long() == 42);
        testOk1(rec.time.secPastEpoch == 10 && rec.time.nsec == 20);

        // TSE != -2 ignores TIME
        rec.tse = 0;
        std::map<std::string, Variant> fields = {
            {"VAL", Variant(99LL)},
            {"TIME", Variant(1000.5)}
        };
        testOk1(Util::handleCommonRecordFields(&rec, Variant(fields)).get_long() == 99);
        testOk1(rec.time.secPastEpoch == 10 && rec.time.nsec == 20);

        // TSE == -2 updates TIME from float
        rec.tse = epicsTimeEventDeviceTime;
        testOk1(Util::handleCommonRecordFields(&rec, Variant(fields)).get_long() == 99);
        testOk1(rec.time.secPastEpoch == 1000);
        testOk1(rec.time.nsec == 500000000);

        // TSE == -2 updates TIME from [sec, nsec] list
        std::map<std::string, Variant> fieldsList = {
            {"TIME", Variant(std::vector<long long int>{2000, 123456789})}
        };
        testOk1(Util::handleCommonRecordFields(&rec, Variant(fieldsList)).type == Variant::Type::NONE);
        testOk1(rec.time.secPastEpoch == 2000 && rec.time.nsec == 123456789);

        // STAT and SEVR by string
        rec.nsta = epicsAlarmNone;
        rec.nsev = epicsSevNone;
        std::map<std::string, Variant> alarmStr = {
            {"VAL", Variant(1LL)},
            {"STAT", Variant(std::string("COMM"))},
            {"SEVR", Variant(std::string("MAJOR"))}
        };
        testOk1(Util::handleCommonRecordFields(&rec, Variant(alarmStr)).get_long() == 1);
        testOk1(rec.nsta == epicsAlarmComm && rec.nsev == epicsSevMajor);

        // Lower severity does not overwrite higher existing nsev
        std::map<std::string, Variant> lowerAlarm = {
            {"STAT", Variant(static_cast<long long>(epicsAlarmRead))},
            {"SEVR", Variant(static_cast<long long>(epicsSevMinor))}
        };
        Util::handleCommonRecordFields(&rec, Variant(lowerAlarm));
        testOk1(rec.nsta == epicsAlarmComm && rec.nsev == epicsSevMajor);

        // STAT only defaults SEVR to INVALID; SEVR only defaults STAT to SOFT
        rec.nsta = epicsAlarmNone;
        rec.nsev = epicsSevNone;
        Util::handleCommonRecordFields(&rec, Variant(std::map<std::string, Variant>{{"STAT", Variant(std::string("TIMEOUT"))}}));
        testOk1(rec.nsta == epicsAlarmTimeout && rec.nsev == epicsSevInvalid);

        rec.nsta = epicsAlarmNone;
        rec.nsev = epicsSevNone;
        Util::handleCommonRecordFields(&rec, Variant(std::map<std::string, Variant>{{"SEVR", Variant(std::string("MINOR"))}}));
        testOk1(rec.nsta == epicsAlarmSoft && rec.nsev == epicsSevMinor);

        // Invalid STAT or SEVR throws ConvertError
        bool threw = false;
        try {
            Util::handleCommonRecordFields(&rec, Variant(std::map<std::string, Variant>{{"STAT", Variant(std::string("BAD_STAT"))}}));
        } catch (const Variant::ConvertError&) {
            threw = true;
        }
        testOk1(threw);

        threw = false;
        try {
            Util::handleCommonRecordFields(&rec, Variant(std::map<std::string, Variant>{{"SEVR", Variant(99LL)}}));
        } catch (const Variant::ConvertError&) {
            threw = true;
        }
        testOk1(threw);
    }
};

MAIN(testutil)
{
    testPlan(100);
    TestReplace::basic();
    TestReplace::multipleInstances();
    TestReplace::singleChar();
    TestReplace::injectDelimiter();
    TestReplace::inTheMiddleOfText();
    TestReplace::pythonStrings();
    TestReplace::edgeCases();

    TestEscape::newLine();
    TestEscape::singleQuote();

    TestJoin::simple();
    TestRecordFields::handleFields();

    return testDone();
}
