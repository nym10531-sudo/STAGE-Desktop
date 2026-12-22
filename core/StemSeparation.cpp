// Source separation into vocals, drums, bass and other (accompaniment).
// Runs the published Spleeter 4-stem U-Net (Deezer Research, MIT licence)
// on the device. The network weights are not part of the app: the user
// downloads the original release archive once and st_stems_install extracts
// the TensorFlow checkpoint from it. Inference follows the reference
// implementation: STFT 4096/1024 with a periodic Hann window, magnitude
// input of 512 frames x 1024 bins per segment, one U-Net per instrument,
// ratio masks with exponent 2 and an inverse STFT with factor 2/3.
#include "StageCore.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <zlib.h>
#if defined(__APPLE__)
#define ACCELERATE_NEW_LAPACK
#include <Accelerate/Accelerate.h>
#endif

namespace {

constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------- matrix
// C[M x N] = A[M x K] * B[K x N], all row-major, C overwritten.
void gemm(size_t M, size_t N, size_t K, const float *A, const float *B, float *C) {
#if defined(__APPLE__)
    cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, int(M), int(N), int(K), 1.0f,
                A, int(K), B, int(N), 0.0f, C, int(N));
#else
    std::fill(C, C + M * N, 0.0f);
    for (size_t i = 0; i < M; ++i) {
        float *c = C + i * N;
        const float *a = A + i * K;
        for (size_t k = 0; k < K; ++k) {
            const float v = a[k];
            if (v == 0.0f) continue;
            const float *b = B + k * N;
            for (size_t j = 0; j < N; ++j) c[j] += v * b[j];
        }
    }
#endif
}

struct Tensor {
    int h = 0, w = 0, c = 0;
    std::vector<float> v;
    void resize(int H, int W, int C) { h = H; w = W; c = C; v.assign(size_t(H) * W * C, 0.0f); }
    float *at(int y, int x) { return v.data() + (size_t(y) * w + x) * c; }
    const float *at(int y, int x) const { return v.data() + (size_t(y) * w + x) * c; }
};

struct BatchNorm { std::vector<float> scale, shift; };
struct Layer { std::vector<float> kernel, bias; int cin = 0, cout = 0; };

struct UNet {
    Layer conv[6], deconv[6], last;
    BatchNorm bn[12];
};

inline float elu(float x) { return x > 0 ? x : std::expm1(x); }

void apply_bn_elu(Tensor &t, const BatchNorm &bn, bool elu_first) {
    const int C = t.c;
    const size_t n = t.v.size() / size_t(C);
    for (size_t i = 0; i < n; ++i) {
        float *p = t.v.data() + i * C;
        for (int c = 0; c < C; ++c) {
            if (elu_first) p[c] = elu(p[c]) * bn.scale[c] + bn.shift[c];
            else p[c] = elu(p[c] * bn.scale[c] + bn.shift[c]);
        }
    }
}

// TensorFlow Conv2D, kernel 5x5, stride 2, padding "same" (pad 1 before).
void conv_down(const Tensor &in, const Layer &L, Tensor &out, std::vector<float> &col) {
    const int H = in.h / 2, W = in.w / 2, Cin = in.c, Cout = L.cout;
    out.resize(H, W, Cout);
    const size_t K = size_t(25) * Cin;
    const size_t chunk = std::max<size_t>(1, std::min<size_t>(size_t(H) * W, (size_t(4) << 20) / K));
    std::vector<float> res;
    for (size_t p0 = 0; p0 < size_t(H) * W; p0 += chunk) {
        const size_t rows = std::min(chunk, size_t(H) * W - p0);
        col.assign(rows * K, 0.0f);
        for (size_t r = 0; r < rows; ++r) {
            const int oy = int((p0 + r) / W), ox = int((p0 + r) % W);
            float *dst = col.data() + r * K;
            for (int ky = 0; ky < 5; ++ky) {
                const int y = 2 * oy + ky - 1;
                if (y < 0 || y >= in.h) continue;
                for (int kx = 0; kx < 5; ++kx) {
                    const int x = 2 * ox + kx - 1;
                    if (x < 0 || x >= in.w) continue;
                    std::memcpy(dst + size_t(ky * 5 + kx) * Cin, in.at(y, x), sizeof(float) * Cin);
                }
            }
        }
        res.resize(rows * Cout);
        gemm(rows, Cout, K, col.data(), L.kernel.data(), res.data());
        for (size_t r = 0; r < rows; ++r) {
            float *o = out.v.data() + (p0 + r) * Cout;
            const float *s = res.data() + r * Cout;
            for (int c = 0; c < Cout; ++c) o[c] = s[c] + L.bias[c];
        }
    }
}

