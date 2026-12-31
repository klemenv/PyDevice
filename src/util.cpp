/*************************************************************************\
* PyDevice is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
\*************************************************************************/

#include "util.h"
#include <alarm.h>
#include <dbCommon.h>
#include <envDefs.h>
#include <epicsTime.h>
#include <cctype>
#include <stdexcept>

namespace Util {

// Returns true if c is a valid 1-character Python string literal prefix (r, b, u, f).
static bool isStringPrefix1(char c)
{
    char lc = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return (lc == 'r' || lc == 'b' || lc == 'u' || lc == 'f');
}

// Returns true if c1+c2 is a valid 2-character Python string literal prefix (rf, fr, rb, br).
static bool isStringPrefix2(char c1, char c2)
{
    char a = static_cast<char>(tolower(static_cast<unsigned char>(c1)));
    char b = static_cast<char>(tolower(static_cast<unsigned char>(c2)));
    return ((a == 'r' && (b == 'f' || b == 'b')) ||
            (b == 'r' && (a == 'f' || a == 'b')));
}

/**
 * Computes a per-character mask indicating which positions in Python source
 * `text` are executable code (true) vs. string literals or comments (false).
 *
 * This lets getMacros() and replaceMacro() avoid substituting bare macro names
 * inside string literals while still substituting them inside f-string
 * expressions:
 *   "print('VAL')"            -> 'VAL' is false (not replaced)
 *   "{'VAL': VAL + 1}"        -> 'VAL' is false, VAL + 1 is true
 *   "f'val={VAL}'"            -> VAL inside {VAL} is true
 *   "f'{{VAL}}'"              -> {{ and }} are escaped; VAL is false
 *   "f\"{ {'VAL': VAL} }\""   -> outer f-string { } switches to code; inner 'VAL' is false, VAL is true
 */
static std::vector<bool> computeCodeMask(const std::string& text)
{
    struct StringState {
        char quote;       // '\'' or '"'
        bool triple;      // true for '''...''' or """..."""
        bool fstring;     // true when prefixed with f/F (enables {expr} interpolation)
        int braceDepth;   // 0 = inside string text, >0 = inside an f-string {expr}
    };

    const size_t n = text.length();
    std::vector<bool> inCode(n, true);
    // Stack of active string contexts (nested when an f-string {expr} contains another string)
    std::vector<StringState> stack;

    for (size_t i = 0; i < n; ) {
        bool currentlyCode = stack.empty() || (stack.back().fstring && stack.back().braceDepth > 0);
        if (currentlyCode) {
            // Track nested { } inside an f-string expression so inner dicts/sets don't close it early
            if (!stack.empty() && stack.back().fstring && stack.back().braceDepth > 0) {
                if (text[i] == '{') {
                    stack.back().braceDepth++;
                    i++;
                    continue;
                } else if (text[i] == '}') {
                    stack.back().braceDepth--;
                    i++;
                    continue;
                }
            }

            // Python comments run until end of line
            if (text[i] == '#') {
                while (i < n && text[i] != '\n') {
                    inCode[i++] = false;
                }
                continue;
            }

            // Detect string start with optional 1- or 2-char prefix; must not be part of an identifier (e.g. foo"...")
            size_t quotePos = n;
            bool fstring = false;
            bool prevIdent = (i > 0 && (isalnum(static_cast<unsigned char>(text[i - 1])) || text[i - 1] == '_'));

            if (text[i] == '\'' || text[i] == '"') {
                quotePos = i;
            } else if (!prevIdent && i + 1 < n && isStringPrefix1(text[i]) && (text[i + 1] == '\'' || text[i + 1] == '"')) {
                quotePos = i + 1;
                fstring = (tolower(static_cast<unsigned char>(text[i])) == 'f');
            } else if (!prevIdent && i + 2 < n && isStringPrefix2(text[i], text[i + 1]) && (text[i + 2] == '\'' || text[i + 2] == '"')) {
                quotePos = i + 2;
                fstring = (tolower(static_cast<unsigned char>(text[i])) == 'f' ||
                           tolower(static_cast<unsigned char>(text[i + 1])) == 'f');
            }

            if (quotePos < n) {
                char q = text[quotePos];
                bool triple = (quotePos + 2 < n && text[quotePos + 1] == q && text[quotePos + 2] == q);
                size_t endOpening = quotePos + (triple ? 3 : 1);
                for (size_t j = i; j < endOpening; j++) {
                    inCode[j] = false;
                }
                stack.push_back(StringState{q, triple, fstring, 0});
                i = endOpening;
                continue;
            }

            i++;
        } else {
            // Inside string literal text (not inside an f-string {expr})
            inCode[i] = false;
            // Skip escaped characters (e.g. \', \", \\) so they don't close the string
            if (text[i] == '\\' && i + 1 < n) {
                inCode[i + 1] = false;
                i += 2;
                continue;
            }

            if (stack.back().fstring) {
                if (text[i] == '{') {
                    if (i + 1 < n && text[i + 1] == '{') {
                        // Escaped literal '{{'
                        inCode[i + 1] = false;
                        i += 2;
                    } else {
                        // Enter f-string expression '{...}'
                        stack.back().braceDepth = 1;
                        i++;
                    }
                    continue;
                } else if (text[i] == '}') {
                    if (i + 1 < n && text[i + 1] == '}') {
                        // Escaped literal '}}'
                        inCode[i + 1] = false;
                        i += 2;
                        continue;
                    }
                }
            }

            // Check for matching closing quote (single or triple)
            if (text[i] == stack.back().quote) {
                if (!stack.back().triple) {
                    stack.pop_back();
                    i++;
                    continue;
                } else if (i + 2 < n && text[i + 1] == stack.back().quote && text[i + 2] == stack.back().quote) {
                    inCode[i + 1] = false;
                    inCode[i + 2] = false;
                    stack.pop_back();
                    i += 3;
                    continue;
                }
            }

            i++;
        }
    }

    return inCode;
}

std::vector<std::string> getMacros(const std::string& text)
{
    const long MAX_FIELD_LEN = 4;
    const std::vector<bool> inCode = computeCodeMask(text);
    std::vector<std::string> fields;

    std::string token;
    char prevChar = '\0';
    for (size_t i = 0; i < text.length(); i++) {
        if (!inCode[i]) {
            if (!token.empty()) {
                if (token.length() <= MAX_FIELD_LEN) {
                    fields.push_back(token);
                }
                token.clear();
            }
            prevChar = '\0';
            continue;
        }
        if (isupper(text.at(i))) {
            if (!isalpha(prevChar) || !token.empty()) {
                token += text.at(i);
            }
        } else if (islower(text.at(i))) {
            token.clear();
        } else {
            if (!token.empty()) {
                if (token.length() <= MAX_FIELD_LEN) {
                    fields.push_back(token);
                }
                token.clear();
            }
        }
        prevChar = text.at(i);
    }
    if (!token.empty()) {
        if (token.length() <= MAX_FIELD_LEN) {
            fields.push_back(token);
        }
    }

    return fields;
}

std::string replaceMacro(const std::string& text, const std::string& search, const std::string& replacement)
{
    const std::string delimiter = "%";
    const std::string delimited = delimiter + search + delimiter;
    const std::vector<bool> inCode = computeCodeMask(text);
    // Allow explicit %MACRO% searches (e.g. "'%VAL%'") to still match inside quotes
    const bool searchHasDelimiter = (!search.empty() && search.front() == '%' && search.back() == '%');

    std::string out;
    out.reserve(text.length());

    bool replaced = false;
    for (size_t pos = 0; pos < text.length(); ) {
        // Try exact match first, ie. VAL, but needs to be surrounded by non-alnum characters
        if ((inCode[pos] || searchHasDelimiter) && text.compare(pos, search.length(), search) == 0) {
            char charBefore = (pos == 0 || replaced ? '.' : text.at(pos-1));
            char charAfter  = (pos+search.length() >= text.length() ? '.' : text.at(pos+search.length()));
            if (!isalnum(charBefore) && !isalnum(charAfter)) {
                out.append(replacement);
                pos += search.length();
                replaced = true;
                continue;
            }
        }

        // Put % sign around the field name, ie. %VAL%
        if (inCode[pos] && text.compare(pos, delimited.length(), delimited) == 0) {
            out.append(replacement);
            pos += delimited.length();
            replaced = true;
            continue;
        }

        out.push_back(text.at(pos));
        pos++;
        replaced = false;
    }

    return out;
}

std::string replace(const std::string& text, const std::map<std::string, std::string>& fields)
{
    std::string out = text;

    for (size_t pos = 0; pos < out.length(); pos++) {
        for (auto& field: fields) {
            if (out.compare(pos, field.first.length(), field.first) == 0) {
                out.replace(pos, field.first.length(), field.second);
                pos += field.second.length() - 1;
                break;
            }
        }
    }

    return out;
}

std::string escape(const std::string& text)
{
    const static std::map<std::string, std::string> escapables = {
        { "\n", "\\n" },
        { "\r", "\\r" },
        { "'",  "\\'" },
    };
    return Util::replace(text, escapables);
}

std::string join(const std::vector<std::string>& tokens, const std::string& glue)
{
    std::string out;
    for (auto& token: tokens) {
        out += token + glue;
    }
    return out.substr(0, out.length() - glue.length());
}

long getEnvConfig(const std::string& name, long defval)
{
    long value = defval;
    std::string sdefval = std::to_string(defval);
    ENV_PARAM param{const_cast<char*>(name.c_str()), const_cast<char*>(sdefval.c_str())};
    envGetLongConfigParam(&param, &value);
    if (value < 1) {
        value = defval;
    }

    return value;
}

Variant handleCommonRecordFields(dbCommon* rec, const Variant& ret)
{
    if (ret.type != Variant::Type::MAP) {
        return ret;
    }

    auto fields = ret.get_map();

    auto timeIt = fields.find("TIME");
    if (timeIt != fields.end() && rec != nullptr && rec->tse == epicsTimeEventDeviceTime) {
        if (timeIt->second.type == Variant::Type::VECTOR_LONG) {
            auto vals = timeIt->second.get_long_array();
            if (vals.size() != 2) {
                throw Variant::ConvertError("TIME list must have 2 elements [secPastEpoch, nsec]");
            }
            rec->time.secPastEpoch = static_cast<epicsUInt32>(vals[0]);
            rec->time.nsec = static_cast<epicsUInt32>(vals[1]);
        } else {
            double ts = timeIt->second.get_double();
            rec->time.secPastEpoch = static_cast<epicsUInt32>(ts);
            rec->time.nsec = static_cast<epicsUInt32>((ts - rec->time.secPastEpoch) * 1e9);
        }
    }

    auto statIt = fields.find("STAT");
    auto sevrIt = fields.find("SEVR");
    if (statIt != fields.end() || sevrIt != fields.end()) {
        epicsEnum16 newStat = epicsAlarmNone;
        epicsEnum16 newSevr = epicsSevNone;

        if (statIt != fields.end()) {
            if (statIt->second.type == Variant::Type::STRING) {
                std::string s = statIt->second.get_string();
                bool found = false;
                for (int i = 0; i < ALARM_NSTATUS; i++) {
                    if (s == epicsAlarmConditionStrings[i]) {
                        newStat = static_cast<epicsEnum16>(i);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    throw Variant::ConvertError("Invalid STAT value: " + s);
                }
            } else {
                long long v = statIt->second.get_long();
                if (v < 0 || v >= ALARM_NSTATUS) {
                    throw Variant::ConvertError("STAT value out of range");
                }
                newStat = static_cast<epicsEnum16>(v);
            }
        }

        if (sevrIt != fields.end()) {
            if (sevrIt->second.type == Variant::Type::STRING) {
                std::string s = sevrIt->second.get_string();
                bool found = false;
                for (int i = 0; i < ALARM_NSEV; i++) {
                    if (s == epicsAlarmSeverityStrings[i]) {
                        newSevr = static_cast<epicsEnum16>(i);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    throw Variant::ConvertError("Invalid SEVR value: " + s);
                }
            } else {
                long long v = sevrIt->second.get_long();
                if (v < 0 || v >= ALARM_NSEV) {
                    throw Variant::ConvertError("SEVR value out of range");
                }
                newSevr = static_cast<epicsEnum16>(v);
            }
        }

        if (statIt == fields.end() && newSevr != epicsSevNone) {
            newStat = epicsAlarmSoft;
        }
        if (sevrIt == fields.end() && newStat != epicsAlarmNone) {
            newSevr = epicsSevInvalid;
        }

        if (rec != nullptr && rec->nsev < newSevr) {
            rec->nsta = newStat;
            rec->nsev = newSevr;
        }
    }

    auto valIt = fields.find("VAL");
    if (valIt != fields.end()) {
        return valIt->second;
    }

    return Variant();
}

}; // namespace Util
