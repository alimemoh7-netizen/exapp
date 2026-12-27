// Pristern 2.5 : مفسر صغير بأسلوب Python
//   let x = 5          ptprint("x =", x)
//   if (x > 3):        else:          while (x > 0):
//   for (let i = 0, i < 5, i++):
//   def add(a, b):     return a + b
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <ctime>
#include <thread>
#include <filesystem>
#include <functional>
#include <regex>
#ifdef _WIN32
#include <io.h>
#endif
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;

// خطأ كتبه المبرمج بـ raise أو error: يعرض كما هو دون ترجمة
struct UserError : runtime_error { using runtime_error::runtime_error; };

// ---------- القيم: عدد صحيح أو عشري أو نص أو لا شيء ----------
struct Stmt;
struct FileState { string name; fstream stream; bool readable = false, writable = false; };
struct Value {
    bool frozen = false;                   // صف (tuple) لا يتغير
    shared_ptr<Stmt> fn;                   // دالة محفوظة في متغير أو lambda
    shared_ptr<FileState> file;            // ملف مفتوح بـ open
    enum Type { NONE, NUMBER, REAL, TEXT, LIST, BOOL, DICT, OBJECT } type = NONE;
    shared_ptr<vector<Value>> items;       // القائمة تُشارك بالمرجع مثل Python
    long long number = 0;
    double real = 0;
    string text;
    Value() {}
    Value(long long n) : type(NUMBER), number(n) {}
    Value(const string& s) : type(TEXT), text(s) {}
    shared_ptr<vector<Value>> keys;        // مفاتيح القاموس، وقيمه في items
    static Value Dict() {
        Value r; r.type = DICT;
        r.items = make_shared<vector<Value>>();
        r.keys = make_shared<vector<Value>>();
        return r;
    }
    static Value Bool(bool b) { Value v((long long)b); v.type = BOOL; return v; }
    bool isWhole() const { return type == NUMBER || type == BOOL; }
    static Value Real(double d) {
        if (!isfinite(d)) throw runtime_error("math error or number too large");
        Value v; v.type = REAL; v.real = d; return v;
    }
    static Value List(const vector<Value>& v) {
        if (v.size() > 100000) throw runtime_error("list too large");
        Value r; r.type = LIST; r.items = make_shared<vector<Value>>(v); return r;
    }
    bool isNumeric() const { return isWhole() || type == REAL; }
    long long asNumber() const {           // عدد صحيح فقط
        if (!isWhole()) throw runtime_error("expected a whole number");
        return number;
    }
    double asReal() const {
        if (!isNumeric()) throw runtime_error("expected a number");
        return type == REAL ? real : (double)number;
    }
    bool truth() const { return asReal() != 0; }
    string show(int depth = 0) const {
        if (type == OBJECT && !text.empty() && text[0] == '@') return "<" + text.substr(1) + ">";
        if (type == OBJECT) return "<" + text + " object>";   // text = اسم الصنف
        if (type == DICT) {
            if (depth > 20) return "{...}";
            auto quoted = [depth](const Value& v) {
                return v.type == TEXT ? "'" + v.text + "'" : v.show(depth + 1);
            };
            string s = "{";
            for (size_t k = 0; k < keys->size(); k++)
                s += (k ? ", " : "") + quoted((*keys)[k]) + ": " + quoted((*items)[k]);
            return s + "}";
        }
        if (type == LIST) {
            if (depth > 20) return "[...]";
            string s = frozen ? "(" : "[";
            for (size_t k = 0; k < items->size(); k++) {
                const Value& v = (*items)[k];
                if (k) s += ", ";
                s += v.type == TEXT ? "'" + v.text + "'" : v.show(depth + 1);
            }
            if (frozen && items->size() == 1) s += ",";
            return s + (frozen ? ")" : "]");
        }
        if (type == BOOL) return number ? "True" : "False";
        if (type == NUMBER) return to_string(number);
        if (type == REAL) {                // أقصر تمثيل دقيق مثل Python
            char buffer[40];
            for (int digits = 1; digits <= 17; digits++) {
                snprintf(buffer, sizeof buffer, "%.*g", digits, real);
                if (strtod(buffer, nullptr) == real) break;
            }
            if (fabs(real) >= 1 && fabs(real) < 1e16 && string(buffer).find('e') != string::npos)
                snprintf(buffer, sizeof buffer, "%.0f", real);
            string s = buffer;
            if (s.find_first_of(".e") == string::npos) s += ".0";
            return s;
        }
        return type == TEXT ? text : "none";
    }
};

// حروف النص كاملة بترميز UTF-8
vector<Value> characters(const string& s) {
    vector<Value> out;
    for (size_t k = 0; k < s.size();) {
        size_t n = 1;
        while (k + n < s.size() && (s[k + n] & 0xC0) == 0x80) n++;
        out.push_back(Value(s.substr(k, n)));
        k += n;
    }
    return out;
}

// موضع المفتاح في القاموس، أو -1 إن لم يوجد
long long findKey(const Value& dict, const Value& key) {
    Value k = key;
    if (k.type == Value::REAL && k.real == floor(k.real) && fabs(k.real) < 9e18)
        k = Value((long long)k.real);
    if (k.type != Value::TEXT && !k.isWhole())
        throw runtime_error("a key must be a text or a whole number");
    for (size_t n = 0; n < dict.keys->size(); n++) {
        const Value& other = (*dict.keys)[n];
        if (k.type == Value::TEXT ? other.type == Value::TEXT && other.text == k.text
                                  : other.isWhole() && other.number == k.number)
            return (long long)n;
    }
    return -1;
}

// قيمة المفتاح، ومع create يضاف المفتاح الجديد
Value& entry(Value& dict, const Value& key, bool create) {
    long long n = findKey(dict, key);
    if (n < 0) {
        if (!create) throw runtime_error("key not found: " + key.show());
        if (dict.keys->size() >= 10000) throw runtime_error("dictionary too large");
        dict.keys->push_back(key);
        dict.items->push_back(Value());
        n = (long long)dict.keys->size() - 1;
    }
    return (*dict.items)[(size_t)n];
}

bool equals(const Value& a, const Value& b, int depth = 0) {
    if (a.type == Value::LIST && b.type == Value::LIST && a.frozen != b.frozen) return false;
    if (a.isNumeric() && b.isNumeric()) return a.asReal() == b.asReal();
    if (a.type != b.type) return false;
    if (a.type == Value::OBJECT) return a.items == b.items;
    if (a.type == Value::DICT) {
        if (a.items == b.items) return true;
        if (a.keys->size() != b.keys->size() || depth > 20) return false;
        for (size_t k = 0; k < a.keys->size(); k++) {
            long long n = findKey(b, (*a.keys)[k]);
            if (n < 0 || !equals((*a.items)[k], (*b.items)[(size_t)n], depth + 1)) return false;
        }
        return true;
    }
    if (a.type != Value::LIST) return a.text == b.text;
    if (a.items == b.items) return true;
    if (a.items->size() != b.items->size() || depth > 20) return false;
    for (size_t k = 0; k < a.items->size(); k++)
        if (!equals((*a.items)[k], (*b.items)[k], depth + 1)) return false;
    return true;
}

// عنصر من قائمة، والفهرس السالب يعد من النهاية
Value& element(vector<Value>& v, const Value& index) {
    long long k = index.asNumber(), n = (long long)v.size();
    if (k < 0) k += n;
    if (k < 0 || k >= n) throw runtime_error("index out of range");
    return v[(size_t)k];
}

vector<string> errors;                      // أخطاء except الجارية، لأمر raise وحده

bool installReady = false;                 // بعد import install

// الدوال الجاهزة وأقل وأكثر عدد من القيم لكل منها
const map<string, pair<size_t, size_t>> builtins = {
    {"sqrt", {1, 1}}, {"abs", {1, 1}}, {"round", {1, 2}}, {"floor", {1, 1}}, {"ceil", {1, 1}},
    {"sin", {1, 1}}, {"cos", {1, 1}}, {"tan", {1, 1}}, {"asin", {1, 1}}, {"acos", {1, 1}},
    {"atan", {1, 1}}, {"log", {1, 2}}, {"log10", {1, 1}}, {"log2", {1, 1}}, {"exp", {1, 1}},
    {"pow", {2, 2}}, {"factorial", {1, 1}}, {"min", {1, 100}}, {"max", {1, 100}}, {"sum", {1, 1}}, {"readfile", {1, 1}}, {"readlines", {1, 1}}, {"file_exists", {1, 1}}, {"writefile", {2, 2}}, {"input", {0, 1}}, {"random", {0, 0}}, {"error", {1, 1}}, {"install", {1, 1}}, {"installed", {0, 0}},
    {"int", {1, 1}}, {"float", {1, 1}}, {"str", {1, 1}}, {"len", {1, 1}}};

double parseReal(const string& s) {
    char* end = nullptr;
    double d = strtod(s.c_str(), &end);
    if (s.empty() || *end != '\0') throw runtime_error("not a number: " + s);
    return d;
}

long long wholeText(const string& s) {
    errno = 0;
    long long n = strtoll(s.c_str(), nullptr, 10);
    if (errno == ERANGE || n > 9000000000000000000LL || n < -9000000000000000000LL)
        throw runtime_error("number too large");
    return n;
}

long long toWhole(double d) {
    if (!(fabs(d) <= 9e18)) throw runtime_error("number too large");
    return (long long)d;
}

// العمليات الحسابية: + - * / // % **
Value calculate(const string& op, const Value& x, const Value& y) {
    if (op == "+" && x.type == Value::LIST && y.type == Value::LIST) {
        vector<Value> joined = *x.items;
        joined.insert(joined.end(), y.items->begin(), y.items->end());
        if (x.frozen != y.frozen) throw runtime_error("cannot join a tuple with a list");
        Value r = Value::List(joined);
        r.frozen = x.frozen;
        return r;
    }
    if (op == "+" && x.type == Value::TEXT && y.type == Value::TEXT)
        return Value(x.text + y.text);                     // دمج نصين
    if (op == "*") {                                   // تكرار نص أو قائمة: "ab" * 3
        bool left = x.type == Value::TEXT || x.type == Value::LIST;
        const Value& seq = left ? x : y;
        if (seq.type == Value::TEXT || seq.type == Value::LIST) {
            long long n = max(0LL, (left ? y : x).asNumber());
            size_t size = seq.type == Value::TEXT ? seq.text.size() : seq.items->size();
            if (size && n > (long long)(100000 / size))
                throw runtime_error(seq.type == Value::TEXT ? "text too large" : "list too large");
            if (!size) n = 0;
            if (seq.type == Value::TEXT) {
                string r;
                for (long long k = 0; k < n; k++) r += seq.text;
                return Value(r);
            }
            vector<Value> all;
            for (long long k = 0; k < n; k++) all.insert(all.end(), seq.items->begin(), seq.items->end());
            Value r = Value::List(all);
            r.frozen = seq.frozen;
            return r;
        }
    }
    double a = x.asReal(), b = y.asReal();
    bool whole = x.isWhole() && y.isWhole();
    if ((op == "/" || op == "//" || op == "%") && b == 0) throw runtime_error("division by zero");
    if (op == "/") return Value::Real(a / b);              // دائما عشري
    if (whole && !(op == "**" && y.number < 0)) {
        long long m = x.number, n = y.number;
        double estimate = op == "+" ? a + b : op == "-" ? a - b : op == "*" ? a * b
                        : op == "**" ? pow(a, b) : a;
        if (fabs(estimate) > 9e18) throw runtime_error("number too large");
        if (op == "+") return Value(m + n);
        if (op == "-") return Value(m - n);
        if (op == "*") return Value(m * n);
        if (op == "**") {
            if (m == 0) return Value((long long)(n == 0));
            if (m == 1) return Value(1LL);
            if (m == -1) return Value(n % 2 ? -1LL : 1LL);
            long long r = 1;
            for (long long k = 0; k < n; k++) r *= m;
            return Value(r);
        }
        long long q = m / n, r = m % n;                    // تقريب للأسفل مثل Python
        if (r != 0 && ((r < 0) != (n < 0))) { q--; r += n; }
        return Value(op == "//" ? q : r);
    }
    if (op == "+") return Value::Real(a + b);
    if (op == "-") return Value::Real(a - b);
    if (op == "*") return Value::Real(a * b);
    if (op == "**") {
        if (a == 0 && b < 0) throw runtime_error("division by zero");
        return Value::Real(pow(a, b));
    }
    double r = fmod(a, b);
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return Value::Real(op == "%" ? r : floor((a - r) / b + 0.5));
}

struct Line : string { int number = 0; string module; };   // السطر ورقمه وملفه
int currentLine = 0;
string currentText, currentModule;

void at(const Line& line) { currentLine = line.number; currentText = line; currentModule = line.module; }

// علامة النص الثلاثي المفتوح في السطر، أو فارغ إن أغلقت كل النصوص
string openTriple(const string& s, string open) {
    for (size_t i = 0; i < s.size();) {
        if (!open.empty()) {
            size_t close = s.find(open, i);
            if (close == string::npos) return open;
            i = close + 3; open.clear();
        } else if (s[i] == '#') break;
        else if (s.compare(i, 3, "\"\"\"") == 0 || s.compare(i, 3, "'''") == 0) { open = s.substr(i, 3); i += 3; }
        else if (s[i] == '"' || s[i] == '\'') {
            size_t close = s.find(s[i], i + 1);
            if (close == string::npos) break;
            i = close + 1;
        } else i++;
    }
    return open;
}

