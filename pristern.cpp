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
            return constant(s.find('.') == string::npos ? Value(stoll(s)) : Value::Real(stod(s)));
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
            if (next() == "[") { s->args.push_back(expression()); expect("]"); }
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

struct Context { bool loop, func; };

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
            if (builtins.count(s->name)) throw runtime_error("invalid function name");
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
            s->body = body(p, line, indent, Context{false, false});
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
    if (name == "error") throw runtime_error(a[0].show());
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
    size_t count = name == "cv_size" ? 1 : name == "cv_resize" ? 4 : 2;
    if (a.size() != count) throw runtime_error("wrong number of arguments for " + name);
    Image image = loadImage(a[0]);
    if (name == "cv_size") return Value::List({Value((long long)image.w), Value((long long)image.h)});
    if (name == "cv_gray") saveImage(gray(image), a[1]);
    else if (name == "cv_edges") saveImage(filtered(image, true), a[1]);
    else if (name == "cv_blur") saveImage(filtered(image, false), a[1]);
    else {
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

// ---------- الإنترنت لمكتبة requests (بأداة curl المدمجة في Windows) ----------
Value httpGet(const Value& address) {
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
    for (const E& a : s->args)
        steps.push_back(a->kind == "field" ? Value(a->text) : evaluate(a));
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
    {"numpy", R"PTN(import lists
def np_sum(a):
    return sum(a)
def np_mean(a):
    return sum(a) / len(a)
def np_std(a):
    let m = np_mean(a)
    let total = 0
    for x in a:
        total += (x - m) ** 2
    return sqrt(total / len(a))
def np_sort(a):
    return sorted(a)
def np_median(a):
    let s = sorted(a)
    let n = len(s)
    if (n % 2 == 1):
        return s[n // 2]
    return (s[n // 2 - 1] + s[n // 2]) / 2
def np_dot(a, b):
    if (len(a) != len(b)):
        error("the two lists must have the same length")
    let total = 0
    for (let i = 0, i < len(a), i++):
        total += a[i] * b[i]
    return total
def _reduce(m, width):
    let n = len(m)
    let det = 1
    for (let c = 0, c < n, c++):
        let best = c
        for (let r = c + 1, r < n, r++):
            if (abs(m[r][c]) > abs(m[best][c])):
                best = r
        if (abs(m[best][c]) < 0.000000000001):
            return 0
        if (best != c):
            let t = m[c]
            m[c] = m[best]
            m[best] = t
            det = -det
        det *= m[c][c]
        for (let r = 0, r < n, r++):
            if (r != c):
                let f = m[r][c] / m[c][c]
                for (let k = c, k < width, k++):
                    m[r][k] -= f * m[c][k]
    return det
def np_det(a):
    let m = []
    for row in a:
        m.append(row + [])
    return _reduce(m, len(a))
def np_solve(a, b):
    let n = len(b)
    let m = []
    for (let i = 0, i < n, i++):
        m.append(a[i] + [b[i]])
    if (_reduce(m, n + 1) == 0):
        error("matrix is singular")
    let x = []
    for (let i = 0, i < n, i++):
        x.append(m[i][n] / m[i][i])
    return x
def np_inverse(a):
    let n = len(a)
    let m = []
    for (let i = 0, i < n, i++):
        let row = a[i] + []
        for (let j = 0, j < n, j++):
            row.append(int(i == j))
        m.append(row)
    if (_reduce(m, 2 * n) == 0):
        error("matrix is singular")
    let result = []
    for (let i = 0, i < n, i++):
        let row = []
        for (let j = 0, j < n, j++):
            row.append(m[i][n + j] / m[i][i])
        result.append(row)
    return result
)PTN"},
    {"pandas", R"PTN(import csv
def _value(s):
    try:
        return int(s)
    except:
        try:
            return float(s)
        except:
            return s
def pd_read_csv(path):
    let rows = read_csv(path)
    let table = []
    for (let r = 1, r < len(rows), r++):
        let record = {}
        for (let c = 0, c < len(rows[0]), c++):
            record[rows[0][c]] = _value(rows[r][c])
        table.append(record)
    return table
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
        let values = []
        for record in table:
            values.append(record[name])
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
    {"csv", R"PTN(def parse_csv(text):
    let rows = []
    for line in text.split("\n"):
        if (line != ""):
            rows.append(line.split(","))
    return rows
def read_csv(path):
    return parse_csv(readfile(path))
def to_csv(rows):
    let out = ""
    for row in rows:
        let line = ""
        for (let i = 0, i < len(row), i++):
            if (i > 0):
                line = line + ","
            line = line + str(row[i])
        out = out + line + "\n"
    return out
def csv_column(rows, name):
    for (let i = 0, i < len(rows[0]), i++):
        if (rows[0][i] == name):
            let values = []
            for (let r = 1, r < len(rows), r++):
                values.append(rows[r][i])
            return values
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
    {"matplotlib", R"PTN(import game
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
)PTN"}};

set<string> imported;                  // الملفات المستوردة سابقا

void importModule(const string& name) {
    if (imported.count(name)) return;
    if ((name == "time" || name == "json" || name == "sound" || name == "requests" || name == "opencv") && !ifstream(name + ".ptn")) {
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
            throw runtime_error(errors.back());
        }
        E what = s->value;                   // raise ValueError("...") مقبولة أيضا
        if (what->kind == "call" && what->kids.size() == 1 && !functions.count(what->text) && !classes.count(what->text) &&
            (what->text == "Exception" || (what->text.size() > 5 && what->text.compare(what->text.size() - 5, 5, "Error") == 0)))
            what = what->kids[0];
        throw runtime_error(evaluate(what).show());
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
                message = e.what();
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
        cout << "Error on line " << currentLine
             << (currentModule.empty() ? "" : " of " + currentModule + ".ptn") << ": " << e.what() << "\n"
             << "    > " << currentText << "\n"
             << "Hint: " << hint(e.what()) << endl;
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
        if (!file) cout << "Error: cannot open file" << endl;
        else execute(loadLines(file, ""));
        argc = 1;
    }
    if (argc > 2 && string(argv[1]) == "-i") {
        ifstream file(argv[2]);
        if (file) execute(loadLines(file, ""));
        else cout << "Error: cannot open file" << endl;
    } else if (argc > 1) {                 // تشغيل ملف .ptn
        ifstream file(argv[1]);
        if (!file) { cout << "Error: cannot open file" << endl; return 1; }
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
