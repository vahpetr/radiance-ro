// SPDX-License-Identifier: Apache-2.0
// Exercise the actual short-run fold without HIP. Supply constant trellis states and inspect
// a lane before red16. A zero dot stays zero even when its four activations are nonzero and
// different K blocks carry unrelated FP32 scales. The neighbouring row must stay independent.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace {

constexpr uint32_t kBlock = 128;
struct Ctx { const uint32_t* W; const float* S; uint32_t N, nkb; };
struct Form { uint32_t kind, bits, lv, l, lrb, sc, pad; };
struct Fixture { enum { KIND, B, LV, L, LRB, SC }; };
int aux_off(Form, int, int64_t) { return 0; }
int cf_off(Form, int, int64_t) { return 0; }
template<class T> T ldg_dw(const T* p) {
    T t;
    std::memcpy(&t, p, sizeof t);
    return t;
}

template<class F> struct Dec {
    static constexpr int NW = 1;
    using Raw = int;
    static int fetch(const Ctx&, uint32_t, uint32_t, uint32_t, bool) { return 0; }
    static void columns(int, uint32_t (*)[1]) {}
    static void mids(uint32_t (*)[1], uint32_t (*)[1]) {}
    static uint32_t state(uint32_t (*)[1], uint32_t (*)[1], uint32_t, uint32_t) { return 0; }
};

// Only the forms used by dot_run: perm broadcasts one byte, the dot never saturates.
uint32_t broadcast(uint32_t, uint32_t x, uint32_t sel) {
    return ((x >> (8 * (sel & 3))) & 255) * 0x01010101u;
}
int dot4(bool sa, uint32_t a, bool sb, uint32_t b, int sum, bool) {
    for (int i = 0; i < 4; ++i, a >>= 8, b >>= 8)
        sum += (sa ? int(int8_t(a)) : int(a & 255)) * (sb ? int(int8_t(b)) : int(b & 255));
    return sum;
}
float red16(float (&v)[16], uint32_t lane) { return v[lane % 16]; }

#define HALO_IQR_DOT_HOST_TEST
#define __device__
#define __forceinline__ inline
#define __umul24(a, b) ((a) * (b))
#define __builtin_amdgcn_perm broadcast
#define __builtin_amdgcn_sudot4 dot4
#include "../libhalo/halo_moe_iqr.hip"
#undef __builtin_amdgcn_sudot4
#undef __builtin_amdgcn_perm
#undef __umul24
#undef __forceinline__
#undef __device__
#undef HALO_IQR_DOT_HOST_TEST

template<uint32_t KW, uint32_t NR>
int check(uint32_t blocks, uint32_t ash, int weight, bool cancel) {
    const uint32_t mad[] = { 1, weight > 0 ? 0x3f3f3f3fu : 0u };  // 4*63-126 or 0-126
    alignas(4) int8_t x[2][16 * kBlock]{};
    float xs[2][16]{}, factors[16]{};
    const Ctx c{mad, factors, 16, blocks};
    const int8_t* rows[] = {x[0], x[1]};
    const float* scales[] = {xs[0], xs[1]};
    for (uint32_t k = 0; k < blocks; ++k) {
        factors[k] = cancel ? float(k + 3) / 17 : 1.0f;
        xs[0][k] = cancel ? float(k + 1) / 127 : 1.0f;
        xs[1][k] = 0.5f;
        for (uint32_t i = 0; i < kBlock; ++i) {
            constexpr int8_t zero[] = {-128, 127, 1, 0};
            x[0][k * kBlock + i] = cancel ? zero[i % 4] : -128;
            x[1][k * kBlock + i] = cancel ? 0 : 127;
        }
    }
    int errors = 0;
    for (uint32_t wave = 0; wave < KW; ++wave) {
        for (uint32_t lane = 0; lane < 32; ++lane) {
            float v[2] = {};
            dot_run<Fixture, KW, NR>(c, 0, wave, lane, rows, scales, ash, v);
            for (uint32_t m = 0; m < 2; ++m) {
                double ref = 0;
                for (uint32_t k = wave; m < NR && k < blocks; k += KW) {
                    int sum = 0;
                    for (int j = 0; j < 4; ++j) sum += weight * x[m][k*kBlock + 4*lane + j];
                    ref += double(sum) * factors[k] * xs[m][k >> ash];
                }
                if (v[m] != ref && ++errors == 1)
                    std::fprintf(stderr, "NR=%u KW=%u K=%u row=%u lane=%u got %a expected %a\n",
                                 NR, KW, blocks*kBlock, m, lane, double(v[m]), ref);
            }
        }
    }
    return errors;
}
}  // namespace

int main() {
    int errors = 0;
    for (bool cancel : {false, true}) {
        errors += check<1, 1>(4, 0, -126, cancel);
        errors += check<1, 2>(16, 1, 126, cancel);
        errors += check<4, 1>(16, 1, 126, cancel);
        errors += check<4, 2>(16, 0, -126, cancel);
    }
    return errors != 0;
}