vector<Line> loadLines(istream& file, const string& module) {
    vector<Line> lines;
    string text;
    while (getline(file, text)) {
        if (lines.empty() && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
        Line l;
        static_cast<string&>(l) = text;
        l.number = (int)lines.size() + 1;
        l.module = module;
        string open = openTriple(text, "");
        while (!open.empty() && getline(file, text)) {      // نص على عدة أسطر
            if (!text.empty() && text.back() == '\r') text.pop_back();
            static_cast<string&>(l) += "\n" + text;
            open = openTriple(text, open);
            lines.push_back(Line());                        // للحفاظ على ترقيم الأسطر
        }
        size_t skipped = 0;
        while (!lines.empty() && lines.back().number == 0) { lines.pop_back(); skipped++; }
        l.number = (int)lines.size() + 1;
        lines.push_back(l);
        lines.insert(lines.end(), skipped, Line());
    }
    return lines;
}

// نص بين علامتين مع رموز الهروب (سطر جديد ومسافة جدولة)
string unquote(const string& s) {
    string r;
    size_t q = s.size() >= 6 && s[1] == s[0] && s[2] == s[0] ? 3 : 1;
    for (size_t k = q; k + q < s.size(); k++) {
        if (s[k] == '\\' && k + 1 + q < s.size() && string("nt\\").find(s[k + 1]) != string::npos) {
            k++;
            r += s[k] == 'n' ? '\n' : s[k] == 't' ? '\t' : '\\';
        } else r += s[k];
    }
    return r;
}

bool isName(const string& s) {
    static const set<string> reserved = {"let", "if", "else", "while", "for",
                                         "def", "return", "ptprint", "elif", "break", "continue",
                                         "and", "or", "not", "True", "False", "in", "import", "class", "try", "except", "as", "super",
                                         "raise", "finally", "global", "lambda", "with"};
    return !s.empty() && (isalpha((unsigned char)s[0]) || s[0] == '_') && !reserved.count(s);
}

string closing(char c) { return c == '(' ? ")" : c == '[' ? "]" : "}"; }

// فحص توازن الأقواس قبل أي شيء آخر
void checkBrackets(const vector<string>& t) {
    string open;
    for (const string& s : t) {
        if (s == "(" || s == "[" || s == "{") open += s;
        if (s == ")" || s == "]" || s == "}") {
            string need = s == ")" ? "(" : s == "]" ? "[" : "{";
            if (open.empty()) throw runtime_error("extra " + s + " without " + need);
            if (open.back() != need[0])
                throw runtime_error(string("expected ") + closing(open.back()) + " but found " + s);
            open.pop_back();
        }
    }
    if (!open.empty())
        throw runtime_error(string("expected ") + closing(open.back()) + " to close " + open.back());
}

// ---------- المحلل اللفظي ----------
vector<string> tokenize(const string& s) {
    vector<string> t;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = s[i];
        if (c == '#') break;                       // تعليق
        if (isspace(c)) { i++; continue; }
        size_t start = i;
        auto quoted = [&](size_t from) {          // نهاية النص، عاديا أو ثلاثيا
            size_t n = s.compare(from, 3, string(3, s[from])) == 0 ? 3 : 1;
            size_t close = s.find(string(n, s[from]), from + n);
            if (close == string::npos) throw runtime_error("missing closing quote");
            return close + n;
        };
        if (c == '"' || c == '\'') {               // نص
            i = quoted(i);
        } else if (isdigit(c)) {
            while (i < s.size() && isdigit((unsigned char)s[i])) i++;
            if (i + 1 < s.size() && s[i] == '.' && isdigit((unsigned char)s[i + 1])) {
                i++;
                while (i < s.size() && isdigit((unsigned char)s[i])) i++;
            }
        } else if (c == 'f' && i + 1 < s.size() && (s[i + 1] == '"' || s[i + 1] == '\'')) {
            i = quoted(i + 1);
        } else if (isalpha(c) || c == '_') {
            while (i < s.size() && (isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
        } else if (string("+-*/%()<>=!:,[].{}").find(c) != string::npos) {
            i++;
            if ((c == '*' || c == '/') && i < s.size() && s[i] == (char)c) i++;   // ** و //
            if (string("+-*/%<>=!").find(c) != string::npos && i < s.size() && s[i] == '=') i++;
        } else {
            throw runtime_error(string("unknown character ") + s[start]);
        }
        t.push_back(s.substr(start, i - start));
    }
    checkBrackets(t);
    return t;
}

// ---------- شجرة AST ----------
struct Expr;
typedef shared_ptr<Expr> E;
struct Stmt;
struct Expr {                      // عقدة تعبير
    string kind, text;             // النوع، والعملية أو الاسم
    shared_ptr<Stmt> fn;           // جسم lambda
    vector<string> names;          // متغيرات for داخل القائمة
    Value value;                   // للقيم الثابتة
    vector<E> kids;
};
E make(const string& kind, const string& text = "", vector<E> kids = {}) {
    E e = make_shared<Expr>();
    e->kind = kind; e->text = text; e->kids = kids;
    return e;
}
E constant(const Value& v) { E e = make("value"); e->value = v; return e; }

struct Stmt;
typedef shared_ptr<Stmt> S;
typedef vector<S> Block;
struct Branch { Line line; E condition; Block body; };
struct Stmt {                      // عقدة أمر
    string kind, name, op;
    Line line;
    E value, condition;            // القيمة، وشرط الحلقة
    vector<E> args;                // قيم ptprint أو فهارس الإسناد
    vector<Branch> branches;       // if / elif / else
    vector<string> params;
    vector<E> defaults;            // القيم الافتراضية لآخر المعاملات
    vector<Value> values;          // قيمها بعد الحساب عند التعريف
    Block handler;                 // كتلة except
    S update;                      // تحديث for
    bool declares = false;
    Block body;
    Block last;                    // كتلة finally
    bool hasExcept = false, hasFinally = false;
    vector<string> names;          // أسماء التفكيك و global
    vector<S> targets;             // أهداف a, b = ...
    map<string, Value> captured;   // متغيرات يلتقطها lambda
};

typedef map<string, Value> Scope;
vector<Scope> scopes(1);                   // الأول عام، والباقي للدوال
map<string, S> functions;
map<string, S> classes;                     // op = اسم الصنف الأب، body = الطرق

// يبحث في متغيرات الدالة ثم في المتغيرات العامة
Value* findVariable(const string& name) {
    if (scopes.back().count(name)) return &scopes.back()[name];
    if (scopes.front().count(name)) return &scopes.front()[name];
    return nullptr;
}

bool isAssign(const string& op) {
    return op == "=" || op == "+=" || op == "-=" || op == "*=" || op == "/=" ||
           op == "//=" || op == "%=" || op == "**=";
}
// هل في السطر فاصلة خارج الأقواس قبل علامة = (مثل a, b = ...)
bool isUnpack(const vector<string>& t) {
    int depth = 0;
    bool comma = false;
    for (const string& s : t) {
        if (s == "(" || s == "[" || s == "{") depth++;
        else if (s == ")" || s == "]" || s == "}") depth--;
        else if (depth == 0 && s == ",") comma = true;
        else if (depth == 0 && s == "=") return comma;
    }
    return false;
}
bool isAssignment(const vector<string>& t) {
    int depth = 0;
    for (const string& s : t) {
        if (s == "(" || s == "[" || s == "{") depth++;
        else if (s == ")" || s == "]" || s == "}") depth--;
        else if (depth == 0 && isAssign(s)) return true;
    }
    size_t n = t.size();
    return n >= 3 && t[n - 1] == t[n - 2] && (t[n - 1] == "+" || t[n - 1] == "-");
}

// ---------- المحلل النحوي: يبني الشجرة ----------
struct Parser {
    vector<string> t;
    size_t pos = 0;
    Line line;

    string peek() { return pos < t.size() ? t[pos] : ""; }
    string next() { string s = peek(); pos++; return s; }
    bool accept(const string& s) { if (peek() != s) return false; pos++; return true; }
    void expect(const string& s) {
        if (peek() == "=" && s != "=") throw runtime_error("use == to compare, not =");
        if (!accept(s)) throw runtime_error("expected " + s);
    }
    void end() { if (pos < t.size()) throw runtime_error("unexpected " + peek()); }
    string name(const string& what) {
        string s = next();
        if (!isName(s)) throw runtime_error("invalid " + what + " name");
        return s;
    }

    E expression() {
        if (accept("lambda")) {
            E e = make("lambda");
            e->fn = make_shared<Stmt>();
            e->fn->kind = "def";
            while (peek() != ":") {
                e->fn->params.push_back(name("parameter"));
                if (accept("=")) e->fn->defaults.push_back(expression());
                else if (!e->fn->defaults.empty())
                    throw runtime_error("a parameter without default cannot follow one with default");
                if (peek() != ":") expect(",");
            }
            expect(":");
            S give = make_shared<Stmt>();
            give->kind = "return";
            give->line = line;
            give->value = expression();
            e->fn->line = line;
            e->fn->body = {give};
            return e;
        }
        E value = disjunction();
        if (!accept("if")) return value;            // a if c else b
        E condition = disjunction();
        expect("else");
        return make("choose", "", {condition, value, expression()});
    }
    // قيمة أو عدة قيم بفواصل (صف)
    E values() {
        E first = expression();
        if (peek() != ",") return first;
        vector<E> items = {first};
        while (accept(",") && !peek().empty()) items.push_back(expression());
        return make("tuple", "", items);
    }
    E disjunction() {
        E left = conjunction();
        while (accept("or")) left = make("or", "", {left, conjunction()});
        return left;
    }
    E conjunction() {
        E left = negation();
        while (accept("and")) left = make("and", "", {left, negation()});
        return left;
    }
    E negation() {
        if (accept("not")) return make("not", "", {negation()});
        E left = sum();
        if (accept("in")) return make("in", "", {left, sum()});
        if (peek() == "not" && pos + 1 < t.size() && t[pos + 1] == "in") {
            pos += 2;
            return make("not", "", {make("in", "", {left, sum()})});
        }
        string op = peek();
        if (op != ">" && op != "<" && op != ">=" && op != "<=" && op != "==" && op != "!=")
            return left;
        pos++;
        return make("compare", op, {left, sum()});
    }
    E sum() {
        E left = term();
        while (peek() == "+" || peek() == "-") {
            string op = next();
            left = make("binary", op, {left, term()});
        }
        return left;
    }
    E term() {
        E left = unary();
        while (peek() == "*" || peek() == "/" || peek() == "//" || peek() == "%") {
            string op = next();
            left = make("binary", op, {left, unary()});
        }
        return left;
    }
    E unary() {
        if (accept("-")) return make("negate", "", {unary()});
        E base = postfix();
        if (accept("**")) return make("binary", "**", {base, unary()});
        return base;
    }
    E postfix() {
        E v = primary();
        while (true) {
            if (accept("[")) {
                E from = peek() == ":" ? constant(Value()) : expression();
                if (accept(":")) {                   // تقطيع a[i:j:k]
                    E to = peek() == ":" || peek() == "]" ? constant(Value()) : expression();
                    E step = constant(Value());
                    if (accept(":") && peek() != "]") step = expression();
                    v = make("slice", "", {v, from, to, step});
                } else v = make("index", "", {v, from});
                expect("]");
            } else if (peek() == "(") {              // استدعاء دالة محفوظة: a[0](x)
                vector<E> kids = arguments();
                kids.insert(kids.begin(), v);
                v = make("apply", "", kids);
            } else if (accept(".")) {
                string method = next();
                if (peek() != "(") {                 // حقل: obj.name
                    if (!isName(method)) throw runtime_error("invalid attribute name");
                    v = make("attr", method, {v});
                    continue;
                }
                vector<E> kids = arguments();
                kids.insert(kids.begin(), v);
                v = make("method", method, kids);
            } else return v;
        }
    }
    vector<E> list(const string& open, const string& close) {
        vector<E> items;
        expect(open);
        while (peek() != close) {
            items.push_back(expression());
            if (peek() != close) expect(",");
        }
        pos++;
        return items;
    }
    // قيم الاستدعاء، ومنها المسماة: f(1, b=2)
    vector<E> arguments() {
        vector<E> items;
        bool named = false;
        expect("(");
        while (peek() != ")") {
            if (pos + 1 < t.size() && t[pos + 1] == "=" && isName(peek())) {
                string key = next();
                pos++;
                for (const E& other : items)
                    if (other->kind == "named" && other->text == key) throw runtime_error("repeated argument " + key);
                items.push_back(make("named", key, {expression()}));
                named = true;
            } else {
                if (named) throw runtime_error("a value without a name cannot follow a named one");
                items.push_back(expression());
            }
            if (peek() != ")") expect(",");
        }
        pos++;
        return items;
    }
    // [قيمة for x in ... if ...]
    E listLiteral() {
        expect("[");
        if (accept("]")) return make("list");
        E first = expression();
        if (peek() != "for") {
            vector<E> items = {first};
            while (peek() != "]") {
                expect(",");
                if (peek() == "]") break;
                items.push_back(expression());
            }
            pos++;
            return make("list", "", items);
        }
        E result = make("comprehension", "", {first});
        while (peek() == "for" || peek() == "if") {
            if (next() == "if") { result->kids.push_back(make("filter", "", {disjunction()})); continue; }
            E loop = make("each");
            do loop->names.push_back(name("variable")); while (accept(","));
            expect("in");
            loop->kids = {disjunction()};
            result->kids.push_back(loop);
        }
        expect("]");
        return result;
    }
    // f"... {expression} ... {x:.2f}"
    E formatted(const string& body) {
        vector<E> parts;
        string plain;
        auto flush = [&]() {
            if (!plain.empty()) parts.push_back(constant(Value(unquote("\"" + plain + "\""))));
            plain.clear();
        };
        for (size_t k = 0; k < body.size(); k++) {
            char c = body[k];
            if ((c == '{' || c == '}') && k + 1 < body.size() && body[k + 1] == c) { plain += c; k++; continue; }
            if (c == '}') throw runtime_error("single } in f-string, write }}");
            if (c != '{') { plain += c; continue; }
            size_t end = k + 1;
            for (int depth = 1; end < body.size(); end++) {
                if (body[end] == '{') depth++;
                if (body[end] == '}' && --depth == 0) break;
            }
            if (end >= body.size()) throw runtime_error("expected } to close { in f-string");
            string inner = body.substr(k + 1, end - k - 1), digits;
            size_t spec = inner.rfind(":.");
            if (spec != string::npos && inner.size() > spec + 3 && inner.back() == 'f') {
                string n = inner.substr(spec + 2, inner.size() - spec - 3);
                if (n.size() <= 2 && n.find_first_not_of("0123456789") == string::npos && stoi(n) <= 15) {
                    digits = n;
                    inner = inner.substr(0, spec);
                }
            }
            Parser sub{tokenize(inner)};
            if (sub.t.empty()) throw runtime_error("empty { } in f-string");
            E e = sub.expression();
            sub.end();
            flush();
            parts.push_back(make("format", digits, {e}));
            k = end;
        }
        flush();
        return make("fstring", "", parts);
    }

    E primary() {
        string s = peek();
        if (s.empty() || (s == ")" && pos > 0 && t[pos - 1] != "("))
            throw runtime_error("a value is missing after " + (pos ? t[pos - 1] : string("this")));
        if (s == "[") return listLiteral();
        pos++;
        if (s == "(") {
            if (accept(")")) return make("tuple");
            E e = expression();
            if (peek() == ",") {                  // صف (1, 2) أو (1,)
                vector<E> items = {e};
                while (accept(",") && peek() != ")") items.push_back(expression());
                e = make("tuple", "", items);
            }
            expect(")");
            return e;
        }
        if (s == "{") {                          // قاموس {مفتاح: قيمة}
            vector<E> pairs;
            while (peek() != "}") {
                pairs.push_back(expression());
                expect(":");
                pairs.push_back(expression());
                if (peek() != "}") expect(",");
            }
            pos++;
            return make("dict", "", pairs);
        }
        if (s == "super") {                      // super().method(...)
            expect("(");
            expect(")");
            expect(".");
            string method = next();
            return make("super", method, arguments());
        }
        if (s == "True" || s == "False") return constant(Value::Bool(s == "True"));
        if (s.size() > 1 && s[0] == 'f' && (s[1] == '"' || s[1] == '\''))
            {
            size_t q = s.size() >= 7 && s[2] == s[1] && s[3] == s[1] ? 3 : 1;
            return formatted(s.substr(1 + q, s.size() - 1 - 2 * q));
        }
        if (s[0] == '"' || s[0] == '\'') return constant(Value(unquote(s)));
        if (isdigit((unsigned char)s[0]))
            return constant(s.find('.') == string::npos ? Value(wholeText(s)) : Value::Real(stod(s)));
        if (peek() == "(" && builtins.count(s)) {
            vector<E> args = arguments();
            for (const E& a : args)
                if (a->kind == "named") throw runtime_error(s + " does not take named arguments");
            pair<size_t, size_t> count = builtins.at(s);
            if (args.size() < count.first || args.size() > count.second)
                throw runtime_error("wrong number of arguments for " + s);
            return make("builtin", s, args);
        }
        if (!isName(s)) throw runtime_error("a value is missing before " + s);
        if (peek() == "(") return make("call", s, arguments());
        return make("name", s);
    }
    // x = v أو x += v أو x++ أو a[i] = v
    S target() {
        S s = make_shared<Stmt>();
        s->kind = "assign";
        s->op = "=";
        s->name = name("variable");
        while (peek() == "[" || peek() == ".") {
            if (next() == "[") {
                E from = peek() == ":" ? constant(Value()) : expression();
                if (accept(":")) {                   // a[i:j] = ...
                    E to = peek() == ":" || peek() == "]" ? constant(Value()) : expression();
                    E step = constant(Value());
                    if (accept(":") && peek() != "]") step = expression();
                    s->args.push_back(make("part", "", {from, to, step}));
                } else s->args.push_back(from);
                expect("]");
            }
            else s->args.push_back(make("field", this->name("attribute")));
        }
        return s;
    }
    S assignment() {
        S s = target();
        s->op = next();
        if ((s->op == "+" || s->op == "-") && accept(s->op)) {
            s->op += "=";
            s->value = constant(Value(1LL));
        } else {
            if (!isAssign(s->op)) throw runtime_error("invalid update");
            s->value = expression();
        }
        return s;
    }
};

size_t indentOf(const string& line) {
    size_t n = line.find_first_not_of(" \t");
    return n == string::npos ? line.size() : n;
}
bool isBlank(const string& line) {
    size_t n = indentOf(line);
    return n == line.size() || line[n] == '#' || line[n] == '\r';
}

struct Context { bool loop, func, cls = false; };

// يحول الأسطر كلها إلى شجرة قبل تنفيذ أي شيء
struct Program {
    vector<Line> code;
    size_t i = 0;

    Block statements(size_t indent, Context context) {
        Block list;
        while (i < code.size() && indentOf(code[i]) >= indent) {
            at(code[i]);
            if (indentOf(code[i]) > indent) throw runtime_error("indentation error");
            list.push_back(statement(indent, context));
        }
        return list;
    }

    // سطر ينتهي بـ : ثم كتلة
    Block body(Parser& p, const Line& header, size_t indent, Context context) {
        p.expect(":");
        p.end();
        if (i >= code.size() || indentOf(code[i]) <= indent) {
            at(header);
            throw runtime_error("expected an indented block");
        }
        return statements(indentOf(code[i]), context);
    }

    S statement(size_t indent, Context context) {
        const Line line = code[i++];
        Parser p{tokenize(line)};
        p.line = line;
        string first = p.peek();
        S s = make_shared<Stmt>();
        s->kind = first;
        s->line = line;
        Context inLoop{true, context.func};

        if (first == "if") {
            Line header = line;
            while (true) {
                Branch b;
                b.line = header;
                string word = p.next();
                if (word != "else") {
                    p.expect("(");
                    b.condition = p.expression();
                    p.expect(")");
                }
                b.body = body(p, header, indent, context);
                s->branches.push_back(b);
                if (word == "else" || i >= code.size() || indentOf(code[i]) != indent) break;
                header = code[i];
                at(header);
                p = Parser{tokenize(header)};
                if (p.peek() != "elif" && p.peek() != "else") break;
                i++;
            }
            return s;
        }
        if (first == "while") {
            p.pos++;
            p.expect("(");
            s->condition = p.expression();
            p.expect(")");
            s->body = body(p, line, indent, inLoop);
            return s;
        }
        if (first == "for" && p.t.size() > 1 && p.t[1] != "(") {     // for x in list:
            p.pos++;
            s->kind = "foreach";
            do s->names.push_back(p.name("variable")); while (p.accept(","));
            p.expect("in");
            s->value = p.values();
            s->body = body(p, line, indent, inLoop);
            return s;
        }
        if (first == "for") {
            p.pos++;
            p.expect("(");
            s->declares = p.accept("let");
            s->name = p.name("variable");
            p.expect("=");
            s->value = p.expression();
            p.expect(",");
            s->condition = p.expression();
            if (!p.accept(",")) throw runtime_error("for needs 3 parts");
            s->update = p.assignment();
            s->update->line = line;
            p.expect(")");
            s->body = body(p, line, indent, inLoop);
            return s;
        }
        if (first == "except") throw runtime_error("except without try");
        if (first == "finally") throw runtime_error("finally without try");
        if (first == "try") {
            p.pos++;
            s->body = body(p, line, indent, context);
            auto follows = [&](const string& word) {
                return i < code.size() && indentOf(code[i]) == indent && tokenize(code[i]).front() == word;
            };
            for (const string word : {"except", "finally"}) {
                if (!follows(word)) continue;
                const Line header = code[i++];
                at(header);
                Parser q{tokenize(header)};
                q.pos++;
                if (word == "except") {
                    s->hasExcept = true;
                    if (q.accept("as")) s->name = q.name("variable");
                    s->handler = body(q, header, indent, context);
                } else {
                    s->hasFinally = true;
                    s->last = body(q, header, indent, context);
                }
            }
            if (!s->hasExcept && !s->hasFinally) { at(line); throw runtime_error("try needs except"); }
            return s;
        }
        if (first == "with") {                      // with open(...) as f:
            p.pos++;
            s->value = p.expression();
            if (p.accept("as")) s->name = p.name("variable");
            s->body = body(p, line, indent, context);
            return s;
        }
        if (first == "def") {
            p.pos++;
            s->name = p.name("function");
            if (!context.cls && builtins.count(s->name)) throw runtime_error("invalid function name");
            p.expect("(");
            while (p.peek() != ")") {
                s->params.push_back(p.name("parameter"));
                if (p.accept("=")) s->defaults.push_back(p.expression());
                else if (!s->defaults.empty())
                    throw runtime_error("a parameter without default cannot follow one with default");
                if (p.peek() != ")") p.expect(",");
            }
            p.pos++;
            s->body = body(p, line, indent, Context{false, true});
            return s;
        }

        if (first == "class") {
            if (context.func || context.loop) throw runtime_error("class must be at the top level");
            p.pos++;
            s->name = p.name("class");
            if (p.accept("(")) { s->op = p.name("parent class"); p.expect(")"); }
            s->body = body(p, line, indent, Context{false, false, true});
            for (const S& method : s->body) {
                at(method->line);
                if (method->kind != "def") throw runtime_error("a class can contain only def");
                if (method->params.empty()) throw runtime_error("a method needs self");
                method->op = s->op;          // الصنف الأب، يستخدمه super
            }
            return s;
        }
        if (first == "import") {
            if (context.func) throw runtime_error("import is not allowed inside a function");
            p.pos++;
            s->kind = "import";
            if (!p.peek().empty() && (p.peek()[0] == '"' || p.peek()[0] == '\'')) {
                string quoted = unquote(p.next());
                size_t dot = quoted.rfind(".ptn");
                s->name = dot == string::npos ? quoted : quoted.substr(0, dot);
            } else {
                s->name = p.name("module");
            }
            p.end();
            return s;
        }
        if (first == "break" || first == "continue") {
            if (!context.loop) throw runtime_error(first + " outside a loop");
            p.pos++;
        } else if (first == "return") {
            if (!context.func) throw runtime_error("return outside a function");
            p.pos++;
            if (!p.peek().empty()) s->value = p.values();
        } else if (first == "ptprint") {
            p.pos++;
            s->args = p.list("(", ")");
        } else if (first == "let") {
            p.pos++;
            do s->names.push_back(p.name("variable")); while (p.accept(","));
            p.expect("=");
            s->value = p.values();
        } else if (first == "raise") {
            p.pos++;
            if (!p.peek().empty()) s->value = p.expression();
        } else if (first == "global") {
            if (!context.func) throw runtime_error("global works only inside a function");
            p.pos++;
            do s->names.push_back(p.name("variable")); while (p.accept(","));
        } else if (isName(first) && isUnpack(p.t)) {
            s->kind = "unpack";
            do s->targets.push_back(p.target()); while (p.accept(","));
            p.expect("=");
            s->value = p.values();
            for (const S& target : s->targets) target->line = line;
        } else if (isName(first) && isAssignment(p.t)) {
            s = p.assignment();
            s->line = line;
        } else {
            s->kind = "expression";
            s->value = p.expression();
        }
        p.end();
        return s;
    }
};

Block parseProgram(const vector<Line>& lines) {
    Program program;
    for (const Line& line : lines)
        if (!isBlank(line)) program.code.push_back(line);
    if (program.code.empty()) return Block();
    Block result = program.statements(indentOf(program.code[0]), Context{false, false});
    if (program.i < program.code.size()) {
        at(program.code[program.i]);
        throw runtime_error("indentation error");
    }
    return result;
}

// ---------- المنفذ: يمشي على الشجرة ----------
enum Signal { NORMAL, BREAK, CONTINUE, RETURN };
Value returned;

Value evaluate(const E& e);
Value guiMethod(const Value& object, const string& method, const vector<Value>& a);
Signal run(const Block& block);
void send(const vector<string>& fields);

Value builtin(const string& name, const vector<Value>& a) {
    if (name == "install" || name == "installed") {
        namespace fs = std::filesystem;
        if (!installReady) throw runtime_error("write import install first");
        fs::create_directories("pristern_libs");
        if (name == "installed") {
            vector<Value> names;
            for (const auto& f : fs::directory_iterator("pristern_libs"))
                if (f.path().extension() == ".ptn") names.push_back(Value(f.path().stem().string()));
            return Value::List(names);
        }
        fs::path source(a[0].show());
        if (source.extension() != ".ptn" || !fs::is_regular_file(source))
            throw runtime_error("cannot open file " + a[0].show());
        fs::copy_file(source, fs::path("pristern_libs") / source.filename(),
                      fs::copy_options::overwrite_existing);
        return Value(source.stem().string());
    }
    if (name == "file_exists") return Value::Bool((bool)ifstream(a[0].show()));
    if (name == "error") throw UserError(a[0].show());
    if (name == "random") {
        static mt19937 engine(random_device{}());
        return Value::Real(uniform_real_distribution<double>(0.0, 1.0)(engine));
    }
    if (name == "input") {
        if (!a.empty()) cout << a[0].show() << flush;
        string answer;
        do {
            if (!getline(cin, answer)) throw runtime_error("no input");
            if (answer.size() > 2 && answer[0] == '\x1e' && answer[1] == 'I')
                send({"ack", answer.substr(3)});
        } while (!answer.empty() && answer[0] == '\x1e');
        if (!answer.empty() && answer.back() == '\r') answer.pop_back();
        return Value(answer);
    }
    Value v = a[0];
    if (v.type == Value::BOOL && name != "str") v = Value(v.number);
    bool whole = v.type == Value::NUMBER;

    if (name == "str") return Value(v.show());
    if (name == "readfile" || name == "readlines") {
        if (v.type != Value::TEXT) throw runtime_error(name + " needs a file name");
        ifstream file(v.text);
        if (!file) throw runtime_error("cannot open file " + v.text);
        vector<Value> lines;
        string text, line;
        while (getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            text += (lines.empty() ? "" : "\n") + line;
            lines.push_back(Value(line));
            if (text.size() > 1000000) throw runtime_error("file too large");
        }
        return name == "readfile" ? Value(text) : Value::List(lines);
    }
    if (name == "writefile") {
        if (v.type != Value::TEXT) throw runtime_error("writefile needs a file name");
        ofstream file(v.text);
        if (!(file << a[1].show())) throw runtime_error("cannot write file " + v.text);
        return Value();
    }
    if (name == "sum") {
        if (v.type != Value::LIST) throw runtime_error("sum needs a list");
        Value total(0LL);
        for (const Value& x : *v.items) {
            x.asReal();
            total = calculate("+", total, x);
        }
        return total;
    }
    if (name == "len") {
        if (v.type == Value::DICT) return Value((long long)v.keys->size());
        if (v.type == Value::LIST) return Value((long long)v.items->size());
        if (v.type != Value::TEXT) throw runtime_error("len needs a text");
        long long n = 0;
        for (unsigned char c : v.text) n += (c & 0xC0) != 0x80;
        return Value(n);
    }
    if (name == "int") {
        if (whole) return v;
        if (v.type == Value::REAL) return Value(toWhole(v.real));
        double d = parseReal(v.text);
        if (v.text.find_first_of(".eE") != string::npos) throw runtime_error("invalid int text");
        return Value(toWhole(d));
    }
    if (name == "float")
        return Value::Real(v.type == Value::TEXT ? parseReal(v.text) : v.asReal());
    if (name == "min" || name == "max") {
        vector<Value> values = a.size() == 1 && v.type == Value::LIST ? *v.items : a;
        if (values.empty()) throw runtime_error(name + " of an empty list");
        Value best = values[0];
        for (const Value& x : values)
            if (name == "min" ? x.asReal() < best.asReal() : x.asReal() > best.asReal()) best = x;
        best.asReal();                     // التأكد أنه عدد
        return best;
    }
    if (name == "pow") return calculate("**", v, a[1]);
    if (name == "factorial") {
        long long n = v.asNumber(), r = 1;
        if (n < 0 || n > 20) throw runtime_error("factorial takes 0 to 20");
        for (long long k = 2; k <= n; k++) r *= k;
        return Value(r);
    }

    double x = v.asReal();
    if (name == "abs") {
        if (!whole) return Value::Real(fabs(x));
        return Value(v.number < 0 ? -v.number : v.number);
    }
    if (name == "floor") return whole ? v : Value(toWhole(floor(x)));
    if (name == "ceil") return whole ? v : Value(toWhole(ceil(x)));
    if (name == "round") {
        if (a.size() == 1) return whole ? v : Value(toWhole(nearbyint(x)));
        long long n = a[1].asNumber();
        if (n < 0 || n > 15) throw runtime_error("round digits must be 0 to 15");
        if (whole) return v;
        char buffer[400];
        snprintf(buffer, sizeof buffer, "%.*f", (int)n, x);
        return Value::Real(strtod(buffer, nullptr));
    }
    if (name == "log" && a.size() == 2) {
        double base = a[1].asReal();
        if (base == 1) throw runtime_error("log base cannot be 1");
        return Value::Real(log(x) / log(base));
    }
    double r = name == "sqrt" ? sqrt(x) : name == "sin" ? sin(x) : name == "cos" ? cos(x)
             : name == "tan" ? tan(x) : name == "asin" ? asin(x) : name == "acos" ? acos(x)
             : name == "atan" ? atan(x) : name == "log" ? log(x) : name == "log10" ? log10(x)
             : name == "log2" ? log2(x) : exp(x);
    return Value::Real(r);
}

// ---------- رسائل الأخطاء بالعربية ----------
// العربية في PristernIDLE وLinux، والإنجليزية في نافذة cmd لأنها لا ترسم الحروف العربية
bool arabic() {
    const char* wanted = getenv("PRISTERN_LANG");
    if (wanted && string(wanted) == "ar") return true;
    if (wanted && string(wanted) == "en") return false;
#ifdef _WIN32
    return !_isatty(_fileno(stdout));
#else
    return true;
#endif
}

string translated(const string& message) {
    static const char* table[][2] = {
        {"invalid or too complex pattern", "نمط غير صحيح أو معقد جدًا"},
        {"cannot do this with the file: {}", "تعذر تنفيذ العملية على الملف: {}"},
        {"extra {} without {}", "قوس {} زائد بلا قوس فتح"},
        {"expected {} but found {}", "المطلوب {} لكن وُجد {}"},
        {"expected {} to close {}", "المطلوب {} لإغلاق القوس {}"},
        {"expected } to close { in f-string", "المطلوب } لإغلاق القوس { داخل f"},
        {"expected {} values to unpack, got {}", "المطلوب {} من القيم للتفكيك، والموجود {}"},
        {"expected an indented block", "المطلوب كتلة بمسافة بادئة"},
        {"expected a whole number", "المطلوب عدد صحيح"},
        {"expected a number", "المطلوب عدد"},
        {"expected a widget or a layout", "المطلوب عنصر أو تخطيط"},
        {"expected {}", "المطلوب {}"},
        {"math error or number too large", "خطأ حسابي أو عدد كبير جدًا"},
        {"list too large", "القائمة كبيرة جدًا"},
        {"a key must be a text or a whole number", "المفتاح يجب أن يكون نصًا أو عددًا صحيحًا"},
        {"key not found: {}", "المفتاح غير موجود: {}"},
        {"dictionary too large", "القاموس كبير جدًا"},
        {"index out of range", "الفهرس خارج النطاق"},
        {"not a number: {}", "النص ليس عددًا: {}"},
        {"number too large", "العدد كبير جدًا"},
        {"cannot join a tuple with a list", "لا يمكن جمع صف مع قائمة"},
        {"division by zero", "القسمة على صفر"},
        {"missing closing quote", "علامة اقتباس غير مغلقة"},
        {"unknown character {}", "رمز غير معروف: {}"},
        {"use == to compare, not =", "للمقارنة استخدم == وليس ="},
        {"unexpected text after ptprint(...)", "رمز غير متوقع بعد ptprint"},
        {"unexpected {}", "رمز غير متوقع: {}"},
        {"invalid attribute name", "اسم الحقل غير صالح"},
        {"invalid update", "تحديث غير صالح"},
        {"invalid function name", "اسم دالة غير صالح"},
        {"invalid int text", "النص ليس عددًا صحيحًا"},
        {"invalid JSON", "نص JSON غير صحيح"},
        {"invalid character in the address", "رمز غير صالح في العنوان"},
        {"invalid {} name", "{} غير صالح"},
        {"a parameter without default cannot follow one with default", "معامل بلا قيمة افتراضية لا يأتي بعد معامل له قيمة"},
        {"repeated argument {}", "قيمة مسماة مكررة: {}"},
        {"a value without a name cannot follow a named one", "لا تأتي قيمة بلا اسم بعد قيمة مسماة"},
        {"single } in f-string, write }}", "قوس } وحيد داخل f، اكتب }}"},
        {"empty { } in f-string", "قوسان { } فارغان داخل f"},
        {"a value is missing after {}", "تنقص قيمة بعد {}"},
        {"a value is missing before {}", "تنقص قيمة قبل {}"},
        {"{} does not take named arguments", "{} لا تقبل قيمًا مسماة"},
        {"wrong number of arguments for {}", "عدد القيم غير صحيح للدالة {}"},
        {"indentation error", "خطأ في المسافات البادئة"},
        {"for needs 3 parts", "for تحتاج إلى ثلاثة أجزاء"},
        {"except without try", "except بلا try"},
        {"finally without try", "finally بلا try"},
        {"try needs except", "try تحتاج إلى except"},
        {"class must be at the top level", "class يكتب في المستوى الرئيسي فقط"},
        {"a class can contain only def", "الصنف يحتوي على def فقط"},
        {"a method needs self", "الطريقة تحتاج إلى self"},
        {"import is not allowed inside a function", "import غير مسموح داخل دالة"},
        {"{} outside a loop", "{} خارج حلقة"},
        {"return outside a function", "return خارج دالة"},
        {"global works only inside a function", "global تعمل داخل دالة فقط"},
        {"write import install first", "اكتب import install أولًا"},
        {"cannot open file {}", "تعذر فتح الملف {}"},
        {"cannot write file {}", "تعذر الكتابة في الملف {}"},
        {"no input", "لا توجد مدخلات"},
        {"{} needs a file name", "{} تحتاج إلى اسم ملف"},
        {"file too large", "الملف كبير جدًا"},
        {"sum needs a list", "sum تحتاج إلى قائمة"},
        {"len needs a text", "len تحتاج إلى نص أو قائمة"},
        {"{} of an empty list", "القائمة فارغة"},
        {"factorial takes 0 to 20", "factorial من 0 إلى 20"},
        {"round digits must be 0 to 15", "منازل round من 0 إلى 15"},
        {"log base cannot be 1", "أساس log لا يمكن أن يكون 1"},
        {"this file is not open for reading", "هذا الملف ليس مفتوحًا للقراءة"},
        {"this file is not open for writing", "هذا الملف ليس مفتوحًا للكتابة"},
        {"for needs a list, a text or a dictionary", "for تحتاج إلى قائمة أو نص أو قاموس"},
        {"cannot unpack this value", "لا يمكن تفكيك هذه القيمة"},
        {"range step cannot be zero", "خطوة range لا تكون صفرًا"},
        {"only lists and texts can be sliced", "التقطيع للقوائم والنصوص فقط"},
        {"slice step cannot be zero", "خطوة التقطيع لا تكون صفرًا"},
        {"a slice can only be set with =", "المقطع يغير بعلامة = فقط"},
        {"only list slices can be changed", "يمكن تغيير مقاطع القوائم فقط"},
        {"a slice needs a list of values", "المقطع يحتاج إلى قائمة قيم"},
        {"this slice needs {} values", "هذا المقطع يحتاج إلى {} من القيم"},
        {"join needs texts", "join تحتاج إلى نصوص"},
        {"find needs texts", "find تحتاج إلى نصوص"},
        {"{} needs texts", "{} تحتاج إلى نصوص"},
        {"text too large", "النص طويل جدًا"},
        {"split separator cannot be empty", "فاصل split لا يمكن أن يكون فارغًا"},
        {"replace cannot search for an empty text", "replace لا تبحث عن نص فارغ"},
        {"unknown method or wrong arguments: {}", "طريقة غير معروفة أو قيم غير صحيحة: {}"},
        {"unknown method {}", "طريقة غير معروفة: {}"},
        {"too much recursion", "استدعاء ذاتي أعمق من اللازم"},
        {"{} has no parameter {}", "{} ليس لها معامل {}"},
        {"two values for {}", "قيمتان للمعامل {}"},
        {"data too deeply nested", "البيانات متداخلة كثيرًا"},
        {"this value cannot be written as JSON", "لا يمكن تحويل هذه القيمة إلى JSON"},
        {"unsupported or damaged image (use PNG, JPG or BMP)", "صورة تالفة أو غير مدعومة (استخدم PNG أو JPG أو BMP)"},
        {"image size must be 1 to 8000", "أبعاد الصورة من 1 إلى 8000"},
        {"only gray and color JPG images are supported", "تدعم صور JPG الرمادية والملونة فقط"},
        {"size must be 1 to 8000", "الأبعاد من 1 إلى 8000"},
        {"the angle must be 90, 180 or 270", "الزاوية 90 أو 180 أو 270"},
        {"flip takes 1 (left to right) or 0 (top to bottom)", "flip تأخذ 1 (أفقي) أو 0 (رأسي)"},
        {"the crop is outside the image", "منطقة القص خارج الصورة"},
        {"the address must start with http:// or https://", "العنوان يجب أن يبدأ بـ http:// أو https://"},
        {"cannot download the address", "تعذر تنزيل العنوان"},
        {"the page is too large", "الصفحة كبيرة جدًا"},
        {"sleep takes 0 to 60 seconds", "sleep من 0 إلى 60 ثانية"},
        {"from_json needs a text", "from_json تحتاج إلى نص"},
        {"too many widgets", "العناصر كثيرة جدًا"},
        {"pass a function name without ( )", "المطلوب اسم دالة دون قوسين"},
        {"pass your own function name without ( )", "المطلوب اسم دالة من برنامجك دون قوسين"},
        {"the function {} must take {} values", "عدد معاملات الدالة {} يجب أن يكون {}"},
        {"cannot save data", "تعذر حفظ البيانات"},
        {"BoxLayout takes \"vertical\" or \"horizontal\"", "BoxLayout تأخذ \"vertical\" أو \"horizontal\""},
        {"the widget was already added", "العنصر مضاف من قبل"},
        {"a layout cannot contain itself", "لا يمكن وضع التخطيط داخل نفسه"},
        {"{} needs a window first: {}", "{} يحتاج إلى نافذة أولًا: {}"},
        {"screen size must be 50 to 800", "أبعاد الشاشة من 50 إلى 800"},
        {"keys are: left right up down space", "المفاتيح المتاحة: left right up down space"},
        {"this value is not a function", "هذه القيمة ليست دالة"},
        {"write open(name, mode)", "اكتب: open(name, mode)"},
        {"the mode must be r, w or a", "النمط يجب أن يكون r أو w أو a"},
        {"unknown function {}", "دالة غير معروفة: {}"},
        {"undefined or unexpected: {}", "غير معرّف: {}"},
        {"super works only inside a method of a child class", "super تعمل داخل طريقة في صنف ابن فقط"},
        {"unknown attribute {}", "حقل غير معروف: {}"},
        {"only objects have attributes", "الحقول للكائنات فقط"},
        {"sort has no parameter {}", "sort ليس لها معامل {}"},
        {"cannot compare different types", "لا يمكن مقارنة نوعين مختلفين"},
        {"{} does not work on this value", "{} لا تعمل على هذه القيمة"},
        {"a tuple cannot be changed", "الصف (tuple) لا يتغير"},
        {"the value is not in the list", "القيمة غير موجودة في القائمة"},
        {"in needs a list, a dictionary or a text", "in تحتاج إلى قائمة أو قاموس أو نص"},
        {"this value cannot be indexed", "لا يمكن فهرسة هذه القيمة"},
        {"{} is not defined, use let", "{} غير معرّف، استخدم let"},
        {"only the text of a widget can be changed", "يمكن تغيير نص العنصر فقط"},
        {"only list and dictionary items can be changed", "يمكن تغيير عناصر القوائم والقواميس فقط"},
        {"{} windows need PristernIDLE.exe: open the file there and press F5", "نوافذ {} تحتاج إلى PristernIDLE.exe: افتح الملف فيه واضغط F5"},
        {"cannot find module {}", "الوحدة غير موجودة: {}"},
        {"{} already exists, use {} = ...", "{} موجود مسبقًا، استخدم {} = ..."},
        {"{} already exists", "{} موجود مسبقًا"},
        {"unknown parent class {}", "الصنف الأب غير معروف: {}"},
        {"a class cannot inherit itself", "الصنف لا يرث من نفسه"},
        {"{} is already a local variable", "{} متغير محلي من قبل"},
        {"raise needs a message", "raise تحتاج إلى رسالة"},
        {"with needs open(...)", "with تحتاج إلى open(...)"},
    };
    for (const auto& row : table) {
        // القالب فيه {} مكان الأجزاء المتغيرة
        string from = row[0];
        vector<string> pieces, found;
        for (size_t at = 0;;) {
            size_t hole = from.find("{}", at);
            pieces.push_back(from.substr(at, hole == string::npos ? string::npos : hole - at));
            if (hole == string::npos) break;
            at = hole + 2;
        }
        if (message.compare(0, pieces[0].size(), pieces[0]) != 0) continue;
        size_t at = pieces[0].size(), k = 1;
        for (; k < pieces.size(); k++) {
            size_t next = pieces[k].empty() ? (k + 1 == pieces.size() ? message.size() : string::npos)
                                            : message.find(pieces[k], at);
            if (next == string::npos) break;
            found.push_back(message.substr(at, next - at));
            at = next + pieces[k].size();
        }
        if (k < pieces.size() || at != message.size()) continue;
        string result = row[1];
        size_t place = 0;
        for (const string& part : found) {
            place = result.find("{}", place);
            if (place == string::npos) break;
            result.replace(place, 2, part);
            place += part.size();
        }
        return result;
    }
    return message;
}

string messageOf(const exception& e) {
    return arabic() && !dynamic_cast<const UserError*>(&e) ? translated(e.what()) : string(e.what());
}

string arabicHint(const string& m) {
    static const char* hints[][2] = {
        {"دالة غير معروفة: print", "الطباعة في Pristern تكون بالأمر ptprint(...)"},
        {"دالة غير معروفة", "عرّف الدالة بـ def قبل استدعائها، وتأكد من كتابة اسمها."},
        {"موجود مسبقًا", "استخدم let عند الإنشاء فقط، وللتغيير اكتب: name = value"},
        {"غير معرّف", "أنشئ المتغير أولًا: let name = value ، وتأكد من كتابة اسمه."},
        {"المطلوب :", "أسطر if و elif و else و while و for و def تنتهي بـ :"},
        {"المطلوب (", "ضع القوسين ( ) بعد if و while و for و ptprint."},
        {"المطلوب )", "كل قوس ( يحتاج إلى قوس إغلاق )."},
        {"المطلوب ]", "كل قوس [ يحتاج إلى قوس إغلاق ]."},
        {"المطلوب ,", "افصل بين القيم بفاصلة."},
        {"كتلة بمسافة", "بعد السطر المنتهي بـ : ابدأ السطر التالي بأربع مسافات."},
        {"المسافات البادئة", "أسطر الكتلة الواحدة تبدأ بالعدد نفسه من المسافات."},
        {"القسمة على صفر", "افحص المقسوم عليه أولًا: if (b != 0):"},
        {"اقتباس", "النص يبدأ وينتهي بعلامة الاقتباس نفسها."},
        {"رمز غير معروف", "احذف هذا الرمز، فاللغة لا تستخدمه."},
        {"خارج النطاق", "الفهرس يبدأ من 0 وينتهي عند len(list) - 1."},
        {"عدد القيم", "مرّر للدالة العدد الذي تنتظره من القيم."},
        {"المطلوب عدد", "هنا يلزم عدد، ويمكن تحويل النص بـ int(x) أو float(x)."},
        {"نوعين مختلفين", "قارن عددًا بعدد أو نصًا بنص."},
        {"حقل غير معروف", "أنشئه أولًا داخل init هكذا: self.name = value"},
        {"super تعمل", "اكتب super().name() داخل طريقة في class Child(Parent)."},
        {"الصنف الأب", "اكتب الصنف الأب قبل الصنف الابن."},
        {"تحتاج إلى self", "أول معامل في الطريقة هو self: def bark(self):"},
        {"طريقة غير معروفة", "تأكد من اسم الطريقة داخل الصنف."},
        {"لا يتغير", "الصف ثابت. استخدم قائمة [ ] إن أردت تغييره."},
        {"للتفكيك", "عدد الأسماء يجب أن يساوي عدد القيم."},
        {"مسماة", "اكتب القيم بالترتيب دون name=."},
        {"تحتاج إلى except", "بعد كتلة try اكتب except: بنفس المسافة."},
        {"except بلا try", "تأتي except مباشرة بعد كتلة try."},
        {"داخل f", "اكتب القيم هكذا: f\"Score: {score}\""},
        {"المفتاح غير موجود", "افحصه أولًا: if (key in d): أو استخدم d.get(key, default)"},
        {"وليس =", "علامة = واحدة للتخزين، و == للمقارنة."},
        {"زائد", "احذف القوس الزائد أو أضف قوس الفتح."},
        {"تنقص قيمة", "اكتب هناك عددًا أو نصًا أو متغيرًا."},
        {"خارج حلقة", "break و continue تعملان داخل for أو while فقط."},
        {"استدعاء ذاتي", "تأكد أن للدالة شرطًا يوقف استدعاء نفسها."},
        {"لا نهائية", "تأكد أن قيمة الشرط تتغير داخل الحلقة، مثل i++"},
        {"غير مكتمل", "ينقص شيء في آخر السطر."},
        {"غير متوقع", "احذف الزيادة، أو اكتب كل أمر في سطر مستقل."},
        {"غير صالح", "الاسم يبدأ بحرف إنجليزي ولا يكون من كلمات اللغة."},
        {"تعذر فتح الملف", "تأكد من اسم الملف، وأنه في مجلد البرنامج."},
        {"الوحدة غير موجودة", "ملف name.ptn يجب أن يكون في المجلد نفسه."},
    };
    for (const auto& h : hints)
        if (m.find(h[0]) != string::npos) return h[1];
    return "راجع كتابة هذا السطر.";
}

typedef vector<pair<string, Value>> Named;
// القيم المرتبة، وتجمع المسماة منها في named
vector<Value> evaluateArgs(const vector<E>& list, Named& named, size_t from = 0) {
    vector<Value> values;
    for (size_t k = from; k < list.size(); k++) {
        if (list[k]->kind == "named") named.push_back({list[k]->text, evaluate(list[k]->kids[0])});
        else values.push_back(evaluate(list[k]));
    }
    return values;
}
void noNames(const Named& named, const string& name) {
    if (!named.empty()) throw runtime_error(name + " does not take named arguments");
}

vector<Value> evaluateAll(const vector<E>& list, size_t from = 0) {
    vector<Value> values;
    for (size_t k = from; k < list.size(); k++) values.push_back(evaluate(list[k]));
    return values;
}

Value tupleOf(const vector<Value>& v) { Value r = Value::List(v); r.frozen = true; return r; }

// العناصر التي تمر عليها for
vector<Value> itemsOf(const Value& source) {
    if (source.type == Value::LIST) return *source.items;
    if (source.type == Value::TEXT) return characters(source.text);
    if (source.type == Value::DICT) return *source.keys;
    if (source.file) {
        if (!source.file->readable) throw runtime_error("this file is not open for reading");
        vector<Value> lines;
        string line;
        while (getline(source.file->stream, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(Value(line));
            if (lines.size() > 100000) throw runtime_error("file too large");
        }
        return lines;
    }
    throw runtime_error("for needs a list, a text or a dictionary");
}

// يوزع قيمة على عدة أسماء
vector<Value> unpack(const Value& v, size_t count) {
    if (v.type != Value::LIST && v.type != Value::TEXT) throw runtime_error("cannot unpack this value");
    vector<Value> parts = itemsOf(v);
    if (parts.size() != count)
        throw runtime_error("expected " + to_string(count) + " values to unpack, got " + to_string(parts.size()));
    return parts;
}

// حدود range: البداية والنهاية والخطوة
void rangeLimits(const vector<Value>& a, long long& from, long long& to, long long& step) {
    if (a.empty() || a.size() > 3) throw runtime_error("wrong number of arguments for range");
    from = a.size() > 1 ? a[0].asNumber() : 0;
    to = a.size() > 1 ? a[1].asNumber() : a[0].asNumber();
    step = a.size() > 2 ? a[2].asNumber() : 1;
    if (!step) throw runtime_error("range step cannot be zero");
    const long long big = 1000000000000000LL;
    if (llabs(from) > big || llabs(to) > big || llabs(step) > big) throw runtime_error("number too large");
}

Value slice(const Value& source, const Value& from, const Value& to, const Value& step) {
    if (source.type != Value::LIST && source.type != Value::TEXT) throw runtime_error("only lists and texts can be sliced");
    vector<Value> all = source.type == Value::LIST ? *source.items : characters(source.text);
    long long n = (long long)all.size(), s = step.type == Value::NONE ? 1 : step.asNumber();
    if (!s) throw runtime_error("slice step cannot be zero");
    s = max(-1000000LL, min(1000000LL, s));
    auto edge = [&](const Value& v, long long missing) {
        if (v.type == Value::NONE) return missing;
        long long k = v.asNumber();
        if (k < 0) k = max(k + n, s < 0 ? -1LL : 0LL);
        return min(k, s < 0 ? n - 1 : n);
    };
    long long a = edge(from, s < 0 ? n - 1 : 0), b = edge(to, s < 0 ? -1 : n);
    vector<Value> out;
    for (long long k = a; s > 0 ? k < b : k > b; k += s) out.push_back(all[(size_t)k]);
    if (source.type == Value::TEXT) {
        string r;
        for (const Value& c : out) r += c.text;
        return Value(r);
    }
    Value r = Value::List(out);
    r.frozen = source.frozen;
    return r;
}

void setSlice(Value& target, const Value& from, const Value& to, const Value& step, const Value& source) {
    if (target.type != Value::LIST) throw runtime_error("only list slices can be changed");
    if (target.frozen) throw runtime_error("a tuple cannot be changed");
    if (source.type != Value::LIST && source.type != Value::TEXT && source.type != Value::DICT)
        throw runtime_error("a slice needs a list of values");
    vector<Value> values = itemsOf(source);              // نسخة، فقد تكون القائمة نفسها
    long long n = (long long)target.items->size(), s = step.type == Value::NONE ? 1 : step.asNumber();
    if (!s) throw runtime_error("slice step cannot be zero");
    s = max(-1000000LL, min(1000000LL, s));
    auto edge = [&](const Value& v, long long missing) {
        if (v.type == Value::NONE) return missing;
        long long k = v.asNumber();
        if (k < 0) k = max(k + n, s < 0 ? -1LL : 0LL);
        return min(k, s < 0 ? n - 1 : n);
    };
    long long a = edge(from, s < 0 ? n - 1 : 0), b = edge(to, s < 0 ? -1 : n);
    if (s == 1) {
        b = max(a, b);
        if (target.items->size() - (b - a) + values.size() > 100000) throw runtime_error("list too large");
        target.items->erase(target.items->begin() + a, target.items->begin() + b);
        target.items->insert(target.items->begin() + a, values.begin(), values.end());
        return;
    }
    vector<long long> places;
    for (long long k = a; s > 0 ? k < b : k > b; k += s) places.push_back(k);
    if (places.size() != values.size())
        throw runtime_error("this slice needs " + to_string(places.size()) + " values");
    for (size_t k = 0; k < places.size(); k++) (*target.items)[(size_t)places[k]] = values[k];
}

// دوال النصوص: upper lower split replace strip find join
Value textMethod(const string& s, const string& method, const vector<Value>& a) {
    if (method == "join" && a.size() == 1) {
        string r;
        bool first = true;
        for (const Value& v : itemsOf(a[0])) {
            if (v.type != Value::TEXT) throw runtime_error("join needs texts");
            r += (first ? "" : s) + v.text;
            first = false;
            if (r.size() > 100000) throw runtime_error("text too large");
        }
        return Value(r);
    }
    if (method == "find" && (a.size() == 1 || a.size() == 2)) {
        if (a[0].type != Value::TEXT) throw runtime_error("find needs texts");
        vector<Value> letters = characters(s);
        long long n = (long long)letters.size(), start = a.size() == 2 ? a[1].asNumber() : 0;
        if (start < 0) start = max(0LL, start + n);
        if (start > n) return Value(-1LL);
        size_t byte = 0;
        for (long long k = 0; k < start; k++) byte += letters[(size_t)k].text.size();
        size_t found = s.find(a[0].text, byte);
        if (found == string::npos) return Value(-1LL);
        for (; byte < found; start++) byte += letters[(size_t)start].text.size();
        return Value(start);
    }
    for (const Value& v : a)
        if (v.type != Value::TEXT) throw runtime_error(method + " needs texts");
    if ((method == "strip" || method == "lstrip" || method == "rstrip") && a.size() <= 1) {
        vector<Value> letters = characters(s);
        set<string> drop = {" ", "\t", "\n", "\r"};
        if (a.size() == 1) {
            drop.clear();
            for (const Value& c : characters(a[0].text)) drop.insert(c.text);
        }
        size_t from = 0, to = letters.size();
        if (method != "rstrip") while (from < to && drop.count(letters[from].text)) from++;
        if (method != "lstrip") while (to > from && drop.count(letters[to - 1].text)) to--;
        string r;
        for (size_t k = from; k < to; k++) r += letters[k].text;
        return Value(r);
    }
    if ((method == "startswith" || method == "endswith") && a.size() == 1) {
        if (a[0].type != Value::TEXT) throw runtime_error(method + " needs texts");
        const string& part = a[0].text;
        bool ok = part.size() <= s.size() &&
                  s.compare(method == "startswith" ? 0 : s.size() - part.size(), part.size(), part) == 0;
        return Value::Bool(ok);
    }
    if (method == "count" && a.size() == 1) {
        if (a[0].type != Value::TEXT) throw runtime_error("count needs texts");
        const string& part = a[0].text;
        if (part.empty()) return Value((long long)characters(s).size() + 1);
        long long n = 0;
        for (size_t at = s.find(part); at != string::npos; at = s.find(part, at + part.size())) n++;
        return Value(n);
    }
    if (method == "isdigit" && a.empty())
        return Value::Bool(!s.empty() && s.find_first_not_of("0123456789") == string::npos);
    if ((method == "upper" || method == "lower") && a.empty()) {
        string r = s;
        for (char& c : r)
            if ((unsigned char)c < 128) c = (char)(method == "upper" ? toupper(c) : tolower(c));
        return Value(r);
    }
    if (method == "split" && a.size() <= 1) {
        vector<Value> parts;
        if (a.empty()) {                       // التقسيم عند المسافات
            string word;
            for (char c : s + " ") {
                if (!isspace((unsigned char)c)) word += c;
                else if (!word.empty()) { parts.push_back(Value(word)); word.clear(); }
            }
        } else {
            const string& sep = a[0].text;
            if (sep.empty()) throw runtime_error("split separator cannot be empty");
            size_t start = 0, found;
            while ((found = s.find(sep, start)) != string::npos) {
                parts.push_back(Value(s.substr(start, found - start)));
                start = found + sep.size();
            }
            parts.push_back(Value(s.substr(start)));
        }
        return Value::List(parts);
    }
    if (method == "replace" && a.size() == 2) {
        const string &from = a[0].text, &to = a[1].text;
        if (from.empty()) throw runtime_error("replace cannot search for an empty text");
        string r;
        size_t start = 0, found;
        while ((found = s.find(from, start)) != string::npos) {
            r += s.substr(start, found - start) + to;
            start = found + from.size();
            if (r.size() > 100000) throw runtime_error("text too large");
        }
        return Value(r + s.substr(start));
    }
    throw runtime_error("unknown method or wrong arguments: " + method);
}

string superClass;                     // أب صنف الطريقة التي تعمل الآن
Value currentSelf;

// ينفذ دالة أو طريقة بقيم جاهزة
Value invoke(const S& f, const vector<Value>& args, const string& name, const Named& named = Named()) {
    size_t required = f->params.size() - f->defaults.size();
    if (args.size() > f->params.size() || (named.empty() && args.size() < required))
        throw runtime_error("wrong number of arguments for " + name);
    if (scopes.size() > 100) throw runtime_error("too much recursion");
    Scope local = f->captured;
    set<size_t> given;
    for (size_t k = 0; k < args.size(); k++) { local[f->params[k]] = args[k]; given.insert(k); }
    for (const auto& n : named) {
        size_t k = find(f->params.begin(), f->params.end(), n.first) - f->params.begin();
        if (k == f->params.size()) throw runtime_error(name + " has no parameter " + n.first);
        if (!given.insert(k).second) throw runtime_error("two values for " + n.first);
        local[n.first] = n.second;
    }
    for (size_t k = 0; k < f->params.size(); k++) {
        if (given.count(k)) continue;
        if (k < required) throw runtime_error("wrong number of arguments for " + name);
        local[f->params[k]] = f->values[k - required];
    }
    int line = currentLine;
    string text = currentText, module = currentModule;
    scopes.push_back(local);
    string outerSuper = superClass;
    Value outerSelf = currentSelf;
    superClass = f->op;
    currentSelf = f->op.empty() ? Value() : args[0];
    Value result;
    if (run(f->body) == RETURN) result = returned;
    scopes.pop_back();
    superClass = outerSuper;
    currentSelf = outerSelf;
    currentLine = line;
    currentText = text;
    currentModule = module;
    return result;
}

// يبحث عن الطريقة في الصنف ثم في آبائه
S findMethod(string className, const string& name) {
    while (!className.empty()) {
        S c = classes[className];
        for (const S& m : c->body)
            if (m->name == name) return m;
        className = c->op;
    }
    return S();
}

// ---------- الدوال الأصلية لمكتبات time و json و sound و python ----------
set<string> nativeModules;

string toJson(const Value& v, int depth = 0) {
    if (depth > 50) throw runtime_error("data too deeply nested");
    if (v.type == Value::NONE) return "null";
    if (v.type == Value::BOOL) return v.number ? "true" : "false";
    if (v.type == Value::NUMBER || v.type == Value::REAL) return v.show();
    if (v.type == Value::TEXT) {
        string r = "\"";
        for (unsigned char c : v.text) {
            if (c == '"' || c == '\\') { r += '\\'; r += c; }
            else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); r += b; }
            else r += c;
        }
        return r + "\"";
    }
    if (v.type == Value::LIST) {
        string r = "[";
        for (size_t k = 0; k < v.items->size(); k++)
            r += (k ? "," : "") + toJson((*v.items)[k], depth + 1);
        return r + "]";
    }
    if (v.type == Value::DICT) {
        string r = "{";
        for (size_t k = 0; k < v.keys->size(); k++)
            r += (k ? "," : "") + toJson(Value((*v.keys)[k].show()), depth + 1) + ":" + toJson((*v.items)[k], depth + 1);
        return r + "}";
    }
    throw runtime_error("this value cannot be written as JSON");
}

struct JsonReader {
    const string& s;
    size_t i = 0;
    void space() { while (i < s.size() && isspace((unsigned char)s[i])) i++; }
    bool accept(char c) { space(); if (i < s.size() && s[i] == c) { i++; return true; } return false; }
    void expect(char c) { if (!accept(c)) throw runtime_error("invalid JSON"); }
    unsigned hex() {
        if (i + 4 > s.size()) throw runtime_error("invalid JSON");
        unsigned n = (unsigned)stoul(s.substr(i, 4), nullptr, 16);
        i += 4;
        return n;
    }
    string text() {
        expect('"');
        string r;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\' || i >= s.size()) { r += c; continue; }
            c = s[i++];
            if (c == 'n') r += '\n';
            else if (c == 't') r += '\t';
            else if (c == 'r') r += '\r';
            else if (c == 'b') r += '\b';
            else if (c == 'f') r += '\f';
            else if (c == 'u') {
                unsigned n = hex();
                if (n >= 0xD800 && n < 0xDC00 && s.compare(i, 2, "\\u") == 0) {
                    i += 2;
                    n = 0x10000 + ((n - 0xD800) << 10) + (hex() - 0xDC00);
                }
                if (n < 0x80) r += (char)n;
                else {
                    int extra = n < 0x800 ? 1 : n < 0x10000 ? 2 : 3;
                    r += (char)((0xF00 >> (extra + 1) & 0xFF) | (n >> (6 * extra)));
                    while (extra--) r += (char)(0x80 | ((n >> (6 * extra)) & 0x3F));
                }
            } else r += c;
        }
        expect('"');
        return r;
    }
    Value value(int depth = 0) {
        if (depth > 50) throw runtime_error("invalid JSON");
        space();
        if (i < s.size() && s[i] == '"') return Value(text());
        if (accept('[')) {
            vector<Value> list;
            while (!accept(']')) {
                list.push_back(value(depth + 1));
                if (!accept(',')) { expect(']'); break; }
            }
            return Value::List(list);
        }
        if (accept('{')) {
            Value d = Value::Dict();
            while (!accept('}')) {
                Value key(text());
                expect(':');
                Value v = value(depth + 1);
                entry(d, key, true) = v;
                if (!accept(',')) { expect('}'); break; }
            }
            return d;
        }
        if (s.compare(i, 4, "true") == 0) { i += 4; return Value::Bool(true); }
        if (s.compare(i, 5, "false") == 0) { i += 5; return Value::Bool(false); }
        if (s.compare(i, 4, "null") == 0) { i += 4; return Value(); }
        size_t start = i;
        while (i < s.size() && string("+-0123456789.eE").find(s[i]) != string::npos) i++;
        string n = s.substr(start, i - start);
        if (n.empty()) throw runtime_error("invalid JSON");
        return n.find_first_of(".eE") == string::npos ? Value(stoll(n)) : Value::Real(stod(n));
    }
};

