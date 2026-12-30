// جزء من مفسر Pristern، يُضمّن من pristern.cpp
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
            r += part->text.empty() ? v.show() : formatValue(v, part->text);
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
            if (e->text == "text" && (a.text == "@Label" || a.text == "@Button" || a.text == "@Entry"))
                return Value(widgets[(int)a.number].text);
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
    if (k == "negate") return a.type == Value::REAL ? Value::Real(-a.real) : calculate("-", Value(0LL), a);
    if (k == "or") return a.truth() ? a : evaluate(e->kids[1]);      // تعيد القيمة نفسها مثل Python
    if (k == "and") return a.truth() ? evaluate(e->kids[1]) : a;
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
            auto less = [](const Value& x, const Value& y) { return ordered(x, y, "<"); };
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
    if (op == "==" || op == "!=") return Value::Bool(equals(a, b) == (op == "=="));
    return Value::Bool(ordered(a, b, op));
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
    for (size_t n = 0; n < steps.size(); n++) {
        if (target->type == Value::OBJECT && !target->text.empty() && target->text[0] == '@') {
            // self.widget.text = ... أيضا
            if (n + 1 != steps.size() || s->args[n]->kind != "field" || steps[n].text != "text" || part)
                throw runtime_error("only the text of a widget can be changed");
            Value next = s->op == "=" ? v
                : calculate(s->op.substr(0, s->op.size() - 1), Value(widgets[(int)target->number].text), v);
            guiMethod(*target, "setText", {next});
            return;
        }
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


set<string> imported;                  // الملفات المستوردة سابقا

// ---------- المكتبات المنفصلة ومدير الحزم ----------
#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned long __stdcall GetModuleFileNameW(void*, wchar_t*, unsigned long);
extern "C" __declspec(dllimport) unsigned long __stdcall GetConsoleProcessList(unsigned long*, unsigned long);
#endif

filesystem::path programPath;              // اسم المفسر كما شغّل

filesystem::path selfPath() {
#ifdef _WIN32
    wchar_t buffer[4096];
    unsigned long n = GetModuleFileNameW(nullptr, buffer, 4096);
    if (n > 0 && n < 4096) return filesystem::path(wstring(buffer, n));
#else
    error_code failed;
    filesystem::path self = filesystem::read_symlink("/proc/self/exe", failed);
    if (!failed) return self;
#endif
    return programPath;
}

// متغير بيئة يشير إلى مجلد، ويقبل المسارات العربية في Windows
filesystem::path envPath(const char* name) {
#ifdef _WIN32
    wstring wide(name, name + strlen(name));
    const wchar_t* value = _wgetenv(wide.c_str());
#else
    const char* value = getenv(name);
#endif
    return value ? filesystem::path(value) : filesystem::path();
}

// مجلد المكتبات التي ينزلها pristern install
filesystem::path userLibs() {
#ifdef _WIN32
    filesystem::path base = envPath("LOCALAPPDATA");
    return base.empty() ? base : base / "Pristern" / "libs";
#else
    filesystem::path base = envPath("HOME");
    return base.empty() ? base : base / ".pristern" / "libs";
#endif
}

// المجلدات بالترتيب: مجلد البرنامج، ثم pristern_libs، ثم المنزلة، ثم المرفقة مع اللغة
vector<filesystem::path> libraryFolders(const filesystem::path& local) {
    vector<filesystem::path> folders = {local, local / "pristern_libs"};
    for (const filesystem::path& p : {envPath("PRISTERN_LIBS"), userLibs()})
        if (!p.empty()) folders.push_back(p);
    folders.push_back(selfPath().parent_path() / "libs");
    return folders;
}

filesystem::path findModule(const string& name, const filesystem::path& local = filesystem::path()) {
    for (const filesystem::path& folder : libraryFolders(local)) {
        filesystem::path p = folder / (name + ".ptn");
        error_code failed;
        if (filesystem::is_regular_file(p, failed)) return p;
    }
    return filesystem::path();
}

// مكتبات جزء من المفسر نفسه فلا تنزل
const set<string> nativeNames = {"time", "json", "sound", "requests", "opencv", "os", "re", "android",
                                 "install", "kivy", "kive", "pyqt", "tkinter", "tekinter", "game"};

map<string, string> bundle;               // ملفات البرنامج المدمجة داخل ملف exe

// يشغل وحدة من مصدرها
void runModule(const string& name, istream& source) {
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

void importModule(const string& name) {
    if (imported.count(name)) return;
    if (bundle.count(name)) {
        istringstream source(bundle.at(name));
        runModule(name, source);
        return;
    }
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
    filesystem::path found = findModule(name);
    ifstream source;
    if (!found.empty()) source.open(found);
    if (!source.is_open()) throw runtime_error("cannot find module " + name + ", run: pristern install " + name);
    runModule(name, source);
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

// ---------- صنع ملف exe من برنامج: pristern build program.ptn ----------
const string packMark = "PTNPACK1";

