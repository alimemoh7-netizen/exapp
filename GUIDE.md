<img src="brand/mark.png" width="96" alt="Pristern">

# دليل لغة Pristern 2.5

Pristern («النجم الأول») لغة تعليمية صغيرة بأسلوب يشبه Python. امتداد ملفاتها `.ptn`.

## التثبيت على Windows
شغّل `PristernSetup.exe`. يثبّت المفسر وPristernIDLE للمستخدم الحالي دون صلاحيات المدير، ويضيف `pristern` إلى PATH، ويربط ملفات `.ptn`. للحذف: من «التطبيقات المثبتة» في إعدادات Windows.

## صنع تطبيقاتك

### ملف EXE لـ Windows
```
pristern build game.ptn                  # ينتج game.exe
pristern build game.ptn -o MyGame.exe
```

- يعمل الملف الناتج على أي Windows دون تثبيت اللغة، ومعه الوحدات التي تستوردها.
- برامج الواجهات (`tkinter game turtle pyqt kivy`) تبنى نوافذ تلقائيًا، وتحتاج `PristernApp.exe` بجانب `pristern.exe`.
- ملفات البيانات التي يقرؤها برنامجك لا تدمج، فانسخها بجانب الملف الناتج.
- الكود يبقى مقروءًا داخل ملف EXE، فلا تضع فيه كلمات سر.

### ملف APK لـ Android
يبنى على GitHub لا على جهازك. ضع برنامجك باسم `app.ptn` في مستودع فيه `Pristern_android.zip` و`build.yml`، واكتب في أوله:

```
# app-name: My Game
# app-id: com.yourname.mygame
```

ولأيقونة خاصة أضف `icon.png`. نزّل **Pristern-apk** من Actions بعد البناء.

## المكتبات ومدير الحزم

المكتبات ملفات `.ptn` منفصلة. يأتي بها المثبّت فتعمل دون إنترنت.

```
pristern list                 # المكتبات الموجودة
pristern install pandas       # تنزيل مكتبة وما تحتاج إليه
pristern update               # تحديث الكل
pristern remove pandas        # حذف النسخة المنزلة
```

تنزل من مستودع `alimemoh7-netizen/pristern-libs` على GitHub إلى `%LOCALAPPDATA%\Pristern\libs`. ترتيب البحث: مجلد برنامجك، ثم `pristern_libs`، ثم المنزلة، ثم المرفقة مع اللغة. لمستودع آخر: `set PRISTERN_REPO=...`.

المتصفح وAndroid يبقيان بمكتباتهما المدمجة، ولا يعمل فيهما `install`. أما VS Code فيستعمل مكتبات اللغة المثبتة.

### مكتبات إضافية

| المكتبة | أهم ما فيها |
|---|---|
| collections | `Counter deque Stack Queue DefaultDict` |
| heapq / bisect | `heappush heappop heapify` / `bisect_left insort` |
| itertools / functools | `chain groupby zip_longest` / `reduce partial1 Memo` |
| copy | `copy deepcopy` |
| string / textwrap | `ascii_letters substitute` / `wrap fill dedent shorten` |
| fractions | `Fraction(1, 2).add(Fraction(1, 3)).text()` |
| calendar / colorsys | `month isleap cal_weekday` / `rgb_to_hsv` |
| html / urllib | `escape unescape` / `urlparse parse_qs` |
| logging | `basicConfig log_info log_error` |
| unittest | `test assert_equal summary` |
| uuid / pprint | `uuid4` / `pprint` |

## توسعات البيانات والرسم والواجهات

```ptn
import matplotlib
let fig, axes = subplots(1, 2)
axes[0].plot([1, 2, 3], [1, 4, 9])
axes[1].bar(["a", "b"], [3, 5])
axes[1].set_title("bars")
fig.savefig("two.svg")
```

- `csv`: `csv_dicts write_csv write_dicts`. و`database`: `db_update db_get db_count db_sort db_where`.
- `matplotlib`: `subplots` و`hlines vlines stackplot`.

`tkwidgets` (عناصر إضافية) و`gamekit` (كائنات وتصادم وأزرار للعبة):