// TensorFlow Conv2DTranspose, kernel 5x5, stride 2, padding "same".
// out[2i + k - 1] += in[i] * w[k]; kernel stored as [Cin][25 * Cout].
void conv_up(const Tensor &in, const Layer &L, Tensor &out, std::vector<float> &col) {
    const int H = in.h * 2, W = in.w * 2, Cin = in.c, Cout = L.cout;
    out.resize(H, W, Cout);
    for (size_t i = 0; i < size_t(H) * W; ++i)
        std::memcpy(out.v.data() + i * Cout, L.bias.data(), sizeof(float) * Cout);
    const size_t N = size_t(25) * Cout;
    const size_t total = size_t(in.h) * in.w;
    const size_t chunk = std::max<size_t>(1, std::min<size_t>(total, (size_t(4) << 20) / N));
    for (size_t p0 = 0; p0 < total; p0 += chunk) {
        const size_t rows = std::min(chunk, total - p0);
        col.resize(rows * N);
        gemm(rows, N, Cin, in.v.data() + p0 * Cin, L.kernel.data(), col.data());
        for (size_t r = 0; r < rows; ++r) {
            const int iy = int((p0 + r) / in.w), ix = int((p0 + r) % in.w);
            const float *src = col.data() + r * N;
            for (int ky = 0; ky < 5; ++ky) {
                const int y = 2 * iy + ky - 1;
                if (y < 0 || y >= H) continue;
                for (int kx = 0; kx < 5; ++kx) {
                    const int x = 2 * ix + kx - 1;
                    if (x < 0 || x >= W) continue;
                    float *o = out.at(y, x);
                    const float *s = src + size_t(ky * 5 + kx) * Cout;
                    for (int c = 0; c < Cout; ++c) o[c] += s[c];
                }
            }
        }
    }
}

void concat(const Tensor &a, const Tensor &b, Tensor &out) {
    out.resize(a.h, a.w, a.c + b.c);
    for (size_t i = 0; i < size_t(a.h) * a.w; ++i) {
        std::memcpy(out.v.data() + i * out.c, a.v.data() + i * a.c, sizeof(float) * a.c);
        std::memcpy(out.v.data() + i * out.c + a.c, b.v.data() + i * b.c, sizeof(float) * b.c);
    }
}

// Network output: estimated magnitude spectrogram [T][F][2] for one instrument.
void run_unet(const UNet &net, const Tensor &x, Tensor &result) {
    std::vector<float> col;
    Tensor enc[6], act;
    for (int i = 0; i < 6; ++i) {
        conv_down(i == 0 ? x : act, net.conv[i], enc[i], col);
        if (i < 5) {
            act = enc[i];
            apply_bn_elu(act, net.bn[i], false);
        }
    }
    Tensor up, merged;
    conv_up(enc[5], net.deconv[0], up, col);
    apply_bn_elu(up, net.bn[6], true);
    for (int i = 1; i < 6; ++i) {
        concat(enc[5 - i], up, merged);
        conv_up(merged, net.deconv[i], up, col);
        apply_bn_elu(up, net.bn[6 + i], true);
    }
    // Final 4x4 convolution, dilation 2, padding "same" (3 before), sigmoid.
    const int T = x.h, F = x.w;
    result.resize(T, F, 2);
    const Layer &L = net.last;
    for (int y = 0; y < T; ++y)
        for (int f = 0; f < F; ++f) {
            float a0 = L.bias[0], a1 = L.bias[1];
            for (int ky = 0; ky < 4; ++ky) {
                const int yy = y + 2 * ky - 3;
                if (yy < 0 || yy >= T) continue;
                for (int kx = 0; kx < 4; ++kx) {
                    const int ff = f + 2 * kx - 3;
                    if (ff < 0 || ff >= F) continue;
                    const float v = *up.at(yy, ff);
                    a0 += v * L.kernel[size_t(ky * 4 + kx) * 2];
                    a1 += v * L.kernel[size_t(ky * 4 + kx) * 2 + 1];
                }
            }
            const float *in = x.at(y, f);
            float *o = result.at(y, f);
            o[0] = in[0] / (1.0f + std::exp(-a0));
            o[1] = in[1] / (1.0f + std::exp(-a1));
        }
}

