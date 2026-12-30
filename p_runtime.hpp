// جزء من مفسر Pristern، يُضمّن من pristern.cpp
// ---------- المنفذ: يمشي على الشجرة ----------
enum Signal { NORMAL, BREAK, CONTINUE, RETURN };
Value returned;

Value evaluate(const E& e);
Value guiMethod(const Value& object, const string& method, const vector<Value>& a);
Signal run(const Block& block);
void send(const vector<string>& fields);

vector<Value> itemsOf(const Value& source);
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
    if (name == "ptprint") {                  // داخل lambda أو تعبير
        for (size_t n = 0; n < a.size(); n++) cout << (n ? " " : "") << a[n].show();
        cout << endl;
        return Value();
    }
    if (name == "bool") return Value::Bool(!a.empty() && a[0].truth());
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
        Value::Type kind = a[0].type;
        vector<Value> values = a.size() == 1 && (kind == Value::LIST || kind == Value::TEXT || kind == Value::DICT)
            ? itemsOf(a[0]) : a;
        if (values.empty()) throw runtime_error(name + " of an empty list");
        Value best = values[0];
        for (size_t n = 1; n < values.size(); n++)
            if (ordered(values[n], best, name == "min" ? "<" : ">")) best = values[n];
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

// تنسيق f"{x:8.2f}": [حشو][محاذاة][إشارة][0][عرض][,][.دقة][نوع]
string formatValue(const Value& v, const string& spec) {
    auto bad = [&]() { return runtime_error("invalid format: " + spec); };
    vector<Value> c = characters(spec);
    size_t i = 0, n = c.size();
    auto at = [&](size_t k) { return k < n && c[k].text.size() == 1 ? c[k].text[0] : '\0'; };
    auto isAlign = [](char d) { return d == '<' || d == '>' || d == '^' || d == '='; };
    string fill = " ";
    char align = 0, sign = 0, group = 0, type = 0;
    bool hasFill = false;
    if (n > 1 && isAlign(at(1))) { fill = c[0].text; hasFill = true; align = at(1); i = 2; }
    else if (isAlign(at(0))) { align = at(0); i = 1; }
    if (at(i) == '+' || at(i) == '-' || at(i) == ' ') sign = at(i++);
    bool zero = at(i) == '0';
    if (zero) i++;
    auto number = [&](int limit) {
        int r = 0;
        while (isdigit((unsigned char)at(i))) { r = r * 10 + (at(i++) - '0'); if (r > limit) throw bad(); }
        return r;
    };
    int width = number(1000), precision = -1;
    if (at(i) == ',' || at(i) == '_') group = at(i++);
    if (at(i) == '.') {
        i++;
        if (!isdigit((unsigned char)at(i))) throw bad();
        precision = number(40);
    }
    if (i < n) type = at(i++);
    if (i < n || (type && !strchr("dfFeEgG%sxXbo", type))) throw bad();

    bool text = v.type == Value::TEXT;
    if (zero) {                                   // 0 يعني حشو الأصفار ما لم يُحدد حشو آخر
        if (!hasFill) fill = "0";
        if (!align) align = text ? '<' : '=';
    }
    string body, head;
    if (text) {
        if ((type && type != 's') || sign || group || align == '=') throw bad();
        vector<Value> letters = characters(v.text);
        for (size_t k = 0; k < letters.size() && (precision < 0 || k < (size_t)precision); k++) body += letters[k].text;
    } else {
        if (!v.isNumeric() || type == 's') throw bad();
        bool whole = v.isWhole();
        bool integer = (type && strchr("dxXbo", type)) || (!type && whole);
        bool negative = whole ? v.number < 0 : signbit(v.real);
        head = negative ? "-" : sign == '+' ? "+" : sign == ' ' ? " " : "";
        auto print = [](const char* f, int p, double x) {
            char buffer[500];
            snprintf(buffer, sizeof buffer, f, p, x);
            return string(buffer);
        };
        if (integer) {
            if (!whole || precision >= 0) throw bad();
            unsigned long long m = (unsigned long long)llabs(v.number);
            unsigned base = type == 'x' || type == 'X' ? 16 : type == 'o' ? 8 : type == 'b' ? 2 : 10;
            if (group == ',' && base != 10) throw bad();
            const char* digits = type == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            do { body.insert(body.begin(), digits[m % base]); m /= base; } while (m);
        } else {
            double x = fabs(v.asReal());
            int p = precision < 0 ? 6 : precision;
            if (type == 'f' || type == 'F') body = print("%.*f", p, x);
            else if (type == '%') body = print("%.*f", p, x * 100) + "%";
            else if (type == 'e') body = print("%.*e", p, x);
            else if (type == 'E') body = print("%.*E", p, x);
            else if (type == 'g') body = print("%.*g", p, x);
            else if (type == 'G') body = print("%.*G", p, x);
            else if (precision < 0) body = Value::Real(x).show();
            else {                                    // دقة دون نوع
                p = max(precision, 1);
                string e = print("%.*e", p - 1, x);
                int exponent = atoi(e.c_str() + e.find('e') + 1);
                bool science = exponent < -4 || exponent >= p - 1;
                string m = science ? e.substr(0, e.find('e')) : print("%.*f", p - 1 - exponent, x);
                if (m.find('.') != string::npos) {
                    while (m.back() == '0') m.pop_back();
                    if (m.back() == '.') m.pop_back();
                }
                if (science) m += e.substr(e.find('e'));
                else if (m.find('.') == string::npos) m += ".0";
                body = m;
            }
        }
    }
    string rest;
    if (group) {                                      // فواصل الآلاف
        size_t end = 0;
        while (end < body.size() && isxdigit((unsigned char)body[end]) && (type == 'x' || type == 'X' || isdigit((unsigned char)body[end]))) end++;
        rest = body.substr(end);
        string digits = body.substr(0, end);
        size_t step = type && strchr("xXbo", type) ? 4 : 3;
        auto grouped = [&]() {
            string r = digits;
            for (long long k = (long long)r.size() - (long long)step; k > 0; k -= step) r.insert((size_t)k, 1, group);
            return r;
        };
        if (!text && fill == "0" && align == '=')
            while ((int)(head.size() + grouped().size() + rest.size()) < width) digits.insert(digits.begin(), '0');
        body = grouped() + rest;
    }
    if (!align) align = text ? '<' : '>';
    long long length = (long long)(head.size() + characters(body).size());
    long long pad = max(0LL, width - length);
    auto filled = [&](long long count) { string r; while (count-- > 0) r += fill; return r; };
    if (align == '<') return head + body + filled(pad);
    if (align == '=') return head + filled(pad) + body;
    if (align == '^') return filled(pad / 2) + head + body + filled(pad - pad / 2);
    return filled(pad) + head + body;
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
        {"invalid format: {}", "تنسيق غير صالح: {}"},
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
        {"cannot find module {}, run: pristern install {}", "الوحدة غير موجودة: {}، نزلها بـ: pristern install {}"},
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