```ptn
import tkwidgets
let w = Window("settings")
let sound_on = Checkbutton(w, "sound")
let level = Spinbox(w, 1, 10)
let color = RadioGroup(w, ["red", "blue"])
```

العناصر مبنية من الأزرار والنصوص، فشكلها ليس كعناصر Windows الأصلية.

## عناصر pyqt و kivy الإضافية

كل عنصر يضاف عبر خاصية `widget`.

```ptn
import qtwidgets
let app = QApplication([])
let win = QWidget()
let layout = QVBoxLayout()
let news = QCheckBox("news")
let level = QSlider(0, 100, 10)
layout.addWidget(news.widget)
layout.addWidget(level.widget)
win.setLayout(layout)
win.show()
app.exec()
```

```ptn
import kivywidgets
let root = BoxLayout("vertical")
let sound_on = Switch()
let volume = Slider(0, 10, 5)
root.add_widget(sound_on.widget)
root.add_widget(volume.widget)
App().run(root)
```

- `qtwidgets`: `QCheckBox QComboBox QRadioGroup QSpinBox QSlider QProgressBar QListWidget QGridLayout QMessageBox`.
- `kivywidgets`: `CheckBox Switch ToggleButton Spinner Slider ProgressBar ListView GridLayout Popup`.
- للربط: `x.connect(f)` في qt، و`x.bind(f)` في kivy.
- العناصر مبنية من الأزرار والنصوص، فشكلها ليس كالمكتبات الأصلية.

## التشغيل
- الكمبيوتر: `pristern.exe file.ptn`، أو `pristern.exe -c "ptprint(1)"`، أو `-i` للوضع التفاعلي، أو `--version`.
- النوافذ: افتح الملف في PristernIDLE واضغط F5.
- المتصفح: `pristern.html`. وفي VS Code: ثبّت `pristern.vsix` واضغط F5. الإضافة تتطلب أن تكون اللغة مثبتة على الجهاز (تجدها في PATH أو مجلد المثبّت، أو حدد `pristern.interpreterPath`)، ودونها لا تشغّل ولا تكشف الأخطاء، ويبقى التلوين فقط. التشغيل (F5) يكون دائمًا باللغة المثبتة: البرامج النصية في الطرفية، وبرامج النوافذ عبر `PristernApp.exe`. ورسائل الخطأ في الطرفية بالإنجليزية.

## الأساسيات
`let` تعرّف متغيرًا جديدًا، والتغيير بعدها دون `let`. التعليق يبدأ بـ `#`، والكتل بالمسافات البادئة.

```ptn
let x = 1
x = 2
x += 5        # و -= *= /= //= %= **=
x++           # و x--
ptprint("x =", x)
ptprint(7 / 2, 7 // 2, 2 ** 10)   # 3.5 3 1024
```

الإدخال: `let name = input("اسمك: ")`، ويعيد نصًا، فحوّله بـ `int()` أو `float()` عند الحاجة.

## الشرط والحلقات
الشرط بين قوسين دائمًا.

```ptn
let n = 7
if (n > 10):
    ptprint("big")
elif (n > 5 and n != 6):
    ptprint("mid")
else:
    ptprint("small")

while (n > 0):
    n -= 3

for (let i = 0, i < 5, i++):
    if (i == 1):
        continue
    if (i == 3):
        break
    ptprint(i)

for item in [1, 2, 3]:
    ptprint(item)
```

المنطق: `True` `False` `and` `or` `not` `in` `not in`.

## الدوال
```ptn
def power(a, b=2):
    return a ** b
ptprint(power(3), power(2, 5))
```

## الأصناف والوراثة
دالة البناء اسمها `init`.

```ptn
class Animal:
    def init(self, name):
        self.name = name
    def hello(self):
        return "I am " + self.name

class Dog(Animal):
    def init(self, name):
        super().init(name)

ptprint(Dog("Rex").hello())
```

## الأخطاء
```ptn
try:
    ptprint(1 / 0)
except as e:
    ptprint(e)
```

`error("رسالة")` تطلق خطأً من برنامجك.

## النصوص
```ptn
let price = 3.14159
ptprint(f"price = {price:.2f}")
let s = "a-b-c"
ptprint(s.split("-"), s.upper(), s.lower(), s.replace("-", "+"))
ptprint(len(s), s[0], str(5) + "!")
```