// ---------------------------------------------------------------- FFT
struct FFT {
    int n = 0;
    std::vector<std::complex<float>> twiddle;
    std::vector<int> rev;
    explicit FFT(int size) : n(size), twiddle(size / 2), rev(size) {
        for (int i = 0; i < n / 2; ++i)
            twiddle[i] = std::complex<float>(float(std::cos(-2 * kPi * i / n)), float(std::sin(-2 * kPi * i / n)));
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[i] = r;
        }
    }
    void run(std::complex<float> *a, bool inverse) const {
        for (int i = 0; i < n; ++i) if (i < rev[i]) std::swap(a[i], a[rev[i]]);
        for (int len = 2; len <= n; len <<= 1) {
            const int step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < len / 2; ++j) {
                    std::complex<float> w = twiddle[size_t(j) * step];
                    if (inverse) w = std::conj(w);
                    const std::complex<float> u = a[i + j], v = a[i + j + len / 2] * w;
                    a[i + j] = u + v;
                    a[i + j + len / 2] = u - v;
                }
        }
    }
};

// ---------------------------------------------------------------- checkpoint
bool varint(const uint8_t *&p, const uint8_t *end, uint64_t &out) {
    out = 0;
    for (int shift = 0; shift < 64 && p < end; shift += 7) {
        const uint8_t c = *p++;
        out |= uint64_t(c & 0x7f) << shift;
        if (c < 0x80) return true;
    }
    return false;
}

struct Entry { int dtype = 0; std::vector<int64_t> shape; uint64_t shard = 0, offset = 0, size = 0; };

bool parse_entry(const uint8_t *p, const uint8_t *end, Entry &e) {
    while (p < end) {
        uint64_t tag = 0, v = 0;
        if (!varint(p, end, tag)) return false;
        const int field = int(tag >> 3), wire = int(tag & 7);
        if (wire == 0) {
            if (!varint(p, end, v)) return false;
            if (field == 1) e.dtype = int(v);
            else if (field == 3) e.shard = v;
            else if (field == 4) e.offset = v;
            else if (field == 5) e.size = v;
        } else if (wire == 2) {
            if (!varint(p, end, v) || v > uint64_t(end - p)) return false;
            const uint8_t *q = p, *qe = p + v;
            p += v;
            if (field != 2) continue;
            while (q < qe) {  // TensorShapeProto: repeated Dim dim = 2 { int64 size = 1 }
                uint64_t t2 = 0, l2 = 0;
                if (!varint(q, qe, t2)) return false;
                if ((t2 & 7) == 0) { if (!varint(q, qe, l2)) return false; continue; }
                if ((t2 & 7) != 2 || !varint(q, qe, l2) || l2 > uint64_t(qe - q)) return false;
                const uint8_t *d = q, *de = q + l2;
                q += l2;
                if ((t2 >> 3) != 2) continue;
                int64_t size = 0;
                while (d < de) {
                    uint64_t t3 = 0, v3 = 0;
                    if (!varint(d, de, t3)) return false;
                    if ((t3 & 7) == 0) { if (!varint(d, de, v3)) return false; if ((t3 >> 3) == 1) size = int64_t(v3); }
                    else if ((t3 & 7) == 2) { if (!varint(d, de, v3) || v3 > uint64_t(de - d)) return false; d += v3; }
                    else return false;
                }
                e.shape.push_back(size);
            }
        } else if (wire == 5) { if (end - p < 4) return false; p += 4; }
        else if (wire == 1) { if (end - p < 8) return false; p += 8; }
        else return false;
    }
    return true;
}