Value fromJson(const string& s) {
    JsonReader reader{s};
    Value v = reader.value();
    reader.space();
    if (reader.i != s.size()) throw runtime_error("invalid JSON");
    return v;
}

// ---------- صور PNG و JPG و BMP لمكتبة opencv ----------
struct Image { int w, h; vector<unsigned char> p; };   // RGB بترتيب BGR

unsigned readNumber(const string& s, size_t at, int bytes) {
    unsigned n = 0;
    for (int k = bytes - 1; k >= 0; k--) n = (n << 8) | (unsigned char)s[at + k];
    return n;
}

// ---------- فك وكتابة PNG ----------
[[noreturn]] void badImage() { throw runtime_error("unsupported or damaged image (use PNG, JPG or BMP)"); }

void checkSize(long long w, long long h) {
    if (w < 1 || h < 1 || w > 8000 || h > 8000) throw runtime_error("image size must be 1 to 8000");
}

// فك ضغط deflate
struct Inflater {
    const string& in; size_t at; unsigned bits = 0; int count = 0;
    struct Table { int n[16]; int symbol[288]; };
    int bit() {
        if (!count) { if (at >= in.size()) badImage(); bits = (unsigned char)in[at++]; count = 8; }
        int b = bits & 1; bits >>= 1; count--; return b;
    }
    int take(int n) { int v = 0; for (int k = 0; k < n; k++) v |= bit() << k; return v; }
    static void build(Table& t, const int* length, int total) {
        int offset[16] = {0};
        for (int k = 0; k < 16; k++) t.n[k] = 0;
        for (int k = 0; k < total; k++) t.n[length[k]]++;
        t.n[0] = 0;
        for (int k = 1; k < 16; k++) offset[k] = offset[k - 1] + t.n[k - 1];
        for (int k = 0; k < total; k++) if (length[k]) t.symbol[offset[length[k]]++] = k;
    }
    int decode(const Table& t) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++) {
            code |= bit();
            if (code - first < t.n[len]) return t.symbol[index + code - first];
            index += t.n[len]; first = (first + t.n[len]) << 1; code <<= 1;
        }
        badImage();
    }
    string run(size_t limit) {
        static const int lenBase[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        static const int lenExtra[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        static const int disBase[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        static const int disExtra[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
        string out;
        for (int last = 0; !last;) {
            last = bit();
            int type = take(2);
            if (type == 0) {
                count = 0;
                if (at + 4 > in.size()) badImage();
                size_t n = (unsigned char)in[at] | ((unsigned char)in[at + 1] << 8);
                at += 4;
                if (at + n > in.size() || out.size() + n > limit) badImage();
                out.append(in, at, n); at += n;
                continue;
            }
            if (type == 3) badImage();
            Table literal, distance;
            int length[320] = {0};
            if (type == 1) {
                for (int k = 0; k < 288; k++) length[k] = k < 144 ? 8 : k < 256 ? 9 : k < 280 ? 7 : 8;
                build(literal, length, 288);
                for (int k = 0; k < 30; k++) length[k] = 5;
                build(distance, length, 30);
            } else {
                static const int order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                int nl = take(5) + 257, nd = take(5) + 1, nc = take(4) + 4;
                int small[19] = {0};
                for (int k = 0; k < nc; k++) small[order[k]] = take(3);
                Table codes;
                build(codes, small, 19);
                for (int k = 0; k < nl + nd;) {
                    int s = decode(codes), repeat = 1, value = s;
                    if (s == 16) { if (!k) badImage(); value = length[k - 1]; repeat = 3 + take(2); }
                    else if (s == 17) { value = 0; repeat = 3 + take(3); }
                    else if (s == 18) { value = 0; repeat = 11 + take(7); }
                    if (k + repeat > nl + nd) badImage();
                    while (repeat--) length[k++] = value;
                }
                build(literal, length, nl);
                build(distance, length + nl, nd);
            }
            for (;;) {
                int s = decode(literal);
                if (s == 256) break;
                if (s < 256) { if (out.size() >= limit) badImage(); out += (char)s; continue; }
                s -= 257;
                if (s >= 29) badImage();
                int len = lenBase[s] + take(lenExtra[s]), d = decode(distance);
                if (d >= 30) badImage();
                size_t back = disBase[d] + take(disExtra[d]);
                if (back > out.size() || out.size() + len > limit) badImage();
                for (int k = 0; k < len; k++) out += out[out.size() - back];
            }
        }
        return out;
    }
};

unsigned bigNumber(const string& s, size_t at, int bytes) {
    if (at + bytes > s.size()) badImage();
    unsigned n = 0;
    for (int k = 0; k < bytes; k++) n = (n << 8) | (unsigned char)s[at + k];
    return n;
}

Image loadPng(const string& s) {
    long long w = 0, h = 0;
    int depth = 0, type = 0, interlace = 0;
    string data, palette, alpha;
    for (size_t at = 8; at + 12 <= s.size();) {
        size_t n = bigNumber(s, at, 4);
        if (n > s.size() - at - 12) badImage();
        string kind = s.substr(at + 4, 4), body = s.substr(at + 8, n);
        if (kind == "IHDR") {
            w = bigNumber(body, 0, 4); h = bigNumber(body, 4, 4);
            depth = bigNumber(body, 8, 1); type = bigNumber(body, 9, 1); interlace = bigNumber(body, 12, 1);
        } else if (kind == "PLTE") palette = body;
        else if (kind == "tRNS") alpha = body;
        else if (kind == "IDAT") data += body;
        else if (kind == "IEND") break;
        at += n + 12;
    }
    checkSize(w, h);
    int channels = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (!channels || interlace > 1 || data.size() < 3 ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) ||
        (depth < 8 && type != 0 && type != 3) || (depth == 16 && type == 3)) badImage();
    Inflater inflater{data, 2};
    string raw = inflater.run((size_t)h * ((size_t)w * channels * depth / 8 + 1) + 8 * (size_t)h + 64);
    Image image{(int)w, (int)h, vector<unsigned char>((size_t)(w * h) * 3)};
    static const int x0[] = {0,4,0,2,0,1,0}, y0[] = {0,0,4,0,2,0,1}, dx[] = {8,8,4,4,2,2,1}, dy[] = {8,8,8,4,4,2,2};
    size_t at = 0, step = (channels * depth + 7) / 8;
    for (int pass = 0; pass < (interlace ? 7 : 1); pass++) {
        int sx = interlace ? x0[pass] : 0, sy = interlace ? y0[pass] : 0;
        int mx = interlace ? dx[pass] : 1, my = interlace ? dy[pass] : 1;
        long long pw = (w - sx + mx - 1) / mx, ph = (h - sy + my - 1) / my;
        if (pw <= 0 || ph <= 0) continue;
        size_t row = (pw * channels * depth + 7) / 8;
        vector<unsigned char> before(row, 0), line(row);
        for (long long y = 0; y < ph; y++) {
            if (at + row + 1 > raw.size()) badImage();
            int filter = (unsigned char)raw[at++];
            if (filter > 4) badImage();
            for (size_t k = 0; k < row; k++) {
                int a = k >= step ? line[k - step] : 0, b = before[k], c = k >= step ? before[k - step] : 0, add = 0;
                if (filter == 1) add = a;
                else if (filter == 2) add = b;
                else if (filter == 3) add = (a + b) / 2;
                else if (filter == 4) {
                    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
                    add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
                }
                line[k] = (unsigned char)((unsigned char)raw[at++] + add);
            }
            for (long long x = 0; x < pw; x++) {
                int v[4] = {0, 0, 0, 0};
                for (int c = 0; c < channels; c++) {
                    size_t n = (size_t)x * channels + c;
                    if (depth == 8) v[c] = line[n];
                    else if (depth == 16) v[c] = line[n * 2] * 256 + line[n * 2 + 1];
                    else v[c] = (line[n * depth / 8] >> (8 - depth - n * depth % 8)) & ((1 << depth) - 1);
                }
                int r, g, b, a = 255;
                auto byte = [&](int value) { return depth == 16 ? value >> 8 : value * 255 / ((1 << depth) - 1); };
                if (type == 3) {
                    size_t i = v[0];
                    if (i * 3 + 3 > palette.size()) badImage();
                    r = (unsigned char)palette[i * 3]; g = (unsigned char)palette[i * 3 + 1]; b = (unsigned char)palette[i * 3 + 2];
                    if (i < alpha.size()) a = (unsigned char)alpha[i];
                } else {
                    bool color = type == 2 || type == 6;
                    r = byte(v[0]); g = color ? byte(v[1]) : r; b = color ? byte(v[2]) : r;
                    if (type == 4) a = byte(v[1]);
                    if (type == 6) a = byte(v[3]);
                    if ((type == 0 && alpha.size() >= 2 && v[0] == (int)bigNumber(alpha, 0, 2)) ||
                        (type == 2 && alpha.size() >= 6 && v[0] == (int)bigNumber(alpha, 0, 2) &&
                         v[1] == (int)bigNumber(alpha, 2, 2) && v[2] == (int)bigNumber(alpha, 4, 2))) a = 0;
                }
                unsigned char* out = &image.p[((size_t)(sy + y * my) * w + sx + x * mx) * 3];
                // الشفافية تُدمج مع خلفية بيضاء
                out[0] = (unsigned char)((b * a + 255 * (255 - a)) / 255);
                out[1] = (unsigned char)((g * a + 255 * (255 - a)) / 255);
                out[2] = (unsigned char)((r * a + 255 * (255 - a)) / 255);
            }
            before = line;
        }
    }
    return image;
}

string pngFile(const Image& image) {
    string raw, out = "\x89PNG\r\n\x1a\n";
    size_t row = (size_t)image.w * 3;
    for (int y = 0; y < image.h; y++) {
        raw += (char)1;                              // مرشح الفرق عن البكسل السابق
        const unsigned char* p = &image.p[(size_t)y * row];
        for (size_t k = 0; k < row; k++) {
            size_t c = k - k % 3 + 2 - k % 3;        // من BGR إلى RGB
            raw += (char)(p[c] - (k >= 3 ? p[c - 3] : 0));
        }
    }
    // ضغط deflate بجدول ثابت مع بحث بسيط عن التكرار
    string z = "\x78\x01";
    unsigned buffer = 0; int used = 0;
    auto put = [&](unsigned v, int n) {
        for (int k = 0; k < n; k++) {
            buffer |= ((v >> k) & 1) << used;
            if (++used == 8) { z += (char)buffer; buffer = 0; used = 0; }
        }
    };
    auto code = [&](unsigned v, int n) { for (int k = n - 1; k >= 0; k--) put((v >> k) & 1, 1); };
    auto symbol = [&](int s) {
        if (s < 144) code(0x30 + s, 8); else if (s < 256) code(0x190 + s - 144, 9);
        else if (s < 280) code(s - 256, 7); else code(0xC0 + s - 280, 8);
    };
    static const int lenBase[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const int lenExtra[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const int disBase[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const int disExtra[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    put(1, 1); put(1, 2);
    vector<long long> seen(65536, -1);
    for (size_t i = 0; i < raw.size();) {
        size_t len = 0, back = 0;
        if (i + 3 <= raw.size()) {
            unsigned h = (((unsigned char)raw[i] << 10) ^ ((unsigned char)raw[i + 1] << 5) ^ (unsigned char)raw[i + 2]) & 65535;
            long long p = seen[h];
            seen[h] = (long long)i;
            if (p >= 0 && i - p <= 32768) {
                while (len < 258 && i + len < raw.size() && raw[p + len] == raw[i + len]) len++;
                back = i - p;
            }
        }
        if (len < 3) { symbol((unsigned char)raw[i++]); continue; }
        int l = 28; while (lenBase[l] > (int)len) l--;
        symbol(257 + l); put((unsigned)len - lenBase[l], lenExtra[l]);
        int d = 29; while (disBase[d] > (int)back) d--;
        code(d, 5); put((unsigned)back - disBase[d], disExtra[d]);
        i += len;
    }
    symbol(256);
    if (used) z += (char)buffer;
    unsigned a = 1, b = 0;
    for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    auto big = [](unsigned n) { string r; for (int k = 3; k >= 0; k--) r += (char)(n >> (8 * k)); return r; };
    z += big(b * 65536 + a);
    auto chunk = [&](const string& kind, const string& body) {
        string all = kind + body;
        unsigned crc = 0xFFFFFFFFu;
        for (unsigned char c : all) { crc ^= c; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1))); }
        out += big((unsigned)body.size()) + all + big(~crc);
    };
    chunk("IHDR", big(image.w) + big(image.h) + string("\x08\x02\x00\x00\x00", 5));
    chunk("IDAT", z);
    chunk("IEND", "");
    return out;
}

// ---------- فك وكتابة JPG ----------
const int zigzag[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};

struct Cosines {
    float c[8][8];
    Cosines() {
        for (int x = 0; x < 8; x++)
            for (int u = 0; u < 8; u++)
                c[x][u] = (float)((u ? 0.5 : sqrt(0.125)) * cos((2 * x + 1) * u * 3.14159265358979 / 16));
    }
};

struct Jpeg {
    struct Huffman { int n[17] = {0}; string symbol; };
    struct Part { int id, h, v, q, dc = 0, ac = 0, last = 0, w = 0, hh = 0; vector<short> block; vector<unsigned char> pixel; };
    const string& s;
    size_t at = 2;
    unsigned bits = 0; int count = 0;
    int w = 0, h = 0, hmax = 1, vmax = 1, mx = 0, my = 0, restart = 0, run = 0, adobe = -1, turn = 1;
    bool progressive = false;
    unsigned short quant[4][64] = {{0}};
    Huffman dc[4], ac[4];
    vector<Part> parts;

    int byte(size_t i) { if (i >= s.size()) badImage(); return (unsigned char)s[i]; }
    int bit() {
        if (!count) {
            int b = 0;                               // أصفار عند نهاية البيانات
            if (at < s.size()) {
                b = byte(at);
                if (b != 0xFF) at++;
                else if (at + 1 < s.size() && byte(at + 1) == 0) at += 2;
                else b = 0;
            }
            bits = b; count = 8;
        }
        return (bits >> --count) & 1;
    }
    int take(int n) { int v = 0; while (n--) v = (v << 1) | bit(); return v; }
    int signedTake(int n) {
        if (n > 16) badImage();
        int v = take(n);
        return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v;
    }
    int decode(const Huffman& t) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 16; len++) {
            code |= bit();
            if (code - first < t.n[len]) {
                size_t i = index + code - first;
                if (i >= t.symbol.size()) badImage();
                return (unsigned char)t.symbol[i];
            }
            index += t.n[len]; first = (first + t.n[len]) << 1; code <<= 1;
        }
        badImage();
    }

    // كتلة واحدة: الفحص العادي أو أحد فحوص progressive
    void block(Part& c, short* d, int from, int to, int high, int low) {
        if (from == 0) {
            if (high == 0) {
                c.last += signedTake(decode(dc[c.dc]));
                d[0] = (short)(c.last * (1 << low));
            } else if (bit()) d[0] = (short)(d[0] | (1 << low));
            if (!progressive) from = 1; else return;
        }
        if (high == 0) {
            if (run) { run--; return; }
            for (int k = from; k <= to; k++) {
                int rs = decode(ac[c.ac]), r = rs >> 4, n = rs & 15;
                if (!n) {
                    if (r == 15) { k += 15; continue; }
                    if (progressive) run = (1 << r) + take(r) - 1;
                    break;
                }
                k += r;
                if (k > 63) badImage();
                d[zigzag[k]] = (short)(signedTake(n) * (1 << low));
            }
            return;
        }
        int one = 1 << low;
        auto refine = [&](short& v) { if (bit() && !(v & one)) v = (short)(v + (v > 0 ? one : -one)); };
        int k = from;
        if (!run) {
            for (; k <= to; k++) {
                int rs = decode(ac[c.ac]), r = rs >> 4, n = rs & 15, value = 0;
                if (n) value = bit() ? one : -one;
                else if (r != 15) { run = (1 << r) + take(r); break; }
                for (; k <= to; k++) {
                    short& v = d[zigzag[k]];
                    if (v) refine(v);
                    else if (r-- == 0) break;
                }
                if (value && k <= to) d[zigzag[k]] = (short)value;
            }
        }
        if (run) {
            for (; k <= to; k++) if (d[zigzag[k]]) refine(d[zigzag[k]]);
            run--;
        }
    }

    void scan(size_t p) {
        int n = byte(p++);
        if (n < 1 || n > 4 || parts.empty()) badImage();
        vector<Part*> chosen;
        for (int k = 0; k < n; k++) {
            int id = byte(p++), tables = byte(p++);
            Part* found = nullptr;
            for (auto& c : parts) if (c.id == id) found = &c;
            if (!found || (tables >> 4) > 3 || (tables & 15) > 3) badImage();
            found->dc = tables >> 4; found->ac = tables & 15; found->last = 0;
            chosen.push_back(found);
        }
        int from = byte(p), to = byte(p + 1), high = byte(p + 2) >> 4, low = byte(p + 2) & 15;
        if (!progressive) { from = 0; to = 63; high = low = 0; }
        if (from > to || to > 63 || low > 13) badImage();
        at = p + 3; count = 0; run = 0;
        bool single = n == 1;
        int across = single ? (chosen[0]->w + 7) / 8 : mx, down = single ? (chosen[0]->hh + 7) / 8 : my;
        int left = restart;
        for (int y = 0; y < down; y++)
            for (int x = 0; x < across; x++) {
                if (restart && !left) {
                    while (at + 1 < s.size() && !(byte(at) == 0xFF && byte(at + 1) >= 0xD0 && byte(at + 1) <= 0xD7)) at++;
                    at += 2; count = 0; run = 0; left = restart;
                    for (auto c : chosen) c->last = 0;
                }
                left--;
                for (auto c : chosen)
                    for (int v = 0; v < (single ? 1 : c->v); v++)
                        for (int u = 0; u < (single ? 1 : c->h); u++) {
                            size_t bx = single ? x : x * c->h + u, by = single ? y : y * c->v + v;
                            block(*c, &c->block[(by * mx * c->h + bx) * 64], from, to, high, low);
                        }
            }
    }

    void orientation(size_t p, size_t end) {         // اتجاه صور الهاتف من Exif
        if (p + 14 > end || s.compare(p, 6, string("Exif\0\0", 6)) != 0) return;
        size_t base = p + 6;
        bool little = s[base] == 'I';
        auto number = [&](size_t i, int n) {
            unsigned v = 0;
            for (int k = 0; k < n; k++) v |= (unsigned)byte(i + k) << (8 * (little ? k : n - 1 - k));
            return v;
        };
        size_t dir = base + number(base + 4, 4);
        if (dir + 2 > end) return;
        unsigned entries = number(dir, 2);
        for (unsigned k = 0; k < entries && dir + 14 + 12 * k <= end; k++)
            if (number(dir + 2 + 12 * k, 2) == 0x112) turn = number(dir + 10 + 12 * k, 2);
    }

    Image load() {
        bool done = false;
        while (!done && at + 1 < s.size()) {
            if (byte(at) != 0xFF) { at++; continue; }
            int marker = byte(at + 1);
            if (marker == 0xFF) { at++; continue; }
            at += 2;
            if (marker == 0xD9) break;
            if (marker == 0 || marker == 1 || (marker >= 0xD0 && marker <= 0xD8)) continue;
            size_t length = byte(at) * 256 + byte(at + 1), p = at + 2, end = at + length;
            if (length < 2 || end > s.size()) badImage();
            at = end;
            if (marker == 0xDB) {
                while (p < end) {
                    int info = byte(p++), wide = info >> 4;
                    for (int k = 0; k < 64; k++) {
                        int v = byte(p++);
                        if (wide) v = v * 256 + byte(p++);
                        quant[info & 3][zigzag[k]] = (unsigned short)v;
                    }
                }
            } else if (marker == 0xC4) {
                while (p < end) {
                    int info = byte(p++), total = 0;
                    Huffman& t = (info >> 4 ? ac : dc)[info & 3];
                    for (int k = 1; k <= 16; k++) total += t.n[k] = byte(p++);
                    if (total > 256 || p + total > end) badImage();
                    t.symbol = s.substr(p, total);
                    p += total;
                }
            } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
                progressive = marker == 0xC2;
                if (byte(p) != 8 || !parts.empty()) badImage();
                h = byte(p + 1) * 256 + byte(p + 2);
                w = byte(p + 3) * 256 + byte(p + 4);
                checkSize(w, h);
                int n = byte(p + 5);
                if (n != 1 && n != 3) throw runtime_error("only gray and color JPG images are supported");
                for (int k = 0; k < n; k++) {
                    Part c{byte(p + 6 + k * 3), byte(p + 7 + k * 3) >> 4, byte(p + 7 + k * 3) & 15, byte(p + 8 + k * 3) & 3};
                    if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) badImage();
                    if (n == 1) c.h = c.v = 1;
                    hmax = max(hmax, c.h); vmax = max(vmax, c.v);
                    parts.push_back(c);
                }
                mx = (w + 8 * hmax - 1) / (8 * hmax);
                my = (h + 8 * vmax - 1) / (8 * vmax);
                for (auto& c : parts) {
                    c.w = (w * c.h + hmax - 1) / hmax;
                    c.hh = (h * c.v + vmax - 1) / vmax;
                    c.block.assign((size_t)mx * c.h * my * c.v * 64, 0);
                }
            } else if (marker >= 0xC3 && marker <= 0xCF && marker != 0xC8 && marker != 0xCC) {
                badImage();
            } else if (marker == 0xDD) restart = byte(p) * 256 + byte(p + 1);
            else if (marker == 0xE1) orientation(p, end);
            else if (marker == 0xEE && length >= 14 && s.compare(p, 5, "Adobe") == 0) adobe = byte(p + 11);
            else if (marker == 0xDA) { scan(p); done = !progressive && byte(p) == (int)parts.size(); }
        }
        if (parts.empty()) badImage();
        return picture();
    }

    Image picture() {
        static const Cosines table;
        for (auto& c : parts) {
            size_t across = (size_t)mx * c.h, down = (size_t)my * c.v, width = across * 8;
            c.pixel.assign(width * down * 8, 0);
            for (size_t by = 0; by < down; by++)
                for (size_t bx = 0; bx < across; bx++) {
                    short* d = &c.block[(by * across + bx) * 64];
                    float in[64], mid[64];
                    for (int k = 0; k < 64; k++) in[k] = (float)d[k] * quant[c.q][k];
                    for (int y = 0; y < 8; y++)
                        for (int x = 0; x < 8; x++) {
                            float sum = 0;
                            for (int u = 0; u < 8; u++) sum += table.c[x][u] * in[y * 8 + u];
                            mid[y * 8 + x] = sum;
                        }
                    for (int y = 0; y < 8; y++)
                        for (int x = 0; x < 8; x++) {
                            float sum = 128.5f;
                            for (int u = 0; u < 8; u++) sum += table.c[y][u] * mid[u * 8 + x];
                            c.pixel[(by * 8 + y) * width + bx * 8 + x] = (unsigned char)max(0.0f, min(255.0f, sum));
                        }
                }
            vector<short>().swap(c.block);
        }
        Image image{w, h, vector<unsigned char>((size_t)w * h * 3)};
        bool rgb = parts.size() == 3 && (adobe == 0 || (parts[0].id == 'R' && parts[1].id == 'G' && parts[2].id == 'B'));
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float v[3] = {0, 128, 128};
                for (size_t k = 0; k < parts.size(); k++) {
                    Part& c = parts[k];
                    // استيفاء خطي لقنوات اللون المصغرة
                    float fx = max(0.0f, (x + 0.5f) * c.h / hmax - 0.5f), fy = max(0.0f, (y + 0.5f) * c.v / vmax - 0.5f);
                    int x0 = min((int)fx, c.w - 1), y0 = min((int)fy, c.hh - 1);
                    int x1 = min(x0 + 1, c.w - 1), y1 = min(y0 + 1, c.hh - 1);
                    float ax = fx - x0, ay = fy - y0;
                    size_t width = (size_t)mx * c.h * 8;
                    v[k] = (c.pixel[y0 * width + x0] * (1 - ax) + c.pixel[y0 * width + x1] * ax) * (1 - ay) +
                           (c.pixel[y1 * width + x0] * (1 - ax) + c.pixel[y1 * width + x1] * ax) * ay;
                }
                float r = v[0], g = v[0], b = v[0];
                if (rgb) { g = v[1]; b = v[2]; }
                else if (parts.size() == 3) {
                    float cb = v[1] - 128, cr = v[2] - 128;
                    r += 1.402f * cr; g -= 0.344136f * cb + 0.714136f * cr; b += 1.772f * cb;
                }
                auto clip = [](float n) { return (unsigned char)max(0.0f, min(255.0f, n + 0.5f)); };
                unsigned char* out = &image.p[((size_t)y * w + x) * 3];
                out[0] = clip(b); out[1] = clip(g); out[2] = clip(r);
            }
        return turned(image);
    }

    Image turned(const Image& in) {
        if (turn < 2 || turn > 8) return in;
        bool swap = turn >= 5;
        Image out{swap ? in.h : in.w, swap ? in.w : in.h, vector<unsigned char>(in.p.size())};
        for (int y = 0; y < out.h; y++)
            for (int x = 0; x < out.w; x++) {
                int sx = x, sy = y;
                if (turn == 2) sx = in.w - 1 - x;
                else if (turn == 3) { sx = in.w - 1 - x; sy = in.h - 1 - y; }
                else if (turn == 4) sy = in.h - 1 - y;
                else if (turn == 5) { sx = y; sy = x; }
                else if (turn == 6) { sx = y; sy = in.h - 1 - x; }
                else if (turn == 7) { sx = in.w - 1 - y; sy = in.h - 1 - x; }
                else { sx = in.w - 1 - y; sy = x; }
                for (int c = 0; c < 3; c++)
                    out.p[((size_t)y * out.w + x) * 3 + c] = in.p[((size_t)sy * in.w + sx) * 3 + c];
            }
        return out;
    }
};

// كتابة JPG عادي بجودة ثابتة (نحو 90) دون تصغير قنوات اللون
string jpegFile(const Image& image) {
    static const Cosines table;
    const int q = 5;
    string out("\xFF\xD8\xFF\xE0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00", 20);
    auto word = [&](int n) { out += (char)(n >> 8); out += (char)n; };
    word(0xFFDB); word(67); out += (char)0;
    out.append(64, (char)q);
    word(0xFFC0); word(17); out += (char)8; word(image.h); word(image.w); out += (char)3;
    for (int k = 1; k <= 3; k++) { out += (char)k; out += (char)0x11; out += (char)0; }
    // جداول Huffman بطول ثابت: 4 بتات لـ DC و 9 بتات لـ AC
    string dcSymbols, acSymbols;
    for (int n = 0; n <= 11; n++) dcSymbols += (char)n;
    acSymbols += (char)0; acSymbols += (char)0xF0;
    for (int r = 0; r < 16; r++) for (int n = 1; n <= 10; n++) acSymbols += (char)(r * 16 + n);
    auto huffman = [&](int kind, int length, const string& symbols) {
        word(0xFFC4); word(19 + (int)symbols.size()); out += (char)kind;
        for (int k = 1; k <= 16; k++) out += (char)(k == length ? symbols.size() : 0);
        out += symbols;
    };
    huffman(0x00, 4, dcSymbols);
    huffman(0x10, 9, acSymbols);
    word(0xFFDA); word(12); out += (char)3;
    for (int k = 1; k <= 3; k++) { out += (char)k; out += (char)0; }
    out += (char)0; out += (char)63; out += (char)0;
    unsigned buffer = 0; int used = 0;
    auto put = [&](int v, int n) {
        for (int k = n - 1; k >= 0; k--) {
            buffer = (buffer << 1) | ((v >> k) & 1);
            if (++used == 8) {
                out += (char)buffer;
                if (buffer == 0xFF) out += (char)0;
                buffer = 0; used = 0;
            }
        }
    };
    auto size = [](int v) { int n = 0; for (v = abs(v); v; v >>= 1) n++; return n; };
    auto value = [&](int v, int n) { put(v < 0 ? v + (1 << n) - 1 : v, n); };
    int last[3] = {0, 0, 0};
    for (int by = 0; by < image.h; by += 8)
        for (int bx = 0; bx < image.w; bx += 8)
            for (int c = 0; c < 3; c++) {
                float in[64], mid[64];
                for (int y = 0; y < 8; y++)
                    for (int x = 0; x < 8; x++) {
                        const unsigned char* p = &image.p[((size_t)min(by + y, image.h - 1) * image.w + min(bx + x, image.w - 1)) * 3];
                        float b = p[0], g = p[1], r = p[2];
                        in[y * 8 + x] = c == 0 ? 0.299f * r + 0.587f * g + 0.114f * b - 128
                                      : c == 1 ? -0.168736f * r - 0.331264f * g + 0.5f * b
                                               : 0.5f * r - 0.418688f * g - 0.081312f * b;
                    }
                for (int y = 0; y < 8; y++)
                    for (int u = 0; u < 8; u++) {
                        float sum = 0;
                        for (int x = 0; x < 8; x++) sum += table.c[x][u] * in[y * 8 + x];
                        mid[y * 8 + u] = sum;
                    }
                int d[64];
                for (int v = 0; v < 8; v++)
                    for (int u = 0; u < 8; u++) {
                        float sum = 0;
                        for (int y = 0; y < 8; y++) sum += table.c[y][v] * mid[y * 8 + u];
                        d[v * 8 + u] = (int)lround(sum / q);
                    }
                int diff = d[0] - last[c], n = size(diff), zeros = 0;
                last[c] = d[0];
                put(n, 4); value(diff, n);
                for (int k = 1; k < 64; k++) {
                    int v = d[zigzag[k]];
                    if (!v) { zeros++; continue; }
                    for (; zeros > 15; zeros -= 16) put(1, 9);
                    n = size(v);
                    put(2 + zeros * 10 + n - 1, 9); value(v, n);
                    zeros = 0;
                }
                if (zeros) put(0, 9);
            }
    if (used) put(0x7F, 8 - used);
    word(0xFFD9);
    return out;
}

Image loadImage(const Value& path) {
    ifstream file(path.show(), ios::binary);
    if (!file) throw runtime_error("cannot open file " + path.show());
    string s((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
    const string bad = "unsupported or damaged image (use PNG, JPG or BMP)";
    // النوع يعرف من محتوى الملف لا من اسمه
    if (s.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) return loadPng(s);
    if (s.compare(0, 2, "\xFF\xD8") == 0) { Jpeg jpeg{s}; return jpeg.load(); }
    if (s.size() < 54 || s[0] != 'B' || s[1] != 'M') throw runtime_error(bad);
    size_t start = readNumber(s, 10, 4);
    int w = (int)readNumber(s, 18, 4), h = (int)readNumber(s, 22, 4);
    int bits = (int)readNumber(s, 28, 2), compression = (int)readNumber(s, 30, 4);
    bool topDown = h < 0;
    if (topDown) h = -h;
    if (w <= 0 || h <= 0 || w > 8000 || h > 8000 || (bits != 24 && bits != 32) ||
        (compression != 0 && compression != 3)) throw runtime_error(bad);
    size_t step = bits / 8, row = (w * step + 3) / 4 * 4;
    if (start + row * h > s.size()) throw runtime_error(bad);
    Image image{w, h, vector<unsigned char>((size_t)w * h * 3)};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            for (int c = 0; c < 3; c++)
                image.p[((size_t)y * w + x) * 3 + c] = s[start + (size_t)(topDown ? y : h - 1 - y) * row + x * step + c];
    return image;
}

void saveImage(const Image& image, const Value& path) {
    string name = path.show(), ext = name.substr(name.find_last_of('.') + 1);
    for (char& c : ext) c = (char)tolower((unsigned char)c);
    ofstream file(name, ios::binary);
    if (ext == "png" || ext == "jpg" || ext == "jpeg") {
        string data = ext == "png" ? pngFile(image) : jpegFile(image);
        file.write(data.data(), data.size());
        file.flush();
        if (!file) throw runtime_error("cannot write file " + name);
        return;
    }
    unsigned row = (image.w * 3 + 3) / 4 * 4, size = 54 + row * image.h;
    auto number = [&](unsigned n, int bytes) { for (int k = 0; k < bytes; k++) file.put((char)(n >> (8 * k))); };
    file << "BM"; number(size, 4); number(0, 4); number(54, 4);
    number(40, 4); number(image.w, 4); number(image.h, 4); number(1, 2); number(24, 2);
    number(0, 4); number(row * image.h, 4); number(2835, 4); number(2835, 4); number(0, 4); number(0, 4);
    for (int y = image.h - 1; y >= 0; y--) {
        file.write((const char*)&image.p[(size_t)y * image.w * 3], image.w * 3);
        for (unsigned k = image.w * 3; k < row; k++) file.put(0);
    }
    if (!file) throw runtime_error("cannot write file " + path.show());
}

Image gray(Image image) {
    for (size_t k = 0; k < image.p.size(); k += 3) {
        int g = (image.p[k] * 114 + image.p[k + 1] * 587 + image.p[k + 2] * 299) / 1000;
        image.p[k] = image.p[k + 1] = image.p[k + 2] = (unsigned char)g;
    }
    return image;
}

// filter: true = كشف الحواف، false = تنعيم
Image filtered(const Image& source, bool edges) {
    Image in = edges ? gray(source) : source, out = in;
    auto at = [&](int x, int y, int c) {
        x = x < 0 ? 0 : x >= in.w ? in.w - 1 : x;
        y = y < 0 ? 0 : y >= in.h ? in.h - 1 : y;
        return (int)in.p[((size_t)y * in.w + x) * 3 + c];
    };
    for (int y = 0; y < in.h; y++)
        for (int x = 0; x < in.w; x++)
            for (int c = 0; c < 3; c++) {
                int result = 0;
                if (edges) {
                    int gx = 0, gy = 0;
                    for (int k = -1; k <= 1; k++) {
                        int weight = k ? 1 : 2;
                        gx += weight * (at(x + 1, y + k, c) - at(x - 1, y + k, c));
                        gy += weight * (at(x + k, y + 1, c) - at(x + k, y - 1, c));
                    }
                    result = abs(gx) + abs(gy) > 150 ? 255 : 0;
                } else {
                    for (int dy = -2; dy <= 2; dy++)
                        for (int dx = -2; dx <= 2; dx++) result += at(x + dx, y + dy, c);
                    result /= 25;
                }
                out.p[((size_t)y * in.w + x) * 3 + c] = (unsigned char)result;
            }
    return out;
}

Value imageCall(const string& name, const vector<Value>& a) {
    size_t count = name == "cv_size" ? 1 : name == "cv_resize" ? 4 : name == "cv_crop" ? 6
        : name == "cv_flip" || name == "cv_rotate" || name == "cv_threshold" || name == "cv_brightness" ? 3 : 2;
    if (a.size() != count) throw runtime_error("wrong number of arguments for " + name);
    Image image = loadImage(a[0]);
    if (name == "cv_size") return Value::List({Value((long long)image.w), Value((long long)image.h)});
    if (name == "cv_gray") saveImage(gray(image), a[1]);
    else if (name == "cv_edges") saveImage(filtered(image, true), a[1]);
    else if (name == "cv_blur") saveImage(filtered(image, false), a[1]);
    else if (name == "cv_invert") {
        for (auto& v : image.p) v = (unsigned char)(255 - v);
        saveImage(image, a[1]);
    } else if (name == "cv_brightness") {
        long long add = max(-255LL, min(255LL, a[2].asNumber()));
        for (auto& v : image.p) v = (unsigned char)max(0LL, min(255LL, v + add));
        saveImage(image, a[1]);
    } else if (name == "cv_threshold") {
        long long limit = a[2].asNumber();
        Image out = gray(image);
        for (auto& v : out.p) v = v > limit ? 255 : 0;
        saveImage(out, a[1]);
    } else if (name == "cv_flip" || name == "cv_rotate") {
        bool turning = name == "cv_rotate";
        long long mode = a[2].asNumber();            // flip: 1 أفقي، 0 رأسي. rotate: مع عقارب الساعة
        if (turning && mode != 90 && mode != 180 && mode != 270) throw runtime_error("the angle must be 90, 180 or 270");
        if (!turning && mode != 0 && mode != 1) throw runtime_error("flip takes 1 (left to right) or 0 (top to bottom)");
        bool swap = turning && mode != 180;
        Image out{swap ? image.h : image.w, swap ? image.w : image.h, vector<unsigned char>(image.p.size())};
        for (int y = 0; y < out.h; y++)
            for (int x = 0; x < out.w; x++) {
                int sx = x, sy = y;
                if (!turning) { if (mode) sx = image.w - 1 - x; else sy = image.h - 1 - y; }
                else if (mode == 180) { sx = image.w - 1 - x; sy = image.h - 1 - y; }
                else if (mode == 90) { sx = y; sy = image.h - 1 - x; }
                else { sx = image.w - 1 - y; sy = x; }
                for (int c = 0; c < 3; c++)
                    out.p[((size_t)y * out.w + x) * 3 + c] = image.p[((size_t)sy * image.w + sx) * 3 + c];
            }
        saveImage(out, a[1]);
    } else if (name == "cv_crop") {
        long long x0 = a[2].asNumber(), y0 = a[3].asNumber(), w = a[4].asNumber(), h = a[5].asNumber();
        if (x0 < 0 || y0 < 0 || w < 1 || h < 1 || x0 >= image.w || y0 >= image.h || w > image.w - x0 || h > image.h - y0)
            throw runtime_error("the crop is outside the image");
        Image out{(int)w, (int)h, vector<unsigned char>((size_t)(w * h) * 3)};
        for (long long y = 0; y < h; y++)
            copy_n(&image.p[((y0 + y) * image.w + x0) * 3], w * 3, &out.p[y * w * 3]);
        saveImage(out, a[1]);
    } else if (name != "cv_resize") {
        throw runtime_error("unknown function " + name);
    } else {
        long long w = a[2].asNumber(), h = a[3].asNumber();
        if (w < 1 || h < 1 || w > 8000 || h > 8000) throw runtime_error("size must be 1 to 8000");
        Image out{(int)w, (int)h, vector<unsigned char>((size_t)(w * h) * 3)};
        for (long long y = 0; y < h; y++)
            for (long long x = 0; x < w; x++)
                for (int c = 0; c < 3; c++)
                    out.p[(y * w + x) * 3 + c] = image.p[((y * image.h / h) * image.w + x * image.w / w) * 3 + c];
        saveImage(out, a[1]);
    }
    return Value::Bool(true);
}

// ---------- مكتبة re: نحول UTF-8 إلى حروف كاملة حتى تعمل مع العربية ----------
wstring wide(const string& s, size_t limit) {
    wstring out;
    for (size_t i = 0; i < s.size();) {
        unsigned c = (unsigned char)s[i++];
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3F >> more;
        while (more-- && i < s.size()) c = (c << 6) | ((unsigned char)s[i++] & 0x3F);
        if (c > 0xFFFF && sizeof(wchar_t) == 2) {
            out += (wchar_t)(0xD800 + ((c - 0x10000) >> 10));
            c = 0xDC00 + ((c - 0x10000) & 0x3FF);
        }
        out += (wchar_t)c;
        if (out.size() > limit) throw runtime_error("text too large");
    }
    return out;
}

string narrow(const wstring& s) {
    string out;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) out += (char)c;
        else {
            int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
            out += (char)(((0xFF00 >> (more + 1)) & 0xFF) | (c >> (6 * more)));
            while (more--) out += (char)(0x80 | ((c >> (6 * more)) & 0x3F));
        }
    }
    return out;
}