## القوائم والقواميس
```ptn
let a = [3, 1, 2]
a.append(5)
ptprint(a.pop(), len(a), sum(a), min(a), max(a), 3 in a)
let ages = {"Ali": 20}
ages["Sara"] = 22
ptprint(ages.keys(), ages.values())
```

## دوال مدمجة
`sqrt pow factorial abs floor ceil round log log10 log2 sin cos tan asin acos atan min max sum int float str len random`، والثابتان `pi` و`e`.

## مزايا بأسلوب Python

```ptn
for i in range(2, 11, 3):
    ptprint(i)
let a = [5, 1, 4, 2]
ptprint(a[1:3], a[::-1])
a.sort(reverse=True)
a.remove(4)
a.insert(0, 9)
ptprint(a)
ptprint("  hi  ".strip(), "hello".find("l"), "-".join(["a", "b"]))
```

```ptn
let point = (3, 4)          # صف لا يتغير
let x, y = point
x, y = y, x
ptprint(point, x, y)
let ages = {"Ali": 20}
for name, age in ages.items():
    ptprint(name, age)

def box(width, height=2, mark="#"):
    return f"{mark} {width}x{height}"
ptprint(box(5, mark="*"))
ptprint("big" if x > 3 else "small")
```

```ptn
def double(n):
    return n * 2
let h = double
let add = lambda a, b: a + b
ptprint(h(4), add(1, 2))
ptprint([n * n for n in range(6) if n % 2 == 0])
let words = ["ccc", "a", "bb"]
words.sort(key=len)
ptprint(words)
```

```ptn
try:
    raise "bad value"
except as e:
    ptprint(e)
finally:
    ptprint("done")

let text = """first line
second line"""
ptprint(text)

with open("log.txt", "w") as f:
    f.write("one\ntwo\n")
with open("log.txt") as f:
    for line in f:
        ptprint(line)
```

```ptn
let total = 0
def add_one():
    global total
    total += 1
add_one()
ptprint(total)
```

`global` اختيارية: الإسناد دون `let` داخل الدالة يغيّر المتغير العام أصلًا.

ما يختلف عن Python:
- `range` تعطي قائمة حدها 100000 عنصر، لكن `for x in range(...)` لا يتقيد بهذا الحد.
- القراءة سطرًا بسطر `for line in f` تحذف نهاية السطر.
- `lambda` داخل دالة تنسخ المتغيرات المحلية لحظة إنشائها.
- الأعداد الصحيحة حدها 9000000000000000000 في كل النسخ.
- المتصفح وVS Code يوقفان البرنامج بعد 200000 خطوة.

## الصدق والمقارنة والتنسيق (مثل Python)
- القيمة الفارغة خطأ: `0` و`""` و`[]` و`{}` و`none`. و`and`/`or` تعيدان القيمة نفسها: `name or "guest"`.
- `==` و`!=` بين نوعين مختلفين تعطيان `False`/`True`. و`<` `>` تقارن القوائم والصفوف عنصرًا عنصرًا.
- داخل النص: `\n \t \r \\ \" \'`. والأعداد بصيغة `1e3`.
- `bool()` و`max`/`min` للنصوص والقوائم، و`ptprint` تعمل داخل `lambda`.
- تنسيق f-string: `{x:8.2f}` `{n:,}` `{n:05}` `{name:<10}` `{p:.1%}`.

## تغيير مقطع وتكرار

```ptn
let a = [1, 2, 3, 4]
a[1:3] = [9, 9, 9]
ptprint(a, "ab" * 3, [0] * 4)
```

## رسائل الأخطاء
بالعربية في المتصفح وVS Code وAndroid وPristernIDLE. أما `pristern.exe` في نافذة cmd فبالإنجليزية لأنها لا ترسم العربية جيدًا. لفرض لغة: `set PRISTERN_LANG=ar` أو `en`.

## فتح ملفات .ptn في Windows
ضع `register_ptn.bat` بجانب `PristernIDLE.exe` وشغّله مرة واحدة، فتظهر أيقونة Pristern على الملفات وتفتح بنقرة مزدوجة. للإلغاء: `unregister_ptn.bat`.

