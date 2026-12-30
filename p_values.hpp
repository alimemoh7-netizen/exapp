// جزء من مفسر Pristern، يُضمّن من pristern.cpp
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
    bool truth() const {                   // الفارغ خطأ مثل Python
        if (type == NONE) return false;
        if (type == TEXT) return !text.empty();
        if (type == LIST || type == DICT) return !items->empty();
        if (type == OBJECT) return true;
        return asReal() != 0;
    }
    // النص داخل قائمة أو قاموس كما يعرضه Python
    static string repr(const string& s) {
        char q = s.find('\'') != string::npos && s.find('"') == string::npos ? '"' : '\'';
        string r(1, q);
        for (char c : s) {
            unsigned char u = (unsigned char)c;
            if (c == q || c == '\\') { r += '\\'; r += c; }
            else if (c == '\n') r += "\\n";
            else if (c == '\t') r += "\\t";
            else if (c == '\r') r += "\\r";
            else if (u < 32 || u == 127) { char b[8]; snprintf(b, sizeof b, "\\x%02x", u); r += b; }
            else r += c;
        }
        return r + q;
    }
    string show(int depth = 0) const {
        if (type == OBJECT && !text.empty() && text[0] == '@') return "<" + text.substr(1) + ">";
        if (type == OBJECT) return "<" + text + " object>";   // text = اسم الصنف
        if (type == DICT) {
            if (depth > 20) return "{...}";
            auto quoted = [depth](const Value& v) {
                return v.type == TEXT ? repr(v.text) : v.show(depth + 1);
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
                s += v.type == TEXT ? repr(v.text) : v.show(depth + 1);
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
    if (a.type == Value::OBJECT) {
        if (!a.text.empty() && a.text[0] == '@')          // دالة أو عنصر واجهة
            return a.text == b.text && a.number == b.number && a.fn == b.fn;
        return a.items == b.items;
    }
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

// الترتيب < > <= >= للأعداد والنصوص والقوائم والصفوف
bool ordered(const Value& a, const Value& b, const string& op, int depth = 0) {
    int c;
    if (a.type == Value::TEXT && b.type == Value::TEXT) c = a.text.compare(b.text);
    else if (a.isNumeric() && b.isNumeric()) c = (a.asReal() > b.asReal()) - (a.asReal() < b.asReal());
    else if (a.type == Value::LIST && b.type == Value::LIST && a.frozen == b.frozen) {
        if (depth > 20) throw runtime_error("data too deeply nested");
        size_t n = a.items->size(), m = b.items->size();
        for (size_t k = 0; k < n && k < m; k++)          // أول عنصر مختلف يحسم
            if (!equals((*a.items)[k], (*b.items)[k]))
                return ordered((*a.items)[k], (*b.items)[k], op, depth + 1);
        c = (n > m) - (n < m);
    } else throw runtime_error("cannot compare different types");
    return op == ">" ? c > 0 : op == "<" ? c < 0 : op == ">=" ? c >= 0 : c <= 0;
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
    {"int", {1, 1}}, {"float", {1, 1}}, {"str", {1, 1}}, {"len", {1, 1}},
    {"bool", {0, 1}}, {"ptprint", {0, 100}}};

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

// موضع علامة الإغلاق مع تخطي الحروف المهربة \" و \'
size_t closeQuote(const string& s, size_t from, const string& mark) {
    for (size_t k = from; k < s.size(); k++) {
        if (s[k] == '\\') k++;
        else if (s.compare(k, mark.size(), mark) == 0) return k;
    }
    return string::npos;
}

// علامة النص الثلاثي المفتوح في السطر، أو فارغ إن أغلقت كل النصوص
string openTriple(const string& s, string open) {
    for (size_t i = 0; i < s.size();) {
        if (!open.empty()) {
            size_t close = closeQuote(s, i, open);
            if (close == string::npos) return open;
            i = close + 3; open.clear();
        } else if (s[i] == '#') break;
        else if (s.compare(i, 3, "\"\"\"") == 0 || s.compare(i, 3, "'''") == 0) { open = s.substr(i, 3); i += 3; }
        else if (s[i] == '"' || s[i] == '\'') {
            size_t close = closeQuote(s, i + 1, string(1, s[i]));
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
        if (s[k] == '\\' && k + 1 + q < s.size() && string("nrt\\\"'").find(s[k + 1]) != string::npos) {
            k++;
            r += s[k] == 'n' ? '\n' : s[k] == 't' ? '\t' : s[k] == 'r' ? '\r' : s[k];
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

