#pragma once
// Minimal protobuf wire-format reader/writer (no CRT, header-only).
#include <stdint.h>

struct PbR { const uint8_t* p; const uint8_t* e; bool ok; };
struct PbField { uint32_t num, wt; uint64_t v; const uint8_t* d; uint32_t len; };

static inline bool PbRVarint(PbR& r, uint64_t& v) {
    v = 0;
    for (int s = 0; s < 64; s += 7) {
        if (r.p >= r.e) { r.ok = false; return false; }
        uint8_t b = *r.p++;
        v |= (uint64_t)(b & 0x7F) << s;
        if (!(b & 0x80)) return true;
    }
    r.ok = false; return false;
}
// next field; false at end or on malformed data (r.ok tells which)
static inline bool PbRNext(PbR& r, PbField& f) {
    if (!r.ok || r.p >= r.e) return false;
    uint64_t key;
    if (!PbRVarint(r, key)) return false;
    f.num = (uint32_t)(key >> 3); f.wt = (uint32_t)(key & 7); f.v = 0; f.d = nullptr; f.len = 0;
    switch (f.wt) {
    case 0: return PbRVarint(r, f.v);
    case 1: if (r.e - r.p < 8) { r.ok = false; return false; }
            f.d = r.p; for (int i = 7; i >= 0; i--) f.v = (f.v << 8) | r.p[i]; r.p += 8; return true;
    case 5: if (r.e - r.p < 4) { r.ok = false; return false; }
            f.d = r.p; for (int i = 3; i >= 0; i--) f.v = (f.v << 8) | r.p[i]; r.p += 4; return true;
    case 2: { uint64_t n; if (!PbRVarint(r, n) || (uint64_t)(r.e - r.p) < n) { r.ok = false; return false; }
              f.d = r.p; f.len = (uint32_t)n; r.p += n; return true; }
    default: r.ok = false; return false;
    }
}
static inline PbR PbSub(const PbField& f) { PbR r = { f.d, f.d + f.len, true }; return r; }

struct PbW { uint8_t* p; uint32_t n, cap; };
static inline void PbWByte(PbW& w, uint8_t b) { if (w.n < w.cap) w.p[w.n] = b; w.n++; }
static inline void PbWVarint(PbW& w, uint64_t v) { while (v >= 0x80) { PbWByte(w, (uint8_t)(v | 0x80)); v >>= 7; } PbWByte(w, (uint8_t)v); }
static inline void PbWTagVarint(PbW& w, uint32_t f, uint64_t v) { PbWVarint(w, (uint64_t)f << 3); PbWVarint(w, v); }
static inline void PbWTagFixed64(PbW& w, uint32_t f, uint64_t v) { PbWVarint(w, ((uint64_t)f << 3) | 1); for (int i = 0; i < 8; i++) PbWByte(w, (uint8_t)(v >> (8 * i))); }
static inline void PbWTagBytes(PbW& w, uint32_t f, const void* d, uint32_t n) {
    PbWVarint(w, ((uint64_t)f << 3) | 2); PbWVarint(w, n);
    for (uint32_t i = 0; i < n; i++) PbWByte(w, ((const uint8_t*)d)[i]);
}
static inline uint32_t PbStrLen(const char* s) { uint32_t n = 0; while (s && s[n]) n++; return n; }