## دوال ونصوص وقوائم إضافية

```ptn
for i, x in enumerate(["a", "b"], 1):
    ptprint(i, x)
for n, c in zip([1, 2], "xy"):
    ptprint(n, c)
ptprint(map(abs, [-1, -2]), filter(lambda x: x > 1, [1, 2, 3]))
ptprint("hello".startswith("he"), "hello".endswith("lo"), "aaa".count("a"), "42".isdigit())
let a = [3, 1, 2, 1]
ptprint(a.index(2), a.count(1))
a.reverse()
ptprint(a)
```

`map` و`filter` و`zip` و`enumerate` تعيد قوائم.

## statistics و datetime

```ptn
import statistics
import datetime
ptprint(mean([1, 2, 3]), median([1, 2, 9]), mode([1, 1, 2]), stdev([1, 2, 3]))
ptprint(add_days("2026-12-31", 1), days_between("2026-01-01", "2026-03-01"))
ptprint(day_name("2026-12-27"), make_date(2026, 5, 1), date_parts("2026-05-01"))
```

## os

```ptn
import os
writefile("note.txt", "hi")
ptprint(path_exists("note.txt"), file_size("note.txt"), path_join("dir", "file"))
rename_file("note.txt", "old.txt")
ptprint(listdir("."))
remove_file("old.txt")
```

`listdir mkdir remove_file rename_file path_exists is_dir file_size getcwd path_join`. الحذف نهائي، وللملف أو المجلد الفارغ. في المتصفح مجلد واحد و`mkdir` لا تعمل.

## re

```ptn
import re
ptprint(re_test("\d+", "ab12"), re_find("(\w+)@(\w+)", "me@site"))
ptprint(re_findall("\d+", "a1b22"), re_split("[,;]", "a,b;c"), re_sub("(\w+) (\w+)", "\2 \1", "hello world"))
```

النص حده 10000 حرف. الأنماط المتداخلة مثل `(a+)+$` قد توقف البرنامج عن الاستجابة.

## sqlite (مجموعة صغيرة من SQL)

```ptn
import sqlite
let db = sql_open("school.json")
sql(db, "CREATE TABLE IF NOT EXISTS s (name TEXT, age INTEGER)")
let added = sql(db, "INSERT INTO s VALUES (?, ?)", ["Ali", 20])
ptprint(sql(db, "SELECT name FROM s WHERE age > 18 ORDER BY age DESC LIMIT 5"))
```

ليست SQLite الحقيقية، والبيانات تحفظ في ملف JSON. ويدعم أيضًا `JOIN` و`LEFT JOIN` والأقواس و`NOT LIKE IN BETWEEN IS NULL` و`DISTINCT` و`GROUP BY` و`SUM AVG MIN MAX` و`OFFSET`. المدعوم: `CREATE TABLE` و`DROP TABLE` و`INSERT` و`SELECT` (مع `COUNT(*)`) و`UPDATE` و`DELETE` مع `WHERE` و`AND` و`OR`. لا توجد `HAVING` ولا استعلامات فرعية ولا قيود على الأعمدة.

## إرسال البيانات
`http_post(url, text)` من مكتبة `requests`، على الكمبيوتر فقط.

## numpy (مكتوبة بلغة Pristern)

المصفوفة قائمة متداخلة، والعمليات بالدوال لا بالرموز: `np_add(a, b)` بدل `a + b`.

```ptn
import numpy
let a = np_reshape(np_arange(1, 7), [2, 3])
ptprint(a, np_shape(a), np_transpose(a))
ptprint(np_add(a, 10), np_multiply(a, [1, 0, 1]), np_greater(a, 2))
ptprint(np_sum(a), np_mean(a, 0), np_max(a, 1), np_argmax(a))
ptprint(np_dot(a, np_transpose(a)), np_det([[2, 1], [1, 3]]))
ptprint(np_solve([[2, 1], [1, 3]], [3, 5]), np_where(np_greater(a, 2), a, 0))
```

الدوال: الإنشاء (`zeros ones full eye arange linspace diag`)، والشكل (`reshape transpose concatenate stack vstack hstack flip tile`)، والحساب عنصرًا بعنصر مع broadcasting، والإحصاء مع `axis` (`sum mean std median percentile argmax cumsum`)، والترتيب (`sort argsort unique`)، والجبر الخطي (`dot det inv solve norm matrix_rank`). كلها تبدأ بـ `np_`.

