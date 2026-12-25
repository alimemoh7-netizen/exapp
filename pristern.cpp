// Pristern 2.4 : مفسر صغير بأسلوب Python
//   let x = 5          ptprint("x =", x)
//   if (x > 3):        else:          while (x > 0):
//   for (let i = 0, i < 5, i++):
//   def add(a, b):     return a + b
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <ctime>
#include <thread>
#include <filesystem>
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
struct Value {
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
            string s = "[";
            for (size_t k = 0; k < items->size(); k++) {
                const Value& v = (*items)[k];
                if (k) s += ", ";
                s += v.type == TEXT ? "'" + v.text + "'" : v.show(depth + 1);
            }
            return s + "]";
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
        return Value::List(joined);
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

vector<Line> loadLines(istream& file, const string& module) {
    vector<Line> lines;
    string text;
    while (getline(file, text)) {
        if (lines.empty() && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
        Line l;
        static_cast<string&>(l) = text;
        l.number = (int)lines.size() + 1;
        l.module = module;
        lines.push_back(l);
    }
    return lines;
}

// نص بين علامتين مع رموز الهروب (سطر جديد ومسافة جدولة)
string unquote(const string& s) {
    string r;
    for (size_t k = 1; k + 1 < s.size(); k++) {
        if (s[k] == '\\' && k + 2 < s.size() && string("nt\\").find(s[k + 1]) != string::npos) {
            k++;
            r += s[k] == 'n' ? '\n' : s[k] == 't' ? '\t' : '\\';
        } else r += s[k];
    }
    return r;
}

bool isName(const string& s) {
    static const set<string> reserved = {"let", "if", "else", "while", "for",
                                         "def", "return", "ptprint", "elif", "break", "continue",
                                         "and", "or", "not", "True", "False", "in", "import", "class", "try", "except", "as", "super"};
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
        if (c == '"' || c == '\'') {               // نص
            size_t close = s.find(c, i + 1);
            if (close == string::npos) throw runtime_error("missing closing quote");
            i = close + 1;
        } else if (isdigit(c)) {
            while (i < s.size() && isdigit((unsigned char)s[i])) i++;
            if (i + 1 < s.size() && s[i] == '.' && isdigit((unsigned char)s[i + 1])) {
                i++;
                while (i < s.size() && isdigit((unsigned char)s[i])) i++;
            }
        } else if (c == 'f' && i + 1 < s.size() && (s[i + 1] == '"' || s[i + 1] == '\'')) {
            size_t close = s.find(s[i + 1], i + 2);
            if (close == string::npos) throw runtime_error("missing closing quote");
            i = close + 1;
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
struct Expr {                      // عقدة تعبير
    string kind, text;             // النوع، والعملية أو الاسم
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
                E index = expression();
                expect("]");
                v = make("index", "", {v, index});
            } else if (accept(".")) {
                string method = next();
                if (peek() != "(") {                 // حقل: obj.name
                    if (!isName(method)) throw runtime_error("invalid attribute name");
                    v = make("attr", method, {v});
                    continue;
                }
                vector<E> kids = list("(", ")");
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
        if (s == "[") return make("list", "", list("[", "]"));
        pos++;
        if (s == "(") { E e = expression(); expect(")"); return e; }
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
            return make("super", method, list("(", ")"));
        }
        if (s == "True" || s == "False") return constant(Value::Bool(s == "True"));
        if (s.size() > 1 && s[0] == 'f' && (s[1] == '"' || s[1] == '\''))
            return formatted(s.substr(2, s.size() - 3));
        if (s[0] == '"' || s[0] == '\'') return constant(Value(unquote(s)));
        if (isdigit((unsigned char)s[0]))
            return constant(s.find('.') == string::npos ? Value(stoll(s)) : Value::Real(stod(s)));
        if (peek() == "(" && builtins.count(s)) {
            vector<E> args = list("(", ")");
            pair<size_t, size_t> count = builtins.at(s);
            if (args.size() < count.first || args.size() > count.second)
                throw runtime_error("wrong number of arguments for " + s);
            return make("builtin", s, args);
        }
        if (!isName(s)) throw runtime_error("a value is missing before " + s);
        if (peek() == "(") return make("call", s, list("(", ")"));
        return make("name", s);
    }
    // x = v أو x += v أو x++ أو a[i] = v
    S assignment() {
        S s = make_shared<Stmt>();
        s->kind = "assign";
        s->name = name("variable");
        while (peek() == "[" || peek() == ".") {
            if (next() == "[") { s->args.push_back(expression()); expect("]"); }
            else s->args.push_back(make("field", this->name("attribute")));
        }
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
            s->name = p.name("variable");
            p.expect("in");
            s->value = p.expression();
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
        if (first == "try") {
            p.pos++;
            s->body = body(p, line, indent, context);
            Parser q{i < code.size() && indentOf(code[i]) == indent ? tokenize(code[i]) : vector<string>()};
            if (q.peek() != "except") { at(line); throw runtime_error("try needs except"); }
            const Line header = code[i++];
            at(header);
            q.pos++;
            if (q.accept("as")) s->name = q.name("variable");
            s->handler = body(q, header, indent, context);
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
            if (!p.peek().empty()) s->value = p.expression();
        } else if (first == "ptprint") {
            p.pos++;
            s->args = p.list("(", ")");
        } else if (first == "let") {
            p.pos++;
            s->name = p.name("variable");
            p.expect("=");
            s->value = p.expression();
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

vector<Value> evaluateAll(const vector<E>& list, size_t from = 0) {
    vector<Value> values;
    for (size_t k = from; k < list.size(); k++) values.push_back(evaluate(list[k]));
    return values;
}

// دوال النصوص: upper lower split replace
Value textMethod(const string& s, const string& method, const vector<Value>& a) {
    for (const Value& v : a)
        if (v.type != Value::TEXT) throw runtime_error(method + " needs texts");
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
Value invoke(const S& f, const vector<Value>& args, const string& name) {
    size_t required = f->params.size() - f->defaults.size();
    if (args.size() < required || args.size() > f->params.size())
        throw runtime_error("wrong number of arguments for " + name);
    if (scopes.size() > 100) throw runtime_error("too much recursion");
    Scope local;
    for (size_t k = 0; k < f->params.size(); k++)
        local[f->params[k]] = k < args.size() ? args[k] : f->values[k - required];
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

// ---------- صور BMP لمكتبة opencv ----------
struct Image { int w, h; vector<unsigned char> p; };   // RGB بترتيب BGR

unsigned readNumber(const string& s, size_t at, int bytes) {
    unsigned n = 0;
    for (int k = bytes - 1; k >= 0; k--) n = (n << 8) | (unsigned char)s[at + k];
    return n;
}

Image loadImage(const Value& path) {
    ifstream file(path.show(), ios::binary);
    if (!file) throw runtime_error("cannot open file " + path.show());
    string s((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
    const string bad = "opencv reads only uncompressed 24 or 32 bit BMP images";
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
    ofstream file(path.show(), ios::binary);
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
struct Widget { string kind, text; };
map<int, Widget> widgets;
map<string, string> callbacks;             // الحدث -> اسم الدالة
set<string> guiModules;                    // tkinter أو game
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
    widgets[++nextWidget] = Widget{kind, text};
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
    S s = functions[name];
    if (params < s->params.size() - s->defaults.size() || params > s->params.size())
        throw runtime_error("the function " + name + " must take " + to_string(params) + " values");
    return name;
}

bool guiCreate(const string& name, const vector<Value>& a, Value& result) {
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

Value call(const E& e) {
    if (classes.count(e->text)) {                // إنشاء كائن
        Value object = Value::Dict();            // الحقول في keys و items
        object.type = Value::OBJECT;
        object.text = e->text;
        vector<Value> args = evaluateAll(e->kids);
        S init = findMethod(e->text, "init");
        if (init) {
            args.insert(args.begin(), object);
            invoke(init, args, e->text);
        } else if (!args.empty()) {
            throw runtime_error("wrong number of arguments for " + e->text);
        }
        return object;
    }
    if (!functions.count(e->text)) {
        Value result;
        if (!guiModules.empty() && (e->text == "Window" || e->text == "Label" || e->text == "Button" ||
                                    e->text == "Entry" || e->text == "Screen") &&
            guiCreate(e->text, evaluateAll(e->kids), result)) return result;
        if (!nativeModules.empty() && native(e->text, evaluateAll(e->kids), result)) return result;
        throw runtime_error("unknown function " + e->text);
    }
    S f = functions[e->text];
    return invoke(f, evaluateAll(e->kids), e->text);
}

Value evaluate(const E& e) {
    const string& k = e->kind;
    if (k == "value") return e->value;
    if (k == "name") {
        if (Value* v = findVariable(e->text)) return *v;
        if (e->text == "pi") return Value::Real(3.141592653589793);
        if (e->text == "e") return Value::Real(2.718281828459045);
        if (functions.count(e->text)) {              // اسم دالة يمرر لزر أو مؤقت
            Value f = Value::Dict();
            f.type = Value::OBJECT;
            f.text = "@fn:" + e->text;
            return f;
        }
        throw runtime_error("undefined or unexpected: " + e->text);
    }
    if (k == "list") return Value::List(evaluateAll(e->kids));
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
        vector<Value> args = evaluateAll(e->kids);
        args.insert(args.begin(), currentSelf);
        return invoke(m, args, e->text);
    }

    Value a = evaluate(e->kids[0]);
    if (k == "attr") {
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
        vector<Value> args = evaluateAll(e->kids, 1);
        const string& method = e->text;
        if (a.type == Value::OBJECT && !a.text.empty() && a.text[0] == '@')
            return guiMethod(a, method, args);
        if (a.type == Value::OBJECT) {
            S m = findMethod(a.text, method);
            if (!m) throw runtime_error("unknown method " + method);
            args.insert(args.begin(), a);        // self
            return invoke(m, args, method);
        }
        if (a.type == Value::TEXT) return textMethod(a.text, method, args);
        if (a.type == Value::DICT) {
            if (method == "keys" && args.empty()) return Value::List(*a.keys);
            if (method == "values" && args.empty()) return Value::List(*a.items);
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
    if (name == "android" && !ifstream(name + ".ptn"))
        throw runtime_error("android works only in the Pristern app and APK");
    if (name == "install" && !ifstream("install.ptn")) { installReady = true; return; }
    if ((name == "kivy" || name == "kive") && !ifstream(name + ".ptn"))
        throw runtime_error(name + " works only in the Pristern app (pristern.html)");
    if (name == "pyqt" && !ifstream(name + ".ptn"))
        throw runtime_error("pyqt works only in the Pristern app (pristern.html)");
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
    } else if (k == "def") {
        s->values = evaluateAll(s->defaults);
        functions[s->name] = s;
    } else if (k == "foreach") {
        Value source = evaluate(s->value);
        vector<Value> fixed;                 // حروف النص أو مفاتيح القاموس
        if (source.type == Value::TEXT) fixed = characters(source.text);
        else if (source.type == Value::DICT) fixed = *source.keys;
        else if (source.type != Value::LIST) throw runtime_error("for needs a list, a text or a dictionary");
        bool existed = scopes.back().count(s->name) > 0;
        size_t depth = scopes.size();
        Signal result = NORMAL;
        for (size_t n = 0; ; n++) {
            const vector<Value>& items = source.type == Value::LIST ? *source.items : fixed;
            if (n >= items.size()) break;
            Value item = items[n];
            scopes[depth - 1][s->name] = item;
            Signal signal = loopBody(s->body);
            if (signal == BREAK) break;
            if (signal == RETURN) { result = RETURN; break; }
        }
        if (!existed) scopes[depth - 1].erase(s->name);
        return result;
    } else if (k == "try") {
        size_t depth = scopes.size();
        string outerSuper = superClass;
        Value outerSelf = currentSelf;
        string message;
        try {
            return run(s->body);
        } catch (const exception& e) {
            message = e.what();
        }
        scopes.resize(depth);                // الخطأ ربما خرج من داخل دالة
        superClass = outerSuper;
        currentSelf = outerSelf;
        bool existed = !s->name.empty() && scopes.back().count(s->name);
        if (!s->name.empty()) scopes.back()[s->name] = Value(message);
        Signal signal = run(s->handler);
        if (!s->name.empty() && !existed) scopes[depth - 1].erase(s->name);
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
        if (scopes.back().count(s->name))
            throw runtime_error(s->name + " already exists, use " + s->name + " = ...");
        Value v = evaluate(s->value);
        scopes.back()[s->name] = v;
    } else if (k == "assign") {
        assign(s);
    } else {
        Value v = evaluate(s->value);
        if (v.type != Value::NONE && s->value->kind != "method" && s->value->kind != "super" &&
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
        cout << "Pristern 2.4" << endl;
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
    cout << "Pristern 2.4  (type exit to quit)" << endl;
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
        size_t last = line.find_last_not_of(" \t");
        if (last != string::npos && line[last] == ':')   // كتلة: انتظر سطرا فارغا
            while (cout << "... " && getline(cin, line) && !line.empty())
                if (line[0] != '\x1e') add(line);     // نتجاهل أحداث النوافذ هنا
        execute(lines);
    }
    return 0;
}