// LevelDB-format table block: prefix-compressed entries plus restart array.
bool parse_block(const std::vector<uint8_t> &file, uint64_t offset, uint64_t size,
                 std::vector<std::pair<std::string, std::vector<uint8_t>>> &out) {
    if (offset > file.size() || file.size() - offset < 5 || size < 4 || size > file.size() - offset - 5) return false;
    if (file[offset + size] != 0) return false;  // compressed blocks are not used by TF bundles
    const uint8_t *base = file.data() + offset;
    uint32_t restarts = 0;
    std::memcpy(&restarts, base + size - 4, 4);
    if (uint64_t(restarts) * 4 + 4 > size) return false;
    const uint8_t *p = base, *end = base + size - 4 - uint64_t(restarts) * 4;
    std::string key;
    while (p < end) {
        uint64_t shared = 0, unshared = 0, vlen = 0;
        if (!varint(p, end, shared) || !varint(p, end, unshared) || !varint(p, end, vlen)) return false;
        if (shared > key.size() || unshared > uint64_t(end - p) || vlen > uint64_t(end - p) - unshared) return false;
        key.resize(size_t(shared));
        key.append(reinterpret_cast<const char *>(p), size_t(unshared));
        p += unshared;
        out.emplace_back(key, std::vector<uint8_t>(p, p + vlen));
        p += vlen;
    }
    return p == end;
}

bool read_index(const char *path, std::unordered_map<std::string, Entry> &entries) {
    FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    std::vector<uint8_t> file;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) {
        file.insert(file.end(), buf, buf + n);
        if (file.size() > (size_t(16) << 20)) { std::fclose(f); return false; }
    }
    std::fclose(f);
    if (file.size() < 48) return false;
    const uint8_t *foot = file.data() + file.size() - 48;
    uint64_t magic = 0;
    std::memcpy(&magic, foot + 40, 8);
    if (magic != 0xdb4775248b80fb57ULL) return false;
    const uint8_t *p = foot, *fe = foot + 40;
    uint64_t mo = 0, ms = 0, io = 0, is = 0;
    if (!varint(p, fe, mo) || !varint(p, fe, ms) || !varint(p, fe, io) || !varint(p, fe, is)) return false;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> index;
    if (!parse_block(file, io, is, index)) return false;
    for (auto &handle : index) {
        const uint8_t *h = handle.second.data(), *he = h + handle.second.size();
        uint64_t bo = 0, bs = 0;
        if (!varint(h, he, bo) || !varint(h, he, bs)) return false;
        std::vector<std::pair<std::string, std::vector<uint8_t>>> block;
        if (!parse_block(file, bo, bs, block)) return false;
        for (auto &kv : block) {
            if (kv.first.empty()) continue;  // bundle header
            Entry e;
            if (!parse_entry(kv.second.data(), kv.second.data() + kv.second.size(), e)) return false;
            entries[kv.first] = e;
        }
    }
    return !entries.empty();
}

struct Reader {
    FILE *data = nullptr;
    uint64_t data_size = 0;
    std::unordered_map<std::string, Entry> entries;
    ~Reader() { if (data) std::fclose(data); }
    bool load(const std::string &name, const std::vector<int64_t> &shape, std::vector<float> &out) {
        auto it = entries.find(name);
        if (it == entries.end()) return false;
        const Entry &e = it->second;
        if (e.dtype != 1 || e.shard != 0 || e.shape != shape) return false;
        uint64_t count = 1;
        for (auto d : shape) { if (d <= 0 || d > 65536) return false; count *= uint64_t(d); }
        if (e.size != count * 4 || e.offset > data_size || e.size > data_size - e.offset) return false;
        out.resize(size_t(count));
        if (std::fseek(data, long(e.offset), SEEK_SET) != 0) return false;
        if (std::fread(out.data(), 4, size_t(count), data) != size_t(count)) return false;
        for (float v : out) if (!std::isfinite(v)) return false;
        return true;
    }
};

std::string indexed(const char *base, int i) {
    return i == 0 ? std::string(base) : std::string(base) + "_" + std::to_string(i);
}

bool load_bn(Reader &r, int index, int channels, BatchNorm &bn) {
    std::vector<float> gamma, beta, mean, var;
    const std::string n = indexed("batch_normalization", index);
    const std::vector<int64_t> s{channels};
    if (!r.load(n + "/gamma", s, gamma) || !r.load(n + "/beta", s, beta) ||
        !r.load(n + "/moving_mean", s, mean) || !r.load(n + "/moving_variance", s, var)) return false;
    bn.scale.resize(size_t(channels));
    bn.shift.resize(size_t(channels));
    for (int c = 0; c < channels; ++c) {
        if (var[c] < 0) return false;
        bn.scale[c] = gamma[c] / std::sqrt(var[c] + 0.001f);  // Keras default epsilon
        bn.shift[c] = beta[c] - mean[c] * bn.scale[c];
    }
    return true;
}

