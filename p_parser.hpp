// جزء من مفسر Pristern، يُضمّن من pristern.cpp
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
            size_t close = closeQuote(s, from + n, string(n, s[from]));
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
            if (i + 1 < s.size() && (s[i] == 'e' || s[i] == 'E')) {          // 1e3 و 2.5e-4
                size_t k = i + (s[i + 1] == '+' || s[i + 1] == '-' ? 2 : 1);
                if (k < s.size() && isdigit((unsigned char)s[k])) {
                    i = k;
                    while (i < s.size() && isdigit((unsigned char)s[i])) i++;
                }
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
            string inner = body.substr(k + 1, end - k - 1), spec;
            int depth = 0;
            for (size_t n = 0; n < inner.size(); n++) {      // أول : خارج الأقواس والنصوص
                char d = inner[n];
                if (d == '"' || d == '\'') {
                    n = closeQuote(inner, n + 1, string(1, d));
                    if (n == string::npos) break;
                } else if (d == '(' || d == '[' || d == '{') depth++;
                else if (d == ')' || d == ']' || d == '}') depth--;
                else if (d == ':' && depth == 0) {
                    spec = inner.substr(n + 1);
                    inner = inner.substr(0, n);
                    break;
                }
            }
            Parser sub{tokenize(inner)};
            if (sub.t.empty()) throw runtime_error("empty { } in f-string");
            E e = sub.expression();
            sub.end();
            flush();
            parts.push_back(make("format", spec, {e}));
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
            return constant(s.find_first_of(".eE") == string::npos ? Value(wholeText(s))
                                                                   : Value::Real(strtod(s.c_str(), nullptr)));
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

