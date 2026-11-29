// De BC1 a BC7 imitando la fórmula de AMD. Se incluye desde emulate.h; usa los decodificadores de bc.h.
//
// Con índices de 2 bits, BC7 interpola con 0, 21, 43 y 64 de 64: los mismos pesos que la fórmula de
// AMD para BC1, y todas las GPU lo decodifican exacto. Lo que no cabe siempre son los extremos (BC7
// guarda 7 bits de algunos canales) ni el punto medio de los bloques de 3 colores.
#pragma once

struct BitWriter {
    uint8_t* data;  // a cero
    unsigned pos = 0;
    void Put(uint32_t v, unsigned bits) {
        for (unsigned i = 0; i < bits; ++i, ++pos) data[pos / 8] |= static_cast<uint8_t>(((v >> i) & 1) << (pos % 8));
    }
};

struct Bc1Block {
    int      end[2][3];  // en 8 bits
    unsigned code[16];
    bool     four;
    bool     transparent;  // 3 colores y algún texel con el código transparente
};

Bc1Block ParseBc1(const uint8_t* block) {
    BitReader r{block};
    const unsigned c[2] = {r.Get(16), r.Get(16)};
    Bc1Block b{};
    for (int k = 0; k < 2; ++k) {
        b.end[k][0] = static_cast<int>(((c[k] >> 11) * 33) >> 2);
        b.end[k][1] = static_cast<int>((((c[k] >> 5) & 63) * 65) >> 4);
        b.end[k][2] = static_cast<int>(((c[k] & 31) * 33) >> 2);
    }
    b.four = c[0] > c[1];
    for (unsigned& code : b.code) {
        code = r.Get(2);
        b.transparent |= !b.four && code == 3;
    }
    return b;
}

// Extremos de un canal: prueba los valores que caben cerca del ideal y se queda con el par que menos
// error da en los texeles del bloque.
template <class Fits>
void PickEnds(const int (&target)[16], const int (&weight)[16], const double (&ideal)[2], Fits fits, int (&best)[2]) {
    long bestError = LONG_MAX;
    const int start[2] = {std::clamp(static_cast<int>(std::lround(ideal[0])), 0, 255), std::clamp(static_cast<int>(std::lround(ideal[1])), 0, 255)};
    for (int a = std::max(0, start[0] - 2); a <= std::min(255, start[0] + 2); ++a)
        for (int b = std::max(0, start[1] - 2); b <= std::min(255, start[1] + 2); ++b) {
            if (!fits(a, 0) || !fits(b, 1)) continue;
            long error = 0;
            for (int t = 0; t < 16; ++t) {
                if (weight[t] < 0) continue;
                const long d = Lerp64(a, b, weight[t]) - target[t];
                error += d * d + (std::abs(d) > 1 ? 1000 : 0);  // antes muchos errores de 1 que uno de 2
            }
            if (error < bestError) {
                bestError = error;
                best[0]   = a;
                best[1]   = b;
            }
        }
}