bool load_unet(Reader &r, int stem, const int filters[6], UNet &net) {
    int cin = 2;
    for (int i = 0; i < 6; ++i) {
        Layer &L = net.conv[i];
        const std::string n = indexed("conv2d", stem * 7 + i);
        if (!r.load(n + "/kernel", {5, 5, cin, filters[i]}, L.kernel) || !r.load(n + "/bias", {filters[i]}, L.bias)) return false;
        L.cin = cin; L.cout = filters[i];
        if (!load_bn(r, stem * 12 + i, filters[i], net.bn[i])) return false;
        cin = filters[i];
    }
    const int outs[6] = {filters[4], filters[3], filters[2], filters[1], filters[0], 1};
    int in = filters[5];
    for (int i = 0; i < 6; ++i) {
        Layer &L = net.deconv[i];
        const std::string n = indexed("conv2d_transpose", stem * 6 + i);
        std::vector<float> raw;  // [5][5][out][in]
        if (!r.load(n + "/kernel", {5, 5, outs[i], in}, raw) || !r.load(n + "/bias", {outs[i]}, L.bias)) return false;
        L.cin = in; L.cout = outs[i];
        L.kernel.assign(raw.size(), 0.0f);  // -> [in][25 * out]
        for (int k = 0; k < 25; ++k)
            for (int o = 0; o < outs[i]; ++o)
                for (int c = 0; c < in; ++c)
                    L.kernel[size_t(c) * 25 * outs[i] + size_t(k) * outs[i] + o] = raw[(size_t(k) * outs[i] + o) * in + c];
        if (!load_bn(r, stem * 12 + 6 + i, outs[i], net.bn[6 + i])) return false;
        in = outs[i] * 2;
    }
    const std::string n = indexed("conv2d", stem * 7 + 6);
    if (!r.load(n + "/kernel", {4, 4, 1, 2}, net.last.kernel) || !r.load(n + "/bias", {2}, net.last.bias)) return false;
    net.last.cin = 1; net.last.cout = 2;
    return true;
}

}  // namespace

struct StageStems {
    UNet nets[4];
    // run state
    uint64_t frames = 0;
    int frame = 4096, hop = 1024, T = 512, F = 1024, mode = 1, segments = 0, next = 0;
    std::unique_ptr<FFT> fft;
    std::vector<float> window;
    std::vector<float> acc;  // [stem*2+channel][T*hop + frame]
};

