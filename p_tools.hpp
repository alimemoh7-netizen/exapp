// جزء من مفسر Pristern، يُضمّن من pristern.cpp
// الملف المدمج: [اسم\n طول\n نص]... ثم 8 بايت للطول ثم العلامة
bool readBundle(const filesystem::path& path, map<string, string>& out) {
    ifstream file(path, ios::binary);
    if (!file) return false;
    file.seekg(0, ios::end);
    long long size = (long long)file.tellg();
    if (size < 16) return false;
    char tail[16];
    file.seekg(size - 16);
    file.read(tail, 16);
    if (!file || string(tail + 8, 8) != packMark) return false;
    unsigned long long length = 0;
    for (int k = 7; k >= 0; k--) length = length * 256 + (unsigned char)tail[k];
    if (length > (unsigned long long)(size - 16) || length > 20000000) return false;
    string data((size_t)length, '\0');
    file.seekg(size - 16 - (long long)length);
    file.read(&data[0], (streamsize)length);
    if (!file) return false;
    for (size_t at = 0; at < data.size();) {
        size_t first = data.find('\n', at), second = first == string::npos ? first : data.find('\n', first + 1);
        if (second == string::npos) return false;
        size_t count = strtoull(data.c_str() + first + 1, nullptr, 10);
        if (count > data.size() - second - 1) return false;
        out[data.substr(at, first - at)] = data.substr(second + 1, count);
        at = second + 1 + count;
    }
    return out.count("__main__") > 0;
}

// أسماء الوحدات المستوردة في نص برنامج
vector<string> importsOf(const string& source) {
    vector<string> names;
    istringstream lines(source);
    string line;
    while (getline(lines, line)) {
        istringstream words(line);
        string word, name;
        if (words >> word && word == "import" && words >> name) {
            size_t end = 0;
            while (end < name.size() && (isalnum((unsigned char)name[end]) || name[end] == '_')) end++;
            if (end) names.push_back(name.substr(0, end));
        }
    }
    return names;
}

