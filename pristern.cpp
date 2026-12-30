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
#include <cstring>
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

#include "p_values.hpp"
#include "p_parser.hpp"
#include "p_runtime.hpp"
#include "p_images.hpp"
#include "p_system.hpp"
#include "p_exec.hpp"
#include "p_tools.hpp"

int main(int argc, char* argv[]) {
    programPath = argv[0];
    string line;
#ifdef _WIN32
    system("chcp 65001 >nul");
#endif
    bool app = false;                       // برنامج نوافذ يشغله PristernApp.exe
#ifdef _WIN32
    const wchar_t* packed = _wgetenv(L"PRISTERN_BUNDLE");
#else
    const char* packed = getenv("PRISTERN_BUNDLE");
#endif
    if (packed && readBundle(filesystem::path(packed), bundle)) {
        istringstream source(bundle.at("__main__"));
        execute(loadLines(source, ""));
        cout << "\x1eready\t0" << endl;
        app = true;
        argc = 1;
    } else if (readBundle(selfPath(), bundle)) {      // هذا الملف برنامج مبني
        istringstream source(bundle.at("__main__"));
        execute(loadLines(source, ""));
#ifdef _WIN32
        unsigned long ids[2];                // فتح بنقرة مزدوجة: أبق النافذة حتى يقرأ المستخدم
        if (GetConsoleProcessList(ids, 2) == 1 && _isatty(_fileno(stdin))) {
            cout << "\nPress Enter to close..." << flush;
            getline(cin, line);
        }
#endif
        return 0;
    }
    if (argc > 1 && string(argv[1]) == "build") return buildProgram(argc, argv);
    if (argc > 1) {
        string command = argv[1];
        if (command == "install" || command == "list" || command == "update" || command == "remove")
            return packageCommand(argc, argv);
    }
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
    if (!app) cout << "Pristern 2.5  (type exit to quit)" << endl;
    bool prompt = true;
    while (true) {
        if (prompt && !app) cout << ">>> " << flush;
        prompt = true;
        if (!getline(cin, line) || line == "exit") break;
        if (!line.empty() && line[0] == '\x1e') {       // حدث من الواجهة
            guiEvent(line);
            prompt = false;
            continue;
        }
        if (app) continue;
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