// Escribe en out el bloque BC7 más parecido.
void TranscodeBc1(const uint8_t* block, uint8_t* out) {
    const Bc1Block b = ParseBc1(block);
    Texels want;
    DecodeColor(block, Lerp::Amd, true, want);
    int target[3][16];
    for (int c = 0; c < 3; ++c)
        for (int t = 0; t < 16; ++t) target[c][t] = static_cast<int>(std::lround(want[t][c] * 255.0f));

    double bestError = 1e30;
    auto consider = [&](const uint8_t* candidate) {
        Texels got;
        DecodeBc7(candidate, got);
        double error = 0;
        for (int t = 0; t < 16; ++t)
            for (int c = 0; c < 4; ++c) error += std::pow((got[t][c] - want[t][c]) * 255.0, 2);
        if (error < bestError) {
            bestError = error;
            std::memcpy(out, candidate, 16);
        }
    };
    // Los índices de un conjunto: si el ancla no cabe con un bit menos, se cambian los extremos.
    auto flip = [](const unsigned (&index)[16], unsigned anchor, unsigned bits) { return (index[anchor] >> (bits - 1)) != 0; };
    auto putIndices = [](BitWriter& w, const unsigned (&index)[16], bool flipped, unsigned bits) {
        for (unsigned t = 0; t < 16; ++t) w.Put(flipped ? (1u << bits) - 1 - index[t] : index[t], bits - (t == 0));
    };

    if (b.four || b.transparent) {
        // Índices de 2 bits. En un bloque transparente, el punto medio se queda en 21 o 43, y los texeles
        // transparentes, en el extremo más oscuro: solo la alfa sale exacta.
        static constexpr unsigned kIndex[4] = {0, 3, 1, 2};
        const bool darker0 = b.end[0][0] + b.end[0][1] + b.end[0][2] <= b.end[1][0] + b.end[1][1] + b.end[1][2];
        unsigned index[16], alpha[16];
        int weight[16];
        for (int t = 0; t < 16; ++t) {
            const bool hole = !b.four && b.code[t] == 3;
            index[t]  = hole ? (darker0 ? 0u : 3u) : kIndex[b.code[t]];
            alpha[t]  = hole ? 3 : 0;
            weight[t] = hole ? -1 : kWeights2[index[t]];
        }
        double ideal[3][2];
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 2; ++k) ideal[c][k] = b.end[k][c];

        // Modo 5: 7 bits por canal salvo uno, que va en el hueco de alfa con 8.
        for (int rotation = 0; rotation < (b.transparent ? 1 : 4); ++rotation) {
            int ends[4][2] = {{255, 255}, {255, 255}, {255, 255}, {255, b.transparent ? 0 : 255}};
            for (int c = 0; c < 3; ++c) {
                const bool wide = c == rotation - 1;
                int pick[2];
                PickEnds(target[c], weight, ideal[c], [&](int v, int) { return wide || (v & 1) == v >> 7; }, pick);
                for (int k = 0; k < 2; ++k) ends[c][k] = pick[k];
            }
            if (rotation > 0) std::swap(ends[rotation - 1], ends[3]);
            const unsigned (&second)[16] = b.transparent ? alpha : index;
            const bool flipColor = flip(index, 0, 2), flipAlpha = flip(second, 0, 2);
            uint8_t candidate[16] = {};
            BitWriter w{candidate};
            w.Put(1u << 5, 6);
            w.Put(static_cast<uint32_t>(rotation), 2);
            for (int c = 0; c < 4; ++c)
                for (int k = 0; k < 2; ++k) {
                    const int v = ends[c][k ^ static_cast<int>(c < 3 ? flipColor : flipAlpha)];
                    w.Put(static_cast<uint32_t>(c < 3 ? v >> 1 : v), c < 3 ? 7 : 8);
                }
            putIndices(w, index, flipColor, 2);
            putIndices(w, second, flipAlpha, 2);
            consider(candidate);
        }
        // Modo 3: 7 bits y uno común a los tres canales de cada extremo; los dos subconjuntos, iguales.
        for (int p = 0; p < (b.transparent ? 0 : 4); ++p) {
            int ends[3][2];
            for (int c = 0; c < 3; ++c) PickEnds(target[c], weight, ideal[c], [&](int v, int k) { return (v & 1) == ((p >> k) & 1); }, ends[c]);
            const bool flipped[2] = {flip(index, 0, 2), flip(index, kAnchor2[0], 2)};
            uint8_t candidate[16] = {};
            BitWriter w{candidate};
            w.Put(1u << 3, 4);
            w.Put(0, 6);  // reparto 0
            for (int c = 0; c < 3; ++c)
                for (int s = 0; s < 2; ++s)
                    for (int k = 0; k < 2; ++k) w.Put(static_cast<uint32_t>(ends[c][k ^ static_cast<int>(flipped[s])] >> 1), 7);
            for (int s = 0; s < 2; ++s)
                for (int k = 0; k < 2; ++k) w.Put(static_cast<uint32_t>((p >> (k ^ static_cast<int>(flipped[s]))) & 1), 1);
            for (unsigned t = 0; t < 16; ++t) {
                const bool f = flipped[SubsetOf(2, 0, t)];
                w.Put(f ? 3 - index[t] : index[t], 2 - IsAnchor(2, 0, t));
            }
            consider(candidate);
        }
        return;
    }

    // 3 colores sin transparencia: hace falta el peso 1/2. Con índices de 4 bits (modo 6) está cerca (30
    // de 64), y hay ternas de pesos igual de separadas si los extremos se pueden alargar.
    static constexpr unsigned kTriples[7][3] = {{0, 7, 15}, {0, 7, 14}, {1, 8, 15}, {0, 4, 8}, {7, 11, 15}, {0, 3, 6}, {9, 12, 15}};
    for (const auto& triple : kTriples) {
        unsigned index[16];
        int weight[16], ends[3][2];
        for (int t = 0; t < 16; ++t) {
            index[t]  = triple[b.code[t] == 0 ? 0 : b.code[t] == 1 ? 2 : 1];
            weight[t] = kWeights4[index[t]];
        }
        const double w0 = kWeights4[triple[0]], w1 = kWeights4[triple[2]];
        bool ok = true;
        for (int c = 0; c < 3; ++c) {
            const double step = (b.end[1][c] - b.end[0][c]) / (w1 - w0);
            const double ideal[2] = {b.end[0][c] - step * w0, b.end[0][c] + step * (64 - w0)};
            for (const double v : ideal) ok &= v > -4 && v < 259;
            if (!ok) break;
            PickEnds(target[c], weight, ideal, [](int v, int) { return (v & 1) != 0; }, ends[c]);
        }
        if (!ok) continue;
        const bool flipped = flip(index, 0, 4);
        uint8_t candidate[16] = {};
        BitWriter w{candidate};
        w.Put(1u << 6, 7);
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 2; ++k) w.Put(static_cast<uint32_t>(ends[c][k ^ static_cast<int>(flipped)] >> 1), 7);
        w.Put(127, 7);
        w.Put(127, 7);
        w.Put(3, 2);
        putIndices(w, index, flipped, 4);
        consider(candidate);
    }
}