int buildProgram(int argc, char* argv[]) {
    bool ar = arabic();
    auto say = [ar](const string& arabicText, const string& english) { cout << (ar ? arabicText : english) << endl; };
    string input, output, mode;
    for (int k = 2; k < argc; k++) {
        string a = argv[k];
        if (a == "-o" && k + 1 < argc) output = argv[++k];
        else if (a == "--window") mode = "window";
        else if (a == "--console") mode = "console";
        else if (input.empty() && a[0] != '-') input = a;
        else { say("خطأ: خيار غير معروف " + a, "Error: unknown option " + a); return 1; }
    }
    if (input.empty()) {
        say("الاستعمال: pristern build program.ptn [-o name.exe] [--window | --console]",
            "Usage: pristern build program.ptn [-o name.exe] [--window | --console]");
        return 1;
    }
    filesystem::path source(input), folder = source.parent_path();
    auto read = [](const filesystem::path& p, string& text) {
        ifstream file(p, ios::binary);
        if (!file) return false;
        text.assign(istreambuf_iterator<char>(file), istreambuf_iterator<char>());
        if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
        return true;
    };
    vector<pair<string, string>> parts(1, {"__main__", ""});
    if (!read(source, parts[0].second)) { say("خطأ: تعذر فتح الملف " + input, "Error: cannot open " + input); return 1; }
    set<string> seen;
    bool windows = false, plots = false, shows = false;
    static const set<string> windowed = {"tkinter", "tekinter", "game", "turtle", "pyqt", "kivy", "kive", "android", "plot"};
    for (size_t n = 0; n < parts.size(); n++) {             // تضاف الوحدات أثناء المرور
        const string text = parts[n].second;
        if (text.find("show(") != string::npos) shows = true;
        for (const string& name : importsOf(text)) {
            if (!seen.insert(name).second) continue;
            if (name == "matplotlib") plots = true;
            string module;
            filesystem::path found = findModule(name, folder);
            if (!found.empty() && read(found, module)) parts.push_back({name, module});
            else if (windowed.count(name)) windows = true;
            else if (!nativeNames.count(name)) {
                say("خطأ: المكتبة غير موجودة: " + name + " (pristern install " + name + ")",
                    "Error: missing library " + name + " (pristern install " + name + ")");
                return 1;
            }
        }
    }
    for (const auto& part : parts) {                        // لا نبني برنامجا فيه خطأ كتابة
        istringstream text(part.second);
        try {
            parseProgram(loadLines(text, part.first == "__main__" ? "" : part.first));
        } catch (const exception& e) {
            string name = part.first == "__main__" ? input : part.first + ".ptn";
            say("خطأ في " + name + " السطر " + to_string(currentLine) + ": " + messageOf(e),
                "Error in " + name + " line " + to_string(currentLine) + ": " + messageOf(e));
            return 1;
        }
    }
    if (mode.empty()) mode = windows || (plots && shows) ? "window" : "console";
    filesystem::path self = selfPath(), stub = self;
    if (mode == "window") {
        stub = self.parent_path() / "PristernApp.exe";
        if (!filesystem::exists(stub)) {
            say("خطأ: برامج النوافذ تحتاج PristernApp.exe بجانب pristern.exe (يأتي مع المثبت)",
                "Error: window programs need PristernApp.exe next to pristern.exe (the installer includes it)");
            return 1;
        }
    }
    filesystem::path target = output.empty() ? filesystem::path(source).replace_extension(
#ifdef _WIN32
        ".exe"
#else
        mode == "window" ? ".exe" : ""
#endif
        ) : filesystem::path(output);
    error_code failed;
    if (target == source || filesystem::equivalent(target, source, failed) ||
        filesystem::equivalent(target, stub, failed) || filesystem::equivalent(target, self, failed)) {
        say("خطأ: اختر اسما آخر للملف الناتج", "Error: choose another name for the output file");
        return 1;
    }
    string program;
    if (!read(stub, program)) { say("خطأ: تعذر قراءة المفسر", "Error: cannot read the interpreter"); return 1; }
    ifstream raw(stub, ios::binary);                        // الملف كما هو بايتا ببايت
    program.assign(istreambuf_iterator<char>(raw), istreambuf_iterator<char>());
    string data;
    for (const auto& part : parts) data += part.first + "\n" + to_string(part.second.size()) + "\n" + part.second;
    unsigned long long length = data.size();
    for (int k = 0; k < 8; k++) data += (char)((length >> (8 * k)) & 255);
    data += packMark;
    ofstream out(target, ios::binary | ios::trunc);
    out << program << data;
    out.close();
    if (!out) { say("خطأ: تعذر كتابة " + target.u8string(), "Error: cannot write " + target.u8string()); return 1; }
#ifndef _WIN32
    filesystem::permissions(target, filesystem::perms::owner_exec | filesystem::perms::group_exec,
                            filesystem::perm_options::add, failed);
#endif
    say("تم: " + target.u8string() + (mode == "window" ? "  (برنامج نوافذ)" : "  (برنامج طرفية)"),
        "Built: " + target.u8string() + (mode == "window" ? "  (window program)" : "  (console program)"));
    return 0;
}

// ينزل ملفا من مستودع المكتبات بأداة curl
int fetch(const string& file, const filesystem::path& target, const string& base) {
#ifdef _WIN32
    string command = "curl.exe";
    wstring line = L"curl.exe -fsSL --connect-timeout 15 --max-time 60 --max-filesize 5000000 -o \"" + target.wstring() + L"\" \"";
    string url = base + file;
    line += wstring(url.begin(), url.end()) + L"\"";
    return _wsystem(line.c_str());
#else
    string line = "curl -fsSL --connect-timeout 15 --max-time 60 --max-filesize 5000000 -o \"" + target.string() + "\" \"" + base + file + "\" 2>/dev/null";
    int status = system(line.c_str());
    return status == -1 ? -1 : (status >> 8 ? status >> 8 : status);
#endif
}

// ثلاث محاولات عند انقطاع الاتصال. الرمز 22 رد HTTP (اسم خاطئ) فلا يعاد
bool download(const string& file, const filesystem::path& target, const string& base) {
    for (int attempt = 1; ; attempt++) {
        int status = fetch(file, target, base);
        if (status == 0) return true;
        if (status == 22 || attempt == 3) return false;
        cout << (arabic() ? "انقطع الاتصال، إعادة المحاولة " : "Connection failed, retrying ") << attempt + 1 << "/3" << endl;
        this_thread::sleep_for(chrono::seconds(2 * attempt));
    }
}