ليست numpy كاملة: لا `dtype` ولا أعداد مركبة كنوع مستقل، وأبعاد بعض الدوال محدودة، وهي أبطأ بكثير من الأصلية.

### عشوائي و fft وغيرها

```ptn
import numpy
np_random_seed(5)
ptprint(np_random_randint(1, 7, [2, 3]), np_random_choice([1, 2, 3], 2))
ptprint(np_fft_abs(np_fft([1, 0, 1, 0])))
ptprint(np_histogram([1, 2, 2, 5], 2), np_polyfit([0, 1, 2], [1, 3, 5], 1))
```

الأعداد المركبة أزواج `[حقيقي, تخيلي]`. والأرقام العشوائية لا تطابق أرقام numpy.

## pandas (مكتوبة بلغة Pristern)

```ptn
import pandas
let df = DataFrame({"name": ["Ali", "Sara", "Omar"], "city": ["B", "A", "B"], "age": [30, 25, 41]})
df.show()
ptprint(df.col("age").mean(), df.shape())
df.where(df.col("age").gt(26)).sort_values("age", False).show()
df.groupby("city").agg({"age": ["mean", "max"]}).show()
let zones = DataFrame({"city": ["A", "B"], "zone": ["north", "south"]})
df.merge(zones, "city", "left").show()
df.assign("next", lambda r: r["age"] + 1).show()
df.describe().show()
df.to_csv("people.csv")
pd_frame_csv("people.csv").head(2).show()
```

- العمود `df.col("age")` بدل `df["age"]`، والمقارنات `gt lt ge le eq`، والحساب `add sub mul div`.
- التصفية `df.where(...)`، والقيمة الناقصة هي النص الفارغ `""` وتظهر `NaN`.
- فيها أيضًا `pivot_table melt drop_duplicates fillna dropna value_counts corr pd_concat`.
- ليست pandas كاملة: لا فهارس (index) ولا تواريخ كنوع ولا قراءة Excel.
- المتصفح يوقف البرامج على البيانات الكبيرة (آلاف الصفوف).

## إضافات pandas

```ptn
import pandas
let df = DataFrame({"name": ["a", "b", "c"], "n": [1, "", 3]})
let ix = df.set_index("name")
ptprint(ix.loc("c", "n"), ix.index())
ix.ffill().show()
ptprint(df.col("n").interpolate().tolist(), df.col("n").rolling(2, 1).mean().tolist())
let d = pd_to_datetime(Series(["2026-12-27"]))
ptprint(d.dt_year().tolist(), d.dt_day_name().tolist())
ptprint(pd_cut(df.col("n"), [0, 2, 5], ["low", "high"]).tolist())
ptprint(df.to_markdown())
```

وفيها أيضًا `reset_index sort_index rank pct_change bfill replace astype info to_json pd_read_json pd_get_dummies pd_crosstab pd_concat(.., 1)`. للجمع بين شرطين: `a.both(b)` و`a.either(b)`.

## matplotlib (مكتوبة بلغة Pristern)

```ptn
import matplotlib
plot([1, 2, 3], [1, 4, 9], "r--o", label="squares")
bar([1, 2, 3], [2, 3, 5], label="bars")
title("demo")
xlabel("x")
grid()
legend(loc="upper left")
savefig("demo.svg")
```

- `savefig` يكتب ملف SVG ويعمل في كل النسخ. و`show()` يعرض الرسم في PristernIDLE والمتصفح وAndroid، **ولا يظهر شيء دونها**.
- الأنواع: `plot scatter bar barh hist pie boxplot imshow fill_between step stem errorbar`، مع `subplot` و`axhline axvline text annotate xlim ylim xticks yticks yscale`.
- ليست matplotlib كاملة: لا ثلاثي الأبعاد ولا حفظ PNG ولا واجهة `fig, ax`. وشاشة `show()` لا ترسم الخطوط المتقطعة وحجم خطها ثابت.

## إضافات المكتبات

