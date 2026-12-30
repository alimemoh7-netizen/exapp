// جزء من مفسر Pristern، يُضمّن من pristern.cpp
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