extern "C" {

int st_stems_install(const char *archive_path, const char *directory) {
    if (!archive_path || !directory) return 0;
    gzFile gz = gzopen(archive_path, "rb");
    if (!gz) return 0;
    const std::string dir(directory);
    const char *wanted[2] = {"model.index", "model.data-00000-of-00001"};
    const uint64_t limits[2] = {uint64_t(16) << 20, uint64_t(512) << 20};
    bool found[2] = {false, false};
    bool ok = true;
    unsigned char header[512];
    std::vector<unsigned char> buf(1 << 20);
    for (;;) {
        if (gzread(gz, header, 512) != 512) { ok = false; break; }
        bool zero = true;
        for (unsigned char c : header) if (c) { zero = false; break; }
        if (zero) break;
        char name[257] = {0};
        std::memcpy(name, header, 100);
        uint64_t size = 0;
        for (int i = 124; i < 136 && header[i]; ++i) {
            if (header[i] == ' ') continue;
            if (header[i] < '0' || header[i] > '7') { ok = false; break; }
            size = size * 8 + uint64_t(header[i] - '0');
            if (size > (uint64_t(1) << 33)) { ok = false; break; }
        }
        if (!ok) break;
        const char type = char(header[156]);
        std::string base(name);
        const size_t slash = base.find_last_of('/');
        if (slash != std::string::npos) base = base.substr(slash + 1);
        int target = -1;
        if (type == '0' || type == 0)
            for (int k = 0; k < 2; ++k) if (base == wanted[k]) target = k;
        const uint64_t padded = (size + 511) / 512 * 512;
        if (target >= 0) {
            if (size > limits[target]) { ok = false; break; }
            const std::string part = dir + "/" + wanted[target] + ".partial";
            FILE *out = std::fopen(part.c_str(), "wb");
            if (!out) { ok = false; break; }
            uint64_t left = size;
            while (left > 0 && ok) {
                const unsigned want = unsigned(std::min<uint64_t>(left, buf.size()));
                if (gzread(gz, buf.data(), want) != int(want) || std::fwrite(buf.data(), 1, want, out) != want) ok = false;
                left -= want;
            }
            if (std::fclose(out) != 0) ok = false;
            if (!ok) { std::remove(part.c_str()); break; }
            const std::string final_path = dir + "/" + wanted[target];
            if (std::rename(part.c_str(), final_path.c_str()) != 0) { std::remove(part.c_str()); ok = false; break; }
            found[target] = true;
            uint64_t skip = padded - size;
            if (skip && gzread(gz, buf.data(), unsigned(skip)) != int(skip)) { ok = false; break; }
        } else {
            uint64_t left = padded;
            while (left > 0) {
                const unsigned want = unsigned(std::min<uint64_t>(left, buf.size()));
                if (gzread(gz, buf.data(), want) != int(want)) { ok = false; break; }
                left -= want;
            }
            if (!ok) break;
        }
        if (found[0] && found[1]) break;
    }
    gzclose(gz);
    return ok && found[0] && found[1] ? 1 : 0;
}

StageStems *st_stems_open(const char *index_path, const char *data_path) {
    if (!index_path || !data_path) return nullptr;
    Reader r;
    if (!read_index(index_path, r.entries)) return nullptr;
    r.data = std::fopen(data_path, "rb");
    if (!r.data) return nullptr;
    std::fseek(r.data, 0, SEEK_END);
    const long size = std::ftell(r.data);
    if (size <= 0) return nullptr;
    r.data_size = uint64_t(size);
    int filters[6];
    for (int i = 0; i < 6; ++i) {
        auto it = r.entries.find(indexed("conv2d", i) + "/bias");
        if (it == r.entries.end() || it->second.shape.size() != 1) return nullptr;
        filters[i] = int(it->second.shape[0]);
        if (filters[i] < 1 || filters[i] > 1024) return nullptr;
    }
    auto stems = std::make_unique<StageStems>();
    for (int s = 0; s < 4; ++s)
        if (!load_unet(r, s, filters, stems->nets[s])) return nullptr;
    return stems.release();
}

void st_stems_close(StageStems *stems) { delete stems; }

int st_stems_begin(StageStems *s, uint64_t frames, int frame_length, int segment_frames, int bins, int mode) {
    if (!s || frames == 0 || frames > uint64_t(44100) * 3600) return 0;
    if (frame_length < 64 || frame_length > 8192 || (frame_length & (frame_length - 1))) return 0;
    if (segment_frames < 64 || segment_frames > 1024 || segment_frames % 64) return 0;
    if (bins < 64 || bins % 64 || bins > frame_length / 2 + 1 || (mode != 0 && mode != 1)) return 0;
    s->frames = frames; s->frame = frame_length; s->hop = frame_length / 4;
    s->T = segment_frames; s->F = bins; s->mode = mode; s->next = 0;
    const uint64_t total = (frames + uint64_t(frame_length) + uint64_t(s->hop) - 1) / uint64_t(s->hop);
    s->segments = int((total + uint64_t(segment_frames) - 1) / uint64_t(segment_frames));
    s->fft = std::make_unique<FFT>(frame_length);
    s->window.resize(size_t(frame_length));
    for (int i = 0; i < frame_length; ++i) s->window[i] = float(0.5 - 0.5 * std::cos(2 * kPi * i / frame_length));
    s->acc.assign(size_t(8) * (size_t(segment_frames) * s->hop + frame_length), 0.0f);
    return s->segments;
}

void st_stems_input_window(const StageStems *s, int segment, int64_t *start, uint64_t *count) {
    if (!s || !start || !count) return;
    *start = int64_t(segment) * s->T * s->hop - s->frame;
    *count = uint64_t(s->T - 1) * uint64_t(s->hop) + uint64_t(s->frame);
}

uint64_t st_stems_output_capacity(const StageStems *s) { return s ? uint64_t(s->T) * uint64_t(s->hop) : 0; }

int64_t st_stems_process(StageStems *s, int segment, const float *left, const float *right,
                         float *const *out, uint64_t capacity, uint64_t *emitted_start) {
    if (!s || !left || !right || !out || !emitted_start || !s->fft || segment != s->next || segment >= s->segments) return -1;
    const int T = s->T, F = s->F, N = s->frame, hop = s->hop, B = N / 2 + 1;
    for (int k = 0; k < 8; ++k) if (!out[k]) return -1;
    if (capacity < uint64_t(T) * uint64_t(hop)) return -1;
    // STFT of this segment, both channels.
    std::vector<std::complex<float>> spec(size_t(T) * B * 2);
    std::vector<std::complex<float>> buf(static_cast<size_t>(N));
    Tensor mag;
    mag.resize(T, F, 2);
    const float *ch[2] = {left, right};
    for (int t = 0; t < T; ++t)
        for (int c = 0; c < 2; ++c) {
            const float *x = ch[c] + size_t(t) * hop;
            for (int i = 0; i < N; ++i) {
                const float v = x[i];
                buf[i] = std::complex<float>(std::isfinite(v) ? v * s->window[i] : 0.0f, 0.0f);
            }
            s->fft->run(buf.data(), false);
            for (int f = 0; f < B; ++f) spec[(size_t(t) * B + f) * 2 + c] = buf[f];
            for (int f = 0; f < F; ++f) mag.at(t, f)[c] = std::abs(buf[f]);
        }
    // Four networks, then ratio masks (exponent 2).
    Tensor est[4];
    for (int k = 0; k < 4; ++k) run_unet(s->nets[k], mag, est[k]);
    const float eps = 1e-10f;
    std::vector<float> mask(size_t(4) * T * B * 2);
    for (int t = 0; t < T; ++t)
        for (int f = 0; f < F; ++f)
            for (int c = 0; c < 2; ++c) {
                float sum = eps;
                float sq[4];
                for (int k = 0; k < 4; ++k) { const float e = est[k].at(t, f)[c]; sq[k] = e * e; sum += sq[k]; }
                for (int k = 0; k < 4; ++k) mask[((size_t(k) * T + t) * B + f) * 2 + c] = (sq[k] + eps / 4) / sum;
            }
    if (s->mode == 1) {  // continue the top quarter band above F instead of muting it
        const int from = F - F / 4;
        for (int k = 0; k < 4; ++k)
            for (int t = 0; t < T; ++t)
                for (int c = 0; c < 2; ++c) {
                    float m = 0;
                    for (int f = from; f < F; ++f) m += mask[((size_t(k) * T + t) * B + f) * 2 + c];
                    m /= float(F - from);
                    for (int f = F; f < B; ++f) mask[((size_t(k) * T + t) * B + f) * 2 + c] = m;
                }
    }
    // Inverse STFT with overlap-add into the carried accumulator.
    const size_t L = size_t(T) * hop + N;
    const uint64_t total_frames = (s->frames + uint64_t(N) + uint64_t(hop) - 1) / uint64_t(hop);
    const float gain = (2.0f / 3.0f) / float(N);
    for (int k = 0; k < 4; ++k)
        for (int c = 0; c < 2; ++c) {
            float *acc = s->acc.data() + size_t(k * 2 + c) * L;
            for (int t = 0; t < T; ++t) {
                if (uint64_t(segment) * T + t >= total_frames) break;
                for (int f = 0; f < B; ++f) buf[f] = spec[(size_t(t) * B + f) * 2 + c] * mask[((size_t(k) * T + t) * B + f) * 2 + c];
                buf[0] = std::complex<float>(buf[0].real(), 0.0f);
                buf[B - 1] = std::complex<float>(buf[B - 1].real(), 0.0f);
                for (int f = B; f < N; ++f) buf[f] = std::conj(buf[N - f]);
                s->fft->run(buf.data(), true);
                float *dst = acc + size_t(t) * hop;
                for (int i = 0; i < N; ++i) dst[i] += buf[i].real() * gain * s->window[i];
            }
        }
    // Emit finished samples: accumulator index 0 is original sample acc_start.
    const int64_t acc_start = int64_t(segment) * T * hop - N;
    const int64_t limit = std::min<int64_t>(acc_start + int64_t(T) * hop, int64_t(s->frames));
    const int64_t begin = std::max<int64_t>(acc_start, 0);
    const int64_t count = std::max<int64_t>(0, limit - begin);
    for (int k = 0; k < 8; ++k) {
        float *acc = s->acc.data() + size_t(k) * L;
        if (count > 0) std::memcpy(out[k], acc + (begin - acc_start), sizeof(float) * size_t(count));
        std::memmove(acc, acc + size_t(T) * hop, sizeof(float) * size_t(N));
        std::fill(acc + N, acc + L, 0.0f);
    }
    *emitted_start = uint64_t(begin);
    s->next = segment + 1;
    return count;
}

}  // extern "C"