```ptn
import math
import lists
import text
ptprint(comb(5, 2), isqrt(17), hypot(3, 4), prod([1, 2, 3]))
ptprint(combinations([1, 2, 3], 2), most_common([1, 1, 2]), chunk([1, 2, 3], 2))
ptprint(capwords("ab cd"), zfill("7", 3), is_palindrome("aba"), word_count("a b a"))
```

```ptn
import statistics
import datetime
import random
ptprint(correlation([1, 2, 3], [2, 4, 7]), quantiles([1, 2, 3, 4, 5]))
ptprint(add_months("2026-01-31", 1), format_date("2026-03-05", "%d %B %Y"))
ptprint(uniform(1, 2), sample([1, 2, 3], 2))
```

```ptn
import turtle
color("blue")
circle(50)
square(40)
polygon(6, 30)
ptprint(position(), heading())
```

صور `opencv` (في `pristern.exe` فقط): `cv_flip cv_rotate cv_crop cv_invert cv_brightness cv_threshold`.

```
import opencv
cv_rotate("photo.jpg", "r.jpg", 90)
cv_crop("photo.jpg", "c.png", 0, 0, 100, 80)     # x, y, العرض, الارتفاع
```

بعد البناء شغّل `examples/check_all.ptn` لفحص المكتبات دفعة واحدة.

## الملفات والاستيراد
```ptn
writefile("notes.txt", "one\ntwo")
ptprint(file_exists("notes.txt"))
ptprint(readlines("notes.txt"))
ptprint(readfile("notes.txt"))
```

`import name` يشغّل الملف `name.ptn` من المجلد نفسه.

## المكتبات

```ptn
import math
import lists
import random
import text
ptprint(gcd(12, 18), is_prime(7), average([1, 2, 3]))
ptprint(sorted([3, 1, 2]), unique([1, 1, 2]))
ptprint(randint(1, 6), choice(["a", "b"]))
ptprint(join(["a", "b"], "-"))
```

```ptn
import time
import json
ptprint(today())
ptprint(from_json(to_json({"a": [1, 2]})))
```

| المكتبة | أهم الدوال |
|---|---|
| math | `gcd lcm is_prime average` |
| lists | `sorted reversed unique count index_of` |
| random | `randint choice shuffle` |
| text | `join repeat starts_with` |
| num | `zeros ones arange linspace add subtract multiply scale dot mean std transpose matmul` |
| numpy | `np_sum np_mean np_std np_median np_sort np_dot np_det np_solve np_inverse` |
| csv | `parse_csv read_csv to_csv csv_column` |
| pandas | `pd_read_csv pd_group_sum pd_describe pd_to_csv` |
| database | `db_all db_insert db_find db_delete` |
| json / time | `to_json from_json` / `now today clock sleep` |
| install | `install(path) installed()` |
| sound | `beep` |
| requests | `http_get(url)` (الكمبيوتر فقط، وتحتاج curl) |
| android | `toast vibrate share save_data load_data` |

## الصور: opencv (في pristern.exe فقط)
تقرأ PNG وJPG وBMP. صيغة الحفظ يحددها امتداد الملف الناتج (`.png` أو `.jpg`، وغير ذلك BMP).

```
import opencv
ptprint(cv_size("photo.jpg"))              # [العرض, الارتفاع]
cv_gray("photo.jpg", "gray.png")
cv_blur("photo.jpg", "blur.jpg")
cv_edges("photo.jpg", "edges.png")
cv_resize("photo.jpg", "small.jpg", 200, 150)
```

حدود الصور:
- أقصى بعد 8000 بكسل.
- الأجزاء الشفافة تُدمج مع خلفية بيضاء، وحفظ JPG أو PNG لا يحتفظ بالشفافية ولا ببيانات EXIF.
- لا تُدعم صور CMYK ولا JPG بعمق 12 بت.

## الواجهات والألعاب
`tkinter pyqt kivy game turtle matplotlib` محاكاة مبسطة، وليست المكتبات الأصلية.

```ptn
import tkinter
let w = Window("Demo")
let entry = Entry(w)
def go():
    ptprint(entry.get())
Button(w, "OK", go)
```

```ptn
import turtle
pencolor("red")
for (let i = 0, i < 4, i++):
    forward(100)
    right(90)
```
