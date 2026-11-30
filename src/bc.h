// H3: ¿decodifica la GPU las texturas BC igual que una referencia de CPU? Se incluye desde
// main.cpp (--bc). Usa la firma raíz de streaming.h.
#pragma once

constexpr UINT kBcSide    = 2048;  // 512 x 512 bloques
constexpr UINT kBcBlocks  = (kBcSide / 4) * (kBcSide / 4);
constexpr UINT kBcTexels  = kBcSide * kBcSide;

struct BitReader {
    const uint8_t* data;
    unsigned       pos = 0;
    uint32_t Get(unsigned bits) {
        uint32_t v = 0;
        for (unsigned i = 0; i < bits; ++i, ++pos) v |= static_cast<uint32_t>((data[pos / 8] >> (pos % 8)) & 1) << i;
        return v;
    }
};

// ------------------------------------------------------------- BC7 y BC6H

// Subconjunto de cada píxel: bit a 1 = subconjunto 1 (dos subconjuntos).
constexpr uint16_t kPartition2[64] = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8,
    0xFF00, 0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110,
    0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696,
    0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660, 0x0272, 0x04E4, 0x4E40, 0x2720,
    0xC936, 0x936C, 0x39C6, 0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
// Lo mismo con tres subconjuntos: bits del 1 y del 2.
constexpr uint16_t kPartition3a[64] = {
    0x08CC, 0x8CC8, 0xCC80, 0xEC00, 0x3300, 0x00CC, 0xFF00, 0xCCCC, 0x0F00, 0x0FF0, 0x00F0, 0x4444, 0x6666,
    0x2222, 0x136C, 0x008C, 0x36C8, 0x08CE, 0x3330, 0xF000, 0x00EE, 0x8888, 0x22C0, 0x4430, 0x0C22, 0x0344,
    0x6996, 0x9960, 0x0330, 0x0066, 0xC22C, 0x8C00, 0x1300, 0xC400, 0x004C, 0x2222, 0x00F0, 0x2492, 0x2942,
    0xC30C, 0xC03C, 0x00AA, 0xAA00, 0x3030, 0xC0C0, 0x9090, 0xA00A, 0xAAA0, 0x0AAA, 0xE0E0, 0x7070, 0x6660,
    0x0EE0, 0x0770, 0x0666, 0x6600, 0x0066, 0x0CC0, 0x0330, 0x6000, 0x8080, 0x1010, 0x000A, 0x08CE};
constexpr uint16_t kPartition3b[64] = {
    0xF600, 0x7300, 0x3310, 0x00CE, 0xCC00, 0xCC00, 0x00CC, 0x3300, 0xF000, 0xF000, 0xFF00, 0x8888, 0x8888,
    0xCCCC, 0xEC80, 0x7310, 0xC800, 0x3100, 0xCCC0, 0x0CCC, 0xEE00, 0x7700, 0xCC00, 0x3300, 0x00CC, 0xFC88,
    0x0660, 0x6600, 0xC88C, 0xF900, 0x0CC0, 0x7310, 0xEC80, 0x08CE, 0xEC80, 0x4444, 0x0F00, 0x4924, 0x4294,
    0x0C30, 0x03C0, 0xFF00, 0x5500, 0xCCCC, 0x0C0C, 0x6666, 0x0FF0, 0x5550, 0xF000, 0x0E0E, 0x8888, 0x9990,
    0xE00E, 0x8888, 0xF000, 0x9900, 0xFF00, 0xC00C, 0xCCCC, 0x9000, 0x0808, 0xEEEE, 0xFFF0, 0x7310};
// Píxel ancla de cada subconjunto salvo el 0: su índice lleva un bit menos.
constexpr uint8_t kAnchor2[64] = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8,
    8, 2, 2, 15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15,
    15, 2, 2, 15};
constexpr uint8_t kAnchor3a[64] = {
    3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3, 3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8, 5, 15, 15,
    8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15, 3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12,
    3, 3};
constexpr uint8_t kAnchor3b[64] = {
    15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8, 15, 8, 15, 3, 15, 8, 15, 8, 3, 15, 6, 10, 15,
    15, 10, 8, 15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8, 15, 3, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 3, 15, 15, 8};
constexpr int kWeights2[4]  = {0, 21, 43, 64};
constexpr int kWeights3[8]  = {0, 9, 18, 27, 37, 46, 55, 64};
constexpr int kWeights4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

int Weight(unsigned bits, uint32_t index) {
    return bits == 2 ? kWeights2[index] : bits == 3 ? kWeights3[index] : kWeights4[index];
}
int Lerp64(int a, int b, int w) { return (a * (64 - w) + b * w + 32) >> 6; }