Value regexCall(const string& name, const vector<Value>& a) {
    for (const Value& v : a)
        if (v.type != Value::TEXT) throw runtime_error(name + " needs texts");
    wstring text = wide(a.back().text, 10000);
    try {
        wregex pattern(wide(a[0].text, 500));
        if (name == "re_test") return Value::Bool(regex_search(text, pattern));
        auto part = [](const wssub_match& m) { return Value(narrow(m.str())); };
        if (name == "re_find") {
            wsmatch m;
            vector<Value> groups;
            if (regex_search(text, m, pattern))
                for (size_t k = 0; k < m.size(); k++) groups.push_back(part(m[k]));
            return Value::List(groups);
        }
        if (name == "re_sub") {
            wstring given = wide(a[1].text, 10000), format;       // \1 تصبح $1
            for (size_t k = 0; k < given.size(); k++) {
                if (given[k] == L'\\' && k + 1 < given.size() && given[k + 1] >= L'0' && given[k + 1] <= L'9') format += L'$';
                else if (given[k] == L'$') format += L"$$";
                else format += given[k];
            }
            wstring result = regex_replace(text, pattern, format);
            if (result.size() > 100000) throw runtime_error("text too large");
            return Value(narrow(result));
        }
        vector<Value> out;
        size_t after = 0;
        for (wsregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
            const wsmatch& m = *it;
            if (name == "re_split") {
                if (!m.length()) continue;
                out.push_back(Value(narrow(text.substr(after, m.position() - after))));
                after = m.position() + m.length();
                for (size_t k = 1; k < m.size(); k++) out.push_back(part(m[k]));
            } else if (m.size() <= 2) out.push_back(part(m[m.size() - 1]));
            else {
                vector<Value> groups;
                for (size_t k = 1; k < m.size(); k++) groups.push_back(part(m[k]));
                out.push_back(tupleOf(groups));
            }
        }
        if (name == "re_split") out.push_back(Value(narrow(text.substr(after))));
        return Value::List(out);
    } catch (const regex_error&) {
        throw runtime_error("invalid or too complex pattern");
    }
}

// ---------- مكتبة os ----------
Value osCall(const string& name, const vector<Value>& a) {
    namespace fs = std::filesystem;
    vector<fs::path> paths;
    for (const Value& v : a) {
        if (v.type != Value::TEXT || v.text.empty()) throw runtime_error(name + " needs a file name");
        paths.push_back(fs::u8path(v.text));
    }
    try {
        if (name == "getcwd") return Value(fs::current_path().u8string());
        if (name == "path_join") return Value((paths[0] / paths[1]).generic_u8string());
        if (name == "path_exists") return Value::Bool(fs::exists(paths[0]));
        if (name == "is_dir") return Value::Bool(fs::is_directory(paths[0]));
        if (name == "file_size") return Value((long long)fs::file_size(paths[0]));
        if (name == "mkdir") { fs::create_directories(paths[0]); return Value(); }
        if (name == "rename_file") { fs::rename(paths[0], paths[1]); return Value(); }
        if (name == "remove_file") {            // ملف أو مجلد فارغ فقط
            if (!fs::remove(paths[0])) throw runtime_error("cannot open file " + a[0].text);
            return Value();
        }
        vector<string> names;
        for (const auto& entry : fs::directory_iterator(paths[0])) {
            names.push_back(entry.path().filename().u8string());
            if (names.size() > 100000) throw runtime_error("list too large");
        }
        sort(names.begin(), names.end());
        vector<Value> out;
        for (const string& n : names) out.push_back(Value(n));
        return Value::List(out);
    } catch (const fs::filesystem_error&) {
        throw runtime_error("cannot do this with the file: " + (a.empty() ? string(".") : a[0].text));
    }
}

// ---------- الإنترنت لمكتبة requests (بأداة curl المدمجة في Windows) ----------
Value httpGet(const Value& address, const Value* data = nullptr) {
    string url = address.show();
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0)
        throw runtime_error("the address must start with http:// or https://");
    for (unsigned char c : url)
        if (c <= 32 || c == '"' || c == '\\') throw runtime_error("invalid character in the address");
    namespace fs = std::filesystem;
    fs::path folder = fs::temp_directory_path() / ("pristern_web_" + to_string(random_device{}()));
    fs::create_directories(folder);
    // العنوان يكتب في ملف إعدادات حتى لا يصل إلى سطر الأوامر
    ofstream(folder / "config") << "url = \"" << url << "\"\noutput = \""
                                << (folder / "body").generic_string() << "\"\n";
    if (data) {                                  // البيانات في ملف أيضا
        ofstream(folder / "data", ios::binary) << data->show();
        ofstream(folder / "config", ios::app) << "data-binary = \"@" << (folder / "data").generic_string() << "\"\n";
    }
    cout << flush;
    string command = "curl -sSfL --max-time 20 -K \"" + (folder / "config").string() + "\"";
    int status = system(command.c_str());
    string body;
    {
        ifstream file(folder / "body", ios::binary);
        body.assign(istreambuf_iterator<char>(file), istreambuf_iterator<char>());
    }
    fs::remove_all(folder);
    if (status != 0) throw runtime_error("cannot download the address");
    if (body.size() > 1000000) throw runtime_error("the page is too large");
    return Value(body);
}