int packageCommand(int argc, char* argv[]) {
    bool ar = arabic();
    auto say = [ar](const string& arabicText, const string& english) { cout << (ar ? arabicText : english) << endl; };
    string command = argv[1];
    vector<string> names(argv + 2, argv + argc);
    for (const string& n : names)
        if (n.empty() || n.size() > 50 || !all_of(n.begin(), n.end(), [](char c) { return isalnum((unsigned char)c) || c == '_'; })) {
            say("خطأ: اسم مكتبة غير صالح: " + n, "Error: invalid library name: " + n);
            return 1;
        }
    filesystem::path folder = userLibs();
    if (folder.empty()) { say("خطأ: لا يعرف مجلد المستخدم", "Error: the user folder is unknown"); return 1; }
    error_code failed;
    auto installed = [&]() {                       // الأسماء المنزلة والمرفقة
        map<string, filesystem::path> all;
        for (const filesystem::path& dir : {envPath("PRISTERN_LIBS"), folder, selfPath().parent_path() / "libs"}) {
            if (dir.empty()) continue;
            error_code missing;
            for (filesystem::directory_iterator it(dir, missing), end; !missing && it != end; it.increment(missing))
                if (it->path().extension() == ".ptn") all.insert({it->path().stem().u8string(), it->path()});
        }
        return all;
    };
    if (command == "list") {
        for (const auto& lib : installed())
            say(lib.first + "  (" + (lib.second.parent_path() == folder ? "منزلة" : "مرفقة") + ")",
                lib.first + "  (" + (lib.second.parent_path() == folder ? "downloaded" : "bundled") + ")");
        return 0;
    }
    if (command == "remove") {
        if (names.empty()) { say("الاستعمال: pristern remove name", "Usage: pristern remove name"); return 1; }
        int status = 0;
        for (const string& n : names) {
            if (filesystem::remove(folder / (n + ".ptn"), failed)) say("حذفت: " + n, "Removed: " + n);
            else { say("خطأ: " + n + " ليست من المكتبات المنزلة", "Error: " + n + " is not a downloaded library"); status = 1; }
        }
        return status;
    }
    if (command == "install" && names.empty()) { say("الاستعمال: pristern install name", "Usage: pristern install name"); return 1; }
    if (command == "update" && names.empty())
        for (const auto& lib : installed()) names.push_back(lib.first);
    const char* custom = getenv("PRISTERN_REPO");
    string base = custom ? custom : "https://raw.githubusercontent.com/alimemoh7-netizen/pristern-libs/main/";
    if (base.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/._-") != string::npos) {
        say("خطأ: عنوان المستودع غير صالح", "Error: invalid repository address");
        return 1;
    }
    if (base.empty() || base.back() != '/') base += '/';
    filesystem::create_directories(folder, failed);
    set<string> done;
    int status = 0;
    for (size_t k = 0; k < names.size(); k++) {     // تضاف المكتبات المطلوبة أثناء المرور
        string name = names[k];
        if (!done.insert(name).second) continue;
        if (nativeNames.count(name)) { say(name + ": جزء من اللغة", name + ": built into the language"); continue; }
        filesystem::path part = folder / (name + ".part"), target = folder / (name + ".ptn");
        bool good = download(name + ".ptn", part, base);
        string text;
        if (good) {
            ifstream file(part, ios::binary);
            text.assign(istreambuf_iterator<char>(file), istreambuf_iterator<char>());
            try {                                   // ملف تالف لا يحل محل القديم
                istringstream source(text);
                parseProgram(loadLines(source, name));
            } catch (const exception&) { good = false; }
        }
        if (good) {
            filesystem::remove(target, failed);
            filesystem::rename(part, target, failed);
            good = !failed;
        }
        if (!good) {
            filesystem::remove(part, failed);
            say("خطأ: تعذر تنزيل " + name + " (تأكد من الاسم والإنترنت)", "Error: cannot download " + name + " (check the name and the internet)");
            status = 1;
            continue;
        }
        say("تم: " + name, "Installed: " + name);
        for (const string& needed : importsOf(text))
            if (!nativeNames.count(needed) && findModule(needed).empty()) names.push_back(needed);
    }
    return status;
}