unsigned SubsetOf(unsigned subsets, unsigned partition, unsigned texel) {
    if (subsets == 1) return 0;
    if (subsets == 2) return (kPartition2[partition] >> texel) & 1;
    return ((kPartition3a[partition] >> texel) & 1) + 2 * ((kPartition3b[partition] >> texel) & 1);
}
bool IsAnchor(unsigned subsets, unsigned partition, unsigned texel) {
    if (texel == 0) return true;
    if (subsets == 2) return texel == kAnchor2[partition];
    return subsets == 3 && (texel == kAnchor3a[partition] || texel == kAnchor3b[partition]);
}

using Texels = float[16][4];

void DecodeBc7(const uint8_t* block, Texels out) {
    struct Mode { unsigned subsets, partition, rotation, indexSel, color, alpha, pEndpoint, pSubset, index, index2; };
    static constexpr Mode kModes[8] = {{3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0},
                                       {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
                                       {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
                                       {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};
    BitReader r{block};
    unsigned mode = 0;
    while (mode < 8 && r.Get(1) == 0) ++mode;
    std::memset(out, 0, sizeof(Texels));
    if (mode == 8) return;  // reservado: negro transparente
    const Mode& m = kModes[mode];
    const unsigned partition = r.Get(m.partition), rotation = r.Get(m.rotation), indexSel = r.Get(m.indexSel);
    int e[6][4] = {};
    const unsigned ends = m.subsets * 2;
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned i = 0; i < ends; ++i) e[i][c] = static_cast<int>(r.Get(m.color));
    for (unsigned i = 0; i < ends && m.alpha; ++i) e[i][3] = static_cast<int>(r.Get(m.alpha));
    unsigned p[6] = {};
    for (unsigned i = 0; i < ends && m.pEndpoint; ++i) p[i] = r.Get(1);
    for (unsigned i = 0; i < ends && m.pSubset; i += 2) p[i] = p[i + 1] = r.Get(1);
    const unsigned pBits = m.pEndpoint | m.pSubset;
    for (unsigned i = 0; i < ends; ++i)
        for (unsigned c = 0; c < 4; ++c) {
            const unsigned raw = c < 3 ? m.color : m.alpha;
            if (raw == 0) { e[i][c] = 255; continue; }
            const unsigned bits = raw + pBits;
            int v = pBits ? (e[i][c] << 1) | static_cast<int>(p[i]) : e[i][c];
            v <<= 8 - bits;
            e[i][c] = v | (v >> bits);
        }
    uint32_t first[16], second[16] = {};
    for (unsigned t = 0; t < 16; ++t) first[t] = r.Get(m.index - IsAnchor(m.subsets, partition, t));
    for (unsigned t = 0; t < 16 && m.index2; ++t) second[t] = r.Get(m.index2 - (t == 0));
    for (unsigned t = 0; t < 16; ++t) {
        const unsigned s = 2 * SubsetOf(m.subsets, partition, t);
        int wc = Weight(m.index, first[t]), wa = wc;
        if (m.index2) {
            wa = Weight(m.index2, second[t]);
            if (indexSel) std::swap(wc, wa);
        }
        int v[4];
        for (unsigned c = 0; c < 4; ++c) v[c] = Lerp64(e[s][c], e[s + 1][c], c < 3 ? wc : wa);
        if (rotation) std::swap(v[3], v[rotation - 1]);
        for (unsigned c = 0; c < 4; ++c) out[t][c] = static_cast<float>(v[c]) / 255.0f;
    }
}

// Modos de BC6H: bits del extremo 0 y de los demás en R, G y B, y el orden en que se lee cada
// trozo. "g2:4" son los 4 bits bajos de G en el extremo 2; "g2+4", su bit 4.
struct Bc6Mode { unsigned id; unsigned bits[4]; const char* layout; };
constexpr Bc6Mode kBc6Modes[14] = {
    {0, {10, 5, 5, 5},
     "g2+4 b2+4 b3+4 r0:10 g0:10 b0:10 r1:5 g3+4 g2:4 g1:5 b3+0 g3:4 b1:5 b3+1 b2:4 r2:5 b3+2 "
     "r3:5 b3+3"},
    {1, {7, 6, 6, 6},
     "g2+5 g3+4 g3+5 r0:7 b3+0 b3+1 b2+4 g0:7 b2+5 b3+2 g2+4 b0:7 b3+3 b3+5 b3+4 r1:6 g2:4 g1:6 "
     "g3:4 b1:6 b2:4 r2:6 r3:6"},
    {2, {11, 5, 4, 4},
     "r0:10 g0:10 b0:10 r1:5 r0+10 g2:4 g1:4 g0+10 b3+0 g3:4 b1:4 b0+10 b3+1 b2:4 r2:5 b3+2 "
     "r3:5 b3+3"},
    {6, {11, 4, 5, 4},
     "r0:10 g0:10 b0:10 r1:4 r0+10 g3+4 g2:4 g1:5 g0+10 g3:4 b1:4 b0+10 b3+1 b2:4 r2:4 b3+0 "
     "b3+2 r3:4 g2+4 b3+3"},
    {10, {11, 4, 4, 5},
     "r0:10 g0:10 b0:10 r1:4 r0+10 b2+4 g2:4 g1:4 g0+10 b3+0 g3:4 b1:5 b0+10 b2:4 r2:4 b3+1 "
     "b3+2 r3:4 b3+4 b3+3"},
    {14, {9, 5, 5, 5},
     "r0:9 b2+4 g0:9 g2+4 b0:9 b3+4 r1:5 g3+4 g2:4 g1:5 b3+0 g3:4 b1:5 b3+1 b2:4 r2:5 b3+2 r3:5 "
     "b3+3"},
    {18, {8, 6, 5, 5},
     "r0:8 g3+4 b2+4 g0:8 b3+2 g2+4 b0:8 b3+3 b3+4 r1:6 g2:4 g1:5 b3+0 g3:4 b1:5 b3+1 b2:4 r2:6 "
     "r3:6"},
    {22, {8, 5, 6, 5},
     "r0:8 b3+0 b2+4 g0:8 g2+5 g2+4 b0:8 g3+5 b3+4 r1:5 g3+4 g2:4 g1:6 g3:4 b1:5 b3+1 b2:4 r2:5 "
     "b3+2 r3:5 b3+3"},
    {26, {8, 5, 5, 6},
     "r0:8 b3+1 b2+4 g0:8 b2+5 g2+4 b0:8 b3+5 b3+4 r1:5 g3+4 g2:4 g1:5 b3+0 g3:4 b1:6 b2:4 r2:5 "
     "b3+2 r3:5 b3+3"},
    {30, {6, 6, 6, 6},
     "r0:6 g3+4 b3+0 b3+1 b2+4 g0:6 g2+5 b2+5 b3+2 g2+4 b0:6 g3+5 b3+3 b3+5 b3+4 r1:6 g2:4 g1:6 "
     "g3:4 b1:6 b2:4 r2:6 r3:6"},
    {3, {10, 10, 10, 10}, "r0:10 g0:10 b0:10 r1:10 g1:10 b1:10"},
    {7, {11, 9, 9, 9}, "r0:10 g0:10 b0:10 r1:9 r0+10 g1:9 g0+10 b1:9 b0+10"},
    {11, {12, 8, 8, 8},
     "r0:10 g0:10 b0:10 r1:8 r0+11 r0+10 g1:8 g0+11 g0+10 b1:8 b0+11 "
     "b0+10"},
    {15, {16, 4, 4, 4},
     "r0:10 g0:10 b0:10 r1:4 r0+15 r0+14 r0+13 r0+12 r0+11 r0+10 g1:4 g0+15 g0+14 g0+13 g0+12 "
     "g0+11 g0+10 b1:4 b0+15 b0+14 b0+13 b0+12 b0+11 b0+10"},
};

int SignExtend(int v, unsigned bits) { return (v ^ (1 << (bits - 1))) - (1 << (bits - 1)); }

int Bc6Unquantize(int v, unsigned bits, bool isSigned) {
    if (!isSigned) {
        if (bits >= 15 || v == 0) return v;
        return v == (1 << bits) - 1 ? 0xFFFF : ((v << 16) + 0x8000) >> bits;
    }
    if (bits >= 16 || v == 0) return v;
    const int mag = std::abs(v);
    const int u = mag >= (1 << (bits - 1)) - 1 ? 0x7FFF : ((mag << 15) + 0x4000) >> (bits - 1);
    return v < 0 ? -u : u;
}

// El signo se mira después de escalar: un -1 se queda en +0, no en -0.
uint32_t Bc6SignedHalf(int v) {
    const int x = v < 0 ? -((-v * 31) >> 5) : (v * 31) >> 5;
    return x < 0 ? 0x8000u | static_cast<uint32_t>(-x) : static_cast<uint32_t>(x);
}

void DecodeBc6h(const uint8_t* block, bool isSigned, Texels out) {
    BitReader r{block};
    unsigned id = r.Get(2);
    if (id > 1) id |= r.Get(3) << 2;
    const Bc6Mode* m = nullptr;
    for (const auto& k : kBc6Modes)
        if (k.id == id) m = &k;
    for (unsigned t = 0; t < 16; ++t)
        for (unsigned c = 0; c < 4; ++c) out[t][c] = c == 3 ? 1.0f : 0.0f;
    if (!m) return;  // reservado: negro opaco
    const unsigned subsets = (id & 3) == 3 ? 1 : 2, ends = subsets * 2;
    const bool transformed = id != 3 && id != 30;

    int e[4][3] = {};
    for (const char* s = m->layout; *s;) {
        const unsigned c = *s == 'r' ? 0 : *s == 'g' ? 1 : 2, i = static_cast<unsigned>(s[1] - '0');
        const bool run = s[2] == ':';
        unsigned n = 0;
        for (s += 3; *s >= '0' && *s <= '9'; ++s) n = n * 10 + static_cast<unsigned>(*s - '0');
        e[i][c] |= run ? static_cast<int>(r.Get(n)) : static_cast<int>(r.Get(1) << n);
        while (*s == ' ') ++s;
    }
    const unsigned partition = subsets == 2 ? r.Get(5) : 0;
    const unsigned bits = m->bits[0];
    for (unsigned c = 0; c < 3; ++c) {
        if (isSigned) e[0][c] = SignExtend(e[0][c], bits);
        for (unsigned i = 1; i < ends; ++i) {
            if (transformed || isSigned) e[i][c] = SignExtend(e[i][c], m->bits[c + 1]);
            if (transformed) {
                e[i][c] = (e[i][c] + e[0][c]) & ((1 << bits) - 1);
                if (isSigned) e[i][c] = SignExtend(e[i][c], bits);
            }
        }
        for (unsigned i = 0; i < ends; ++i) e[i][c] = Bc6Unquantize(e[i][c], bits, isSigned);
    }
    const unsigned indexBits = subsets == 2 ? 3 : 4;
    for (unsigned t = 0; t < 16; ++t) {
        const int w = Weight(indexBits, r.Get(indexBits - IsAnchor(subsets, partition, t)));
        const unsigned s = 2 * SubsetOf(subsets, partition, t);
        for (unsigned c = 0; c < 3; ++c) {
            const int v = Lerp64(e[s][c], e[s + 1][c], w);
            const uint32_t half = !isSigned ? static_cast<uint32_t>((v * 31) >> 6)
                                            : Bc6SignedHalf(v);
            out[t][c] = HalfToFloat(half);
        }
    }
}

// ------------------------------------------------------------- BC1 a BC5

// La especificación da a BC1-BC5 una tolerancia, y cada fabricante interpola a su manera.
// Nvidia: en color, la fórmula de rgbcx; en alfa, BC4 y BC5, ajustada a una RTX 4070 SUPER.
// Amd: fórmula de rgbcx, solo de color, sin comprobar en una GPU AMD.
enum class Lerp { Ideal, Round8, Nvidia, Amd };

// Valor en unidades de 1/255 de un canal de color: código 0 = a, 1 = b, 2 y 3 = intermedios.
double ColorChannel(Lerp model, bool green, int a, int b, unsigned code, bool four) {
    const int max = green ? 63 : 31;
    auto expand = [&](int v) { return green ? (v << 2) | (v >> 4) : (v << 3) | (v >> 2); };
    if (code == 1 || (code == 3 && four)) std::swap(a, b);
    if (code == 3 && !four) return 0;
    if (model == Lerp::Ideal) {
        const double x = a * 255.0 / max, y = b * 255.0 / max;
        return code < 2 ? x : four ? (2 * x + y) / 3 : (x + y) / 2;
    }
    const int x = expand(a), y = expand(b);
    if (code < 2) return x;
    switch (model) {
        case Lerp::Round8: return four ? (2 * x + y + 1) / 3 : (x + y + 1) / 2;
        case Lerp::Amd:    return four ? (x * 43 + y * 21 + 32) >> 6 : (x + y + 1) >> 1;
        default:
            if (!green) return four ? (2 * a + b) * 22 / 8 : (a + b) * 33 / 8;
            return (256 * x + (y - x) / 4 + 128 + (y - x) * (four ? 80 : 128)) / 256;
    }
}

void DecodeColor(const uint8_t* block, Lerp model, bool bc1, Texels out) {
    BitReader r{block};
    const unsigned c0 = r.Get(16), c1 = r.Get(16);
    const bool four = !bc1 || c0 > c1;
    for (unsigned t = 0; t < 16; ++t) {
        const unsigned code = r.Get(2);
        for (unsigned c = 0; c < 3; ++c) {
            const unsigned shift = c == 0 ? 11 : c == 1 ? 5 : 0, mask = c == 1 ? 63 : 31;
            out[t][c] = static_cast<float>(ColorChannel(model, c == 1, static_cast<int>((c0 >> shift) & mask),
                                                        static_cast<int>((c1 >> shift) & mask), code, four) / 255.0);
        }
        out[t][3] = code == 3 && !four ? 0.0f : 1.0f;
    }
}

// Índices 2 a 7 de la alfa de BC3 en una RTX: peso del extremo b sobre 2048, con 8 bits de salida.
constexpr int kNvAlpha8[8] = {0, 2048, 289, 578, 892, 1156, 1470, 1759};
constexpr int kNvAlpha6[6] = {0, 2048, 385, 770, 1278, 1663};
// Lo mismo en BC4 y BC5: peso de b sobre 256, 16 bits de salida. El byte bajo es el de a o el de b.
constexpr int  kNvWide8[8]     = {0, 256, 36, 72, 112, 144, 184, 220};
constexpr int  kNvWide6[6]     = {0, 256, 48, 96, 160, 208};
constexpr bool kNvWideLowB8[8] = {false, true, false, false, true, false, true, true};
constexpr bool kNvWideLowB6[6] = {false, true, false, false, true, true};

void DecodeAlpha(const uint8_t* block, Lerp model, bool isSigned, bool bc3, unsigned channel, Texels out) {
    BitReader r{block};
    int a = static_cast<int>(r.Get(8)), b = static_cast<int>(r.Get(8));
    if (isSigned) {
        a = std::max(-127, SignExtend(a, 8));
        b = std::max(-127, SignExtend(b, 8));
    }
    const int lo = isSigned ? -127 : 0, hi = isSigned ? 127 : 255;
    auto lowByte = [&](int v) {
        if (!isSigned) return v;
        const int mag = std::abs(v), low = (mag << 1) | (mag >> 6);
        return v < 0 ? -low : low;
    };
    for (unsigned t = 0; t < 16; ++t) {
        const int i = static_cast<int>(r.Get(3));
        double v;
        if (a <= b && i > 5) {
            v = i == 6 ? lo : hi;
        } else if (model == Lerp::Nvidia && bc3) {
            const int w = a > b ? kNvAlpha8[i] : kNvAlpha6[i];
            v = (a * (2048 - w) + b * w + 1024) >> 11;
        } else if (model == Lerp::Nvidia) {
            const int w = a > b ? kNvWide8[i] : kNvWide6[i];
            const bool lowB = a > b ? kNvWideLowB8[i] : kNvWideLowB6[i];
            out[t][channel] = static_cast<float>((a * (256 - w) + b * w + lowByte(lowB ? b : a)) / (isSigned ? 32767.0 : 65535.0));
            continue;
        } else {
            const int n = a > b ? 7 : 5;
            v = i < 2 ? (i == 0 ? a : b) : ((n + 1 - i) * a + (i - 1) * b) / static_cast<double>(n);
            if (model != Lerp::Ideal) v = std::floor(v + 0.5);
        }
        out[t][channel] = static_cast<float>(v / hi);
    }
}

// ---------------------------------------------------------------- prueba

struct BcFormat {
    const char* name;
    DXGI_FORMAT format;
    UINT        blockBytes;
};
constexpr BcFormat kBcFormats[] = {
    {"BC1", DXGI_FORMAT_BC1_UNORM, 8},       {"BC2", DXGI_FORMAT_BC2_UNORM, 16},      {"BC3", DXGI_FORMAT_BC3_UNORM, 16},
    {"BC4 UNORM", DXGI_FORMAT_BC4_UNORM, 8}, {"BC4 SNORM", DXGI_FORMAT_BC4_SNORM, 8}, {"BC5 UNORM", DXGI_FORMAT_BC5_UNORM, 16},
    {"BC5 SNORM", DXGI_FORMAT_BC5_SNORM, 16}, {"BC6H UF16", DXGI_FORMAT_BC6H_UF16, 16}, {"BC6H SF16", DXGI_FORMAT_BC6H_SF16, 16},
    {"BC7", DXGI_FORMAT_BC7_UNORM, 16}};

void DecodeBlock(DXGI_FORMAT format, Lerp model, const uint8_t* block, Texels out) {
    std::memset(out, 0, sizeof(Texels));
    for (unsigned t = 0; t < 16; ++t) out[t][3] = 1.0f;
    switch (format) {
        case DXGI_FORMAT_BC1_UNORM: DecodeColor(block, model, true, out); break;
        case DXGI_FORMAT_BC2_UNORM: {
            DecodeColor(block + 8, model, false, out);
            BitReader r{block};
            for (unsigned t = 0; t < 16; ++t) out[t][3] = static_cast<float>(r.Get(4)) / 15.0f;
            break;
        }
        case DXGI_FORMAT_BC3_UNORM:
            DecodeColor(block + 8, model, false, out);
            DecodeAlpha(block, model, false, true, 3, out);
            break;
        case DXGI_FORMAT_BC4_UNORM: DecodeAlpha(block, model, false, false, 0, out); break;
        case DXGI_FORMAT_BC4_SNORM: DecodeAlpha(block, model, true, false, 0, out); break;
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
            DecodeAlpha(block, model, format == DXGI_FORMAT_BC5_SNORM, false, 0, out);
            DecodeAlpha(block + 8, model, format == DXGI_FORMAT_BC5_SNORM, false, 1, out);
            break;
        case DXGI_FORMAT_BC7_UNORM: DecodeBc7(block, out); break;
        default: DecodeBc6h(block, format == DXGI_FORMAT_BC6H_SF16, out); break;
    }
}

// Bloques al azar, con todos los pares de extremos de BC4 y BC5 y los mismos bloques de cada modo
// de BC6H y BC7.
std::vector<uint8_t> MakeBlocks(const BcFormat& f) {
    std::vector<uint8_t> data(static_cast<size_t>(kBcBlocks) * f.blockBytes);
    auto alphaBlock = [](uint8_t* p, uint32_t pair, uint32_t variant) {
        uint64_t v = pair & 0xFFFF;
        for (uint32_t t = 0; t < 16; ++t) v |= static_cast<uint64_t>((t * (2 * variant + 1) + variant) & 7) << (16 + 3 * t);
        std::memcpy(p, &v, 8);
    };
    for (uint32_t i = 0; i < kBcBlocks; ++i) {
        uint8_t* p = data.data() + static_cast<size_t>(i) * f.blockBytes;
        for (uint32_t w = 0; w < f.blockBytes / 4; ++w) {
            const uint32_t h = Hash(i * 4 + w + static_cast<uint32_t>(f.format) * 0x9E3779B9u);
            std::memcpy(p + w * 4, &h, 4);
        }
        switch (f.format) {
            case DXGI_FORMAT_BC1_UNORM:
                if (i % 64 == 0) std::memcpy(p + 2, p, 2);  // extremos iguales
                break;
            case DXGI_FORMAT_BC3_UNORM:
            case DXGI_FORMAT_BC4_UNORM:
            case DXGI_FORMAT_BC4_SNORM: alphaBlock(p, i, i >> 16); break;
            case DXGI_FORMAT_BC5_UNORM:
            case DXGI_FORMAT_BC5_SNORM:
                alphaBlock(p, i, i >> 16);
                alphaBlock(p + 8, i * 40503, (i >> 16) ^ 1);
                break;
            case DXGI_FORMAT_BC6H_UF16:
            case DXGI_FORMAT_BC6H_SF16: p[0] = static_cast<uint8_t>((p[0] & 0xE0) | (i % 32)); break;
            case DXGI_FORMAT_BC7_UNORM: {
                const uint32_t mode = i % 9;
                p[0] = mode == 8 ? uint8_t{0} : static_cast<uint8_t>((p[0] & ~((2u << mode) - 1)) | (1u << mode));
                break;
            }
            default: break;
        }
    }
    return data;
}

struct GpuTexture {
    ComPtr<ID3D12Resource>       texture;
    ComPtr<ID3D12DescriptorHeap> descriptors;  // su SRV
};

// Sube una textura: cada mip, con las filas seguidas. `view`: el formato con que se lee, si no es el suyo.
GpuTexture UploadTexture(Gpu& g, DXGI_FORMAT format, UINT side, const std::vector<std::vector<uint8_t>>& mips, DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN) {
    ID3D12Device* dev = g.device.Get();
    const UINT count = static_cast<UINT>(mips.size());
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type             = D3D12_HEAP_TYPE_DEFAULT;
    hp.CreationNodeMask = 1;
    hp.VisibleNodeMask  = 1;
    D3D12_RESOURCE_DESC td{};
    td.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width            = side;
    td.Height           = side;
    td.DepthOrArraySize = 1;
    td.MipLevels        = static_cast<UINT16>(count);
    td.Format           = format;
    td.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> texture;
    Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)),
          "CreateCommittedResource (textura)");
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> places(count);
    std::vector<UINT> rows(count);
    std::vector<UINT64> rowBytes(count);
    UINT64 uploadBytes = 0;
    dev->GetCopyableFootprints(&td, 0, count, 0, places.data(), rows.data(), rowBytes.data(), &uploadBytes);
    auto upload = CreateBuffer(dev, uploadBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    uint8_t* p = nullptr;
    const D3D12_RANGE noRead{0, 0};
    Check(upload->Map(0, &noRead, reinterpret_cast<void**>(&p)), "Map (textura)");
    for (UINT m = 0; m < count; ++m)
        for (UINT y = 0; y < rows[m]; ++y)
            std::memcpy(p + places[m].Offset + static_cast<size_t>(y) * places[m].Footprint.RowPitch,
                        mips[m].data() + static_cast<size_t>(y) * rowBytes[m], static_cast<size_t>(rowBytes[m]));
    upload->Unmap(0, nullptr);
    D3D12_DESCRIPTOR_HEAP_DESC dh{};
    dh.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    dh.NumDescriptors = 1;
    dh.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    Check(dev->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&descriptors)), "CreateDescriptorHeap");
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format                  = view == DXGI_FORMAT_UNKNOWN ? format : view;
    sv.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels     = count;
    dev->CreateShaderResourceView(texture.Get(), &sv, descriptors->GetCPUDescriptorHandleForHeapStart());

    ID3D12GraphicsCommandList* list = g.list.Get();
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(list->Reset(g.allocator.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    for (UINT m = 0; m < count; ++m) {
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource        = texture.Get();
        dst.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = m;
        src.pResource        = upload.Get();
        src.Type             = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint  = places[m];
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    D3D12_RESOURCE_BARRIER b{};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = texture.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter  = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &b);
    Check(list->Close(), "ID3D12GraphicsCommandList::Close");
    ID3D12CommandList* lists[] = {list};
    g.queue->ExecuteCommandLists(1, lists);
    WaitForGpu(g);
    return {texture, descriptors};
}

// Sube una textura, ejecuta el shader y devuelve sus float4. Con ms, lo repite 512 veces y guarda
// los milisegundos de la segunda mitad, con la GPU ya despierta.
std::vector<float> ReadOnGpu(Gpu& g, ID3D12RootSignature* root, ID3D12PipelineState* pso, DXGI_FORMAT format, UINT side,
                             const std::vector<std::vector<uint8_t>>& mips, UINT groups, UINT constant = 0,
                             std::vector<double>* ms = nullptr) {
    ID3D12Device* dev = g.device.Get();
    const GpuTexture texture = UploadTexture(g, format, side, mips);
    const UINT64 bytes = static_cast<UINT64>(groups) * groups * 64 * 16;  // grupos de 8 x 8
    auto output   = CreateBuffer(dev, bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    auto readback = CreateBuffer(dev, bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    ID3D12GraphicsCommandList* list = g.list.Get();
    Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
    Check(list->Reset(g.allocator.Get(), pso), "ID3D12GraphicsCommandList::Reset");
    auto setState = [&] {
        ID3D12DescriptorHeap* heaps[] = {texture.descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(root);
        list->SetComputeRootUnorderedAccessView(0, output->GetGPUVirtualAddress());
        list->SetComputeRoot32BitConstant(1, constant, 0);
        list->SetComputeRootDescriptorTable(2, texture.descriptors->GetGPUDescriptorHandleForHeapStart());
    };
    auto submit = [&] {
        Check(list->Close(), "ID3D12GraphicsCommandList::Close");
        ID3D12CommandList* lists[] = {list};
        g.queue->ExecuteCommandLists(1, lists);
        WaitForGpu(g);
    };
    setState();
    constexpr UINT kReps = 512, kSkip = 256, kPerSubmit = 8;
    ComPtr<ID3D12QueryHeap> heap;
    ComPtr<ID3D12Resource> stamps;
    if (ms) {
        D3D12_QUERY_HEAP_DESC qh{};
        qh.Type  = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        qh.Count = 2 * kReps;
        Check(dev->CreateQueryHeap(&qh, IID_PPV_ARGS(&heap)), "CreateQueryHeap");
        stamps = CreateBuffer(dev, 2 * kReps * sizeof(UINT64), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_RESOURCE_BARRIER uav{};
        uav.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        uav.UAV.pResource = output.Get();
        for (UINT i = 0; i < kReps; ++i) {
            list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * i);
            list->Dispatch(groups, groups, 1);
            list->ResourceBarrier(1, &uav);
            list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * i + 1);
            if (i + 1 == kReps) list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2 * kReps, stamps.Get(), 0);
            if ((i + 1) % kPerSubmit != 0) continue;
            submit();  // envíos cortos: Windows reinicia la GPU si uno dura más de 2 segundos
            Check(g.allocator->Reset(), "ID3D12CommandAllocator::Reset");
            Check(list->Reset(g.allocator.Get(), pso), "ID3D12GraphicsCommandList::Reset");
            setState();
        }
    }
    list->Dispatch(groups, groups, 1);
    D3D12_RESOURCE_BARRIER b{};
    b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource   = output.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    b.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &b);
    list->CopyResource(readback.Get(), output.Get());
    submit();

    std::vector<float> result(static_cast<size_t>(bytes / 4));
    uint8_t* p = nullptr;
    const D3D12_RANGE noRead{0, 0};
    Check(readback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map (resultado)");
    std::memcpy(result.data(), p, static_cast<size_t>(bytes));
    readback->Unmap(0, &noRead);
    if (ms) {
        UINT64 freq = 0;
        Check(g.queue->GetTimestampFrequency(&freq), "GetTimestampFrequency");
        const UINT64* t = nullptr;
        Check(stamps->Map(0, nullptr, reinterpret_cast<void**>(const_cast<UINT64**>(&t))), "Map (timestamps)");
        for (UINT i = kSkip; i < kReps; ++i) ms->push_back(static_cast<double>(t[2 * i + 1] - t[2 * i]) * 1e3 / static_cast<double>(freq));
        stamps->Unmap(0, &noRead);
    }
    return result;
}

constexpr Lerp kModels[] = {Lerp::Ideal, Lerp::Round8, Lerp::Nvidia, Lerp::Amd};

struct BcStats {
    size_t texels = 0;
    size_t exact[4] = {};     // texeles con los cuatro canales idénticos bit a bit a cada modelo
    size_t over1[4] = {};     // texeles con algún canal a más de 1/255 (1/127 con signo)
    double maxError[4] = {};  // en las mismas unidades
};

BcStats CompareBc(const BcFormat& f, int models, const std::vector<uint8_t>& blocks, const std::vector<float>& gpu) {
    BcStats s;
    const bool snorm = f.format == DXGI_FORMAT_BC4_SNORM || f.format == DXGI_FORMAT_BC5_SNORM;
    const double unit = snorm ? 127.0 : 255.0;
    for (UINT i = 0; i < kBcBlocks; ++i) {
        const uint8_t* block = blocks.data() + static_cast<size_t>(i) * f.blockBytes;
        // Con signo, (-127, -128): son iguales o distintos según se sature antes o después de
        // compararlos. Se informa aparte.
        bool ambiguous = false;
        for (UINT k = 0; snorm && k < f.blockBytes; k += 8) ambiguous |= block[k] == 0x81 && block[k + 1] == 0x80;
        if (ambiguous) continue;
        const UINT bx = i % (kBcSide / 4) * 4, by = i / (kBcSide / 4) * 4;
        s.texels += 16;
        for (int m = 0; m < models; ++m) {
            Texels ref;
            DecodeBlock(f.format, kModels[m], block, ref);
            for (UINT t = 0; t < 16; ++t) {
                const float* got = &gpu[(static_cast<size_t>(by + t / 4) * kBcSide + bx + t % 4) * 4];
                s.exact[m] += std::memcmp(got, ref[t], sizeof(ref[t])) == 0;
                double worst = 0;
                for (int c = 0; c < 4; ++c) {
                    const double d = std::abs(static_cast<double>(got[c]) - ref[t][c]) * unit;
                    if (!(d <= worst)) worst = d;  // así también cuenta un NaN
                }
                if (!(worst <= s.maxError[m])) s.maxError[m] = worst;
                s.over1[m] += !(worst <= 1.0 + 1e-4);
            }
        }
    }
    return s;
}

// Devuelve cuántos formatos fallan. BC6H y BC7 tienen que ser exactos; BC1-BC5, quedarse cerca
// del valor ideal, con un margen que solo descarta errores gruesos.
size_t RunBc(Gpu& g, const fs::path& shaderDir) {
    constexpr double kMargin = 8;
    auto root = CreateStreamRootSignature(g.device.Get());
    const std::vector<uint8_t> code = ReadBinary(shaderDir / "bc_read.cso");
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = root.Get();
    pd.CS             = {code.data(), code.size()};
    ComPtr<ID3D12PipelineState> pso;
    Check(g.device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)), "CreateComputePipelineState (BC)");

    std::printf("\n=== Texturas BC: %u bloques por formato ===\n", kBcBlocks);
    std::printf("  Error en 1/255 (1/127 con signo). Iguales: texeles idénticos bit a bit a cada modelo.\n");
    std::printf("  formato   | texeles | error máx. al ideal | a más de 1 | iguales: ideal | 8 bits  | NVIDIA  | AMD     | veredicto\n");
    size_t failed = 0;
    for (const auto& f : kBcFormats) {
        const auto blocks = MakeBlocks(f);
        const auto gpu = ReadOnGpu(g, root.Get(), pso.Get(), f.format, kBcSide, {blocks}, kBcSide / 8);
        const bool color = f.format == DXGI_FORMAT_BC1_UNORM || f.format == DXGI_FORMAT_BC2_UNORM;
        const bool mustBeExact = f.format == DXGI_FORMAT_BC7_UNORM || f.format == DXGI_FORMAT_BC6H_UF16 || f.format == DXGI_FORMAT_BC6H_SF16;
        const int models = mustBeExact ? 1 : color ? 4 : 3;
        const BcStats s = CompareBc(f, models, blocks, gpu);
        auto percent = [&](size_t n) { return 100.0 * static_cast<double>(n) / static_cast<double>(s.texels); };
        const bool pass = mustBeExact ? s.exact[0] == s.texels : s.maxError[0] <= kMargin;
        failed += !pass;
        std::printf("  %-9s | %7zu | %19.4f | %9.4f%% |", f.name, s.texels, s.maxError[0], percent(s.over1[0]));
        for (int m = 0; m < 4; ++m) {
            if (m < models) std::printf(m == 0 ? " %13.4f%% |" : " %6.2f%% |", percent(s.exact[m]));
            else            std::printf("       - |");
        }
        std::printf(" %s\n", pass ? "PASS" : "FAIL");
        if (color) std::printf("              frente a AMD: error máx. %.4f, a más de 1: %.4f%%\n", s.maxError[3], percent(s.over1[3]));
        if (f.format == DXGI_FORMAT_BC4_SNORM) {
            const UINT i = 0x8081, t = 7;  // extremos (-127, -128), índice 7
            std::printf("              extremos (-127, -128), índice 7: %g\n",
                        gpu[(static_cast<size_t>(i / (kBcSide / 4) * 4 + t / 4) * kBcSide + i % (kBcSide / 4) * 4 + t % 4) * 4]);
        }
    }
    std::printf("BC: %s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