bool native(const string& name, const vector<Value>& a, Value& result) {
    auto need = [&](const string& module, size_t count) {
        if (!nativeModules.count(module)) return false;
        if (a.size() != count) throw runtime_error("wrong number of arguments for " + name);
        return true;
    };
    if ((name == "now" && need("time", 0)) || (name == "today" && need("time", 0))) {
        time_t t = time(nullptr);
        char buffer[40];
        strftime(buffer, sizeof buffer, name == "now" ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d", localtime(&t));
        result = Value(string(buffer));
    } else if (name == "clock" && need("time", 0)) {
        result = Value::Real(chrono::duration<double>(chrono::system_clock::now().time_since_epoch()).count());
    } else if (name == "sleep" && need("time", 1)) {
        double seconds = a[0].asReal();
        if (seconds < 0 || seconds > 60) throw runtime_error("sleep takes 0 to 60 seconds");
        cout << flush;
        this_thread::sleep_for(chrono::duration<double>(seconds));
        result = Value();
    } else if (name == "to_json" && need("json", 1)) {
        result = Value(toJson(a[0]));
    } else if (name == "from_json" && need("json", 1)) {
        if (a[0].type != Value::TEXT) throw runtime_error("from_json needs a text");
        result = fromJson(a[0].text);
    } else if (name == "beep" && need("sound", 2)) {
        cout << '\a' << flush;
        result = Value();
    } else if (name == "http_post" && need("requests", 2)) {
        result = httpGet(a[0], &a[1]);
    } else if ((name.compare(0, 3, "re_") == 0) && nativeModules.count("re") &&
               (name == "re_test" || name == "re_find" || name == "re_findall" || name == "re_split" || name == "re_sub")) {
        need("re", name == "re_sub" ? 3 : 2);
        result = regexCall(name, a);
    } else if (((name == "listdir" && need("os", 1)) || (name == "mkdir" && need("os", 1)) ||
                (name == "remove_file" && need("os", 1)) || (name == "rename_file" && need("os", 2)) ||
                (name == "path_exists" && need("os", 1)) || (name == "is_dir" && need("os", 1)) ||
                (name == "file_size" && need("os", 1)) || (name == "getcwd" && need("os", 0)) ||
                (name == "path_join" && need("os", 2)))) {
        result = osCall(name, a);
    } else if (name == "http_get" && need("requests", 1)) {
        result = httpGet(a[0]);
    } else if (name.rfind("cv_", 0) == 0 && nativeModules.count("opencv")) {
        result = imageCall(name, a);
    } else return false;
    return true;
}

// ---------- النوافذ: المفسر يرسل أوامر و PristernIDLE يرسمها ----------
// كل أمر سطر يبدأ بالرمز 0x1E وحقوله مفصولة بمسافة جدولة
struct Widget { string kind, text; bool placed = false; };
map<int, Widget> widgets;
map<string, string> callbacks;             // الحدث -> اسم الدالة
set<string> guiModules;                    // tkinter game pyqt kivy android
int nextWidget = 0;

string escapeField(const string& s) {
    string r;
    for (char c : s) {
        if (c == '\\') r += "\\\\";
        else if (c == '\n') r += "\\n";
        else if (c == '\t') r += "\\t";
        else if (c != '\r' && c != '\x1e') r += c;
    }
    return r;
}

void send(const vector<string>& fields) {
    cout << '\x1e';
    for (size_t k = 0; k < fields.size(); k++) cout << (k ? "\t" : "") << escapeField(fields[k]);
    cout << endl;
}

int newWidget(const string& kind, const string& text) {
    if (widgets.size() >= 500) throw runtime_error("too many widgets");
    widgets[++nextWidget].kind = kind;
    widgets[nextWidget].text = text;
    return nextWidget;
}

Value handle(int id) {
    Value v = Value::Dict();
    v.type = Value::OBJECT;
    v.text = "@" + widgets[id].kind;
    v.number = id;
    return v;
}

string callbackName(const Value& f, size_t params) {
    if (f.type != Value::OBJECT || f.text.compare(0, 4, "@fn:") != 0)
        throw runtime_error("pass a function name without ( )");
    string name = f.text.substr(4);
    S s = f.fn;
    if (!s) throw runtime_error("pass your own function name without ( )");
    functions[name] = s;               // لتجدها أحداث الواجهة
    if (params < s->params.size() - s->defaults.size() || params > s->params.size())
        throw runtime_error("the function " + name + " must take " + to_string(params) + " values");
    return name;
}

map<int, int> parents;                     // العنصر -> التخطيط أو النافذة
string dataPath() { return "pristern_data.json"; }
Value fromJson(const string& s);
string toJson(const Value& v, int depth);

// مكتبة android على الكمبيوتر
bool androidCall(const string& name, const vector<Value>& a, Value& result) {
    size_t count = name == "save_data" || name == "load_data" ? 2 : 1;
    if (a.size() != count) throw runtime_error("wrong number of arguments for " + name);
    result = Value();
    if (name == "toast" || name == "share") {
        if (getenv("PRISTERN_GUI")) send({name, "0", a[0].show()});
        else cout << "[" << name << "] " << a[0].show() << endl;
    } else if (name != "vibrate") {
        Value data = Value::Dict();
        {
            ifstream file(dataPath(), ios::binary);
            string text((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
            if (!text.empty()) data = fromJson(text);
        }
        Value key(a[0].show());
        if (name == "save_data") {
            entry(data, key, true) = Value(a[1].show());
            ofstream file(dataPath(), ios::binary);
            if (!(file << toJson(data, 0))) throw runtime_error("cannot save data");
        } else {
            long long n = findKey(data, key);
            result = n >= 0 ? (*data.items)[(size_t)n] : a[1];
        }
    }
    return true;
}

// إنشاء عناصر pyqt و kivy
bool otherCreate(const string& name, const vector<Value>& a, Value& result) {
    auto need = [&](size_t count) {
        if (a.size() != count) throw runtime_error("wrong number of arguments for " + name);
    };
    auto item = [&](const string& kind, const string& text) {
        int id = newWidget(kind, text);
        send({"new", to_string(id), kind, text});
        result = handle(id);
    };
    auto box = [&](const string& direction) {
        int id = newWidget(direction, "");
        send({"box", to_string(id), direction});
        result = handle(id);
    };
    bool qt = guiModules.count("pyqt") > 0, kivy = guiModules.count("kivy") > 0;
    if (qt && (name == "QApplication" || name == "QWidget")) {
        if (name == "QApplication") { need(1); result = handle(newWidget("App", "")); }
        else {
            need(0);
            int id = newWidget("Window", "Pristern");
            send({"win", to_string(id), "Pristern", "hidden"});
            result = handle(id);
        }
    } else if (qt && (name == "QLabel" || name == "QPushButton")) {
        need(1);
        item(name == "QLabel" ? "Label" : "Button", a[0].show());
    } else if (qt && name == "QLineEdit") { need(0); item("Entry", ""); }
    else if (qt && (name == "QVBoxLayout" || name == "QHBoxLayout")) { need(0); box(name == "QVBoxLayout" ? "Column" : "Row"); }
    else if (kivy && name == "App") { need(0); result = handle(newWidget("App", "")); }
    else if (kivy && (name == "Label" || name == "Button") && a.size() == 1) item(name, a[0].show());
    else if (kivy && name == "TextInput") { need(0); item("Entry", ""); }
    else if (kivy && name == "BoxLayout") {
        string way = a.empty() ? "horizontal" : a[0].show();
        if (a.size() > 1 || (way != "vertical" && way != "horizontal"))
            throw runtime_error("BoxLayout takes \"vertical\" or \"horizontal\"");
        box(way == "vertical" ? "Column" : "Row");
    } else return false;
    return true;
}

void place(int container, const Value& child) {
    if (child.type != Value::OBJECT || (child.text != "@Label" && child.text != "@Button" &&
        child.text != "@Entry" && child.text != "@Row" && child.text != "@Column"))
        throw runtime_error("expected a widget or a layout");
    int id = (int)child.number;
    if (widgets[id].placed) throw runtime_error("the widget was already added");
    for (int p = container; p; p = parents.count(p) ? parents[p] : 0)
        if (p == id) throw runtime_error("a layout cannot contain itself");
    widgets[id].placed = true;
    parents[id] = container;
    send({"add", to_string(container), to_string(id)});
}

bool guiCreate(const string& name, const vector<Value>& a, Value& result) {
    if (guiModules.count("android") && (name == "toast" || name == "vibrate" || name == "share" ||
                                        name == "save_data" || name == "load_data"))
        return androidCall(name, a, result);
    if (otherCreate(name, a, result)) return true;
    auto need = [&](size_t count) {
        if (a.size() != count) throw runtime_error("wrong number of arguments for " + name);
    };
    if (guiModules.count("tkinter") && name == "Window") {
        need(1);
        int id = newWidget("Window", a[0].show());
        send({"win", to_string(id), a[0].show()});
        result = handle(id);
    } else if (guiModules.count("tkinter") && (name == "Label" || name == "Button" || name == "Entry")) {
        need(name == "Entry" ? 1 : name == "Label" ? 2 : 3);
        if (a[0].type != Value::OBJECT || a[0].text != "@Window")
            throw runtime_error(name + " needs a window first: " + name + "(win, ...)");
        string text = name == "Entry" ? "" : a[1].show();
        string action = name == "Button" ? callbackName(a[2], 0) : "";
        int id = newWidget(name, text);
        if (name == "Button") callbacks["C " + to_string(id)] = action;
        send({name, to_string(id), to_string(a[0].number), text});
        result = handle(id);
    } else if (guiModules.count("game") && name == "Screen") {
        need(2);
        long long w = llround(a[0].asReal()), h = llround(a[1].asReal());
        if (w < 50 || w > 800 || h < 50 || h > 800) throw runtime_error("screen size must be 50 to 800");
        int window = newWidget("Window", "Game"), id = newWidget("Screen", "");
        send({"win", to_string(window), "Game"});
        send({"screen", to_string(id), to_string(window), to_string(w), to_string(h)});
        result = handle(id);
    } else return false;
    return true;
}

Value guiMethod(const Value& object, const string& method, const vector<Value>& a) {
    int id = (int)object.number;
    string kind = object.text.substr(1), key = to_string(id);
    auto need = [&](size_t count) {
        if (a.size() != count) throw runtime_error("wrong number of arguments for " + method);
    };
    if (method == "setText" || (method == "text" && a.empty())) {
        if (kind == "Label" || kind == "Button" || kind == "Entry") {
            if (method == "text") return Value(widgets[id].text);
            need(1);
            widgets[id].text = a[0].show();
            send({"set", key, widgets[id].text});
            return Value();
        }
    }
    if (kind == "Signal" && method == "connect") {
        need(1);
        callbacks["C " + key] = callbackName(a[0], 0);
        return Value();
    }
    if (kind == "Button" && method == "bind") { need(1); callbacks["C " + key] = callbackName(a[0], 0); return Value(); }
    if ((kind == "Row" || kind == "Column") && (method == "addWidget" || method == "addLayout" || method == "add_widget")) {
        need(1); place(id, a[0]); return Value();
    }
    if (kind == "App" && method == "exec") { need(0); return Value(); }
    if (kind == "App" && method == "run") {
        need(1);
        int window = newWidget("Window", "Kivy");
        send({"win", to_string(window), "Kivy", "hidden"});
        place(window, a[0]);
        send({"show", to_string(window)});
        return Value();
    }
    if (kind == "Window" && method == "setWindowTitle") { need(1); send({"set", key, a[0].show()}); return Value(); }
    if (kind == "Window" && method == "setLayout") { need(1); place(id, a[0]); return Value(); }
    if (kind == "Window" && method == "show") { need(0); send({"show", key}); return Value(); }
    if (kind == "Label" || kind == "Button" || kind == "Entry") {
        if (method == "set") { need(1); widgets[id].text = a[0].show(); send({"set", key, widgets[id].text}); return Value(); }
        if (method == "get") { need(0); return Value(widgets[id].text); }
    } else if (kind == "Window") {
        if (method == "mainloop") { need(0); return Value(); }
    } else if (kind == "Screen") {
        auto number = [&](size_t k) { return Value::Real(a[k].asReal()).show(); };
        auto draw = [&](const string& shape, size_t numbers, size_t texts) {
            need(numbers + texts);
            vector<string> fields{"draw", key, shape};
            for (size_t k = 0; k < numbers; k++) fields.push_back(number(k));
            for (size_t k = numbers; k < a.size(); k++) fields.push_back(a[k].show());
            send(fields);
            return Value();
        };
        if (method == "rect") return draw("rect", 4, 1);
        if (method == "line") return draw("line", 4, 1);
        if (method == "circle") return draw("circle", 3, 1);
        if (method == "text") return draw("text", 2, 2);
        if (method == "clear") { need(0); send({"clear", key}); return Value(); }
        if (method == "fill") { need(1); send({"clear", key}); send({"draw", key, "fill", a[0].show()}); return Value(); }
        if (method == "on_key") {
            need(2);
            string k = a[0].show();
            if (k != "left" && k != "right" && k != "up" && k != "down" && k != "space")
                throw runtime_error("keys are: left right up down space");
            callbacks["K " + key + " " + k] = callbackName(a[1], 0);
            send({"key", key, k});
            return Value();
        }
        if (method == "on_click") { need(1); callbacks["M " + key] = callbackName(a[0], 2); send({"click", key}); return Value(); }
        if (method == "every") {
            need(2);
            long long ms = llround(a[0].asReal());
            callbacks["I " + key] = callbackName(a[1], 0);
            send({"timer", key, to_string(ms < 30 ? 30 : ms > 5000 ? 5000 : ms)});
            return Value();
        }
        if (method == "stop") { need(0); callbacks.erase("I " + key); send({"timer", key, "0"}); return Value(); }
    }
    throw runtime_error("unknown method " + method);
}

// حدث من PristernIDLE: T رقم نص | C رقم | K رقم مفتاح | M رقم x y | I رقم
void guiEvent(const string& line) {
    istringstream in(line.substr(1));
    string type, id;
    in >> type >> id;
    if (type == "T") {
        string text, r;
        getline(in >> std::ws, text);
        for (size_t k = 0; k < text.size(); k++) {
            if (text[k] == '\\' && k + 1 < text.size()) {
                char c = text[++k];
                r += c == 'n' ? '\n' : c == 't' ? '\t' : c;
            } else r += text[k];
        }
        widgets[atoi(id.c_str())].text = r;
        return;
    }
    string event = type + " " + id;
    vector<Value> args;
    if (type == "K") { string k; in >> k; event += " " + k; }
    if (type == "M") { long long x = 0, y = 0; in >> x >> y; args = {Value(x), Value(y)}; }
    if (callbacks.count(event)) {
        try {
            S f = functions[callbacks[event]];
            invoke(f, args, callbacks[event]);
        } catch (const exception& e) {
            cout << "Error on line " << currentLine << ": " << e.what() << "\n    > " << currentText << endl;
            scopes.resize(1);
            if (type == "I") { callbacks.erase(event); send({"timer", id, "0"}); }
        }
    }
    if (type == "I") send({"ack", id});
}

bool isFunction(const Value& v) { return v.type == Value::OBJECT && v.text.compare(0, 4, "@fn:") == 0; }

Value functionValue(const string& name, const S& fn) {
    Value f = Value::Dict();
    f.type = Value::OBJECT;
    f.text = "@fn:" + name;
    f.fn = fn;
    return f;
}

// يستدعي دالة محفوظة في متغير
Value apply(const Value& f, const vector<Value>& args, const Named& named = Named()) {
    if (!isFunction(f)) throw runtime_error("this value is not a function");
    string name = f.text.substr(4);
    if (f.fn) return invoke(f.fn, args, name, named);
    noNames(named, name);
    pair<size_t, size_t> count = builtins.at(name);
    if (args.size() < count.first || args.size() > count.second)
        throw runtime_error("wrong number of arguments for " + name);
    return builtin(name, args);
}

Value openFile(const vector<Value>& a) {
    if (a.empty() || a.size() > 2 || a[0].type != Value::TEXT) throw runtime_error("write open(name, mode)");
    string mode = a.size() == 2 ? a[1].show() : "r";
    if (mode != "r" && mode != "w" && mode != "a") throw runtime_error("the mode must be r, w or a");
    Value f = Value::Dict();
    f.type = Value::OBJECT;
    f.text = "file";
    f.file = make_shared<FileState>();
    f.file->name = a[0].text;
    f.file->readable = mode == "r";
    f.file->writable = mode != "r";
    f.file->stream.open(a[0].text, mode == "r" ? ios::in : mode == "w" ? ios::out | ios::trunc : ios::out | ios::app);
    if (!f.file->stream) throw runtime_error("cannot open file " + a[0].text);
    return f;
}

void closeFile(const Value& f) {
    f.file->stream.close();
    f.file->readable = f.file->writable = false;
}

Value fileMethod(const Value& f, const string& method, const vector<Value>& a) {
    FileState& file = *f.file;
    if (method == "close" && a.empty()) { closeFile(f); return Value(); }
    if (method == "write" && a.size() == 1) {
        if (!file.writable) throw runtime_error("this file is not open for writing");
        if (!(file.stream << a[0].show() << flush)) throw runtime_error("cannot write file " + file.name);
        return Value();
    }
    if (method == "readlines" && a.empty()) return Value::List(itemsOf(f));
    if ((method == "read" || method == "readline") && a.empty()) {
        if (!file.readable) throw runtime_error("this file is not open for reading");
        string text, line;
        if (method == "readline") {
            if (getline(file.stream, line)) text = line + (file.stream.eof() ? "" : "\n");
        } else {
            char c;
            while (file.stream.get(c)) {
                text += c;
                if (text.size() > 1000000) throw runtime_error("file too large");
            }
        }
        return Value(text);
    }
    throw runtime_error("unknown method or wrong arguments: " + method);
}

// enumerate zip map filter: تعيد قوائم
Value sequences(const string& name, const vector<Value>& a) {
    auto need = [&](bool ok) { if (!ok) throw runtime_error("wrong number of arguments for " + name); };
    vector<Value> out;
    if (name == "enumerate") {
        need(a.size() == 1 || a.size() == 2);
        long long n = a.size() == 2 ? a[1].asNumber() : 0;
        for (const Value& v : vector<Value>(itemsOf(a[0]))) out.push_back(tupleOf({Value(n++), v}));
    } else if (name == "filter") {
        need(a.size() == 2);
        for (const Value& v : vector<Value>(itemsOf(a[1])))
            if (apply(a[0], {v}).truth()) out.push_back(v);
    } else {                                            // zip و map
        size_t first = name == "map" ? 1 : 0;
        need(a.size() > first);
        vector<vector<Value>> lists;
        size_t shortest = 100000;
        for (size_t k = first; k < a.size(); k++) {
            lists.push_back(itemsOf(a[k]));
            shortest = min(shortest, lists.back().size());
        }
        for (size_t n = 0; n < shortest; n++) {
            vector<Value> row;
            for (const auto& list : lists) row.push_back(list[n]);
            out.push_back(name == "map" ? ::apply(a[0], row) : tupleOf(row));
        }
    }
    return Value::List(out);
}

Value call(const E& e) {
    Named named;
    Value* variable = findVariable(e->text);
    if (variable && isFunction(*variable)) {       // دالة محفوظة: let h = g
        Value f = *variable;
        vector<Value> args = evaluateArgs(e->kids, named);
        return apply(f, args, named);
    }
    if (classes.count(e->text)) {                // إنشاء كائن
        Value object = Value::Dict();            // الحقول في keys و items
        object.type = Value::OBJECT;
        object.text = e->text;
        vector<Value> args = evaluateArgs(e->kids, named);
        S init = findMethod(e->text, "init");
        if (init) {
            args.insert(args.begin(), object);
            invoke(init, args, e->text, named);
        } else if (!args.empty() || !named.empty()) {
            throw runtime_error("wrong number of arguments for " + e->text);
        }
        return object;
    }
    if (!functions.count(e->text)) {
        vector<Value> args = evaluateArgs(e->kids, named);
        if (e->text == "range") {
            noNames(named, "range");
            long long from, to, step;
            rangeLimits(args, from, to, step);
            vector<Value> out;
            for (long long n = from; step > 0 ? n < to : n > to; n += step) {
                if (out.size() >= 100000) throw runtime_error("list too large");
                out.push_back(Value(n));
            }
            return Value::List(out);
        }
        if (e->text == "open") { noNames(named, "open"); return openFile(args); }
        if (e->text == "_plt_screen" && args.size() == 2) {      // نافذة الرسم لمكتبة matplotlib
            if (!getenv("PRISTERN_GUI"))
                throw runtime_error("matplotlib windows need PristernIDLE.exe: open the file there and press F5");
            guiModules.insert("game");
            Value screen;
            guiCreate("Screen", args, screen);
            return screen;
        }
        if (e->text == "is_list" && args.size() == 1) return Value::Bool(args[0].type == Value::LIST);
        if (e->text == "is_dict" && args.size() == 1) return Value::Bool(args[0].type == Value::DICT);
        if (e->text == "is_text" && args.size() == 1) return Value::Bool(args[0].type == Value::TEXT);
        if (e->text == "is_number" && args.size() == 1) return Value::Bool(args[0].isNumeric());
        if (e->text == "enumerate" || e->text == "zip" || e->text == "map" || e->text == "filter") {
            noNames(named, e->text);
            return sequences(e->text, args);
        }
        Value result;
        static const set<string> guiNames = {"Window", "Label", "Button", "Entry", "Screen",
            "QApplication", "QWidget", "QLabel", "QPushButton", "QLineEdit", "QVBoxLayout", "QHBoxLayout",
            "App", "TextInput", "BoxLayout", "toast", "vibrate", "share", "save_data", "load_data"};
        if (!guiModules.empty() && guiNames.count(e->text)) {
            noNames(named, e->text);
            if (guiCreate(e->text, args, result)) return result;
        }
        if (!nativeModules.empty() && native(e->text, args, result)) { noNames(named, e->text); return result; }
        throw runtime_error("unknown function " + e->text);
    }
    S f = functions[e->text];
    vector<Value> args = evaluateArgs(e->kids, named);
    return invoke(f, args, e->text, named);
}

// [قيمة for x in ... if ...]
void comprehend(const E& e, size_t at, vector<Value>& out) {
    if (at == e->kids.size()) {
        if (out.size() >= 100000) throw runtime_error("list too large");
        out.push_back(evaluate(e->kids[0]));
        return;
    }
    const E& clause = e->kids[at];
    if (clause->kind == "filter") {
        if (evaluate(clause->kids[0]).truth()) comprehend(e, at + 1, out);
        return;
    }
    vector<Value> items = itemsOf(evaluate(clause->kids[0]));
    size_t depth = scopes.size() - 1;
    Scope before = scopes[depth];
    for (const Value& item : items) {
        vector<Value> parts = clause->names.size() == 1 ? vector<Value>{item} : unpack(item, clause->names.size());
        for (size_t k = 0; k < parts.size(); k++) scopes[depth][clause->names[k]] = parts[k];
        comprehend(e, at + 1, out);
    }
    for (const string& n : clause->names) {          // متغيرات التكرار مؤقتة
        if (before.count(n)) scopes[depth][n] = before[n];
        else scopes[depth].erase(n);
    }
}

Value evaluate(const E& e) {
    const string& k = e->kind;
    if (k == "value") return e->value;
    if (k == "name") {
        if (Value* v = findVariable(e->text)) return *v;
        if (e->text == "pi") return Value::Real(3.141592653589793);
        if (e->text == "e") return Value::Real(2.718281828459045);
        if (functions.count(e->text)) return functionValue(e->text, functions[e->text]);   // الدالة قيمة
        if (builtins.count(e->text)) return functionValue(e->text, S());
        throw runtime_error("undefined or unexpected: " + e->text);
    }
    if (k == "list") return Value::List(evaluateAll(e->kids));
    if (k == "tuple") return tupleOf(evaluateAll(e->kids));
    if (k == "comprehension") {
        vector<Value> out;
        comprehend(e, 1, out);
        return Value::List(out);
    }
    if (k == "choose") return evaluate(e->kids[evaluate(e->kids[0]).truth() ? 1 : 2]);
    if (k == "lambda") {
        static int count = 0;
        S f = make_shared<Stmt>(*e->fn);
        f->values = evaluateAll(f->defaults);
        if (scopes.size() > 1) f->captured = scopes.back();
        return functionValue("lambda#" + to_string(++count), f);
    }
    if (k == "dict") {
        Value d = Value::Dict();
        for (size_t n = 0; n + 1 < e->kids.size(); n += 2) {
            Value key = evaluate(e->kids[n]);
            Value v = evaluate(e->kids[n + 1]);
            entry(d, key, true) = v;
        }
        return d;
    }
    if (k == "builtin") return builtin(e->text, evaluateAll(e->kids));
    if (k == "call") return call(e);
    if (k == "fstring") {
        string r;
        for (const E& part : e->kids) {
            if (part->kind != "format") { r += evaluate(part).show(); continue; }
            Value v = evaluate(part->kids[0]);
            if (part->text.empty()) r += v.show();
            else {
                char buffer[400];
                snprintf(buffer, sizeof buffer, "%.*f", stoi(part->text), v.asReal());
                r += buffer;
            }
            if (r.size() > 100000) throw runtime_error("text too large");
        }
        return Value(r);
    }
    if (k == "super") {
        if (superClass.empty())
            throw runtime_error("super works only inside a method of a child class");
        S m = findMethod(superClass, e->text);
        if (!m) throw runtime_error("unknown method " + e->text);
        Named named;
        vector<Value> args = evaluateArgs(e->kids, named);
        args.insert(args.begin(), currentSelf);
        return invoke(m, args, e->text, named);
    }

    Value a = evaluate(e->kids[0]);
    if (k == "apply") {
        Named named;
        vector<Value> args = evaluateArgs(e->kids, named, 1);
        return apply(a, args, named);
    }
    if (k == "slice") {
        Value from = evaluate(e->kids[1]), to = evaluate(e->kids[2]);
        return slice(a, from, to, evaluate(e->kids[3]));
    }
    if (k == "attr") {
        if (a.type == Value::OBJECT && !a.text.empty() && a.text[0] == '@') {
            if (e->text == "text") return Value(widgets[(int)a.number].text);
            if (e->text == "clicked" && a.text == "@Button") {
                Value signal = a;
                signal.text = "@Signal";
                return signal;
            }
            throw runtime_error("unknown attribute " + e->text);
        }
        if (a.type != Value::OBJECT) throw runtime_error("only objects have attributes");
        long long n = findKey(a, Value(e->text));
        if (n < 0) throw runtime_error("unknown attribute " + e->text);
        return (*a.items)[(size_t)n];
    }
    if (k == "not") return Value::Bool(!a.truth());
    if (k == "negate") return calculate("-", Value(0LL), a);
    if (k == "or") return Value::Bool((a.truth() || evaluate(e->kids[1]).truth()));
    if (k == "and") return Value::Bool((a.truth() && evaluate(e->kids[1]).truth()));
    if (k == "method") {
        Named named;
        vector<Value> args = evaluateArgs(e->kids, named, 1);
        const string& method = e->text;
        if (a.file) { noNames(named, method); return fileMethod(a, method, args); }
        if (a.type == Value::OBJECT && !a.text.empty() && a.text[0] == '@') {
            noNames(named, method);
            return guiMethod(a, method, args);
        }
        if (a.type == Value::OBJECT) {
            S m = findMethod(a.text, method);
            if (!m) {
                long long n = findKey(a, Value(method));      // حقل يحمل دالة
                if (n >= 0) return apply((*a.items)[(size_t)n], args, named);
                throw runtime_error("unknown method " + method);
            }
            args.insert(args.begin(), a);        // self
            return invoke(m, args, method, named);
        }
        if (a.type == Value::LIST && method == "sort" && args.empty() && !a.frozen) {
            Value key, reverse = Value::Bool(false);
            for (const auto& n : named) {
                if (n.first == "key") key = n.second;
                else if (n.first == "reverse") reverse = n.second;
                else throw runtime_error("sort has no parameter " + n.first);
            }
            vector<pair<Value, Value>> items;          // مفتاح الترتيب ثم العنصر
            for (const Value& v : vector<Value>(*a.items))
                items.push_back({key.type == Value::NONE ? v : apply(key, {v}), v});
            function<bool(const Value&, const Value&)> less = [&](const Value& x, const Value& y) -> bool {
                if (x.type == Value::TEXT && y.type == Value::TEXT) return x.text < y.text;
                if (x.isNumeric() && y.isNumeric()) return x.asReal() < y.asReal();
                if (x.type == Value::LIST && y.type == Value::LIST)
                    return lexicographical_compare(x.items->begin(), x.items->end(), y.items->begin(), y.items->end(), less);
                throw runtime_error("cannot compare different types");
            };
            bool down = reverse.truth();
            stable_sort(items.begin(), items.end(), [&](const pair<Value, Value>& x, const pair<Value, Value>& y) {
                return down ? less(y.first, x.first) : less(x.first, y.first);
            });
            a.items->clear();
            for (auto& item : items) a.items->push_back(item.second);
            return Value();
        }
        noNames(named, method);
        if (a.type == Value::LIST && (method == "index" || method == "count") && args.size() == 1) {
            long long found = 0;
            for (size_t n = 0; n < a.items->size(); n++) {
                if (!equals((*a.items)[n], args[0])) continue;
                if (method == "index") return Value((long long)n);
                found++;
            }
            if (method == "index") throw runtime_error("the value is not in the list");
            return Value(found);
        }
        if (a.type == Value::LIST && method == "reverse" && args.empty() && !a.frozen) {
            reverse(a.items->begin(), a.items->end());
            return Value();
        }
        if (a.type == Value::TEXT) return textMethod(a.text, method, args);
        if (a.type == Value::DICT) {
            if (method == "keys" && args.empty()) return Value::List(*a.keys);
            if (method == "values" && args.empty()) return Value::List(*a.items);
            if (method == "items" && args.empty()) {
                vector<Value> pairs;
                for (size_t n = 0; n < a.keys->size(); n++) pairs.push_back(tupleOf({(*a.keys)[n], (*a.items)[n]}));
                return Value::List(pairs);
            }
            if (method == "get" && (args.size() == 1 || args.size() == 2)) {
                long long n = findKey(a, args[0]);
                if (n >= 0) return (*a.items)[(size_t)n];
                return args.size() == 2 ? args[1] : Value();
            }
            if (method == "pop" && args.size() == 1) {
                Value item = entry(a, args[0], false);
                long long n = findKey(a, args[0]);
                a.keys->erase(a.keys->begin() + n);
                a.items->erase(a.items->begin() + n);
                return item;
            }
            throw runtime_error("unknown method or wrong arguments: " + method);
        }
        if (a.type != Value::LIST) throw runtime_error(method + " does not work on this value");
        if (a.frozen) throw runtime_error("a tuple cannot be changed");
        if (method == "insert" && args.size() == 2) {
            if (a.items->size() >= 100000) throw runtime_error("list too large");
            long long n = args[0].asNumber(), size = (long long)a.items->size();
            if (n < 0) n = max(0LL, n + size);
            a.items->insert(a.items->begin() + min(n, size), args[1]);
            return Value();
        }
        if (method == "remove" && args.size() == 1) {
            for (size_t n = 0; n < a.items->size(); n++)
                if (equals((*a.items)[n], args[0])) { a.items->erase(a.items->begin() + n); return Value(); }
            throw runtime_error("the value is not in the list");
        }
        if (method == "append" && args.size() == 1) {
            if (a.items->size() >= 100000) throw runtime_error("list too large");
            a.items->push_back(args[0]);
            return Value();
        }
        if (method == "pop" && args.size() <= 1) {
            Value index = args.empty() ? Value(-1LL) : args[0];
            Value item = element(*a.items, index);
            long long n = index.asNumber();
            if (n < 0) n += (long long)a.items->size();
            a.items->erase(a.items->begin() + n);
            return item;
        }
        throw runtime_error("unknown method or wrong arguments: " + method);
    }

    Value b = evaluate(e->kids[1]);
    if (k == "binary") return calculate(e->text, a, b);
    if (k == "in") {
        if (b.type == Value::DICT) return Value::Bool(findKey(b, a) >= 0);
        if (b.type == Value::LIST) {
            for (const Value& item : *b.items)
                if (equals(a, item)) return Value::Bool(true);
            return Value::Bool(false);
        }
        if (a.type != Value::TEXT || b.type != Value::TEXT)
            throw runtime_error("in needs a list, a dictionary or a text");
        return Value::Bool(b.text.find(a.text) != string::npos);
    }
    if (k == "index") {
        if (a.type == Value::DICT) return entry(a, b, false);
        if (a.type == Value::LIST) return element(*a.items, b);
        if (a.type != Value::TEXT) throw runtime_error("this value cannot be indexed");
        vector<Value> letters = characters(a.text);
        return element(letters, b);
    }
    const string& op = e->text;                  // compare
    if ((op == "==" || op == "!=") && (a.type == Value::LIST || b.type == Value::LIST ||
                                     a.type == Value::DICT || b.type == Value::DICT ||
                                     a.type == Value::OBJECT || b.type == Value::OBJECT))
        return Value::Bool((equals(a, b) == (op == "==")));
    int c;
    if (a.type == Value::TEXT && b.type == Value::TEXT) c = a.text.compare(b.text);
    else if (a.isNumeric() && b.isNumeric())
        c = (a.asReal() > b.asReal()) - (a.asReal() < b.asReal());
    else throw runtime_error("cannot compare different types");
    bool r = op == ">" ? c > 0 : op == "<" ? c < 0 : op == ">=" ? c >= 0
           : op == "<=" ? c <= 0 : op == "==" ? c == 0 : c != 0;
    return Value::Bool(r);
}

void assign(const S& s) {
    if (!findVariable(s->name)) throw runtime_error(s->name + " is not defined, use let");
    vector<Value> steps;                     // الفهارس وأسماء الحقول بالترتيب
    E part;                                  // مقطع في آخر الهدف
    vector<Value> limits;
    for (size_t n = 0; n < s->args.size(); n++) {
        const E& a = s->args[n];
        if (a->kind == "part") {
            if (n + 1 != s->args.size() || s->op != "=") throw runtime_error("a slice can only be set with =");
            part = a;
            limits = evaluateAll(a->kids);
        } else steps.push_back(a->kind == "field" ? Value(a->text) : evaluate(a));
    }
    Value v = evaluate(s->value);
    Value* target = findVariable(s->name);   // بعد الحساب لأن القائمة قد تتغير
    if (target->type == Value::OBJECT && !target->text.empty() && target->text[0] == '@' && !steps.empty()) {
        if (steps.size() != 1 || s->args[0]->kind != "field" || steps[0].text != "text")
            throw runtime_error("only the text of a widget can be changed");
        Value next = s->op == "=" ? v
            : calculate(s->op.substr(0, s->op.size() - 1), Value(widgets[(int)target->number].text), v);
        guiMethod(*target, "setText", {next});
        return;
    }
    for (size_t n = 0; n < steps.size(); n++) {
        bool create = s->op == "=" && n + 1 == steps.size();
        if (s->args[n]->kind == "field") {
            if (target->type != Value::OBJECT) throw runtime_error("only objects have attributes");
            if (!create && findKey(*target, steps[n]) < 0)
                throw runtime_error("unknown attribute " + steps[n].text);
            target = &entry(*target, steps[n], create);
        } else if (target->type == Value::DICT) {
            target = &entry(*target, steps[n], create);
        } else if (target->type == Value::LIST) {
            if (target->frozen) throw runtime_error("a tuple cannot be changed");
            target = &element(*target->items, steps[n]);
        } else {
            throw runtime_error("only list and dictionary items can be changed");
        }
    }
    if (part) { setSlice(*target, limits[0], limits[1], limits[2], v); return; }
    *target = s->op == "=" ? v : calculate(s->op.substr(0, s->op.size() - 1), *target, v);
}

// ينفذ جسم الحلقة ثم يحذف المتغيرات المعرفة داخله
Signal loopBody(const Block& body) {
    set<string> before;
    for (auto& v : scopes.back()) before.insert(v.first);
    size_t depth = scopes.size();
    auto clean = [&]() {
        for (auto it = scopes[depth - 1].begin(); it != scopes[depth - 1].end();)
            if (before.count(it->first)) ++it;
            else it = scopes[depth - 1].erase(it);
    };
    Signal signal;
    try {
        signal = run(body);
    } catch (...) {
        clean();
        throw;
    }
    clean();
    return signal;
}

// المكتبات الجاهزة، مكتوبة بلغة Pristern
const map<string, string> libraries = {
    {"statistics", R"PTN(def mean(a):
    if (len(a) == 0):
        error("mean needs values")
    return sum(a) / len(a)

def median(a):
    let s = [x for x in a]
    s.sort()
    let n = len(s)
    if (n == 0):
        error("median needs values")
    if (n % 2 == 1):
        return s[n // 2]
    return (s[n // 2 - 1] + s[n // 2]) / 2

def mode(a):
    if (len(a) == 0):
        error("mode needs values")
    let best = a[0]
    let times = 0
    for x in a:
        let c = a.count(x)
        if (c > times):
            best = x
            times = c
    return best

def pvariance(a):
    let m = mean(a)
    return sum([(x - m) ** 2 for x in a]) / len(a)

def variance(a):
    if (len(a) < 2):
        error("variance needs two values")
    return pvariance(a) * len(a) / (len(a) - 1)

def pstdev(a):
    return sqrt(pvariance(a))

def stdev(a):
    return sqrt(variance(a))
def fmean(a):
    return mean(a)
def geometric_mean(a):
    let total = 0
    for x in a:
        if (x <= 0):
            error("geometric_mean needs positive numbers")
        total += log(x)
    return e ** (total / len(a))
def harmonic_mean(a):
    let total = 0
    for x in a:
        if (x <= 0):
            error("harmonic_mean needs positive numbers")
        total += 1 / x
    return len(a) / total
def median_low(a):
    let s = a[:]
    s.sort()
    return s[(len(s) - 1) // 2]
def median_high(a):
    let s = a[:]
    s.sort()
    return s[len(s) // 2]
def multimode(a):
    let out = []
    let best = 0
    for x in a:
        let n = a.count(x)
        if (n > best):
            best = n
            out = [x]
        elif (n == best and x not in out):
            out.append(x)
    return out
def quantiles(a, n=4):
    let s = a[:]
    s.sort()
    let size = len(s)
    if (size < 2):
        error("quantiles needs two values")
    let out = []
    for i in range(1, n):
        let j = i * (size + 1) // n
        j = 1 if j < 1 else size - 1 if j > size - 1 else j
        let delta = i * (size + 1) - j * n
        out.append((s[j - 1] * (n - delta) + s[j] * delta) / n)
    return out
def covariance(x, y):
    let mx = mean(x)
    let my = mean(y)
    let total = 0
    for a, b in zip(x, y):
        total += (a - mx) * (b - my)
    return total / (len(x) - 1)
def correlation(x, y):
    return covariance(x, y) / (stdev(x) * stdev(y))
def linear_regression(x, y):
    let slope = covariance(x, y) / variance(x)
    return (slope, mean(y) - slope * mean(x))
)PTN"},
    {"datetime", R"PTN(import time

def date_parts(d):
    let p = d[0:10].split("-")
    return [int(p[0]), int(p[1]), int(p[2])]

def _date_two(n):
    if (n < 10):
        return "0" + str(n)
    return str(n)

def make_date(y, m, d):
    let text = str(y) + "-" + _date_two(m) + "-" + _date_two(d)
    if (_date_text(_date_days(y, m, d)) != text):
        error("invalid date: " + text)
    return text

def _date_days(y, m, d):
    if (m <= 2):
        y -= 1
    let era = y // 400
    let yoe = y - era * 400
    let doy = (153 * ((m + 9) % 12) + 2) // 5 + d - 1
    let doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
    return era * 146097 + doe - 719468

def _date_text(z):
    z += 719468
    let era = z // 146097
    let doe = z - era * 146097
    let yoe = (doe - doe // 1460 + doe // 36524 - doe // 146096) // 365
    let doy = doe - (365 * yoe + yoe // 4 - yoe // 100)
    let mp = (5 * doy + 2) // 153
    let d = doy - (153 * mp + 2) // 5 + 1
    let m = mp + 3
    if (mp >= 10):
        m = mp - 9
    let y = yoe + era * 400
    if (m <= 2):
        y += 1
    return str(y) + "-" + _date_two(m) + "-" + _date_two(d)

def _date_number(d):
    let p = date_parts(d)
    return _date_days(p[0], p[1], p[2])

def add_days(d, n):
    return _date_text(_date_number(d) + n)

def days_between(a, b):
    return _date_number(b) - _date_number(a)

# 0 = Monday
def weekday(d):
    return (_date_number(d) + 3) % 7

def day_name(d):
    return ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"][weekday(d)]
def is_leap(year):
    return year % 4 == 0 and (year % 100 != 0 or year % 400 == 0)
def days_in_month(year, month):
    if (month < 1 or month > 12):
        error("month must be 1 to 12")
    if (month == 2):
        return 29 if is_leap(year) else 28
    return 30 if month in [4, 6, 9, 11] else 31
def add_months(date, n):
    let p = date.split("-")
    let total = int(p[0]) * 12 + int(p[1]) - 1 + n
    let year = total // 12
    let month = total % 12 + 1
    return make_date(year, month, min(int(p[2]), days_in_month(year, month)))
def day_of_year(date):
    return days_between(date[:4] + "-01-01", date) + 1
def _date_month(n):
    return ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"][n - 1]
def _date_three(n):
    let s = str(n)
    return "0" * (3 - len(s)) + s
def format_date(date, pattern="%d/%m/%Y"):
    let p = date.split("-")
    return pattern.replace("%Y", p[0]).replace("%m", p[1]).replace("%d", p[2]).replace("%A", day_name(date)).replace("%a", day_name(date)[:3]).replace("%B", _date_month(int(p[1]))).replace("%b", _date_month(int(p[1]))[:3]).replace("%j", _date_three(day_of_year(date)))
)PTN"},
    {"sqlite", R"PTN(# A small SQL subset stored in a JSON file. It is not the real SQLite.
import json

def sql_open(path):
    let tables = {}
    if (file_exists(path)):
        tables = from_json(readfile(path))
    return {"path": path, "tables": tables}

def _sql_tokens(q):
    let out = []
    let i = 0
    let n = len(q)
    while (i < n):
        let c = q[i]
        if (c in " \t\n\r;"):
            i++
        elif (c == "'"):
            let text = ""
            i++
            let closed = False
            while (i < n and not closed):
                if (q[i] != "'"):
                    text += q[i]
                    i++
                elif (i + 1 < n and q[i + 1] == "'"):
                    text += "'"
                    i += 2
                else:
                    closed = True
                    i++
            if (not closed):
                error("SQL: missing closing quote")
            out.append(["text", text])
        elif (c in "(),*?="):
            out.append(["sign", c])
            i++
        elif (c in "<>!"):
            let op = c
            i++
            if (i < n and q[i] in "=>"):
                op += q[i]
                i++
            out.append(["sign", op])
        else:
            let word = ""
            while (i < n and q[i] not in " \t\n\r;(),*?=<>!'"):
                word += q[i]
                i++
            out.append(["word", word])
    return out

def _sql_peek(s):
    if (s["pos"] >= len(s["tokens"])):
        return ""
    let t = s["tokens"][s["pos"]]
    if (t[0] == "text"):
        return "'"
    return t[1].lower()

def _sql_accept(s, word):
    if (_sql_peek(s) == word):
        s["pos"] += 1
        return True
    return False

def _sql_expect(s, word):
    if (not _sql_accept(s, word)):
        error("SQL: expected " + word.upper())

def _sql_name(s):
    let p = s["pos"]
    if (p >= len(s["tokens"]) or s["tokens"][p][0] != "word"):
        error("SQL: expected a name")
    s["pos"] += 1
    return s["tokens"][p][1]

def _sql_value(s):
    let p = s["pos"]
    if (p >= len(s["tokens"])):
        error("SQL: expected a value")
    let t = s["tokens"][p]
    s["pos"] += 1
    if (t[0] == "text"):
        return t[1]
    if (t[1] == "?"):
        let k = s["used"]
        if (k >= len(s["params"])):
            error("SQL: not enough parameters")
        s["used"] += 1
        return s["params"][k]
    let digits = t[1]
    if (digits[0] == "-"):
        digits = digits[1:]
    if (not digits.replace(".", "").isdigit()):
        error("SQL: put texts inside ' ': " + t[1])
    if ("." in digits):
        return float(t[1])
    return int(t[1])

def _sql_table(s, db):
    let name = _sql_name(s)
    if (name not in db["tables"]):
        error("SQL: no such table: " + name)
    return db["tables"][name]

def _sql_column(table, name):
    if (name not in table["columns"]):
        error("SQL: no such column: " + name)
    return name

# conditions: groups joined by OR, each group joined by AND
def _sql_where(s, table):
    if (not _sql_accept(s, "where")):
        return []
    let groups = [[]]
    while (True):
        let column = _sql_column(table, _sql_name(s))
        let op = _sql_peek(s)
        if (op not in ["=", "!=", "<>", "<", ">", "<=", ">="]):
            error("SQL: expected a comparison")
        s["pos"] += 1
        groups[-1].append([column, op, _sql_value(s)])
        if (_sql_accept(s, "or")):
            groups.append([])
        elif (not _sql_accept(s, "and")):
            break
    return groups

def _sql_test(row, c):
    let a = row[c[0]]
    let op = c[1]
    if (op == "="):
        return a == c[2]
    if (op == "!=" or op == "<>"):
        return a != c[2]
    if (op == "<"):
        return a < c[2]
    if (op == ">"):
        return a > c[2]
    if (op == "<="):
        return a <= c[2]
    return a >= c[2]

def _sql_match(row, groups):
    if (len(groups) == 0):
        return True
    for group in groups:
        let ok = True
        for c in group:
            if (not _sql_test(row, c)):
                ok = False
                break
        if (ok):
            return True
    return False

def _sql_end(s):
    if (s["pos"] < len(s["tokens"])):
        error("SQL: not supported near " + s["tokens"][s["pos"]][1])
    if (s["used"] != len(s["params"])):
        error("SQL: too many parameters")

def _sql_save(db):
    writefile(db["path"], to_json(db["tables"]))

def _sql_select(s, db):
    let wanted = []
    let counting = False
    if (_sql_accept(s, "count")):
        _sql_expect(s, "(")
        _sql_expect(s, "*")
        _sql_expect(s, ")")
        counting = True
    elif (not _sql_accept(s, "*")):
        wanted.append(_sql_name(s))
        while (_sql_accept(s, ",")):
            wanted.append(_sql_name(s))
    _sql_expect(s, "from")
    let table = _sql_table(s, db)
    for name in wanted:
        let checked = _sql_column(table, name)
    let groups = _sql_where(s, table)
    let order = ""
    let down = False
    if (_sql_accept(s, "order")):
        _sql_expect(s, "by")
        order = _sql_column(table, _sql_name(s))
        if (_sql_accept(s, "desc")):
            down = True
        else:
            let plain = _sql_accept(s, "asc")
    let limit = -1
    if (_sql_accept(s, "limit")):
        limit = _sql_value(s)
    _sql_end(s)
    let rows = [r for r in table["rows"] if _sql_match(r, groups)]
    if (counting):
        return len(rows)
    if (order != ""):
        rows.sort(key=lambda r: r[order], reverse=down)
    if (limit >= 0):
        rows = rows[0:limit]
    if (len(wanted) == 0):
        wanted = table["columns"]
    let result = []
    for r in rows:
        let one = {}
        for name in wanted:
            one[name] = r[name]
        result.append(one)
    return result

def sql(db, query, params=[]):
    let s = {"tokens": _sql_tokens(query), "pos": 0, "params": params, "used": 0}
    let tables = db["tables"]
    if (_sql_accept(s, "select")):
        return _sql_select(s, db)
    if (_sql_accept(s, "create")):
        _sql_expect(s, "table")
        let optional = False
        if (_sql_accept(s, "if")):
            _sql_expect(s, "not")
            _sql_expect(s, "exists")
            optional = True
        let name = _sql_name(s)
        _sql_expect(s, "(")
        let columns = []
        while (True):
            columns.append(_sql_name(s))
            # column types are accepted and ignored
            while (_sql_peek(s) not in [",", ")", ""]):
                if (_sql_peek(s) == "("):
                    error("SQL: not supported in a column: (")
                s["pos"] += 1
            if (not _sql_accept(s, ",")):
                break
        _sql_expect(s, ")")
        _sql_end(s)
        if (name in tables):
            if (optional):
                return 0
            error("SQL: table already exists: " + name)
        tables[name] = {"columns": columns, "rows": []}
        _sql_save(db)
        return 0
    if (_sql_accept(s, "drop")):
        _sql_expect(s, "table")
        let name = _sql_name(s)
        _sql_end(s)
        if (name not in tables):
            error("SQL: no such table: " + name)
        tables.pop(name)
        _sql_save(db)
        return 0
    if (_sql_accept(s, "insert")):
        _sql_expect(s, "into")
        let table = _sql_table(s, db)
        let columns = table["columns"]
        if (_sql_accept(s, "(")):
            columns = [_sql_column(table, _sql_name(s))]
            while (_sql_accept(s, ",")):
                columns.append(_sql_column(table, _sql_name(s)))
            _sql_expect(s, ")")
        _sql_expect(s, "values")
        let added = []
        while (True):
            _sql_expect(s, "(")
            let values = [_sql_value(s)]
            while (_sql_accept(s, ",")):
                values.append(_sql_value(s))
            _sql_expect(s, ")")
            if (len(values) != len(columns)):
                error("SQL: the number of values does not match the columns")
            let row = {}
            for name in table["columns"]:
                row[name] = ""
            for name, value in zip(columns, values):
                row[name] = value
            added.append(row)
            if (not _sql_accept(s, ",")):
                break
        _sql_end(s)
        for row in added:
            table["rows"].append(row)
        _sql_save(db)
        return len(added)
    if (_sql_accept(s, "update")):
        let table = _sql_table(s, db)
        _sql_expect(s, "set")
        let changes = []
        while (True):
            let column = _sql_column(table, _sql_name(s))
            _sql_expect(s, "=")
            changes.append([column, _sql_value(s)])
            if (not _sql_accept(s, ",")):
                break
        let groups = _sql_where(s, table)
        _sql_end(s)
        let count = 0
        for row in table["rows"]:
            if (_sql_match(row, groups)):
                for column, value in changes:
                    row[column] = value
                count++
        _sql_save(db)
        return count
    if (_sql_accept(s, "delete")):
        _sql_expect(s, "from")
        let table = _sql_table(s, db)
        let groups = _sql_where(s, table)
        _sql_end(s)
        let kept = [r for r in table["rows"] if not _sql_match(r, groups)]
        let count = len(table["rows"]) - len(kept)
        table["rows"] = kept
        _sql_save(db)
        return count
    error("SQL: use SELECT, INSERT, UPDATE, DELETE, CREATE TABLE or DROP TABLE")
)PTN"},
    {"numpy", R"PTN(# numpy written in Pristern: arrays are nested lists
def np_shape(a):
    let shape = []
    while (is_list(a)):
        shape.append(len(a))
        if (len(a) == 0):
            break
        a = a[0]
    return shape
def np_ndim(a):
    return len(np_shape(a))
def np_size(a):
    return len(np_ravel(a))
def _flat(a, out):
    if (is_list(a)):
        for x in a:
            _flat(x, out)
    else:
        out.append(a)
def np_ravel(a):
    let out = []
    _flat(a, out)
    return out
def np_flatten(a):
    return np_ravel(a)
def _check(a, shape, depth):
    if (depth == len(shape)):
        if (is_list(a)):
            error("the array is not rectangular")
        return a
    if (not is_list(a) or len(a) != shape[depth]):
        error("the array is not rectangular")
    return [_check(x, shape, depth + 1) for x in a]
def np_array(a):
    return _check(a, np_shape(a), 0)

# ---- creation
def _fill(shape, depth, value):
    if (depth == len(shape) - 1):
        return [value] * shape[depth]
    return [_fill(shape, depth + 1, value) for i in range(shape[depth])]
def np_full(shape, value):
    if (not is_list(shape)):
        shape = [shape]
    if (len(shape) == 0):
        return value
    return _fill(shape, 0, value)
def np_zeros(shape):
    return np_full(shape, 0)
def np_ones(shape):
    return np_full(shape, 1)
def np_eye(n, m=-1):
    if (m < 0):
        m = n
    return [[int(i == j) for j in range(m)] for i in range(n)]
def np_identity(n):
    return np_eye(n)
def np_diag(a):
    if (np_ndim(a) == 2):
        let width = len(a[0])
        return [a[i][i] for i in range(len(a)) if i < width]
    let n = len(a)
    let out = np_zeros([n, n])
    for i in range(n):
        out[i][i] = a[i]
    return out
def np_arange(start, stop="none", step=1):
    if (str(stop) == "none"):
        stop = start
        start = 0
    if (step == 0):
        error("step cannot be zero")
    let count = ceil((stop - start) / step)
    return [start + i * step for i in range(count)]
def np_linspace(start, stop, num=50):
    if (num == 1):
        return [start]
    let step = (stop - start) / (num - 1)
    return [start + i * step for i in range(num)]

# ---- shape
def _build(flat, shape, depth, at):
    if (depth == len(shape) - 1):
        return flat[at:at + shape[depth]]
    let block = 1
    for n in shape[depth + 1:]:
        block *= n
    return [_build(flat, shape, depth + 1, at + i * block) for i in range(shape[depth])]
def np_reshape(a, shape):
    let flat = np_ravel(a)
    if (not is_list(shape)):
        shape = [shape]
    shape = shape[:]
    let known = 1
    let free = -1
    for i, n in enumerate(shape):
        if (n == -1 and free < 0):
            free = i
        else:
            known *= n
    if (free >= 0 and known != 0):
        shape[free] = len(flat) // known
        known *= shape[free]
    if (known != len(flat)):
        error("cannot reshape to this shape")
    return _build(flat, shape, 0, 0)
def np_transpose(a):
    if (np_ndim(a) != 2):
        return a[:]
    return [[row[j] for row in a] for j in range(len(a[0]))]
def np_concatenate(arrays, axis=0):
    if (axis < 0):
        axis += np_ndim(arrays[0])
    if (axis == 0):
        let out = []
        for a in arrays:
            for x in a:
                out.append(x)
        return out
    let n = len(arrays[0])
    for a in arrays:
        if (len(a) != n):
            error("the arrays do not match")
    return [np_concatenate([a[i] for a in arrays], axis - 1) for i in range(n)]
def np_stack(arrays, axis=0):
    if (axis == 0):
        return np_array(arrays)
    return [np_stack([a[i] for a in arrays], axis - 1) for i in range(len(arrays[0]))]
def np_vstack(arrays):
    let rows = []
    for a in arrays:
        if (np_ndim(a) == 1):
            rows.append([a])
        else:
            rows.append(a)
    return np_concatenate(rows, 0)
def np_hstack(arrays):
    if (np_ndim(arrays[0]) == 1):
        return np_concatenate(arrays, 0)
    return np_concatenate(arrays, 1)
def np_flip(a):
    if (not is_list(a)):
        return a
    return [np_flip(x) for x in a[::-1]]
def np_repeat(a, n):
    return [x for x in np_ravel(a) for i in range(n)]
def np_tile(a, n):
    if (np_ndim(a) == 1):
        return a * n
    return [np_tile(x, n) for x in a]

# ---- element by element, with broadcasting
def _bin(a, b, f):
    if (is_list(a) and is_list(b)):
        let da = np_ndim(a)
        let db = np_ndim(b)
        if (da > db):
            return [_bin(x, b, f) for x in a]
        if (db > da):
            return [_bin(a, y, f) for y in b]
        if (len(a) == len(b)):
            return [_bin(x, y, f) for x, y in zip(a, b)]
        if (len(a) == 1):
            return [_bin(a[0], y, f) for y in b]
        if (len(b) == 1):
            return [_bin(x, b[0], f) for x in a]
        error("the shapes do not match")
    if (is_list(a)):
        return [_bin(x, b, f) for x in a]
    if (is_list(b)):
        return [_bin(a, y, f) for y in b]
    return f(a, b)
def _map(a, f):
    if (is_list(a)):
        return [_map(x, f) for x in a]
    return f(a)
def np_add(a, b):
    return _bin(a, b, lambda x, y: x + y)
def np_subtract(a, b):
    return _bin(a, b, lambda x, y: x - y)
def np_multiply(a, b):
    return _bin(a, b, lambda x, y: x * y)
def np_divide(a, b):
    return _bin(a, b, lambda x, y: x / y)
def np_floor_divide(a, b):
    return _bin(a, b, lambda x, y: x // y)
def np_mod(a, b):
    return _bin(a, b, lambda x, y: x % y)
def np_power(a, b):
    return _bin(a, b, lambda x, y: x ** y)
def np_maximum(a, b):
    return _bin(a, b, lambda x, y: max(x, y))
def np_minimum(a, b):
    return _bin(a, b, lambda x, y: min(x, y))
def np_equal(a, b):
    return _bin(a, b, lambda x, y: x == y)
def np_not_equal(a, b):
    return _bin(a, b, lambda x, y: x != y)
def np_greater(a, b):
    return _bin(a, b, lambda x, y: x > y)
def np_greater_equal(a, b):
    return _bin(a, b, lambda x, y: x >= y)
def np_less(a, b):
    return _bin(a, b, lambda x, y: x < y)
def np_less_equal(a, b):
    return _bin(a, b, lambda x, y: x <= y)
def np_logical_and(a, b):
    return _bin(a, b, lambda x, y: not not x and not not y)
def np_logical_or(a, b):
    return _bin(a, b, lambda x, y: not not x or not not y)
def np_logical_not(a):
    return _map(a, lambda x: not x)
def np_abs(a):
    return _map(a, abs)
def np_negative(a):
    return _map(a, lambda x: -x)
def np_sign(a):
    return _map(a, lambda x: int(x > 0) - int(x < 0))
def np_square(a):
    return _map(a, lambda x: x * x)
def np_sqrt(a):
    return _map(a, sqrt)
def np_exp(a):
    return _map(a, lambda x: e ** x)
def np_log(a):
    return _map(a, log)
def np_log10(a):
    return _map(a, log10)
def np_log2(a):
    return _map(a, log2)
def np_sin(a):
    return _map(a, sin)
def np_cos(a):
    return _map(a, cos)
def np_tan(a):
    return _map(a, tan)
def np_floor(a):
    return _map(a, floor)
def np_ceil(a):
    return _map(a, ceil)
def np_round(a, digits=0):
    return _map(a, lambda x: round(x, digits))
def np_clip(a, low, high):
    return _map(a, lambda x: min(max(x, low), high))
def np_where(condition, x, y):
    let picked = _bin(condition, x, lambda c, v: v if c else "_no")
    return _bin(picked, y, lambda p, q: q if str(p) == "_no" else p)

# ---- reductions, with axis
def _along(a, axis, f):
    if (str(axis) == "all"):
        return f(np_ravel(a))
    if (axis < 0):
        axis += np_ndim(a)
    if (np_ndim(a) == 1):
        return f(a)
    if (axis == 0):
        return [_along([row[i] for row in a], 0, f) for i in range(len(a[0]))]
    return [_along(row, axis - 1, f) for row in a]
def _total(v):
    let t = 0
    for x in v:
        t += x
    return t
def _product(v):
    let t = 1
    for x in v:
        t *= x
    return t
def _average(v):
    return _total(v) / len(v)
def _variance(v):
    let m = _average(v)
    return _total([(x - m) ** 2 for x in v]) / len(v)
def _rank_value(v, q):
    let s = v[:]
    s.sort()
    let at = (len(s) - 1) * q / 100
    let low = int(floor(at))
    let high = int(ceil(at))
    return s[low] + (s[high] - s[low]) * (at - low)
def _first(v, wanted):
    return v.index(wanted)
def np_sum(a, axis="all"):
    return _along(a, axis, _total)
def np_prod(a, axis="all"):
    return _along(a, axis, _product)
def np_min(a, axis="all"):
    return _along(a, axis, lambda v: min(v))
def np_max(a, axis="all"):
    return _along(a, axis, lambda v: max(v))
def np_ptp(a, axis="all"):
    return _along(a, axis, lambda v: max(v) - min(v))
def np_mean(a, axis="all"):
    return _along(a, axis, _average)
def np_var(a, axis="all"):
    return _along(a, axis, _variance)
def np_std(a, axis="all"):
    return _along(a, axis, lambda v: sqrt(_variance(v)))
def np_percentile(a, q, axis="all"):
    return _along(a, axis, lambda v: _rank_value(v, q))
def np_median(a, axis="all"):
    return np_percentile(a, 50, axis)
def np_argmin(a, axis="all"):
    return _along(a, axis, lambda v: _first(v, min(v)))
def np_argmax(a, axis="all"):
    return _along(a, axis, lambda v: _first(v, max(v)))
def np_any(a, axis="all"):
    return _along(a, axis, lambda v: len([x for x in v if x]) > 0)
def np_all(a, axis="all"):
    return _along(a, axis, lambda v: len([x for x in v if not x]) == 0)
def np_count_nonzero(a, axis="all"):
    return _along(a, axis, lambda v: len([x for x in v if x]))
def _running(v, f):
    let out = []
    for x in v:
        if (len(out) == 0):
            out.append(x)
        else:
            out.append(f(out[-1], x))
    return out
def np_cumsum(a):
    return _running(np_ravel(a), lambda t, x: t + x)
def np_cumprod(a):
    return _running(np_ravel(a), lambda t, x: t * x)
def np_diff(a):
    return [a[i] - a[i - 1] for i in range(1, len(a))]

# ---- sorting and searching
def np_sort(a):
    if (np_ndim(a) > 1):
        return [np_sort(x) for x in a]
    let out = a[:]
    out.sort()
    return out
def np_argsort(a):
    let order = range(len(a))
    order.sort(key=lambda i: a[i])
    return order
def np_unique(a):
    let out = []
    for x in np_sort(np_ravel(a)):
        if (len(out) == 0 or out[-1] != x):
            out.append(x)
    return out
def np_nonzero(a):
    return [i for i, x in enumerate(a) if x]

# ---- linear algebra
def _inner(a, b):
    if (len(a) != len(b)):
        error("the shapes do not match")
    let t = 0
    for x, y in zip(a, b):
        t += x * y
    return t
def np_dot(a, b):
    if (not is_list(a) or not is_list(b)):
        return np_multiply(a, b)
    if (np_ndim(a) == 1 and np_ndim(b) == 1):
        return _inner(a, b)
    if (np_ndim(a) == 1):
        return [_inner(a, column) for column in np_transpose(b)]
    if (np_ndim(b) == 1):
        return [_inner(row, b) for row in a]
    let columns = np_transpose(b)
    return [[_inner(row, column) for column in columns] for row in a]
def np_matmul(a, b):
    return np_dot(a, b)
def np_inner(a, b):
    return _inner(a, b)
def np_outer(a, b):
    return [[x * y for y in np_ravel(b)] for x in np_ravel(a)]
def np_trace(a):
    return _total(np_diag(a))
def np_norm(a):
    return sqrt(_total([x * x for x in np_ravel(a)]))
def _reduce(m, width):
    let n = len(m)
    let det = 1
    for c in range(n):
        let best = c
        for r in range(c + 1, n):
            if (abs(m[r][c]) > abs(m[best][c])):
                best = r
        if (abs(m[best][c]) < 0.000000000001):
            return 0
        if (best != c):
            m[c], m[best] = m[best], m[c]
            det = -det
        det *= m[c][c]
        for r in range(n):
            if (r != c):
                let f = m[r][c] / m[c][c]
                for k in range(c, width):
                    m[r][k] -= f * m[c][k]
    return det
def _square_matrix(a):
    if (np_ndim(a) != 2 or len(a) != len(a[0])):
        error("a square matrix is needed")
def np_det(a):
    _square_matrix(a)
    return _reduce([row[:] for row in a], len(a))
def np_solve(a, b):
    _square_matrix(a)
    let n = len(a)
    let single = np_ndim(b) == 1
    let right = [[x] for x in b] if single else b
    let m = [a[i] + right[i] for i in range(n)]
    let width = len(m[0])
    if (_reduce(m, width) == 0):
        error("matrix is singular")
    let x = [[m[i][k] / m[i][i] for k in range(n, width)] for i in range(n)]
    return [row[0] for row in x] if single else x
def np_inv(a):
    _square_matrix(a)
    return np_solve(a, np_eye(len(a)))
def np_inverse(a):
    return np_inv(a)
def np_matrix_power(a, n):
    _square_matrix(a)
    if (n < 0):
        a = np_inv(a)
        n = -n
    let out = np_eye(len(a))
    for i in range(n):
        out = np_dot(out, a)
    return out
def np_matrix_rank(a):
    let m = [row[:] for row in a]
    let rank = 0
    for c in range(len(m[0])):
        if (rank >= len(m)):
            break
        let best = rank
        for r in range(rank + 1, len(m)):
            if (abs(m[r][c]) > abs(m[best][c])):
                best = r
        if (abs(m[best][c]) < 0.0000000001):
            continue
        m[rank], m[best] = m[best], m[rank]
        for r in range(rank + 1, len(m)):
            let f = m[r][c] / m[rank][c]
            for k in range(c, len(m[0])):
                m[r][k] -= f * m[rank][k]
        rank++
    return rank

# ---- more creation
def np_empty(shape):
    return np_zeros(shape)
def np_zeros_like(a):
    return np_zeros(np_shape(a))
def np_ones_like(a):
    return np_ones(np_shape(a))
def np_full_like(a, value):
    return np_full(np_shape(a), value)
def np_logspace(start, stop, num=50):
    return [10 ** x for x in np_linspace(start, stop, num)]
def np_meshgrid(x, y):
    return ([x[:] for i in range(len(y))], [[v] * len(x) for v in y])
def np_astype(a, kind):
    if (kind == "int"):
        return _map(a, lambda x: int(x))
    if (kind == "float"):
        return _map(a, lambda x: float(x))
    if (kind == "bool"):
        return _map(a, lambda x: not not x)
    if (kind == "str"):
        return _map(a, str)
    error("the type must be int, float, bool or str")

# ---- editing
def np_append(a, values):
    return np_ravel(a) + np_ravel(values)
def np_insert(a, at, value):
    let out = a[:]
    out.insert(at, value)
    return out
def np_delete(a, at):
    if (at < 0):
        at += len(a)
    if (at < 0 or at >= len(a)):
        error("index out of range")
    return [x for i, x in enumerate(a) if i != at]
def np_roll(a, shift):
    let n = len(a)
    if (n == 0):
        return []
    return [a[(i - shift) % n] for i in range(n)]
def np_split(a, parts):
    if (parts < 1 or len(a) % parts != 0):
        error("the array does not split into equal parts")
    let size = len(a) // parts
    return [a[i * size:(i + 1) * size] for i in range(parts)]
def np_squeeze(a):
    return np_reshape(a, [n for n in np_shape(a) if n != 1])
def np_expand_dims(a, axis):
    let shape = np_shape(a)
    if (axis < 0):
        axis += len(shape) + 1
    shape.insert(axis, 1)
    return np_reshape(a, shape)
def np_swapaxes(a, i, j):
    if (np_ndim(a) != 2):
        error("swapaxes works on 2 dimensions here")
    if (i == j):
        return [row[:] for row in a]
    return np_transpose(a)
def np_tril(a, k=0):
    return [[x if j - i <= k else 0 for j, x in enumerate(row)] for i, row in enumerate(a)]
def np_triu(a, k=0):
    return [[x if j - i >= k else 0 for j, x in enumerate(row)] for i, row in enumerate(a)]
def np_kron(a, b):
    return [[x * y for x in ra for y in rb] for ra in a for rb in b]

# ---- sets and searching
def np_isin(a, values):
    return _map(a, lambda x: x in values)
def np_intersect1d(a, b):
    let other = np_ravel(b)
    return [x for x in np_unique(a) if x in other]
def np_union1d(a, b):
    return np_unique(np_ravel(a) + np_ravel(b))
def np_setdiff1d(a, b):
    let other = np_ravel(b)
    return [x for x in np_unique(a) if x not in other]
def np_searchsorted(a, v, side="left"):
    let low = 0
    let high = len(a)
    while (low < high):
        let middle = (low + high) // 2
        if (a[middle] < v or (side == "right" and a[middle] == v)):
            low = middle + 1
        else:
            high = middle
    return low
def np_array_equal(a, b):
    return np_shape(a) == np_shape(b) and np_ravel(a) == np_ravel(b)
def np_allclose(a, b, rtol=0.00001, atol=0.00000001):
    return np_all(_bin(a, b, lambda x, y: abs(x - y) <= atol + rtol * abs(y)))

# ---- statistics
def np_average(a, weights="none"):
    if (str(weights) == "none"):
        return np_mean(a)
    let total = _total(weights)
    if (total == 0):
        error("the weights sum to zero")
    return _inner(a, weights) / total
def np_cov(a, b="none"):
    let rows = a if str(b) == "none" else [a, b]
    let n = len(rows[0])
    let centered = []
    for row in rows:
        let m = _average(row)
        centered.append([x - m for x in row])
    return [[_inner(p, q) / (n - 1) for q in centered] for p in centered]
def np_corrcoef(a, b="none"):
    let c = np_cov(a, b)
    return [[c[i][j] / sqrt(c[i][i] * c[j][j]) for j in range(len(c))] for i in range(len(c))]
def np_bincount(a):
    if (len(a) == 0):
        return []
    let out = [0] * (max(a) + 1)
    for x in a:
        if (x < 0):
            error("bincount needs values that are not negative")
        out[x] += 1
    return out
def np_histogram(a, bins=10):
    let values = np_ravel(a)
    let low = min(values)
    let high = max(values)
    if (low == high):
        low -= 0.5
        high += 0.5
    let width = (high - low) / bins
    let edges = [low + i * width for i in range(bins)] + [high]
    let counts = [0] * bins
    for x in values:
        let k = int((x - low) / width)
        k = min(k, bins - 1)
        if (x < edges[k]):
            k--
        elif (k < bins - 1 and x >= edges[k + 1]):
            k++
        counts[k] += 1
    return (counts, edges)

# ---- numeric
def np_interp(x, xs, ys):
    if (is_list(x)):
        return [np_interp(v, xs, ys) for v in x]
    if (x <= xs[0]):
        return ys[0]
    if (x >= xs[-1]):
        return ys[-1]
    let i = np_searchsorted(xs, x, "right")
    return ys[i - 1] + (ys[i] - ys[i - 1]) * (x - xs[i - 1]) / (xs[i] - xs[i - 1])
def np_trapezoid(y, dx=1):
    return _total([(y[i] + y[i - 1]) / 2 * dx for i in range(1, len(y))])
def np_gradient(y):
    let n = len(y)
    if (n < 2):
        error("gradient needs two values")
    let out = [y[1] - y[0]]
    for i in range(1, n - 1):
        out.append((y[i + 1] - y[i - 1]) / 2)
    out.append(y[n - 1] - y[n - 2])
    return out
def np_convolve(a, b):
    let out = [0] * (len(a) + len(b) - 1)
    for i, x in enumerate(a):
        for j, y in enumerate(b):
            out[i + j] += x * y
    return out
def np_polyval(p, x):
    if (is_list(x)):
        return [np_polyval(p, v) for v in x]
    let out = 0
    for c in p:
        out = out * x + c
    return out
def np_polyfit(x, y, degree):
    let a = [[v ** (degree - k) for k in range(degree + 1)] for v in x]
    return np_lstsq(a, y)
def np_vdot(a, b):
    return _inner(np_ravel(a), np_ravel(b))
def np_cross(a, b):
    if (len(a) != 3 or len(b) != 3):
        error("cross needs two vectors of 3 values")
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]

# ---- decompositions
def np_cholesky(a):
    _square_matrix(a)
    let n = len(a)
    let low = np_zeros([n, n])
    for i in range(n):
        for j in range(i + 1):
            let rest = a[i][j]
            for k in range(j):
                rest -= low[i][k] * low[j][k]
            if (i == j):
                if (rest <= 0):
                    error("the matrix is not positive definite")
                low[i][j] = sqrt(rest)
            else:
                low[i][j] = rest / low[j][j]
    return low
def np_qr(a):
    let columns = np_transpose(a)
    let q = []
    let r = np_zeros([len(columns), len(columns)])
    for j, column in enumerate(columns):
        let v = column[:]
        for i, basis in enumerate(q):
            r[i][j] = _inner(basis, v)
            v = [x - r[i][j] * b for x, b in zip(v, basis)]
        r[j][j] = sqrt(_inner(v, v))
        if (r[j][j] < 0.0000000001):
            error("the columns are not independent")
        q.append([x / r[j][j] for x in v])
    return (np_transpose(q), r)
def np_lstsq(a, b):
    let q, r = np_qr(a)
    let n = len(r)
    let right = np_dot(np_transpose(q), b)
    let x = [0] * n
    for i in range(n - 1, -1, -1):
        let rest = right[i]
        for k in range(i + 1, n):
            rest -= r[i][k] * x[k]
        x[i] = rest / r[i][i]
    return x
# eigenvalues and eigenvectors of a symmetric matrix (Jacobi)
def np_eigh(a):
    _square_matrix(a)
    let n = len(a)
    for i in range(n):
        for j in range(n):
            if (abs(a[i][j] - a[j][i]) > 0.0000001):
                error("eigh needs a symmetric matrix")
    let m = [row[:] for row in a]
    let v = np_eye(n)
    for sweep in range(60):
        let off = 0
        for i in range(n):
            for j in range(i + 1, n):
                off += m[i][j] * m[i][j]
        if (off < 0.00000000000000000001):
            break
        for p in range(n):
            for q in range(p + 1, n):
                if (abs(m[p][q]) < 0.000000000000001):
                    continue
                let theta = (m[q][q] - m[p][p]) / (2 * m[p][q])
                let t = (1 if theta >= 0 else -1) / (abs(theta) + sqrt(theta * theta + 1))
                let c = 1 / sqrt(t * t + 1)
                let s = t * c
                for k in range(n):
                    let x = m[k][p]
                    let y = m[k][q]
                    m[k][p] = c * x - s * y
                    m[k][q] = s * x + c * y
                for k in range(n):
                    let x = m[p][k]
                    let y = m[q][k]
                    m[p][k] = c * x - s * y
                    m[q][k] = s * x + c * y
                for k in range(n):
                    let x = v[k][p]
                    let y = v[k][q]
                    v[k][p] = c * x - s * y
                    v[k][q] = s * x + c * y
    let order = range(n)
    order.sort(key=lambda i: m[i][i])
    return ([m[i][i] for i in order], [[row[i] for i in order] for row in v])

# ---- fft: a complex number is a pair [real, imaginary]
def _fft(x, sign):
    let n = len(x)
    if (n == 1):
        return [x[0]]
    if (n % 2 == 1):
        let out = []
        for k in range(n):
            let re = 0
            let im = 0
            for t, v in enumerate(x):
                let angle = sign * 2 * pi * k * t / n
                re += v[0] * cos(angle) - v[1] * sin(angle)
                im += v[0] * sin(angle) + v[1] * cos(angle)
            out.append([re, im])
        return out
    let even = _fft(x[::2], sign)
    let odd = _fft(x[1::2], sign)
    let half = n // 2
    let out = [0] * n
    for k in range(half):
        let angle = sign * 2 * pi * k / n
        let re = cos(angle) * odd[k][0] - sin(angle) * odd[k][1]
        let im = cos(angle) * odd[k][1] + sin(angle) * odd[k][0]
        out[k] = [even[k][0] + re, even[k][1] + im]
        out[k + half] = [even[k][0] - re, even[k][1] - im]
    return out
def _complex(v):
    if (is_list(v)):
        return v
    return [v, 0]
def np_fft(a):
    return _fft([_complex(v) for v in a], -1)
def np_ifft(a):
    let n = len(a)
    return [[v[0] / n, v[1] / n] for v in _fft([_complex(v) for v in a], 1)]
def np_fft_abs(a):
    return [sqrt(v[0] * v[0] + v[1] * v[1]) for v in a]

# ---- random (Park-Miller generator, can be seeded; not the same numbers as numpy)
let _np_state = [int(random() * 2147483645) + 1]
def np_random_seed(seed):
    _np_state[0] = seed % 2147483646 + 1
def _uniform():
    _np_state[0] = _np_state[0] * 48271 % 2147483647
    return (_np_state[0] - 1) / 2147483646
def _random_array(shape, f):
    return _map(np_zeros(shape), f)
def np_random_rand(shape=1):
    return _random_array(shape, lambda x: _uniform())
def np_random_uniform(low, high, shape=1):
    return _random_array(shape, lambda x: low + (high - low) * _uniform())
def np_random_randint(low, high, shape=1):
    return _random_array(shape, lambda x: low + int(_uniform() * (high - low)))
def _gauss(mean, deviation):
    return mean + deviation * sqrt(-2 * log(1 - _uniform())) * cos(2 * pi * _uniform())
def np_random_randn(shape=1):
    return _random_array(shape, lambda x: _gauss(0, 1))
def np_random_normal(mean=0, deviation=1, shape=1):
    return _random_array(shape, lambda x: _gauss(mean, deviation))
def np_random_shuffle(a):
    for i in range(len(a) - 1, 0, -1):
        let j = int(_uniform() * (i + 1))
        a[i], a[j] = a[j], a[i]
def np_random_permutation(n):
    let out = n[:] if is_list(n) else range(n)
    np_random_shuffle(out)
    return out
def np_random_choice(a, size=1):
    let values = range(a) if not is_list(a) else a
    return [values[int(_uniform() * len(values))] for i in range(size)]
)PTN"},
    {"pandas", R"PTN(# pandas written in Pristern. A missing value is the empty text ""
import csv
import json
import datetime

def _missing(v):
    return is_text(v) and v == ""
def _present(values):
    return [v for v in values if not _missing(v)]
def _numbers(values):
    let out = _present(values)
    for v in out:
        if (not is_number(v)):
            error("this needs a column of numbers")
    return out
def _is_numeric(values):
    let found = False
    for v in values:
        if (not _missing(v)):
            if (not is_number(v)):
                return False
            found = True
    return found
def _p_sum(values):
    let t = 0
    for v in _numbers(values):
        t += v
    return t
def _p_mean(values):
    let v = _numbers(values)
    if (len(v) == 0):
        return ""
    return _p_sum(v) / len(v)
def _p_var(values):
    let v = _numbers(values)
    if (len(v) < 2):
        return ""
    let m = _p_mean(v)
    let t = 0
    for x in v:
        t += (x - m) ** 2
    return t / (len(v) - 1)
def _p_std(values):
    let v = _p_var(values)
    return "" if _missing(v) else sqrt(v)
def _p_min(values):
    let v = _present(values)
    return "" if len(v) == 0 else _ordered(v)[0]
def _p_max(values):
    let v = _present(values)
    return "" if len(v) == 0 else _ordered(v)[-1]
def _p_quantile(values, q):
    let v = _ordered(_numbers(values))
    if (len(v) == 0):
        return ""
    let at = (len(v) - 1) * q
    let low = int(floor(at))
    let high = int(ceil(at))
    return v[low] + (v[high] - v[low]) * (at - low)
def _p_median(values):
    return _p_quantile(values, 0.5)
def _p_count(values):
    return len(_present(values))
def _p_first(values):
    let v = _present(values)
    return "" if len(v) == 0 else v[0]
def _p_last(values):
    let v = _present(values)
    return "" if len(v) == 0 else v[-1]
def _ordered(values):
    let out = values[:]
    out.sort()
    return out
def _unique(values):
    let out = []
    let seen = {}
    for v in values:
        let k = ("t" if is_text(v) else "n") + str(v)
        if (k not in seen):
            seen[k] = True
            out.append(v)
    return out
def _aggregate(name, values):
    if (not is_text(name)):
        return name(values)
    let table = {"sum": _p_sum, "mean": _p_mean, "min": _p_min, "max": _p_max, "count": _p_count, "median": _p_median, "std": _p_std, "var": _p_var, "first": _p_first, "last": _p_last, "nunique": lambda v: len(_unique(_present(v)))}
    if (name not in table):
        error("unknown aggregation: " + name)
    let f = table[name]
    return f(values)
# positions of values in order; missing values go last
def _order(values, ascending):
    let good = [i for i, v in enumerate(values) if not _missing(v)]
    let empty = [i for i, v in enumerate(values) if _missing(v)]
    good.sort(key=lambda i: values[i], reverse=not ascending)
    return good + empty
def _pad(text, width):
    return " " * (width - len(text)) + text
def _cell(v):
    if (_missing(v)):
        return "NaN"
    return str(v)
def _wanted(x):
    if (is_list(x)):
        return x
    return [x]

class Series:
    def init(self, values, name=""):
        if (not is_list(values)):
            error("a Series needs a list")
        self.values = values
        self.name = name
    def size(self):
        return len(self.values)
    def len(self):
        return len(self.values)
    def tolist(self):
        return self.values[:]
    def get(self, i):
        return self.values[i]
    def sum(self):
        return _p_sum(self.values)
    def mean(self):
        return _p_mean(self.values)
    def median(self):
        return _p_median(self.values)
    def min(self):
        return _p_min(self.values)
    def max(self):
        return _p_max(self.values)
    def std(self):
        return _p_std(self.values)
    def var(self):
        return _p_var(self.values)
    def count(self):
        return _p_count(self.values)
    def quantile(self, q=0.5):
        return _p_quantile(self.values, q)
    def unique(self):
        return _unique(self.values)
    def nunique(self):
        return len(_unique(_present(self.values)))
    def mode(self):
        let best = []
        let times = 0
        for v in _unique(_present(self.values)):
            let n = self.values.count(v)
            if (n > times):
                best = [v]
                times = n
            elif (n == times):
                best.append(v)
        return _ordered(best)
    def value_counts(self):
        let keys = _unique(_present(self.values))
        let counts = [self.values.count(k) for k in keys]
        return [(keys[i], counts[i]) for i in _order(counts, False)]
    def idxmax(self):
        return self.values.index(self.max())
    def idxmin(self):
        return self.values.index(self.min())
    def head(self, n=5):
        return Series(self.values[:n], self.name)
    def tail(self, n=5):
        return Series(self.values[max(len(self.values) - n, 0):], self.name)
    def map(self, f):
        return Series([v if _missing(v) else f(v) for v in self.values], self.name)
    def apply(self, f):
        return self.map(f)
    def _with(self, other, f):
        let right = _aligned(other, len(self.values))
        return Series(["" if _missing(a) or _missing(b) else f(a, b) for a, b in zip(self.values, right)], self.name)
    def add(self, other):
        return self._with(other, lambda a, b: a + b)
    def sub(self, other):
        return self._with(other, lambda a, b: a - b)
    def mul(self, other):
        return self._with(other, lambda a, b: a * b)
    def div(self, other):
        return self._with(other, lambda a, b: a / b)
    def _test(self, other, f):
        let right = _aligned(other, len(self.values))
        return Series([False if _missing(a) or _missing(b) else f(a, b) for a, b in zip(self.values, right)], self.name)
    def eq(self, other):
        return self._test(other, lambda a, b: a == b)
    def ne(self, other):
        let same = self.eq(other)
        return Series([not x for x in same.values], self.name)
    def gt(self, other):
        return self._test(other, lambda a, b: a > b)
    def lt(self, other):
        return self._test(other, lambda a, b: a < b)
    def ge(self, other):
        return self._test(other, lambda a, b: a >= b)
    def le(self, other):
        return self._test(other, lambda a, b: a <= b)
    def isin(self, values):
        return Series([v in values for v in self.values], self.name)
    def between(self, low, high):
        return Series([not _missing(v) and v >= low and v <= high for v in self.values], self.name)
    def isna(self):
        return Series([_missing(v) for v in self.values], self.name)
    def fillna(self, value):
        return Series([value if _missing(v) else v for v in self.values], self.name)
    def dropna(self):
        return Series(_present(self.values), self.name)
    def abs(self):
        return self.map(abs)
    def round(self, digits=0):
        return self.map(lambda v: round(v, digits))
    def astype(self, kind):
        if (kind == "int"):
            return self.map(int)
        if (kind == "float"):
            return self.map(float)
        if (kind == "str"):
            return self.map(str)
        error("the type must be int, float or str")
    def cumsum(self):
        let t = 0
        let out = []
        for v in self.values:
            if (_missing(v)):
                out.append("")
            else:
                t += v
                out.append(t)
        return Series(out, self.name)
    def diff(self):
        let a = self.values
        return Series(["" if i == 0 or _missing(a[i]) or _missing(a[i - 1]) else a[i] - a[i - 1] for i in range(len(a))], self.name)
    def shift(self, n=1):
        let a = self.values
        return Series([a[i - n] if i - n >= 0 and i - n < len(a) else "" for i in range(len(a))], self.name)
    def sort_values(self, ascending=True):
        return Series([self.values[i] for i in _order(self.values, ascending)], self.name)
    def str_upper(self):
        return self.map(lambda v: v.upper())
    def str_lower(self):
        return self.map(lambda v: v.lower())
    def str_strip(self):
        return self.map(lambda v: v.strip())
    def str_contains(self, part):
        return Series([not _missing(v) and part in v for v in self.values], self.name)
    def str_len(self):
        return self.map(len)
    def prod(self):
        let t = 1
        for v in _numbers(self.values):
            t *= v
        return t
    def sem(self):
        return self.std() / sqrt(self.count())
    def skew(self):
        let v = _numbers(self.values)
        let n = len(v)
        if (n < 3):
            return ""
        let m = _p_mean(v)
        let second = 0
        let third = 0
        for x in v:
            second += (x - m) ** 2
            third += (x - m) ** 3
        if (second == 0):
            return 0
        return sqrt(n * (n - 1)) / (n - 2) * (third / n) / (second / n) ** 1.5
    def _running(self, f):
        let out = []
        let have = False
        let t = 0
        for v in self.values:
            if (_missing(v)):
                out.append("")
                continue
            t = f(t, v) if have else v
            have = True
            out.append(t)
        return Series(out, self.name)
    def cummax(self):
        return self._running(lambda a, b: max(a, b))
    def cummin(self):
        return self._running(lambda a, b: min(a, b))
    def cumprod(self):
        return self._running(lambda a, b: a * b)
    def ffill(self):
        let out = []
        let last = ""
        for v in self.values:
            if (not _missing(v)):
                last = v
            out.append(last)
        return Series(out, self.name)
    def bfill(self):
        let back = Series(self.values[::-1]).ffill()
        return Series(back.values[::-1], self.name)
    def interpolate(self):
        let out = self.values[:]
        let previous = -1
        for i, v in enumerate(out):
            if (_missing(v)):
                continue
            if (previous >= 0):
                for j in range(previous + 1, i):
                    out[j] = out[previous] + (v - out[previous]) * (j - previous) / (i - previous)
            previous = i
        if (previous >= 0):
            for j in range(previous + 1, len(out)):
                out[j] = out[previous]
        return Series(out, self.name)
    def pct_change(self):
        let a = self.ffill().values
        return Series(["" if i == 0 or _missing(a[i]) or _missing(a[i - 1]) else a[i] / a[i - 1] - 1 for i in range(len(a))], self.name)
    def rank(self, method="average", ascending=True):
        let order = [i for i in _order(self.values, ascending) if not _missing(self.values[i])]
        let out = [""] * len(self.values)
        let start = 0
        let group = 0
        while (start < len(order)):
            let stop = start
            while (stop + 1 < len(order) and self.values[order[stop + 1]] == self.values[order[start]]):
                stop++
            group++
            for k in range(start, stop + 1):
                if (method == "average"):
                    out[order[k]] = (start + stop) / 2 + 1
                elif (method == "min"):
                    out[order[k]] = start + 1
                elif (method == "max"):
                    out[order[k]] = stop + 1
                elif (method == "first"):
                    out[order[k]] = k + 1
                elif (method == "dense"):
                    out[order[k]] = group
                else:
                    error("unknown rank method: " + method)
            start = stop + 1
        return Series(out, self.name)
    def replace(self, old, new):
        return Series([new if v in [old] else v for v in self.values], self.name)
    def clip(self, lower, upper):
        return self.map(lambda v: min(max(v, lower), upper))
    def nlargest(self, n=5):
        return self.sort_values(False).head(n)
    def nsmallest(self, n=5):
        return self.sort_values().head(n)
    def notna(self):
        return Series([not _missing(v) for v in self.values], self.name)
    def mask(self, condition, value=""):
        let flags = _aligned(condition, len(self.values))
        return Series([value if flags[i] else v for i, v in enumerate(self.values)], self.name)
    def keep(self, condition, value=""):
        let flags = _aligned(condition, len(self.values))
        return Series([v if flags[i] else value for i, v in enumerate(self.values)], self.name)
    def both(self, other):
        return Series([not not a and not not b for a, b in zip(self.values, _aligned(other, len(self.values)))], self.name)
    def either(self, other):
        return Series([not not a or not not b for a, b in zip(self.values, _aligned(other, len(self.values)))], self.name)
    def invert(self):
        return Series([not v for v in self.values], self.name)
    def rolling(self, window, min_periods=-1):
        return Rolling(self, window, window if min_periods < 0 else min_periods)
    def str_replace(self, old, new):
        return self.map(lambda v: v.replace(old, new))
    def str_split(self, sep=" "):
        return self.map(lambda v: v.split(sep))
    def str_startswith(self, part):
        return Series([not _missing(v) and v.startswith(part) for v in self.values], self.name)
    def str_endswith(self, part):
        return Series([not _missing(v) and v.endswith(part) for v in self.values], self.name)
    def dt_year(self):
        return self.map(lambda v: int(v[0:4]))
    def dt_month(self):
        return self.map(lambda v: int(v[5:7]))
    def dt_day(self):
        return self.map(lambda v: int(v[8:10]))
    def dt_day_name(self):
        return self.map(day_name)
    def to_frame(self, name=""):
        let data = {}
        data[name if name != "" else (self.name if self.name != "" else "0")] = self.values
        return DataFrame(data)
    def describe(self):
        return self.to_frame().describe()
    def show(self):
        for i, v in enumerate(self.values):
            ptprint(str(i) + "  " + _cell(v))

# a value or a Series, as a list of the given length
def _aligned(other, n):
    if (is_list(other)):
        if (len(other) != n):
            error("the lengths do not match")
        return other
    if (is_text(other) or is_number(other)):
        return [other] * n
    if (other.size() != n):
        error("the lengths do not match")
    return other.values

class DataFrame:
    def init(self, data, columns=[]):
        self.names = []
        self.data = {}
        self.labels = []
        self.label_name = ""
        if (is_dict(data)):
            let n = -1
            for name in data:
                let values = data[name]
                if (n >= 0 and len(values) != n):
                    error("the columns must have the same length")
                n = len(values)
                self.names.append(name)
                self.data[name] = values[:]
        elif (len(data) > 0 and is_dict(data[0])):
            self.names = columns[:]
            if (len(columns) == 0):
                for record in data:
                    for name in record:
                        if (name not in self.names):
                            self.names.append(name)
            for name in self.names:
                self.data[name] = [record[name] if name in record else "" for record in data]
        else:
            self.names = columns[:]
            if (len(columns) == 0 and len(data) > 0):
                self.names = [str(i) for i in range(len(data[0]))]
            for row in data:
                if (len(row) != len(self.names)):
                    error("every row needs a value for every column")
            for i, name in enumerate(self.names):
                self.data[name] = [row[i] for row in data]
    def columns(self):
        return self.names[:]
    def len(self):
        if (len(self.names) == 0):
            return 0
        return len(self.data[self.names[0]])
    def size(self):
        return self.len() * len(self.names)
    def shape(self):
        return (self.len(), len(self.names))
    def _check(self, name):
        if (name not in self.data):
            error("column not found: " + name)
    def col(self, name):
        self._check(name)
        return Series(self.data[name][:], name)
    def row(self, i):
        let out = {}
        for name in self.names:
            out[name] = self.data[name][i]
        return out
    def rows(self):
        return [self.row(i) for i in range(self.len())]
    def values(self):
        return [[self.data[name][i] for name in self.names] for i in range(self.len())]
    def _take(self, positions):
        let out = {}
        for name in self.names:
            let column = self.data[name]
            out[name] = [column[i] for i in positions]
        let frame = DataFrame(out)
        if (len(self.labels) > 0):
            frame.labels = [self.labels[i] for i in positions]
            frame.label_name = self.label_name
        return frame
    def select(self, names):
        let out = {}
        for name in _wanted(names):
            self._check(name)
            out[name] = self.data[name]
        return self._keep(DataFrame(out))
    def drop(self, names):
        let gone = _wanted(names)
        for name in gone:
            self._check(name)
        return self.select([n for n in self.names if n not in gone])
    def rename(self, names):
        let out = {}
        for name in self.names:
            out[names[name] if name in names else name] = self.data[name]
        return self._keep(DataFrame(out))
    def assign(self, name, value):
        let out = {}
        for n in self.names:
            out[n] = self.data[n]
        if (is_list(value)):
            out[name] = value
        elif (is_text(value) or is_number(value)):
            out[name] = [value] * self.len()
        else:
            let made = []
            try:
                made = _aligned(value, self.len())
            except:
                made = [value(r) for r in self.rows()]
            out[name] = made
        return self._keep(DataFrame(out))
    def head(self, n=5):
        return self._take(range(min(n, self.len())))
    def tail(self, n=5):
        return self._take(range(max(self.len() - n, 0), self.len()))
    def slice(self, start, stop):
        return self._take(range(self.len())[start:stop])
    def iloc(self, i):
        return self.row(i)
    # keep the rows: give a Series of True/False, or a function of a row
    def where(self, condition):
        let keep = []
        try:
            keep = _aligned(condition, self.len())
        except:
            keep = [condition(r) for r in self.rows()]
        return self._take([i for i, k in enumerate(keep) if k])
    def sort_values(self, by, ascending=True):
        let names = _wanted(by)
        let ways = ascending if is_list(ascending) else [ascending] * len(names)
        let positions = range(self.len())
        for k in range(len(names) - 1, -1, -1):
            self._check(names[k])
            let column = self.data[names[k]]
            let now = [column[i] for i in positions]
            positions = [positions[j] for j in _order(now, ways[k])]
        return self._take(positions)
    def nlargest(self, n, column):
        return self.sort_values(column, False).head(n)
    def nsmallest(self, n, column):
        return self.sort_values(column).head(n)
    def _key(self, i, names):
        return str([self.data[n][i] for n in names])
    def drop_duplicates(self, subset=[]):
        let names = self.names if len(subset) == 0 else subset
        let seen = {}
        let keep = []
        for i in range(self.len()):
            let k = self._key(i, names)
            if (k not in seen):
                seen[k] = True
                keep.append(i)
        return self._take(keep)
    def dropna(self):
        return self._take([i for i in range(self.len()) if len([n for n in self.names if _missing(self.data[n][i])]) == 0])
    def fillna(self, value):
        let out = {}
        for name in self.names:
            out[name] = [value if _missing(v) else v for v in self.data[name]]
        return self._keep(DataFrame(out))
    def isna(self):
        let out = {}
        for name in self.names:
            out[name] = [_missing(v) for v in self.data[name]]
        return DataFrame(out)
    def _each(self, how, numeric):
        let out = {}
        for name in self.names:
            if (not numeric or _is_numeric(self.data[name])):
                out[name] = _aggregate(how, self.data[name])
        return out
    def sum(self):
        return self._each("sum", True)
    def mean(self):
        return self._each("mean", True)
    def median(self):
        return self._each("median", True)
    def std(self):
        return self._each("std", True)
    def var(self):
        return self._each("var", True)
    def min(self):
        return self._each("min", True)
    def max(self):
        return self._each("max", True)
    def count(self):
        return self._each("count", False)
    def nunique(self):
        return self._each("nunique", False)
    def describe(self):
        let out = {"stat": ["count", "mean", "std", "min", "25%", "50%", "75%", "max"]}
        for name in self.names:
            let v = self.data[name]
            if (_is_numeric(v)):
                out[name] = [_p_count(v), _p_mean(v), _p_std(v), _p_min(v), _p_quantile(v, 0.25), _p_quantile(v, 0.5), _p_quantile(v, 0.75), _p_max(v)]
        return DataFrame(out)
    def corr(self):
        let names = [n for n in self.names if _is_numeric(self.data[n])]
        let out = {"column": names}
        for a in names:
            let result = []
            for b in names:
                let x = []
                let y = []
                for p, q in zip(self.data[a], self.data[b]):
                    if (not _missing(p) and not _missing(q)):
                        x.append(p)
                        y.append(q)
                let mx = _p_mean(x)
                let my = _p_mean(y)
                let top = 0
                let left = 0
                let right = 0
                for p, q in zip(x, y):
                    top += (p - mx) * (q - my)
                    left += (p - mx) ** 2
                    right += (q - my) ** 2
                result.append("" if left == 0 or right == 0 else top / sqrt(left * right))
            out[a] = result
        return DataFrame(out)
    def apply(self, f):
        return Series([f(r) for r in self.rows()])
    def groupby(self, by):
        return GroupBy(self, _wanted(by))
    def merge(self, other, on, how="inner"):
        if (how not in ["inner", "left", "right", "outer"]):
            error("how must be inner, left, right or outer")
        let keys = _wanted(on)
        for k in keys:
            self._check(k)
            other._check(k)
        let index = {}
        for j in range(other.len()):
            let k = other._key(j, keys)
            if (k not in index):
                index[k] = []
            index[k].append(j)
        let pairs = []
        let used = {}
        if (how == "right"):
            let mine = {}
            for i in range(self.len()):
                let k = self._key(i, keys)
                if (k not in mine):
                    mine[k] = []
                mine[k].append(i)
            for j in range(other.len()):
                let k = other._key(j, keys)
                if (k in mine):
                    for i in mine[k]:
                        pairs.append((i, j))
                else:
                    pairs.append((-1, j))
        else:
            for i in range(self.len()):
                let k = self._key(i, keys)
                if (k in index):
                    for j in index[k]:
                        pairs.append((i, j))
                        used[str(j)] = True
                elif (how != "inner"):
                    pairs.append((i, -1))
            if (how == "outer"):
                for j in range(other.len()):
                    if (str(j) not in used):
                        pairs.append((-1, j))
                pairs.sort(key=lambda p: [self.data[n][p[0]] if p[0] >= 0 else other.data[n][p[1]] for n in keys])
        let out = {}
        let theirs = [n for n in other.names if n not in keys]
        for name in self.names:
            let title = name + "_x" if name in theirs else name
            if (name in keys):
                out[title] = [self.data[name][i] if i >= 0 else other.data[name][j] for i, j in pairs]
            else:
                out[title] = [self.data[name][i] if i >= 0 else "" for i, j in pairs]
        for name in theirs:
            let title = name + "_y" if name in self.names else name
            out[title] = [other.data[name][j] if j >= 0 else "" for i, j in pairs]
        return DataFrame(out)
    def pivot_table(self, index, columns, values, aggfunc="mean"):
        self._check(index)
        self._check(columns)
        self._check(values)
        let down = _ordered(_unique(self.data[index]))
        let across = _ordered(_unique(self.data[columns]))
        let out = {index: down}
        for c in across:
            let column = []
            for d in down:
                let found = [self.data[values][i] for i in range(self.len()) if self.data[index][i] == d and self.data[columns][i] == c]
                column.append("" if len(found) == 0 else _aggregate(aggfunc, found))
            out[str(c)] = column
        return DataFrame(out)
    def melt(self, id_vars, value_vars=[]):
        let ids = _wanted(id_vars)
        let others = value_vars if len(value_vars) > 0 else [n for n in self.names if n not in ids]
        let out = {}
        for n in ids:
            out[n] = self.data[n] * len(others)
        let names = []
        let found = []
        for n in others:
            self._check(n)
            for v in self.data[n]:
                names.append(n)
                found.append(v)
        out["variable"] = names
        out["value"] = found
        return DataFrame(out)
    def sample(self, n=1):
        let positions = range(self.len())
        let picked = []
        for i in range(min(n, len(positions))):
            let j = i + int(random() * (len(positions) - i))
            positions[i], positions[j] = positions[j], positions[i]
            picked.append(positions[i])
        return self._take(picked)
    def to_dict(self):
        let out = {}
        for name in self.names:
            out[name] = self.data[name][:]
        return out
    def to_csv(self, path, sep=","):
        writefile(path, to_csv([self.names] + self.values(), sep))
    def show(self, limit=60):
        let n = min(self.len(), limit)
        let widths = []
        for name in self.names:
            let w = len(name)
            for v in self.data[name][:n]:
                w = max(w, len(_cell(v)))
            widths.append(w)
        let labels = self._labels()
        let side = 0
        for i in range(n):
            side = max(side, len(str(labels[i])))
        ptprint(" " * side + "".join(["  " + _pad(name, w) for name, w in zip(self.names, widths)]))
        for i in range(n):
            ptprint(_pad(str(labels[i]), side) + "".join(["  " + _pad(_cell(self.data[name][i]), w) for name, w in zip(self.names, widths)]))
        if (n < self.len()):
            ptprint("... " + str(self.len()) + " rows")

    # ---- index: labels for the rows
    def _labels(self):
        if (len(self.labels) == self.len()):
            return self.labels
        return range(self.len())
    def _keep(self, frame):
        frame.labels = self.labels
        frame.label_name = self.label_name
        return frame
    def set_index(self, name):
        self._check(name)
        let out = self.drop(name)
        out.labels = self.data[name][:]
        out.label_name = name
        return out
    def reset_index(self):
        if (len(self.labels) == 0):
            return self.select(self.names)
        let out = {}
        out[self.label_name if self.label_name != "" else "index"] = self.labels[:]
        for name in self.names:
            out[name] = self.data[name]
        return DataFrame(out)
    def index(self):
        return self._labels()[:]
    def _position(self, label):
        let labels = self._labels()
        if (label not in labels):
            error("label not found: " + str(label))
        return labels.index(label)
    def loc(self, label, column=""):
        if (is_list(label)):
            return self._take([self._position(x) for x in label])
        let i = self._position(label)
        if (column == ""):
            return self.row(i)
        self._check(column)
        return self.data[column][i]
    def at(self, label, column):
        return self.loc(label, column)
    def set_value(self, label, column, value):
        self._check(column)
        self.data[column][self._position(label)] = value
    def sort_index(self, ascending=True):
        return self._take(_order(self._labels(), ascending))
    # ---- cleaning and reshaping
    def _columns(self, f):
        let out = {}
        for name in self.names:
            out[name] = f(Series(self.data[name], name)).values
        return self._keep(DataFrame(out))
    def ffill(self):
        return self._columns(lambda s: s.ffill())
    def bfill(self):
        return self._columns(lambda s: s.bfill())
    def replace(self, old, new):
        return self._columns(lambda s: s.replace(old, new))
    def notna(self):
        return self._columns(lambda s: s.notna())
    def isnull(self):
        return self.isna()
    def astype(self, kinds):
        let out = {}
        for name in self.names:
            out[name] = self.data[name]
        if (is_text(kinds)):
            for name in self.names:
                out[name] = Series(self.data[name]).astype(kinds).values
        else:
            for name in kinds:
                self._check(name)
                out[name] = Series(self.data[name]).astype(kinds[name]).values
        return self._keep(DataFrame(out))
    def cumsum(self):
        let numbers = self.select([n for n in self.names if _is_numeric(self.data[n])])
        return numbers._columns(lambda s: s.cumsum())
    def quantile(self, q=0.5):
        let out = {}
        for name in self.names:
            if (_is_numeric(self.data[name])):
                out[name] = _p_quantile(self.data[name], q)
        return out
    def prod(self):
        let out = {}
        for name in self.names:
            if (_is_numeric(self.data[name])):
                out[name] = Series(self.data[name]).prod()
        return out
    def transpose(self):
        let labels = self._labels()
        let out = {"column": self.names[:]}
        for i in range(self.len()):
            out[str(labels[i])] = [self.data[name][i] for name in self.names]
        return DataFrame(out)
    def value_counts(self, column):
        return self.col(column).value_counts()
    def isin(self, values):
        return self._columns(lambda s: s.isin(values))
    def info(self):
        ptprint("rows: " + str(self.len()) + ", columns: " + str(len(self.names)))
        for name in self.names:
            let values = self.data[name]
            let kind = "text"
            if (_is_numeric(values)):
                kind = "number"
            ptprint("  " + name + "  " + str(len(_present(values))) + " non-null  " + kind)
    def to_json(self, path=""):
        let text = to_json(self.rows())
        if (path != ""):
            writefile(path, text)
            return
        return text
    def to_markdown(self):
        let lines = ["| " + " | ".join(self.names) + " |", "|" + "---|" * len(self.names)]
        for i in range(self.len()):
            lines.append("| " + " | ".join([_cell(self.data[n][i]) for n in self.names]) + " |")
        return "\n".join(lines)

class Rolling:
    def init(self, series, window, need):
        if (window < 1):
            error("the window must be at least 1")
        self.series = series
        self.window = window
        self.need = need
    def _each(self, f):
        let values = self.series.values
        let out = []
        for i in range(len(values)):
            let part = _present(values[max(i - self.window + 1, 0):i + 1])
            if (len(part) < self.need or len(part) == 0):
                out.append("")
            else:
                out.append(f(part))
        return Series(out, self.series.name)
    def sum(self):
        return self._each(_p_sum)
    def mean(self):
        return self._each(_p_mean)
    def min(self):
        return self._each(_p_min)
    def max(self):
        return self._each(_p_max)
    def median(self):
        return self._each(_p_median)
    def std(self):
        return self._each(_p_std)

class GroupBy:
    def init(self, frame, keys):
        self.frame = frame
        self.keys = keys
        for k in keys:
            frame._check(k)
        let found = {}
        let labels = []
        let members = []
        for i in range(frame.len()):
            let k = frame._key(i, keys)
            if (k not in found):
                found[k] = len(labels)
                labels.append([frame.data[n][i] for n in keys])
                members.append([])
            members[found[k]].append(i)
        let order = range(len(labels))
        order.sort(key=lambda g: labels[g])
        self.labels = [labels[g] for g in order]
        self.members = [members[g] for g in order]
    def _build(self, plan):
        let out = {}
        for i, key in enumerate(self.keys):
            out[key] = [label[i] for label in self.labels]
        for title, column, how in plan:
            let source = self.frame.data[column]
            out[title] = [_aggregate(how, [source[i] for i in rows]) for rows in self.members]
        return DataFrame(out)
    def _all(self, how, numeric):
        let names = [n for n in self.frame.names if n not in self.keys]
        if (numeric):
            names = [n for n in names if _is_numeric(self.frame.data[n])]
        return self._build([(n, n, how) for n in names])
    def sum(self):
        return self._all("sum", True)
    def mean(self):
        return self._all("mean", True)
    def median(self):
        return self._all("median", True)
    def std(self):
        return self._all("std", True)
    def var(self):
        return self._all("var", True)
    def min(self):
        return self._all("min", False)
    def max(self):
        return self._all("max", False)
    def count(self):
        return self._all("count", False)
    def first(self):
        return self._all("first", False)
    def last(self):
        return self._all("last", False)
    def nunique(self):
        return self._all("nunique", False)
    def size(self):
        let out = self._build([])
        return out.assign("size", [len(rows) for rows in self.members])
    # agg({"age": "mean", "score": ["min", "max"]})
    def agg(self, spec):
        let plan = []
        for column in spec:
            self.frame._check(column)
            if (is_list(spec[column])):
                for how in spec[column]:
                    plan.append((column + "_" + how, column, how))
            else:
                plan.append((column, column, spec[column]))
        return self._build(plan)

def _value(s):
    let t = s.strip()
    if (t == "" or t == "NaN"):
        return ""
    try:
        return int(t)
    except:
        try:
            return float(t)
        except:
            return s
def pd_DataFrame(data, columns=[]):
    return DataFrame(data, columns)
def pd_Series(values, name=""):
    return Series(values, name)
def pd_frame_csv(path, sep=","):
    let rows = read_csv(path, sep)
    if (len(rows) == 0):
        error("the file is empty")
    let out = {}
    for i, name in enumerate(rows[0]):
        out[name] = [_value(r[i]) if i < len(r) else "" for r in rows[1:]]
    return DataFrame(out)
def pd_concat(frames, axis=0):
    if (axis == 1):
        let out = {}
        let n = 0
        for f in frames:
            n = max(n, f.len())
        for f in frames:
            for name in f.names:
                let title = name
                while (title in out):
                    title += "_2"
                out[title] = f.data[name] + [""] * (n - f.len())
        return DataFrame(out)
    let names = []
    for f in frames:
        for n in f.names:
            if (n not in names):
                names.append(n)
    let out = {}
    for n in names:
        let column = []
        for f in frames:
            if (n in f.data):
                column = column + f.data[n]
            else:
                column = column + [""] * f.len()
        out[n] = column
    return DataFrame(out)

# older functions, kept for old programs
def pd_read_csv(path):
    let frame = pd_frame_csv(path)
    return frame.rows()
def pd_group_sum(path, key, value):
    let totals = {}
    for record in pd_read_csv(path):
        totals[record[key]] = totals.get(record[key], 0) + record[value]
    return totals
def pd_describe(path):
    let table = pd_read_csv(path)
    let result = {}
    if (len(table) == 0):
        return result
    for name in table[0]:
        let values = [record[name] for record in table]
        try:
            result[name] = {"count": len(values), "mean": sum(values) / len(values), "min": min(values), "max": max(values)}
        except:
            result[name] = {"count": len(values)}
    return result
def pd_to_csv(table, path):
    let rows = [table[0].keys()]
    for record in table:
        rows.append(record.values())
    writefile(path, to_csv(rows))

def pd_read_json(path):
    return DataFrame(from_json(readfile(path)))
def pd_isna(v):
    return _missing(v)
def pd_to_numeric(series):
    return Series([_value(v) if is_text(v) else v for v in series.values], series.name)
def pd_to_datetime(series):
    let out = []
    for v in series.values:
        if (_missing(v)):
            out.append("")
        else:
            let p = v.replace("/", "-").split("-")
            if (len(p) != 3):
                error("a date must look like 2026-12-31")
            out.append(make_date(int(p[0]), int(p[1]), int(p[2])))
    return Series(out, series.name)
def pd_cut(series, bins, labels=[]):
    let out = []
    for v in series.values:
        let found = ""
        if (not _missing(v)):
            for i in range(len(bins) - 1):
                if (v > bins[i] and v <= bins[i + 1]):
                    found = labels[i] if len(labels) > 0 else "(" + str(bins[i]) + ", " + str(bins[i + 1]) + "]"
                    break
        out.append(found)
    return Series(out, series.name)
def pd_get_dummies(frame, column):
    let out = frame.drop(column)
    let values = frame.col(column).values
    for u in _ordered(_unique(_present(values))):
        out = out.assign(column + "_" + str(u), [v == u for v in values])
    return out
def pd_crosstab(rows, columns):
    let down = _ordered(_unique(_present(rows.values)))
    let across = _ordered(_unique(_present(columns.values)))
    let out = {rows.name: down}
    for c in across:
        out[str(c)] = [len([1 for a, b in zip(rows.values, columns.values) if a == d and b == c]) for d in down]
    return DataFrame(out)
)PTN"},
    {"database", R"PTN(import json
def db_all(file):
    if (not file_exists(file)):
        return []
    return from_json(readfile(file))
def db_insert(file, row):
    let rows = db_all(file)
    rows.append(row)
    writefile(file, to_json(rows))
def db_find(file, key, value):
    let found = []
    for row in db_all(file):
        if (row.get(key) == value):
            found.append(row)
    return found
def db_delete(file, key, value):
    let kept = []
    let removed = 0
    for row in db_all(file):
        if (row.get(key) == value):
            removed++
        else:
            kept.append(row)
    writefile(file, to_json(kept))
    return removed
)PTN"},
    {"csv", R"PTN(def _csv_quoted(text, sep):
    let rows = []
    let row = []
    let field = ""
    let inside = False
    let i = 0
    let n = len(text)
    while (i < n):
        let c = text[i]
        if (inside):
            if (c == '"'):
                if (i + 1 < n and text[i + 1] == '"'):
                    field += '"'
                    i++
                else:
                    inside = False
            else:
                field += c
        elif (c == '"' and field == ""):
            inside = True
        elif (c == sep):
            row.append(field)
            field = ""
        elif (c == "\n"):
            row.append(field)
            rows.append(row)
            row = []
            field = ""
        elif (c != "\r"):
            field += c
        i++
    if (field != "" or len(row) > 0):
        row.append(field)
        rows.append(row)
    return rows
def parse_csv(text, sep=","):
    if ('"' in text):
        return _csv_quoted(text, sep)
    return [line.rstrip("\r").split(sep) for line in text.split("\n") if line.rstrip("\r") != ""]
def read_csv(path, sep=","):
    return parse_csv(readfile(path), sep)
def _csv_field(v, sep):
    let s = str(v)
    if (sep in s or '"' in s or "\n" in s):
        return '"' + s.replace('"', '""') + '"'
    return s
def to_csv(rows, sep=","):
    let out = ""
    for row in rows:
        out += sep.join([_csv_field(v, sep) for v in row]) + "\n"
    return out
def csv_column(rows, name):
    for i, title in enumerate(rows[0]):
        if (title == name):
            return [row[i] for row in rows[1:]]
    error("column not found: " + name)
)PTN"},
    {"turtle", R"PTN(import game
let _pen = Screen(300, 300)
_pen.fill("white")
let _x = 150
let _y = 150
let _angle = 0
let _down = True
let _color = "black"
def forward(d):
    let nx = _x + d * cos(_angle * pi / 180)
    let ny = _y - d * sin(_angle * pi / 180)
    if (_down):
        _pen.line(_x, _y, nx, ny, _color)
    _x = nx
    _y = ny
def back(d):
    forward(-d)
def left(a):
    _angle += a
def right(a):
    _angle -= a
def penup():
    _down = False
def pendown():
    _down = True
def pencolor(c):
    _color = c
def goto(x, y):
    let nx = 150 + x
    let ny = 150 - y
    if (_down):
        _pen.line(_x, _y, nx, ny, _color)
    _x = nx
    _y = ny
def dot(r):
    _pen.circle(_x, _y, r, _color)
let _heading_state = {"fill": "black", "path": [], "filling": False}
def fd(d):
    forward(d)
def bk(d):
    back(d)
def lt(a):
    left(a)
def rt(a):
    right(a)
def pu():
    penup()
def pd():
    pendown()
def setheading(a):
    global _angle
    _angle = a
def heading():
    return _angle % 360
def position():
    return (round(_x - 150, 4), round(150 - _y, 4))
def home():
    goto(0, 0)
    setheading(0)
def color(c):
    pencolor(c)
    fillcolor(c)
def fillcolor(c):
    _heading_state["fill"] = c
def circle(radius, extent=360):
    let steps = max(int(abs(extent) / 10), 1)
    let turn = extent / steps
    let chord = 2 * radius * sin(abs(turn) * pi / 360)
    if (radius < 0):
        turn = -turn
        chord = -chord
    for i in range(steps):
        left(turn / 2)
        forward(chord)
        left(turn / 2)
        if (_heading_state["filling"]):
            _heading_state["path"].append((_x, _y))
def square(side):
    for i in range(4):
        forward(side)
        left(90)
def polygon(sides, side):
    for i in range(sides):
        forward(side)
        left(360 / sides)
def write(s):
    _pen.text(_x, _y, str(s), _color)
def clear():
    _pen.clear()
    _pen.fill("white")
def speed(n):
    return
)PTN"},
    {"plot", R"PTN(import game
let _fig = Screen(320, 240)
_fig.fill("white")
def title(t):
    _fig.text(12, 20, t, "black")
def _range(values):
    if (len(values) == 0):
        error("there is nothing to plot")
    let low = min(min(values), 0)
    let high = max(max(values), 0)
    if (low == high):
        high = low + 1
    _fig.line(30, 30, 30, 220, "gray")
    _fig.text(4, 44, str(round(high, 1)), "gray")
    _fig.text(4, 236, str(round(low, 1)), "gray")
    return [low, high]
def _height(v, limits):
    return 220 - (v - limits[0]) * 180 / (limits[1] - limits[0])
def plot(values):
    let limits = _range(values)
    let step = 270 / max(len(values) - 1, 1)
    for (let i = 0, i < len(values), i++):
        let y = _height(values[i], limits)
        _fig.circle(35 + i * step, y, 4, "blue")
        if (i > 0):
            _fig.line(35 + (i - 1) * step, _height(values[i - 1], limits), 35 + i * step, y, "blue")
def bar(values):
    let limits = _range(values)
    let width = 280 / len(values)
    let zero = _height(0, limits)
    for (let i = 0, i < len(values), i++):
        let y = _height(values[i], limits)
        _fig.rect(35 + i * width, min(y, zero), width * 0.7, abs(zero - y), "orange")
def scatter(xs, ys):
    let limits = _range(ys)
    let start = min(xs)
    let span = max(xs) - start
    if (span == 0):
        span = 1
    for (let i = 0, i < len(xs), i++):
        _fig.circle(35 + (xs[i] - start) * 270 / span, _height(ys[i], limits), 4, "red")
def show():
    return
)PTN"},
    {"matplotlib", R"PTN(# matplotlib written in Pristern: draws to SVG (savefig) or to a game screen (show)
let _plt = {"w": 640, "h": 480, "axes": [], "cur": 0, "title": ""}
let _plt_colors = ["#1f77b4", "#ff7f0e", "#2ca02c", "#d62728", "#9467bd", "#8c564b", "#e377c2", "#7f7f7f", "#bcbd22", "#17becf"]
let _plt_names = {"b": "#0000ff", "g": "#008000", "r": "#ff0000", "c": "#00bfbf", "m": "#bf00bf", "y": "#bfbf00", "k": "#000000", "w": "#ffffff", "blue": "#0000ff", "green": "#008000", "red": "#ff0000", "black": "#000000", "white": "#ffffff", "orange": "#ffa500", "purple": "#800080", "gray": "#808080", "grey": "#808080", "yellow": "#ffff00", "pink": "#ffc0cb", "brown": "#a52a2a", "cyan": "#00ffff", "magenta": "#ff00ff", "navy": "#000080", "teal": "#008080", "olive": "#808000", "gold": "#ffd700", "skyblue": "#87ceeb", "lime": "#00ff00"}

def _plt_new_axes(rows, cols, index):
    return {"rows": rows, "cols": cols, "index": index, "items": [], "title": "", "xlabel": "", "ylabel": "", "xlim": [], "ylim": [], "xticks": [], "xnames": [], "yticks": [], "ynames": [], "grid": False, "legend": False, "where": "upper right", "xlog": False, "ylog": False, "cats": [], "next": 0, "bar": False}
def _plt_ax():
    if (len(_plt["axes"]) == 0):
        _plt["axes"].append(_plt_new_axes(1, 1, 1))
        _plt["cur"] = 0
    return _plt["axes"][_plt["cur"]]
def _plt_color(c):
    let ax = _plt_ax()
    if (c == ""):
        let chosen = _plt_colors[ax["next"] % 10]
        ax["next"] = ax["next"] + 1
        return chosen
    if (c in _plt_names):
        return _plt_names[c]
    if (len(c) == 2 and c[0] == "C" and c[1].isdigit()):
        return _plt_colors[int(c[1])]
    return c
def _plt_list(v):
    if (is_list(v)):
        return v[:]
    if (is_number(v) or is_text(v)):
        return [v]
    return v.tolist()
# text values on the x axis become positions 0, 1, 2 ...
def _plt_x(values):
    let out = _plt_list(values)
    if (len(out) == 0 or not is_text(out[0])):
        return out
    let cats = _plt_ax()["cats"]
    let places = []
    for name in out:
        if (name not in cats):
            cats.append(name)
        places.append(cats.index(name))
    return places
def _plt_same(x, y):
    if (len(x) != len(y)):
        error("x and y must have the same length")
def _plt_add(item):
    _plt_ax()["items"].append(item)

# ---- figure
def figure(figsize=[6.4, 4.8]):
    _plt["w"] = int(figsize[0] * 100)
    _plt["h"] = int(figsize[1] * 100)
    _plt["axes"] = []
    _plt["cur"] = 0
    _plt["title"] = ""
def close():
    figure()
def clf():
    _plt["axes"] = []
    _plt["cur"] = 0
    _plt["title"] = ""
def cla():
    let ax = _plt_ax()
    _plt["axes"][_plt["cur"]] = _plt_new_axes(ax["rows"], ax["cols"], ax["index"])
def subplot(rows, cols, index):
    if (index < 1 or index > rows * cols):
        error("subplot index out of range")
    for i, ax in enumerate(_plt["axes"]):
        if (ax["rows"] == rows and ax["cols"] == cols and ax["index"] == index):
            _plt["cur"] = i
            return
    _plt["axes"].append(_plt_new_axes(rows, cols, index))
    _plt["cur"] = len(_plt["axes"]) - 1
def tight_layout():
    return
def suptitle(t):
    _plt["title"] = str(t)
def title(t):
    let ax = _plt_ax()
    ax["title"] = str(t)
def xlabel(t):
    let ax = _plt_ax()
    ax["xlabel"] = str(t)
def ylabel(t):
    let ax = _plt_ax()
    ax["ylabel"] = str(t)
def xlim(low, high):
    let ax = _plt_ax()
    ax["xlim"] = [low, high]
def ylim(low, high):
    let ax = _plt_ax()
    ax["ylim"] = [low, high]
def xticks(places, labels=[]):
    let ax = _plt_ax()
    ax["xticks"] = _plt_x(places)
    ax["xnames"] = [str(v) for v in (labels if len(labels) > 0 else places)]
def yticks(places, labels=[]):
    let ax = _plt_ax()
    ax["yticks"] = _plt_list(places)
    ax["ynames"] = [str(v) for v in (labels if len(labels) > 0 else places)]
def xscale(kind):
    let ax = _plt_ax()
    ax["xlog"] = kind == "log"
def yscale(kind):
    let ax = _plt_ax()
    ax["ylog"] = kind == "log"
def grid(on=True):
    let ax = _plt_ax()
    ax["grid"] = on
def legend(labels=[], loc="upper right"):
    let ax = _plt_ax()
    ax["legend"] = True
    ax["where"] = loc
    let k = 0
    for item in ax["items"]:
        if (k >= len(labels)):
            break
        if (item["kind"] in ["line", "scatter", "bar", "barh", "fill", "step"]):
            item["label"] = labels[k]
            k++

# ---- plotting
def plot(x, y="_none", fmt="", color="", label="", linewidth=1.5, linestyle="", marker="", markersize=6):
    if (is_text(y) and y != "_none"):
        fmt = y
        y = "_none"
    let ys = []
    let xs = []
    if (is_text(y)):
        ys = _plt_list(x)
        xs = range(len(ys))
    else:
        xs = _plt_x(x)
        ys = _plt_list(y)
    _plt_same(xs, ys)
    let style = linestyle
    let mark = marker
    let rest = fmt
    for s in ["--", "-.", ":", "-"]:
        if (s in rest):
            if (style == ""):
                style = s
            rest = rest.replace(s, "")
            break
    for m in ["o", "s", "^", "x", "+", ".", "*", "D"]:
        if (m in rest):
            if (mark == ""):
                mark = m
            rest = rest.replace(m, "")
            break
    if (color == "" and rest != ""):
        color = rest
    if (style == ""):
        style = "none" if mark != "" and fmt != "" else "-"
    _plt_add({"kind": "line", "x": xs, "y": ys, "color": _plt_color(color), "label": label, "width": linewidth, "style": style, "marker": mark, "size": markersize})
def semilogy(x, y, fmt="", color="", label=""):
    plot(x, y, fmt, color, label)
    yscale("log")
def semilogx(x, y, fmt="", color="", label=""):
    plot(x, y, fmt, color, label)
    xscale("log")
def loglog(x, y, fmt="", color="", label=""):
    plot(x, y, fmt, color, label)
    xscale("log")
    yscale("log")
def scatter(x, y, color="", s=36, label="", marker="o", c=""):
    let xs = _plt_x(x)
    let ys = _plt_list(y)
    _plt_same(xs, ys)
    _plt_add({"kind": "scatter", "x": xs, "y": ys, "color": _plt_color(color if c == "" else c), "label": label, "marker": marker, "size": sqrt(s)})
def _plt_bars(kind, x, height, width, color, label, bottom):
    let xs = []
    let hs = []
    if (is_text(height)):
        hs = _plt_list(x)
        xs = range(len(hs))
    else:
        xs = _plt_x(x)
        hs = _plt_list(height)
    _plt_same(xs, hs)
    let base = bottom if is_list(bottom) else [bottom] * len(hs)
    let colors = []
    if (is_list(color)):
        colors = [_plt_color(c) for c in color]
    else:
        colors = [_plt_color(color)]
    _plt_add({"kind": kind, "x": xs, "y": hs, "base": base, "wide": width, "colors": colors, "color": colors[0], "label": label})
def bar(x, height="_none", width=0.8, color="", label="", bottom=0):
    _plt_bars("bar", x, height, width, color, label, bottom)
def barh(y, width="_none", height=0.8, color="", label="", left=0):
    _plt_bars("barh", y, width, height, color, label, left)
def hist(data, bins=10, color="", label="", density=False):
    let values = _plt_list(data)
    if (len(values) == 0):
        error("there is nothing to plot")
    let low = min(values)
    let high = max(values)
    let edges = []
    if (is_list(bins)):
        edges = bins
    else:
        if (low == high):
            low -= 0.5
            high += 0.5
        let w = (high - low) / bins
        edges = [low + i * w for i in range(bins)] + [high]
    let n = len(edges) - 1
    let counts = [0] * n
    for v in values:
        if (v < edges[0] or v > edges[n]):
            continue
        let k = 0
        while (k < n - 1 and v >= edges[k + 1]):
            k++
        counts[k] += 1
    if (density):
        let total = sum(counts)
        for i in range(n):
            counts[i] = counts[i] / (total * (edges[i + 1] - edges[i]))
    let widths = [edges[i + 1] - edges[i] for i in range(n)]
    let chosen = _plt_color(color)
    _plt_add({"kind": "bar", "x": [(edges[i] + edges[i + 1]) / 2 for i in range(n)], "y": counts, "base": [0] * n, "wide": widths, "colors": [chosen], "color": chosen, "label": label})
def fill_between(x, y1, y2=0, color="", label="", alpha=0.4):
    let xs = _plt_x(x)
    let top = _plt_list(y1)
    _plt_same(xs, top)
    let low = y2 if is_list(y2) else [y2] * len(top)
    _plt_add({"kind": "fill", "x": xs, "y": top, "base": low, "color": _plt_color(color), "label": label, "alpha": alpha})
def step(x, y, color="", label="", where="pre"):
    let xs = _plt_x(x)
    let ys = _plt_list(y)
    _plt_same(xs, ys)
    let px = []
    let py = []
    for i in range(len(xs)):
        if (i > 0):
            if (where == "pre"):
                px.append(xs[i - 1])
                py.append(ys[i])
            else:
                px.append(xs[i])
                py.append(ys[i - 1])
        px.append(xs[i])
        py.append(ys[i])
    _plt_add({"kind": "line", "x": px, "y": py, "color": _plt_color(color), "label": label, "width": 1.5, "style": "-", "marker": "", "size": 6})
def stem(x, y="_none", color=""):
    let xs = []
    let ys = []
    if (is_text(y)):
        ys = _plt_list(x)
        xs = range(len(ys))
    else:
        xs = _plt_x(x)
        ys = _plt_list(y)
    _plt_same(xs, ys)
    _plt_add({"kind": "stem", "x": xs, "y": ys, "color": _plt_color(color)})
def errorbar(x, y, yerr=0, color="", label="", fmt="o"):
    let xs = _plt_x(x)
    let ys = _plt_list(y)
    _plt_same(xs, ys)
    let errors = yerr if is_list(yerr) else [yerr] * len(ys)
    let chosen = _plt_color(color)
    _plt_add({"kind": "error", "x": xs, "y": ys, "err": errors, "color": chosen})
    _plt_add({"kind": "line", "x": xs, "y": ys, "color": chosen, "label": label, "width": 1.5, "style": "-" if "-" in fmt else "none", "marker": "o" if "o" in fmt else "", "size": 6})
def axhline(y=0, color="k", linestyle="-"):
    _plt_add({"kind": "hline", "at": y, "color": _plt_color(color), "style": linestyle})
def axvline(x=0, color="k", linestyle="-"):
    _plt_add({"kind": "vline", "at": x, "color": _plt_color(color), "style": linestyle})
def text(x, y, s, color="k"):
    _plt_add({"kind": "text", "x": x, "y": y, "text": str(s), "color": _plt_color(color)})
def annotate(s, xy, xytext=[]):
    if (len(xytext) == 0):
        text(xy[0], xy[1], s)
        return
    _plt_add({"kind": "arrow", "x": xytext[0], "y": xytext[1], "tox": xy[0], "toy": xy[1], "color": "#000000"})
    text(xytext[0], xytext[1], s)
def pie(x, labels=[], colors=[], autopct="", startangle=0):
    let values = _plt_list(x)
    for v in values:
        if (v < 0):
            error("pie values cannot be negative")
    if (sum(values) == 0):
        error("there is nothing to plot")
    let chosen = [_plt_color(colors[i % len(colors)]) if len(colors) > 0 else _plt_colors[i % 10] for i in range(len(values))]
    _plt_add({"kind": "pie", "y": values, "names": labels, "colors": chosen, "pct": autopct, "start": startangle})
def boxplot(data, labels=[]):
    let groups = data
    if (len(data) > 0 and not is_list(data[0])):
        groups = [data]
    let boxes = []
    for g in groups:
        let v = _plt_list(g)
        v.sort()
        let q = []
        for part in [0.25, 0.5, 0.75]:
            let at = (len(v) - 1) * part
            let low = int(floor(at))
            q.append(v[low] + (v[int(ceil(at))] - v[low]) * (at - low))
        let reach = 1.5 * (q[2] - q[0])
        let inside = [a for a in v if a >= q[0] - reach and a <= q[2] + reach]
        boxes.append({"q1": q[0], "median": q[1], "q3": q[2], "low": min(inside), "high": max(inside), "out": [a for a in v if a not in inside]})
    let ax = _plt_ax()
    ax["xticks"] = range(1, len(boxes) + 1)
    ax["xnames"] = [str(labels[i]) if i < len(labels) else str(i + 1) for i in range(len(boxes))]
    _plt_add({"kind": "box", "boxes": boxes, "color": "#000000"})
def imshow(data, cmap="viridis"):
    let rows = [_plt_list(r) for r in data]
    if (len(rows) == 0 or len(rows[0]) == 0):
        error("there is nothing to plot")
    _plt_add({"kind": "image", "data": rows, "cmap": cmap, "bar": False})
def colorbar():
    let found = False
    for item in _plt_ax()["items"]:
        if (item["kind"] == "image"):
            item["bar"] = True
            found = True
    if (not found):
        error("colorbar needs imshow first")

# ---- layout
def _plt_digit(n):
    return "0123456789abcdef"[n]
def _plt_hex(rgb):
    let out = "#"
    for v in rgb:
        let n = int(round(v))
        out += _plt_digit(n // 16) + _plt_digit(n % 16)
    return out
def _plt_shade(cmap, t):
    let stops = [[68, 1, 84], [59, 82, 139], [33, 145, 140], [94, 201, 98], [253, 231, 37]]
    if (cmap == "gray"):
        stops = [[0, 0, 0], [255, 255, 255]]
    elif (cmap == "hot"):
        stops = [[11, 0, 0], [255, 0, 0], [255, 255, 0], [255, 255, 255]]
    let at = t * (len(stops) - 1)
    let i = min(int(floor(at)), len(stops) - 2)
    return _plt_hex([stops[i][k] + (stops[i + 1][k] - stops[i][k]) * (at - i) for k in range(3)])
def _plt_label(v, size):
    let digits = 0
    let s = size
    while (digits < 10 and abs(s - round(s)) > 0.000001 * s):
        s *= 10
        digits++
    if (digits == 0):
        return str(int(round(v)))
    return str(round(v, digits))
# round tick places between low and high
def _plt_ticks(low, high):
    let raw = (high - low) / 6
    let mag = 10 ** floor(log10(raw))
    let ratio = raw / mag
    let size = mag * 10
    for nice in [1, 2, 2.5, 5]:
        if (ratio <= nice):
            size = mag * nice
            break
    let out = []
    let k = ceil(low / size - 0.000001)
    while (k * size <= high + size * 0.000001):
        out.append((k * size, _plt_label(k * size, size)))
        k++
    return out
def _plt_bounds(ax):
    let xs = []
    let ys = []
    let flat_x = False
    let flat_y = False
    let tight = False
    for item in ax["items"]:
        let kind = item["kind"]
        if (kind in ["line", "scatter", "stem", "error", "fill"]):
            xs += item["x"]
            ys += item["y"]
            if (kind == "stem"):
                ys.append(0)
                flat_y = True
            if (kind == "fill"):
                ys += item["base"]
            if (kind == "error"):
                ys += [a + b for a, b in zip(item["y"], item["err"])]
                ys += [a - b for a, b in zip(item["y"], item["err"])]
        elif (kind == "bar" or kind == "barh"):
            let along = []
            let across = []
            for i in range(len(item["x"])):
                let w = item["wide"][i] if is_list(item["wide"]) else item["wide"]
                along += [item["x"][i] - w / 2, item["x"][i] + w / 2]
                across += [item["base"][i], item["base"][i] + item["y"][i]]
            if (kind == "bar"):
                xs += along
                ys += across
                flat_y = True
            else:
                ys += along
                xs += across
                flat_x = True
        elif (kind == "hline"):
            ys.append(item["at"])
        elif (kind == "vline"):
            xs.append(item["at"])
        elif (kind == "box"):
            for i, b in enumerate(item["boxes"]):
                xs += [i + 0.5, i + 1.5]
                ys += [b["low"], b["high"]]
                ys += b["out"]
        elif (kind == "image"):
            xs += [-0.5, len(item["data"][0]) - 0.5]
            ys += [-0.5, len(item["data"]) - 0.5]
            tight = True
    return (_plt_limit(xs, ax["xlim"], ax["xlog"], flat_x, tight), _plt_limit(ys, ax["ylim"], ax["ylog"], flat_y, tight))
def _plt_limit(values, fixed, is_log, sticky, tight):
    if (is_log):
        values = [log10(v) for v in values if v > 0]
    let low = 0
    let high = 1
    if (len(values) > 0):
        low = min(values)
        high = max(values)
    if (low == high):
        low -= 0.5
        high += 0.5
    let margin = 0 if tight else (high - low) * 0.05
    let bottom = low if sticky and low == 0 else low - margin
    let top = high if sticky and high == 0 else high + margin
    if (len(fixed) == 2):
        bottom = log10(fixed[0]) if is_log else fixed[0]
        top = log10(fixed[1]) if is_log else fixed[1]
    return (bottom, top)

# drawing commands: ["line", points, color, width, style] ["rect", x, y, w, h, color, opacity] ["poly", points, color, opacity] ["dot", x, y, r, color] ["text", x, y, text, color, anchor, size, turn]
def _plt_marker(out, kind, x, y, size, color):
    let r = size / 2
    if (kind == "o" or kind == ""):
        out.append(["dot", x, y, r, color])
    elif (kind == "."):
        out.append(["dot", x, y, r / 2, color])
    elif (kind == "s"):
        out.append(["rect", x - r, y - r, size, size, color, 1])
    elif (kind == "^"):
        out.append(["poly", [(x, y - r), (x + r, y + r), (x - r, y + r)], color, 1])
    elif (kind == "D"):
        out.append(["poly", [(x, y - r), (x + r, y), (x, y + r), (x - r, y)], color, 1])
    elif (kind == "*"):
        let points = []
        for k in range(10):
            let far = r * 1.4 if k % 2 == 0 else r * 0.55
            let angle = pi * k / 5 - pi / 2
            points.append((x + far * cos(angle), y + far * sin(angle)))
        out.append(["poly", points, color, 1])
    elif (kind == "x"):
        out.append(["line", [(x - r, y - r), (x + r, y + r)], color, 1.5, "-"])
        out.append(["line", [(x - r, y + r), (x + r, y - r)], color, 1.5, "-"])
    else:
        out.append(["line", [(x - r, y), (x + r, y)], color, 1.5, "-"])
        out.append(["line", [(x, y - r), (x, y + r)], color, 1.5, "-"])

def _plt_pie(out, ax, item, left, top, width, height):
    let cx = left + width / 2
    let cy = top + height / 2
    let r = min(width, height) * 0.4
    let total = sum(item["y"])
    let angle = item["start"]
    for i, v in enumerate(item["y"]):
        let sweep = 360 * v / total
        let steps = int(sweep / 4) + 1
        let points = [(cx, cy)]
        for k in range(steps + 1):
            let a = (angle + sweep * k / steps) * pi / 180
            points.append((cx + r * cos(a), cy - r * sin(a)))
        out.append(["poly", points, item["colors"][i], 1])
        let middle = (angle + sweep / 2) * pi / 180
        if (i < len(item["names"])):
            out.append(["text", cx + r * 1.1 * cos(middle), cy - r * 1.1 * sin(middle) + 4, str(item["names"][i]), "#000000", "start" if cos(middle) >= 0 else "end", 12, 0])
        if (item["pct"] != ""):
            let digits = 1
            let dot = item["pct"].find(".")
            if (dot >= 0):
                digits = int(item["pct"][dot + 1])
            let share = round(100 * v / total, digits) if digits > 0 else int(round(100 * v / total))
            out.append(["text", cx + r * 0.6 * cos(middle), cy - r * 0.6 * sin(middle) + 4, str(share) + "%", "#000000", "middle", 12, 0])
        angle += sweep

def _plt_draw(out, ax):
    let W = _plt["w"]
    let H = _plt["h"] - (24 if _plt["title"] != "" else 0)
    let cw = W / ax["cols"]
    let ch = H / ax["rows"]
    let cx = ((ax["index"] - 1) % ax["cols"]) * cw
    let cy = ((ax["index"] - 1) // ax["cols"]) * ch + (24 if _plt["title"] != "" else 0)
    let single = ax["rows"] == 1 and ax["cols"] == 1
    let pad_left = 72 if single else 52
    let pad_bottom = 52 if single else 40
    let pad_top = 36 if single else 26
    let pad_right = 20 if single else 12
    let images = [i for i in ax["items"] if i["kind"] == "image"]
    if (len(images) > 0 and images[0]["bar"]):
        pad_right += 60
    let left = cx + pad_left
    let top = cy + pad_top
    let width = cw - pad_left - pad_right
    let height = ch - pad_top - pad_bottom
    if (ax["title"] != ""):
        out.append(["text", left + width / 2, top - 10, ax["title"], "#000000", "middle", 15, 0])
    let pies = [i for i in ax["items"] if i["kind"] == "pie"]
    if (len(pies) > 0):
        _plt_pie(out, ax, pies[0], left, top, width, height)
        return
    let xl, yl = _plt_bounds(ax)
    let flip = len(images) > 0
    let x_log = ax["xlog"]
    let y_log = ax["ylog"]
    let x0 = xl[0]
    let y0 = yl[0]
    let x_each = width / (xl[1] - xl[0])
    let y_each = height / (yl[1] - yl[0])
    let base = top if flip else top + height
    let turn = 1 if flip else -1
    let sx = lambda v: left + ((log10(v) if x_log else v) - x0) * x_each
    let sy = lambda v: base + turn * ((log10(v) if y_log else v) - y0) * y_each
    let xt = []
    let yt = []
    if (len(ax["xticks"]) > 0):
        xt = [(p, n) for p, n in zip(ax["xticks"], ax["xnames"])]
    elif (len(ax["cats"]) > 0 and len([i for i in ax["items"] if i["kind"] == "barh"]) == 0):
        xt = [(i, n) for i, n in enumerate(ax["cats"])]
    elif (ax["xlog"]):
        xt = [(10 ** k, str(10 ** k)) for k in range(int(ceil(xl[0])), int(floor(xl[1])) + 1)]
    else:
        xt = _plt_ticks(xl[0], xl[1])
    if (len(ax["yticks"]) > 0):
        yt = [(p, n) for p, n in zip(ax["yticks"], ax["ynames"])]
    elif (len(ax["cats"]) > 0 and len([i for i in ax["items"] if i["kind"] == "barh"]) > 0):
        yt = [(i, n) for i, n in enumerate(ax["cats"])]
    elif (ax["ylog"]):
        yt = [(10 ** k, str(10 ** k)) for k in range(int(ceil(yl[0])), int(floor(yl[1])) + 1)]
    else:
        yt = _plt_ticks(yl[0], yl[1])
    if (flip and len(ax["xticks"]) == 0):
        let columns = len(images[0]["data"][0])
        xt = [(i, str(i)) for i in range(0, columns, max(int(ceil(columns / 10)), 1))]
    if (flip and len(ax["yticks"]) == 0):
        let count = len(images[0]["data"])
        yt = [(i, str(i)) for i in range(0, count, max(int(ceil(count / 10)), 1))]
    for place, name in xt:
        let px = sx(place)
        if (px < left - 0.5 or px > left + width + 0.5):
            continue
        if (ax["grid"]):
            out.append(["line", [(px, top), (px, top + height)], "#d0d0d0", 1, "-"])
        out.append(["line", [(px, top + height), (px, top + height + 4)], "#000000", 1, "-"])
        out.append(["text", px, top + height + 17, name, "#000000", "middle", 12, 0])
    for place, name in yt:
        let py = sy(place)
        if (py < top - 0.5 or py > top + height + 0.5):
            continue
        if (ax["grid"]):
            out.append(["line", [(left, py), (left + width, py)], "#d0d0d0", 1, "-"])
        out.append(["line", [(left - 4, py), (left, py)], "#000000", 1, "-"])
        out.append(["text", left - 7, py + 4, name, "#000000", "end", 12, 0])
    for item in ax["items"]:
        let kind = item["kind"]
        if (kind == "line"):
            let points = [(sx(x), sy(y)) for x, y in zip(item["x"], item["y"])]
            if (item["style"] != "none" and len(points) > 1):
                out.append(["line", points, item["color"], item["width"], item["style"]])
            if (item["marker"] != ""):
                for p in points:
                    _plt_marker(out, item["marker"], p[0], p[1], item["size"], item["color"])
        elif (kind == "scatter"):
            for x, y in zip(item["x"], item["y"]):
                _plt_marker(out, item["marker"], sx(x), sy(y), item["size"], item["color"])
        elif (kind == "bar" or kind == "barh"):
            for i in range(len(item["x"])):
                let w = item["wide"][i] if is_list(item["wide"]) else item["wide"]
                let color = item["colors"][i % len(item["colors"])]
                let a = item["x"][i] - w / 2
                let b = item["x"][i] + w / 2
                let c = item["base"][i]
                let d = c + item["y"][i]
                if (kind == "bar"):
                    out.append(["rect", sx(a), min(sy(c), sy(d)), sx(b) - sx(a), abs(sy(d) - sy(c)), color, 1])
                else:
                    out.append(["rect", min(sx(c), sx(d)), min(sy(a), sy(b)), abs(sx(d) - sx(c)), abs(sy(b) - sy(a)), color, 1])
        elif (kind == "fill"):
            let points = [(sx(x), sy(y)) for x, y in zip(item["x"], item["y"])]
            let under = [(sx(x), sy(y)) for x, y in zip(item["x"], item["base"])]
            out.append(["poly", points + under[::-1], item["color"], item["alpha"]])
        elif (kind == "stem"):
            for x, y in zip(item["x"], item["y"]):
                out.append(["line", [(sx(x), sy(0)), (sx(x), sy(y))], item["color"], 1.5, "-"])
                out.append(["dot", sx(x), sy(y), 3.5, item["color"]])
        elif (kind == "error"):
            for x, y, err in zip(item["x"], item["y"], item["err"]):
                out.append(["line", [(sx(x), sy(y - err)), (sx(x), sy(y + err))], item["color"], 1.5, "-"])
                for end in [y - err, y + err]:
                    out.append(["line", [(sx(x) - 4, sy(end)), (sx(x) + 4, sy(end))], item["color"], 1.5, "-"])
        elif (kind == "hline"):
            out.append(["line", [(left, sy(item["at"])), (left + width, sy(item["at"]))], item["color"], 1.2, item["style"]])
        elif (kind == "vline"):
            out.append(["line", [(sx(item["at"]), top), (sx(item["at"]), top + height)], item["color"], 1.2, item["style"]])
        elif (kind == "text"):
            out.append(["text", sx(item["x"]), sy(item["y"]), item["text"], item["color"], "start", 12, 0])
        elif (kind == "arrow"):
            out.append(["line", [(sx(item["x"]), sy(item["y"])), (sx(item["tox"]), sy(item["toy"]))], item["color"], 1, "-"])
            out.append(["dot", sx(item["tox"]), sy(item["toy"]), 3, item["color"]])
        elif (kind == "box"):
            for i, b in enumerate(item["boxes"]):
                let mid = sx(i + 1)
                let half = (sx(i + 1.25) - sx(i + 0.75)) / 2
                out.append(["line", [(mid - half, sy(b["q1"])), (mid + half, sy(b["q1"])), (mid + half, sy(b["q3"])), (mid - half, sy(b["q3"])), (mid - half, sy(b["q1"]))], "#000000", 1.2, "-"])
                out.append(["line", [(mid - half, sy(b["median"])), (mid + half, sy(b["median"]))], "#ff7f0e", 2, "-"])
                for a, z in [(b["q1"], b["low"]), (b["q3"], b["high"])]:
                    out.append(["line", [(mid, sy(a)), (mid, sy(z))], "#000000", 1.2, "-"])
                    out.append(["line", [(mid - half / 2, sy(z)), (mid + half / 2, sy(z))], "#000000", 1.2, "-"])
                for v in b["out"]:
                    out.append(["dot", mid, sy(v), 3, "#000000"])
        elif (kind == "image"):
            let data = item["data"]
            let low = min([min(r) for r in data])
            let high = max([max(r) for r in data])
            let span = high - low if high > low else 1
            for r, row in enumerate(data):
                for c, v in enumerate(row):
                    out.append(["rect", sx(c - 0.5), sy(r - 0.5), sx(c + 0.5) - sx(c - 0.5), sy(r + 0.5) - sy(r - 0.5), _plt_shade(item["cmap"], (v - low) / span), 1])
            if (item["bar"]):
                let bx = left + width + 12
                for k in range(40):
                    out.append(["rect", bx, top + height - (k + 1) * height / 40, 14, height / 40 + 0.5, _plt_shade(item["cmap"], k / 39), 1])
                out.append(["text", bx + 18, top + height, str(round(low, 2)), "#000000", "start", 12, 0])
                out.append(["text", bx + 18, top + 10, str(round(high, 2)), "#000000", "start", 12, 0])
    out.append(["line", [(left, top), (left + width, top), (left + width, top + height), (left, top + height), (left, top)], "#000000", 1, "-"])
    if (ax["xlabel"] != ""):
        out.append(["text", left + width / 2, top + height + 36, ax["xlabel"], "#000000", "middle", 13, 0])
    if (ax["ylabel"] != ""):
        out.append(["text", cx + 16, top + height / 2, ax["ylabel"], "#000000", "middle", 13, -90])
    if (ax["legend"]):
        let entries = [i for i in ax["items"] if "label" in i and i["label"] != ""]
        if (len(entries) > 0):
            let wide = 40 + 7.5 * max([len(str(i["label"])) for i in entries])
            let tall = 8 + 18 * len(entries)
            let lx = left + 8 if "left" in ax["where"] else left + width - wide - 8
            let ly = top + height - tall - 8 if "lower" in ax["where"] else top + 8
            out.append(["rect", lx, ly, wide, tall, "#ffffff", 0.85])
            out.append(["line", [(lx, ly), (lx + wide, ly), (lx + wide, ly + tall), (lx, ly + tall), (lx, ly)], "#cccccc", 1, "-"])
            for k, item in enumerate(entries):
                let y = ly + 13 + 18 * k
                if (item["kind"] == "line"):
                    out.append(["line", [(lx + 6, y), (lx + 28, y)], item["color"], 2, item["style"] if item["style"] != "none" else "-"])
                    if (item["marker"] != ""):
                        _plt_marker(out, item["marker"], lx + 17, y, 6, item["color"])
                elif (item["kind"] == "scatter"):
                    _plt_marker(out, item["marker"], lx + 17, y, 7, item["color"])
                else:
                    out.append(["rect", lx + 6, y - 5, 22, 10, item["color"], 1])
                out.append(["text", lx + 34, y + 4, str(item["label"]), "#000000", "start", 12, 0])

def _plt_commands():
    let out = []
    let first = _plt_ax()
    if (_plt["title"] != ""):
        out.append(["text", _plt["w"] / 2, 18, _plt["title"], "#000000", "middle", 17, 0])
    for ax in _plt["axes"]:
        _plt_draw(out, ax)
    return out

# ---- output
def _plt_n(v):
    return str(round(v, 2))
def _plt_safe(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
def _plt_svg():
    let w = str(_plt["w"])
    let h = str(_plt["h"])
    let parts = ["<svg xmlns='http://www.w3.org/2000/svg' width='" + w + "' height='" + h + "' viewBox='0 0 " + w + " " + h + "' font-family='sans-serif'>", "<rect width='" + w + "' height='" + h + "' fill='#ffffff'/>"]
    let dashes = {"--": " stroke-dasharray='6,4'", ":": " stroke-dasharray='2,3'", "-.": " stroke-dasharray='8,3,2,3'"}
    for c in _plt_commands():
        let kind = c[0]
        if (kind == "line"):
            let points = " ".join([_plt_n(p[0]) + "," + _plt_n(p[1]) for p in c[1]])
            parts.append("<polyline points='" + points + "' fill='none' stroke='" + c[2] + "' stroke-width='" + str(c[3]) + "'" + (dashes[c[4]] if c[4] in dashes else "") + "/>")
        elif (kind == "rect"):
            parts.append("<rect x='" + _plt_n(c[1]) + "' y='" + _plt_n(c[2]) + "' width='" + _plt_n(c[3]) + "' height='" + _plt_n(c[4]) + "' fill='" + c[5] + "' fill-opacity='" + str(c[6]) + "'/>")
        elif (kind == "poly"):
            let points = " ".join([_plt_n(p[0]) + "," + _plt_n(p[1]) for p in c[1]])
            parts.append("<polygon points='" + points + "' fill='" + c[2] + "' fill-opacity='" + str(c[3]) + "'/>")
        elif (kind == "dot"):
            parts.append("<circle cx='" + _plt_n(c[1]) + "' cy='" + _plt_n(c[2]) + "' r='" + _plt_n(c[3]) + "' fill='" + c[4] + "'/>")
        else:
            let turn = ""
            if (c[7] != 0):
                turn = " transform='rotate(" + str(c[7]) + " " + _plt_n(c[1]) + " " + _plt_n(c[2]) + ")'"
            parts.append("<text x='" + _plt_n(c[1]) + "' y='" + _plt_n(c[2]) + "' fill='" + c[4] + "' font-size='" + str(c[6]) + "' text-anchor='" + c[5] + "'" + turn + ">" + _plt_safe(c[3]) + "</text>")
    parts.append("</svg>")
    return "\n".join(parts)
def savefig(path):
    if (not path.lower().endswith(".svg")):
        error("savefig writes SVG files: use a name ending in .svg")
    writefile(path, _plt_svg())

def _plt_fill(screen, points, color):
    let ys = [p[1] for p in points]
    let y = int(min(ys)) + 1
    let end = max(ys)
    while (y <= end):
        let cuts = []
        for i in range(len(points)):
            let a = points[i - 1]
            let b = points[i]
            if ((a[1] <= y and b[1] > y) or (b[1] <= y and a[1] > y)):
                cuts.append(a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]))
        cuts.sort()
        for k in range(0, len(cuts) - 1, 2):
            screen.line(cuts[k], y, cuts[k + 1], y, color)
        y += 2
def _plt_light(color, alpha):
    if (alpha >= 0.8 or len(color) != 7):
        return color
    let out = []
    for i in [1, 3, 5]:
        let v = "0123456789abcdef".find(color[i].lower()) * 16 + "0123456789abcdef".find(color[i + 1].lower())
        out.append(255 - (255 - v) * alpha)
    return _plt_hex(out)
def show():
    let commands = _plt_commands()
    let scale = min(1, 800 / max(_plt["w"], _plt["h"]))
    let screen = _plt_screen(max(int(_plt["w"] * scale), 50), max(int(_plt["h"] * scale), 50))
    screen.fill("#ffffff")
    for c in commands:
        let kind = c[0]
        if (kind == "line"):
            let p = c[1]
            for i in range(1, len(p)):
                screen.line(p[i - 1][0] * scale, p[i - 1][1] * scale, p[i][0] * scale, p[i][1] * scale, c[2])
        elif (kind == "rect"):
            screen.rect(c[1] * scale, c[2] * scale, c[3] * scale, c[4] * scale, _plt_light(c[5], c[6]))
        elif (kind == "poly"):
            _plt_fill(screen, [(q[0] * scale, q[1] * scale) for q in c[1]], _plt_light(c[2], c[3]))
        elif (kind == "dot"):
            screen.circle(c[1] * scale, c[2] * scale, max(c[3] * scale, 1), c[4])
        else:
            let x = c[1] * scale
            let y = c[2] * scale
            let guess = len(c[3]) * 9
            if (c[7] != 0):
                x = 4
                y = 20
            elif (c[5] == "middle"):
                x -= guess / 2
            elif (c[5] == "end"):
                x -= guess
            screen.text(max(x, 0), y, c[3], c[4])
    clf()
)PTN"},
    {"num", R"PTN(def zeros(n):
    let r = []
    for (let i = 0, i < n, i++):
        r.append(0)
    return r
def ones(n):
    let r = []
    for (let i = 0, i < n, i++):
        r.append(1)
    return r
def arange(a, b):
    let r = []
    for (let i = a, i < b, i++):
        r.append(i)
    return r
def linspace(a, b, n):
    if (n < 2):
        error("linspace needs n of 2 or more")
    let r = []
    for (let i = 0, i < n, i++):
        r.append(a + (b - a) * i / (n - 1))
    return r
def check_sizes(a, b):
    if (len(a) != len(b)):
        error("the two lists must have the same length")
def add(a, b):
    check_sizes(a, b)
    let r = []
    for (let i = 0, i < len(a), i++):
        r.append(a[i] + b[i])
    return r
def subtract(a, b):
    check_sizes(a, b)
    let r = []
    for (let i = 0, i < len(a), i++):
        r.append(a[i] - b[i])
    return r
def multiply(a, b):
    check_sizes(a, b)
    let r = []
    for (let i = 0, i < len(a), i++):
        r.append(a[i] * b[i])
    return r
def scale(a, k):
    let r = []
    for (let i = 0, i < len(a), i++):
        r.append(a[i] * k)
    return r
def dot(a, b):
    return sum(multiply(a, b))
def mean(a):
    return sum(a) / len(a)
def std(a):
    let m = mean(a)
    let total = 0
    for (let i = 0, i < len(a), i++):
        total += (a[i] - m) ** 2
    return sqrt(total / len(a))
def transpose(m):
    let r = []
    for (let j = 0, j < len(m[0]), j++):
        let row = []
        for (let i = 0, i < len(m), i++):
            row.append(m[i][j])
        r.append(row)
    return r
def matmul(a, b):
    if (len(a[0]) != len(b)):
        error("matrix sizes do not match")
    let columns = transpose(b)
    let r = []
    for (let i = 0, i < len(a), i++):
        let row = []
        for (let j = 0, j < len(columns), j++):
            row.append(dot(a[i], columns[j]))
        r.append(row)
    return r
)PTN"},
    {"math", R"PTN(def gcd(a, b):
    a = abs(a)
    b = abs(b)
    while (b != 0):
        let r = a % b
        a = b
        b = r
    return a
def lcm(a, b):
    if (a == 0 or b == 0):
        return 0
    return abs(a * b) // gcd(a, b)
def is_prime(n):
    if (n < 2):
        return False
    for (let d = 2, d * d <= n, d++):
        if (n % d == 0):
            return False
    return True
def average(a):
    return sum(a) / len(a)
def degrees(x):
    return x * 180 / pi
def radians(x):
    return x * pi / 180
def atan2(y, x):
    if (x > 0):
        return atan(y / x)
    if (x < 0):
        return atan(y / x) + (pi if y >= 0 else -pi)
    if (y > 0):
        return pi / 2
    if (y < 0):
        return -pi / 2
    return 0
def hypot(x, y):
    return sqrt(x * x + y * y)
def dist(a, b):
    let t = 0
    for x, y in zip(a, b):
        t += (x - y) ** 2
    return sqrt(t)
def cbrt(x):
    if (x < 0):
        return -((-x) ** (1 / 3))
    return x ** (1 / 3)
def sinh(x):
    return (e ** x - e ** -x) / 2
def cosh(x):
    return (e ** x + e ** -x) / 2
def tanh(x):
    return sinh(x) / cosh(x)
def trunc(x):
    return int(x)
def copysign(x, y):
    return abs(x) if y >= 0 else -abs(x)
def isqrt(n):
    if (n < 0):
        error("isqrt needs a number that is not negative")
    let r = int(sqrt(n))
    while (r * r > n):
        r -= 1
    while ((r + 1) * (r + 1) <= n):
        r += 1
    return r
def prod(values):
    let t = 1
    for v in values:
        t *= v
    return t
def comb(n, k):
    if (k < 0 or k > n):
        return 0
    k = min(k, n - k)
    let out = 1
    for i in range(k):
        out = out * (n - i) // (i + 1)
    return out
def perm(n, k):
    if (k < 0 or k > n):
        return 0
    let out = 1
    for i in range(k):
        out *= n - i
    return out
def isclose(a, b, rel_tol=0.000000001, abs_tol=0.0):
    return abs(a - b) <= max(rel_tol * max(abs(a), abs(b)), abs_tol)
)PTN"},
    {"lists", R"PTN(def sorted(a):
    let r = a + []
    for (let i = 1, i < len(r), i++):
        let x = r[i]
        let j = i - 1
        while (j >= 0 and r[j] > x):
            r[j + 1] = r[j]
            j--
        r[j + 1] = x
    return r
def reversed(a):
    let r = []
    for (let i = len(a) - 1, i >= 0, i--):
        r.append(a[i])
    return r
def unique(a):
    let r = []
    for (let i = 0, i < len(a), i++):
        if (a[i] not in r):
            r.append(a[i])
    return r
def count(a, x):
    let n = 0
    for (let i = 0, i < len(a), i++):
        if (a[i] == x):
            n++
    return n
def index_of(a, x):
    for (let i = 0, i < len(a), i++):
        if (a[i] == x):
            return i
    return -1
def chunk(a, size):
    if (size < 1):
        error("chunk size must be at least 1")
    return [a[i:i + size] for i in range(0, len(a), size)]
def flatten(a):
    let out = []
    for x in a:
        if (is_list(x)):
            out += flatten(x)
        else:
            out.append(x)
    return out
def accumulate(a):
    let out = []
    for x in a:
        out.append(x if len(out) == 0 else out[-1] + x)
    return out
def pairwise(a):
    return [(a[i], a[i + 1]) for i in range(len(a) - 1)]
def product(a, b):
    return [(x, y) for x in a for y in b]
def _lists_pick(a, k, start, chosen, out):
    if (len(chosen) == k):
        out.append(chosen[:])
        return
    for i in range(start, len(a)):
        chosen.append(a[i])
        _lists_pick(a, k, i + 1, chosen, out)
        chosen.pop()
def combinations(a, k):
    let out = []
    _lists_pick(a, k, 0, [], out)
    return out
def _lists_order(a, k, used, chosen, out):
    if (len(chosen) == k):
        out.append(chosen[:])
        return
    for i in range(len(a)):
        if (not used[i]):
            used[i] = True
            chosen.append(a[i])
            _lists_order(a, k, used, chosen, out)
            chosen.pop()
            used[i] = False
def permutations(a, k=-1):
    if (k < 0):
        k = len(a)
    let out = []
    if (k <= len(a)):
        _lists_order(a, k, [False] * len(a), [], out)
    return out
def take(a, n):
    return a[:n]
def drop(a, n):
    return a[n:]
def rotate(a, n):
    if (len(a) == 0):
        return []
    let k = n % len(a)
    return a[k:] + a[:k]
def union(a, b):
    return unique(a + b)
def intersection(a, b):
    return [x for x in unique(a) if x in b]
def difference(a, b):
    return [x for x in unique(a) if x not in b]
def most_common(a, n=-1):
    let found = [(x, a.count(x)) for x in unique(a)]
    found.sort(key=lambda p: p[1], reverse=True)
    return found if n < 0 else found[:n]
def group_by(a, f):
    let out = {}
    for x in a:
        let k = f(x)
        if (k not in out):
            out[k] = []
        out[k].append(x)
    return out
def binary_search(a, x):
    let low = 0
    let high = len(a) - 1
    while (low <= high):
        let middle = (low + high) // 2
        if (a[middle] == x):
            return middle
        if (a[middle] < x):
            low = middle + 1
        else:
            high = middle - 1
    return -1
)PTN"},
    {"random", R"PTN(def randint(a, b):
    return a + int(random() * (b - a + 1))
def choice(a):
    return a[randint(0, len(a) - 1)]
def shuffle(a):
    for (let i = len(a) - 1, i > 0, i--):
        let j = randint(0, i)
        let t = a[i]
        a[i] = a[j]
        a[j] = t
def uniform(a, b):
    return a + (b - a) * random()
def randrange(start, stop="_none", step=1):
    if (str(stop) == "_none"):
        stop = start
        start = 0
    let values = ceil((stop - start) / step)
    if (values <= 0):
        error("randrange has no values to choose from")
    return start + step * int(random() * values)
def sample(a, k):
    if (k < 0 or k > len(a)):
        error("sample is larger than the list")
    let pool = [x for x in a]
    for i in range(k):
        let j = i + int(random() * (len(pool) - i))
        pool[i], pool[j] = pool[j], pool[i]
    return pool[:k]
def choices(a, k=1):
    return [choice(a) for i in range(k)]
def gauss(mu=0, sigma=1):
    return mu + sigma * sqrt(-2 * log(1 - random())) * cos(2 * pi * random())
)PTN"},
    {"text", R"PTN(def join(items, sep):
    let r = ""
    for (let i = 0, i < len(items), i++):
        if (i > 0):
            r = r + sep
        r = r + str(items[i])
    return r
def repeat(s, n):
    let r = ""
    for (let i = 0, i < n, i++):
        r = r + s
    return r
def starts_with(s, p):
    if (len(p) > len(s)):
        return False
    for (let i = 0, i < len(p), i++):
        if (s[i] != p[i]):
            return False
    return True
def ends_with(s, part):
    return s.endswith(part)
def capitalize(s):
    return s[:1].upper() + s[1:].lower()
def capwords(s):
    return " ".join([capitalize(w) for w in s.split(" ") if w != ""])
def swapcase(s):
    let out = ""
    for c in s:
        out += c.lower() if c == c.upper() else c.upper()
    return out
def ljust(s, width, fill=" "):
    return s + fill * (width - len(s))
def rjust(s, width, fill=" "):
    return fill * (width - len(s)) + s
def center(s, width, fill=" "):
    let extra = max(width - len(s), 0)
    let left = extra // 2 + (extra % 2) * (width % 2)
    return fill * left + s + fill * (extra - left)
def zfill(s, width):
    if (s.startswith("-") or s.startswith("+")):
        return s[0] + "0" * (width - len(s)) + s[1:]
    return "0" * (width - len(s)) + s
def reverse_text(s):
    return s[::-1]
def is_palindrome(s):
    return s == s[::-1]
def words(s):
    return [w for w in s.replace("\n", " ").replace("\t", " ").split(" ") if w != ""]
def lines(s):
    let out = s.split("\n")
    if (len(out) > 0 and out[-1] == ""):
        out.pop()
    return out
def word_count(s):
    let out = {}
    for w in words(s):
        out[w] = (out[w] if w in out else 0) + 1
    return out
)PTN"}};

set<string> imported;                  // الملفات المستوردة سابقا

void importModule(const string& name) {
    if (imported.count(name)) return;
    if ((name == "time" || name == "json" || name == "sound" || name == "requests" || name == "opencv" || name == "os" || name == "re") && !ifstream(name + ".ptn")) {
        nativeModules.insert(name);
        return;
    }
    if (name == "android" && !ifstream(name + ".ptn")) { guiModules.insert("android"); return; }
    if (name == "install" && !ifstream("install.ptn")) { installReady = true; return; }
    if ((name == "kivy" || name == "kive" || name == "pyqt") && !ifstream(name + ".ptn")) {
        if (!getenv("PRISTERN_GUI"))
            throw runtime_error(name + " windows need PristernIDLE.exe: open the file there and press F5");
        guiModules.insert(name == "pyqt" ? "pyqt" : "kivy");
        return;
    }
    if ((name == "tkinter" || name == "tekinter" || name == "game") && !ifstream(name + ".ptn")) {
        if (!getenv("PRISTERN_GUI"))
            throw runtime_error(name + " windows need PristernIDLE.exe: open the file there and press F5");
        guiModules.insert(name == "game" ? "game" : "tkinter");
        return;
    }
    ifstream file(name + ".ptn");       // ملف المستخدم، ثم المثبتة، ثم الجاهزة
    if (!file) { file.clear(); file.open("pristern_libs/" + name + ".ptn"); }
    istringstream builtIn(libraries.count(name) ? libraries.at(name) : "");
    if (!file && !libraries.count(name)) throw runtime_error("cannot find module " + name);
    istream& source = file ? static_cast<istream&>(file) : builtIn;
    imported.insert(name);
    int line = currentLine;
    string text = currentText, module = currentModule;
    try {
        run(parseProgram(loadLines(source, name)));
    } catch (...) {
        imported.erase(name);
        throw;
    }
    currentLine = line;
    currentText = text;
    currentModule = module;
}

Signal execute(const S& s) {
    at(s->line);
    const string& k = s->kind;
    if (k == "if") {
        for (const Branch& b : s->branches) {
            at(b.line);
            if (!b.condition || evaluate(b.condition).truth()) return run(b.body);
        }
    } else if (k == "while" || k == "for") {
        if (k == "for") {
            Value start = evaluate(s->value);
            if (s->declares) {
                if (scopes.back().count(s->name)) throw runtime_error(s->name + " already exists");
                scopes.back()[s->name] = start;
            } else {
                Value* target = findVariable(s->name);
                if (!target) throw runtime_error(s->name + " is not defined, use let");
                *target = start;
            }
        }
        // متغير for يحذف عند الخروج ولو بسبب خطأ
        struct Eraser {
            string name; size_t depth; bool active;
            ~Eraser() { if (active && scopes.size() >= depth) scopes[depth - 1].erase(name); }
        } eraser{s->name, scopes.size(), s->declares};
        Signal result = NORMAL;
        while (true) {
            at(s->line);
            if (!evaluate(s->condition).truth()) break;
            Signal signal = loopBody(s->body);
            if (signal == BREAK) break;
            if (signal == RETURN) { result = RETURN; break; }
            if (s->update) { at(s->line); assign(s->update); }
        }
        return result;
    } else if (k == "class") {
        if (!s->op.empty() && !classes.count(s->op))
            throw runtime_error("unknown parent class " + s->op);
        if (s->op == s->name) throw runtime_error("a class cannot inherit itself");
        if (classes.count(s->name)) throw runtime_error(s->name + " already exists");
        for (const S& method : s->body) method->values = evaluateAll(method->defaults);
        classes[s->name] = s;
    } else if (k == "import") {
        importModule(s->name);
    } else if (k == "global") {
        for (const string& n : s->names) {
            if (scopes.back().count(n)) throw runtime_error(n + " is already a local variable");
            if (!scopes.front().count(n)) throw runtime_error(n + " is not defined, use let");
        }
    } else if (k == "raise") {
        if (!s->value) {
            if (errors.empty()) throw runtime_error("raise needs a message");
            throw UserError(errors.back());
        }
        E what = s->value;                   // raise ValueError("...") مقبولة أيضا
        if (what->kind == "call" && what->kids.size() == 1 && !functions.count(what->text) && !classes.count(what->text) &&
            (what->text == "Exception" || (what->text.size() > 5 && what->text.compare(what->text.size() - 5, 5, "Error") == 0)))
            what = what->kids[0];
        throw UserError(evaluate(what).show());
    } else if (k == "with") {
        Value f = evaluate(s->value);
        if (!f.file) throw runtime_error("with needs open(...)");
        if (!s->name.empty()) scopes.back()[s->name] = f;
        try {
            Signal signal = run(s->body);
            closeFile(f);
            return signal;
        } catch (...) {
            closeFile(f);
            throw;
        }
    } else if (k == "unpack") {
        vector<Value> parts = unpack(evaluate(s->value), s->targets.size());
        for (size_t n = 0; n < parts.size(); n++) {
            s->targets[n]->value = constant(parts[n]);
            assign(s->targets[n]);
        }
    } else if (k == "def") {
        s->values = evaluateAll(s->defaults);
        functions[s->name] = s;
    } else if (k == "foreach") {
        // range لا يبني قائمة، فيقبل أعدادا كبيرة
        bool ranged = s->value->kind == "call" && s->value->text == "range" && !functions.count("range") &&
                      !findVariable("range");
        long long from = 0, to = 0, step = 1;
        Value source;
        vector<Value> fixed;                 // حروف النص أو مفاتيح القاموس
        if (ranged) rangeLimits(evaluateAll(s->value->kids), from, to, step);
        else {
            source = evaluate(s->value);
            if (source.type != Value::LIST) fixed = itemsOf(source);
        }
        size_t depth = scopes.size();
        set<string> existed;
        for (const string& n : s->names) if (scopes.back().count(n)) existed.insert(n);
        Signal result = NORMAL;
        for (size_t n = 0; ; n++) {
            Value item;
            if (ranged) {
                long long at = from + (long long)n * step;
                if (step > 0 ? at >= to : at <= to) break;
                item = Value(at);
            } else {
                const vector<Value>& items = source.type == Value::LIST ? *source.items : fixed;
                if (n >= items.size()) break;
                item = items[n];
            }
            vector<Value> parts = s->names.size() == 1 ? vector<Value>{item} : unpack(item, s->names.size());
            for (size_t p = 0; p < parts.size(); p++) scopes[depth - 1][s->names[p]] = parts[p];
            Signal signal = loopBody(s->body);
            if (signal == BREAK) break;
            if (signal == RETURN) { result = RETURN; break; }
        }
        for (const string& n : s->names) if (!existed.count(n)) scopes[depth - 1].erase(n);
        return result;
    } else if (k == "try") {
        size_t depth = scopes.size();
        string outerSuper = superClass;
        Value outerSelf = currentSelf;
        auto unwind = [&]() {                // الخطأ ربما خرج من داخل دالة
            scopes.resize(depth);
            superClass = outerSuper;
            currentSelf = outerSelf;
        };
        auto handled = [&]() -> Signal {
            if (!s->hasExcept) return run(s->body);
            string message;
            try {
                return run(s->body);
            } catch (const exception& e) {
                message = messageOf(e);
            }
            unwind();
            bool existed = !s->name.empty() && scopes.back().count(s->name);
            if (!s->name.empty()) scopes.back()[s->name] = Value(message);
            errors.push_back(message);
            struct Pop { ~Pop() { errors.pop_back(); } } pop;
            Signal signal = run(s->handler);
            if (!s->name.empty() && !existed) scopes[depth - 1].erase(s->name);
            return signal;
        };
        if (!s->hasFinally) return handled();
        Signal signal = NORMAL;
        exception_ptr failed;
        try {
            signal = handled();
        } catch (...) {
            failed = current_exception();
        }
        Value kept = returned;
        int line = currentLine;
        string text = currentText, module = currentModule;
        if (failed) unwind();
        Signal other = run(s->last);
        if (other != NORMAL) return other;
        returned = kept;
        if (failed) {
            currentLine = line; currentText = text; currentModule = module;
            rethrow_exception(failed);
        }
        return signal;
    } else if (k == "break") {
        return BREAK;
    } else if (k == "continue") {
        return CONTINUE;
    } else if (k == "return") {
        returned = s->value ? evaluate(s->value) : Value();
        return RETURN;
    } else if (k == "ptprint") {
        vector<Value> args = evaluateAll(s->args);
        for (size_t n = 0; n < args.size(); n++) cout << (n ? " " : "") << args[n].show();
        cout << endl;
    } else if (k == "let") {
        for (const string& n : s->names)
            if (scopes.back().count(n)) throw runtime_error(n + " already exists, use " + n + " = ...");
        Value v = evaluate(s->value);
        if (s->names.size() == 1) scopes.back()[s->names[0]] = v;
        else {
            vector<Value> parts = unpack(v, s->names.size());
            for (size_t n = 0; n < parts.size(); n++) scopes.back()[s->names[n]] = parts[n];
        }
    } else if (k == "assign") {
        assign(s);
    } else {
        Value v = evaluate(s->value);
        if (v.type != Value::NONE && s->value->kind != "method" && s->value->kind != "super" &&
            s->value->kind != "apply" &&
            !(v.type == Value::OBJECT && !v.text.empty() && v.text[0] == '@')) cout << v.show() << endl;
    }
    return NORMAL;
}

Signal run(const Block& block) {
    for (const S& s : block) {
        Signal signal = execute(s);
        if (signal != NORMAL) return signal;
    }
    return NORMAL;
}

// نصيحة مناسبة لكل خطأ
string hint(const string& m) {
    const pair<const char*, const char*> hints[] = {
        {"unknown function print", "Printing in Pristern is done with ptprint(...)"},
        {"unknown function", "Define it with def before calling it, and check the spelling."},
        {"is not defined", "Create the variable first: let name = value"},
        {"undefined or unexpected", "Check the spelling, or create it first with let."},
        {"already exists", "Use let only the first time. To change it write: name = value"},
        {"expected :", "Lines starting with if, elif, else, while, for, def end with :"},
        {"expected (", "Put ( ) after if, while, for and ptprint."},
        {"expected )", "Every ( needs a matching )."},
        {"expected ]", "Every [ needs a matching ]."},
        {"expected ,", "Separate the values with commas."},
        {"indented block", "After a line ending with : indent the next line by 4 spaces."},
        {"indentation", "Lines in the same block must start with the same number of spaces."},
        {"division by zero", "Check the divisor first: if (b != 0):"},
        {"closing quote", "A text must start and end with the same quote."},
        {"unknown character", "Remove this symbol; Pristern does not use it."},
        {"index out of range", "Indexes go from 0 to len(list) - 1."},
        {"number of arguments", "Pass as many values as the function expects."},
        {"expected a number", "This needs a number. Convert a text with int(x) or float(x)."},
        {"expected a whole number", "Use a whole number here, for example int(x)."},
        {"different types", "Compare two numbers or two texts."},
        {"cannot open file", "Check the name, and that the file is in the program folder."},
        {"cannot find module", "The file name.ptn must be in the same folder."},
        {"unknown attribute", "Create it first inside init: self.name = value"},
        {"super works", "Write super().name() inside a method of class Child(Parent)."},
        {"unknown parent", "Write the parent class before the child class."},
        {"needs self", "The first parameter of a method is self: def bark(self):"},
        {"unknown method", "Check the method name inside the class."},
        {"tuple cannot", "A tuple is fixed. Use a list [ ] if you need to change it."},
        {"to unpack", "The number of names must match the number of values."},
        {"named argument", "Write the values in order, without name=."},
        {"try needs except", "After the try block write except: at the same indentation."},
        {"except without", "except must come right after a try block."},
        {"f-string", "Write values as {name} inside f\"...\"."},
        {"key not found", "Check it first: if (key in d): or use d.get(key, default)"},
        {"use ==", "One = stores a value, two == compare values."},
        {"extra", "Delete the extra bracket or add the opening one."},
        {"value is missing", "Write a number, a text or a variable there."},
        {"outside a loop", "break and continue work only inside for or while."},
        {"recursion", "Make sure the function has a condition that stops it."},
        {"incomplete", "Something is missing at the end of the line."},
        {"unexpected", "Remove the extra part, or write each command on its own line."},
        {"invalid", "Names start with a letter and must not be a keyword."}};
    for (const auto& h : hints)
        if (m.find(h.first) != string::npos) return h.second;
    return "Check how this line is written.";
}

void execute(const vector<Line>& lines) {
    try {
        run(parseProgram(lines));
    } catch (const exception& e) {
        string message = messageOf(e);
        if (arabic())
            cout << "خطأ في السطر " << currentLine
                 << (currentModule.empty() ? "" : " من الملف " + currentModule + ".ptn") << ": " << message << "\n"
                 << "    > " << currentText << "\n"
                 << "تلميح: " << arabicHint(message) << endl;
        else
            cout << "Error on line " << currentLine
                 << (currentModule.empty() ? "" : " of " + currentModule + ".ptn") << ": " << message << "\n"
                 << "    > " << currentText << "\n"
                 << "Hint: " << hint(message) << endl;
        scopes.resize(1);
        superClass.clear();
    }
}

int main(int argc, char* argv[]) {
    string line;
#ifdef _WIN32
    system("chcp 65001 >nul");
#endif
    if (argc > 1 && string(argv[1]) == "--version") {
        cout << "Pristern 2.5" << endl;
        return 0;
    }
    if (argc > 2 && string(argv[1]) == "-c") {     // pristern -c "ptprint(1)"
        istringstream source(argv[2]);
        execute(loadLines(source, ""));
        return 0;
    }
    if (argc > 2 && string(argv[1]) == "-i") {     // نفذ الملف ثم ابق في الوضع التفاعلي
        ifstream file(argv[2]);
        if (!file) cout << (arabic() ? "خطأ: تعذر فتح الملف" : "Error: cannot open file") << endl;
        else execute(loadLines(file, ""));
        argc = 1;
    }
    if (argc > 2 && string(argv[1]) == "-i") {
        ifstream file(argv[2]);
        if (file) execute(loadLines(file, ""));
        else cout << (arabic() ? "خطأ: تعذر فتح الملف" : "Error: cannot open file") << endl;
    } else if (argc > 1) {                 // تشغيل ملف .ptn
        ifstream file(argv[1]);
        if (!file) { cout << (arabic() ? "خطأ: تعذر فتح الملف" : "Error: cannot open file") << endl; return 1; }
        vector<Line> lines;
        lines = loadLines(file, "");
        execute(lines);
        return 0;
    }
    cout << "Pristern 2.5  (type exit to quit)" << endl;
    bool prompt = true;
    while (true) {
        if (prompt) cout << ">>> " << flush;
        prompt = true;
        if (!getline(cin, line) || line == "exit") break;
        if (!line.empty() && line[0] == '\x1e') {       // حدث من الواجهة
            guiEvent(line);
            prompt = false;
            continue;
        }
        vector<Line> lines;
        auto add = [&lines](const string& text) {
            Line l;
            static_cast<string&>(l) = text;
            l.number = (int)lines.size() + 1;
            lines.push_back(l);
        };
        add(line);
        string open = openTriple(line, "");
        while (!open.empty() && (cout << "... " << flush) && getline(cin, line)) {
            add(line);
            open = openTriple(line, open);
        }
        if (lines.size() > 1) {
            string all;
            for (const Line& l : lines) all += (all.empty() ? "" : "\n") + l;
            static_cast<string&>(lines[0]) = all;
            lines.resize(1);
        }
        size_t last = line.find_last_not_of(" \t");
        if (last != string::npos && line[last] == ':')   // كتلة: انتظر سطرا فارغا
            while (cout << "... " && getline(cin, line) && !line.empty())
                if (line[0] != '\x1e') add(line);     // نتجاهل أحداث النوافذ هنا
        execute(lines);
    }
    return 0;
}
