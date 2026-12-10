#include "brain_subsystems.hpp"
#include "mmap_table.hpp"

#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_NO_EXTERNAL_IMAGE
#include <tiny_gltf.h>

#if defined(__has_include)
#  if __has_include(<stb_image.h>)
#    if !defined(LILITH_HAS_MTMD_LINKED)
#      define STB_IMAGE_IMPLEMENTATION
#    endif
#    define LILITH_HAS_STB_IMAGE_DEC 1
#    include <stb_image.h>
#  endif
#  if __has_include(<stb_image_write.h>)
#    define STB_IMAGE_WRITE_IMPLEMENTATION
#    define LILITH_HAS_STB_IMAGE_WRITE 1
#    include <stb_image_write.h>
#  endif
#  if __has_include(<dr_wav.h>)
#    define DR_WAV_IMPLEMENTATION
#    define LILITH_HAS_DR_WAV 1
#    include <dr_wav.h>
#  endif
#endif
#include <miniz.h>

#include <exprtk.hpp>
#include <Eigen/Dense>
#include <Eigen/Eigenvalues>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>
#include <re2/re2.h>
#include <sodium.h>
#if defined(LILITH_HAS_OPENSSL)
#  include <openssl/bio.h>
#  include <openssl/buffer.h>
#  include <openssl/crypto.h>
#  include <openssl/err.h>
#  include <openssl/evp.h>
#  include <openssl/hmac.h>
#  include <openssl/pem.h>
#  include <openssl/x509.h>
#endif
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <cctype>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <numeric>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lilith::maths {

namespace {

struct CheatSheetEntry {
  const char* key;
  const char* domain;
  const char* formula;
};

constexpr std::array<CheatSheetEntry, 20> kBuiltinGrimoire = {{
    {"calculus", "Maths", "d/dx(x^n)=n*x^(n-1); Taylor e^x=sum(x^n/n!); Euler: e^(i*pi)+1=0"},
    {"trig", "Maths", "sin^2+cos^2=1; sin(a+b)=sin a cos b + cos a sin b; cos(2a)=1-2sin^2(a)"},
    {"euler_rk4", "Game Physics", "RK4: k1=f(t,y), k2=f(t+h/2,y+h*k1/2), k3=f(t+h/2,y+h*k2/2), k4=f(t+h,y+h*k3); y+=h/6*(k1+2k2+2k3+k4)"},
    {"verlet", "Game Physics", "x_{n+1}=2x_n - x_{n-1} + a*dt^2 (time-reversible collision stability)"},
    {"spring", "Game Physics", "F=-k*(x-x0)-c*v; omega_n=sqrt(k/m); damping ratio zeta=c/(2*sqrt(k*m)) (<1 underdamped, =1 critical)"},
    {"pbr", "Game Physics", "Cook-Torrance f_spec=(D*F*G)/(4*max(NdotL*NdotV,1e-4)); Schlick F=F0+(1-F0)*(1-HdotV)^5"},
    {"quaternion", "Game Physics", "Unit quat q=(w,x,y,z), |q|=1; rotate v'=q*v*q^-1; SLERP(q1,q2,t) avoids gimbal lock"},
    {"ray_aabb", "Game Physics", "Slab test: t0=(bmin-orig)/dir, t1=(bmax-orig)/dir; t_enter=max(min(t0,t1)), t_exit=min(max(t0,t1)); hit iff t_exit>=max(0,t_enter)"},
    {"arm64_abi", "Reverse Eng", "AAPCS64: args X0-X7 (V0-V7 float), ret X0, X8 indirect struct, X29=FP, X30=LR, 16-byte SP alignment"},
    {"elf64", "Reverse Eng", "ELF64 magic 0x7F 'ELF' (EI_CLASS=2 64-bit, e_machine=0xB7 AArch64); .text RX, .rodata R, .plt/.got.plt dynamic"},
    {"page_align", "Reverse Eng", "align_up(x,p)=(x+p-1)&~(p-1); Android 4KB (0x1000) & mandatory Android 15+ 16KB ELF page alignment (0x4000)"},
    {"ieee754", "Reverse Eng", "f32=[sign:1 | exp:8 bias 127 | frac:23]; f64=[1 | 11 bias 1023 | 52]; 0x3F800000=1.0f, 0x40490FDB=pi"},
    {"crypto_magic", "Reverse Eng", "0x9E3779B9=TEA/FNV golden | 0xEDB88320=CRC32 | 0x67452301=MD5/SHA1 | 0x6A09E667=SHA256 | 0x61707865='expa' ChaCha20"},
    {"android_dp", "App Eng", "px = dp * (dpi/160); mdpi=1x(160), hdpi=1.5x(240), xhdpi=2x(320), xxhdpi=3x(480), xxxhdpi=4x(640)"},
    {"frame_budget", "App Eng", "Frame time budgets: 60Hz=16.67ms | 90Hz=11.11ms | 120Hz=8.33ms | 144Hz=6.94ms"},
    {"gguf_ram", "App Eng", "Weights_MB ~ params_B * 1000 * bpw / 8; Q8_0 KV_MB ~ 2 * layers * kv_heads * head_dim * ctx * 1.06 / 1e6"},
    {"blender_cli", "Blender CLI", "blender --background --factory-startup --python script.py -- <in> <out>; bpy.ops.import_scene.gltf / export_scene.gltf"},
    {"blender_rig", "Blender CLI", "Armature edit_bones Hips->Spine->Chest->Neck->Head + L/R UpperArm/LowerArm/Hand/UpperLeg/LowerLeg/Foot; parent_set(type='ARMATURE_AUTO')"},
    {"godot_cli", "Godot 4 CLI", "godot --headless --path <dir> [--check-only] [--script res://s.gd] [--doctool xml_dir] [--export-pack Preset out.pck]"},
    {"godot_avatar", "Godot 4 CLI", "GLTFDocument.append_from_file() -> Skeleton3D.set_bone_pose_rotation(idx, quat) + AnimationTree + CharacterBody3D.move_and_slide()"},
}};

struct CompiledExpr {
  std::mutex eval_mu;
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  double t = 0.0;
  double m = 1.0;
  double v = 0.0;
  double g = 9.80665;
  double dt = 0.016;
  exprtk::symbol_table<double> symbols;
  exprtk::expression<double> expr;
};

class ExprCache {
 public:
  static ExprCache& instance() {
    static ExprCache cache;
    return cache;
  }

  std::shared_ptr<CompiledExpr> get_or_compile(const std::string& raw_expression) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = map_.find(raw_expression);
    if (it != map_.end()) {
      lru_.splice(lru_.begin(), lru_, it->second);
      return it->second->second;
    }

    auto compiled = std::make_shared<CompiledExpr>();
    compiled->symbols.add_variable("x", compiled->x);
    compiled->symbols.add_variable("y", compiled->y);
    compiled->symbols.add_variable("z", compiled->z);
    compiled->symbols.add_variable("t", compiled->t);
    compiled->symbols.add_variable("m", compiled->m);
    compiled->symbols.add_variable("v", compiled->v);
    compiled->symbols.add_variable("g", compiled->g);
    compiled->symbols.add_variable("dt", compiled->dt);
    compiled->symbols.add_constants();
    compiled->expr.register_symbol_table(compiled->symbols);

    exprtk::parser<double> parser;
    if (!parser.compile(raw_expression, compiled->expr)) {
      return nullptr;
    }

    lru_.emplace_front(raw_expression, compiled);
    map_[raw_expression] = lru_.begin();
    if (lru_.size() > 64) {
      map_.erase(lru_.back().first);
      lru_.pop_back();
    }
    return compiled;
  }

 private:
  ExprCache() = default;
  std::mutex mu_;
  std::list<std::pair<std::string, std::shared_ptr<CompiledExpr>>> lru_;
  std::unordered_map<std::string, decltype(lru_)::iterator> map_;
};

std::string to_lower_ascii(std::string s) {
  for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

std::string base64_encode(const std::string& in) {
  static constexpr char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  int val = 0;
  int valb = -6;
  for (unsigned char c : in) {
    val = (val << 8) + c;
    valb += 8;
    while (valb >= 0) {
      out.push_back(kTbl[(val >> valb) & 0x3F]);
      valb -= 6;
    }
  }
  if (valb > -6) out.push_back(kTbl[((val << 8) >> (valb + 8)) & 0x3F]);
  while (out.size() % 4) out.push_back('=');
  return out;
}

std::string fmt_num(double v) {
  if (!std::isfinite(v)) return "undefined";
  std::ostringstream os;
  os << std::setprecision(8) << v;
  return os.str();
}

// Ultra-fast zero-allocation character guard: keeps normal voice chat at 0.00ms maths/crypto overhead
bool needs_math_or_domain_scan(const std::string& prompt) noexcept {
  for (unsigned char ch : prompt) {
    if ((ch >= '0' && ch <= '9') || ch == '+' || ch == '*' || ch == '/' || ch == '^' || ch == '=' || ch == ':') {
      return true;
    }
  }
  return prompt.find("glb") != std::string::npos || prompt.find("gltf") != std::string::npos ||
         prompt.find("hex") != std::string::npos || prompt.find("spring") != std::string::npos ||
         prompt.find("decipher") != std::string::npos || prompt.find("decode") != std::string::npos ||
         prompt.find("decrypt") != std::string::npos || prompt.find("encrypt") != std::string::npos ||
         prompt.find("cipher") != std::string::npos || prompt.find("caesar") != std::string::npos ||
         prompt.find("vigenere") != std::string::npos || prompt.find("rot13") != std::string::npos ||
         prompt.find("xor") != std::string::npos || prompt.find("base64") != std::string::npos ||
         prompt.find("hash") != std::string::npos || prompt.find("jwt") != std::string::npos ||
         prompt.find("entropy") != std::string::npos || prompt.find("factor") != std::string::npos ||
         prompt.find("sympy") != std::string::npos || prompt.find("z3") != std::string::npos ||
         prompt.find("differentiate") != std::string::npos || prompt.find("integrate") != std::string::npos ||
         prompt.find("sign") != std::string::npos || prompt.find("verify") != std::string::npos ||
         prompt.find("keygen") != std::string::npos || prompt.find("ed25519") != std::string::npos ||
         prompt.find("x25519") != std::string::npos || prompt.find("seal") != std::string::npos ||
         prompt.find("elf") != std::string::npos || prompt.find("arm64") != std::string::npos ||
         prompt.find("adrp") != std::string::npos || prompt.find("struct") != std::string::npos ||
         prompt.find("sizeof") != std::string::npos || prompt.find("crc") != std::string::npos ||
         prompt.find("lcg") != std::string::npos || prompt.find("redos") != std::string::npos ||
         prompt.find("jitter") != std::string::npos || prompt.find("vlsm") != std::string::npos ||
         prompt.find("ipv6") != std::string::npos || prompt.find("disasm") != std::string::npos ||
         prompt.find("capstone") != std::string::npos || prompt.find("f16") != std::string::npos ||
         prompt.find("q15") != std::string::npos || prompt.find("q31") != std::string::npos;
}

// Compact arbitrary-precision unsigned BigInt (base-2^32 limbs) for exact RSA/CRT/modpow math
struct BigUInt {
  std::vector<uint32_t> limbs;  // little-endian base 2^32

  BigUInt() = default;
  explicit BigUInt(uint64_t v) {
    while (v > 0) {
      limbs.push_back(static_cast<uint32_t>(v & 0xFFFFFFFFULL));
      v >>= 32;
    }
  }

  void trim() {
    while (!limbs.empty() && limbs.back() == 0) limbs.pop_back();
  }

  bool is_zero() const noexcept { return limbs.empty(); }

  int cmp(const BigUInt& o) const noexcept {
    if (limbs.size() != o.limbs.size()) return limbs.size() < o.limbs.size() ? -1 : 1;
    for (size_t i = limbs.size(); i-- > 0;) {
      if (limbs[i] != o.limbs[i]) return limbs[i] < o.limbs[i] ? -1 : 1;
    }
    return 0;
  }

  static BigUInt add(const BigUInt& a, const BigUInt& b) {
    BigUInt res;
    const size_t n = std::max(a.limbs.size(), b.limbs.size());
    res.limbs.resize(n, 0);
    uint64_t carry = 0;
    for (size_t i = 0; i < n; ++i) {
      const uint64_t va = i < a.limbs.size() ? a.limbs[i] : 0;
      const uint64_t vb = i < b.limbs.size() ? b.limbs[i] : 0;
      const uint64_t sum = va + vb + carry;
      res.limbs[i] = static_cast<uint32_t>(sum & 0xFFFFFFFFULL);
      carry = sum >> 32;
    }
    if (carry) res.limbs.push_back(static_cast<uint32_t>(carry));
    res.trim();
    return res;
  }

  static BigUInt sub(const BigUInt& a, const BigUInt& b) {
    BigUInt res;
    res.limbs.resize(a.limbs.size(), 0);
    int64_t borrow = 0;
    for (size_t i = 0; i < a.limbs.size(); ++i) {
      const int64_t va = static_cast<int64_t>(a.limbs[i]);
      const int64_t vb = i < b.limbs.size() ? static_cast<int64_t>(b.limbs[i]) : 0;
      int64_t cur = va - vb - borrow;
      if (cur < 0) {
        cur += (1LL << 32);
        borrow = 1;
      } else {
        borrow = 0;
      }
      res.limbs[i] = static_cast<uint32_t>(cur);
    }
    res.trim();
    return res;
  }

  static BigUInt mul(const BigUInt& a, const BigUInt& b) {
    if (a.is_zero() || b.is_zero()) return BigUInt{};
    BigUInt res;
    res.limbs.assign(a.limbs.size() + b.limbs.size(), 0);
    for (size_t i = 0; i < a.limbs.size(); ++i) {
      uint64_t carry = 0;
      for (size_t j = 0; j < b.limbs.size(); ++j) {
        const uint64_t cur = res.limbs[i + j] + static_cast<uint64_t>(a.limbs[i]) * b.limbs[j] + carry;
        res.limbs[i + j] = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
        carry = cur >> 32;
      }
      if (carry) res.limbs[i + b.limbs.size()] += static_cast<uint32_t>(carry);
    }
    res.trim();
    return res;
  }

  static void div_mod(const BigUInt& a, const BigUInt& b, BigUInt& q, BigUInt& r) {
    q.limbs.clear();
    r.limbs.clear();
    if (b.is_zero()) return;
    if (a.cmp(b) < 0) {
      r = a;
      return;
    }
    q.limbs.assign(a.limbs.size(), 0);
    for (size_t li = a.limbs.size(); li-- > 0;) {
      for (int bit = 31; bit >= 0; --bit) {
        // r = (r << 1) | bit
        uint32_t carry = (a.limbs[li] >> bit) & 1U;
        for (size_t k = 0; k < r.limbs.size(); ++k) {
          const uint32_t next_c = (r.limbs[k] >> 31) & 1U;
          r.limbs[k] = (r.limbs[k] << 1) | carry;
          carry = next_c;
        }
        if (carry) r.limbs.push_back(carry);
        r.trim();
        if (r.cmp(b) >= 0) {
          r = sub(r, b);
          q.limbs[li] |= (1U << bit);
        }
      }
    }
    q.trim();
    r.trim();
  }

  static BigUInt mod(const BigUInt& a, const BigUInt& m) {
    BigUInt q, r;
    div_mod(a, m, q, r);
    return r;
  }

  static BigUInt pow_mod(BigUInt base, const BigUInt& exp, const BigUInt& mod_n) {
    if (mod_n.is_zero()) return BigUInt{};
    BigUInt result(1);
    base = mod(base, mod_n);
    for (size_t li = 0; li < exp.limbs.size(); ++li) {
      const uint32_t w = exp.limbs[li];
      const int top = (li + 1 == exp.limbs.size()) ? (31 - __builtin_clz(w)) : 31;
      for (int bit = 0; bit <= top; ++bit) {
        if ((w >> bit) & 1U) result = mod(mul(result, base), mod_n);
        base = mod(mul(base, base), mod_n);
      }
    }
    return result;
  }

  static BigUInt from_dec(const std::string& s) {
    BigUInt res;
    BigUInt ten(10);
    for (unsigned char ch : s) {
      if (ch < '0' || ch > '9') continue;
      res = add(mul(res, ten), BigUInt(static_cast<uint64_t>(ch - '0')));
    }
    return res;
  }

  std::string to_dec() const {
    if (is_zero()) return "0";
    BigUInt tmp = *this;
    BigUInt billion(1000000000ULL);
    std::vector<uint32_t> chunks;
    while (!tmp.is_zero()) {
      BigUInt q, r;
      div_mod(tmp, billion, q, r);
      chunks.push_back(r.limbs.empty() ? 0U : r.limbs[0]);
      tmp = std::move(q);
    }
    std::ostringstream os;
    os << chunks.back();
    for (size_t i = chunks.size() - 1; i-- > 0;) {
      os << std::setw(9) << std::setfill('0') << chunks[i];
    }
    return os.str();
  }
};

uint64_t mul_mod_u64(uint64_t a, uint64_t b, uint64_t m) {
  return static_cast<uint64_t>((static_cast<unsigned __int128>(a) * b) % m);
}

uint64_t pow_mod_u64(uint64_t base, uint64_t exp, uint64_t m) {
  uint64_t res = 1 % m;
  base %= m;
  while (exp > 0) {
    if (exp & 1ULL) res = mul_mod_u64(res, base, m);
    base = mul_mod_u64(base, base, m);
    exp >>= 1;
  }
  return res;
}

bool is_prime_u64(uint64_t n) {
  if (n < 2) return false;
  for (uint64_t p : {2ULL, 3ULL, 5ULL, 7ULL, 11ULL, 13ULL, 17ULL, 19ULL, 23ULL, 29ULL, 31ULL, 37ULL}) {
    if (n == p) return true;
    if (n % p == 0) return false;
  }
  uint64_t d = n - 1;
  int s = 0;
  while ((d & 1ULL) == 0) {
    d >>= 1;
    ++s;
  }
  for (uint64_t a : {2ULL, 325ULL, 9375ULL, 28178ULL, 450775ULL, 9780504ULL, 1795265022ULL}) {
    if (a % n == 0) continue;
    uint64_t x = pow_mod_u64(a, d, n);
    if (x == 1 || x == n - 1) continue;
    bool comp = true;
    for (int r = 1; r < s; ++r) {
      x = mul_mod_u64(x, x, n);
      if (x == n - 1) {
        comp = false;
        break;
      }
    }
    if (comp) return false;
  }
  return true;
}

uint64_t pollard_rho_u64(uint64_t n) {
  if ((n & 1ULL) == 0) return 2;
  for (uint64_t c = 1; c < 64; ++c) {
    uint64_t x = 2;
    uint64_t y = 2;
    uint64_t d = 1;
    auto f = [&](uint64_t v) { return (mul_mod_u64(v, v, n) + c) % n; };
    while (d == 1) {
      x = f(x);
      y = f(f(y));
      const uint64_t diff = x > y ? (x - y) : (y - x);
      d = std::gcd(diff, n);
    }
    if (d != n && d > 1) return d;
  }
  return n;
}

void factor_u64_rec(uint64_t n, std::vector<uint64_t>& out) {
  if (n <= 1) return;
  if (is_prime_u64(n)) {
    out.push_back(n);
    return;
  }
  const uint64_t d = pollard_rho_u64(n);
  if (d == n) {
    out.push_back(n);
    return;
  }
  factor_u64_rec(d, out);
  factor_u64_rec(n / d, out);
}

std::string to_hex_lower(const uint8_t* data, size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(len * 2);
  for (size_t i = 0; i < len; ++i) {
    out.push_back(kHex[(data[i] >> 4) & 0xF]);
    out.push_back(kHex[data[i] & 0xF]);
  }
  return out;
}

bool hex_decode(const std::string& in, std::string& out) {
  std::string clean;
  for (unsigned char c : in) {
    if (std::isspace(c)) continue;
    if (!std::isxdigit(c)) return false;
    clean.push_back(static_cast<char>(c));
  }
  if (clean.size() < 4 || (clean.size() % 2) != 0) return false;
  out.clear();
  for (size_t i = 0; i < clean.size(); i += 2) {
    auto hex_val = [](char ch) -> int {
      if (ch >= '0' && ch <= '9') return ch - '0';
      if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
      return ch - 'A' + 10;
    };
    out.push_back(static_cast<char>((hex_val(clean[i]) << 4) | hex_val(clean[i + 1])));
  }
  return true;
}

bool base64_decode_any(const std::string& in, std::string& out) {
  std::array<int, 256> tbl{};
  tbl.fill(-1);
  for (int i = 0; i < 26; ++i) {
    tbl[static_cast<size_t>('A' + i)] = i;
    tbl[static_cast<size_t>('a' + i)] = i + 26;
  }
  for (int i = 0; i < 10; ++i) tbl[static_cast<size_t>('0' + i)] = i + 52;
  tbl[static_cast<size_t>('+')] = 62;
  tbl[static_cast<size_t>('-')] = 62;
  tbl[static_cast<size_t>('/')] = 63;
  tbl[static_cast<size_t>('_')] = 63;

  out.clear();
  int val = 0;
  int valb = -8;
  size_t valid_chars = 0;
  for (unsigned char c : in) {
    if (std::isspace(c) || c == '=') continue;
    const int d = tbl[c];
    if (d == -1) return false;
    ++valid_chars;
    val = (val << 6) + d;
    valb += 6;
    if (valb >= 0) {
      out.push_back(static_cast<char>((val >> valb) & 0xFF));
      valb -= 8;
    }
  }
  return valid_chars >= 4 && !out.empty();
}

bool base32_decode(const std::string& in, std::string& out) {
  out.clear();
  int buffer = 0;
  int bits = 0;
  size_t valid = 0;
  for (unsigned char ch : in) {
    if (std::isspace(ch) || ch == '=') continue;
    int v = -1;
    if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
    else if (ch >= 'a' && ch <= 'z') v = ch - 'a';
    else if (ch >= '2' && ch <= '7') v = 26 + (ch - '2');
    else return false;
    ++valid;
    buffer = (buffer << 5) | v;
    bits += 5;
    if (bits >= 8) {
      out.push_back(static_cast<char>((buffer >> (bits - 8)) & 0xFF));
      bits -= 8;
    }
  }
  return valid >= 8 && !out.empty();
}

bool url_decode(const std::string& in, std::string& out) {
  if (in.find('%') == std::string::npos) return false;
  out.clear();
  bool changed = false;
  for (size_t i = 0; i < in.size(); ++i) {
    if (in[i] == '%' && i + 2 < in.size() &&
        std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
        std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
      unsigned int byte = 0;
      std::sscanf(in.substr(i + 1, 2).c_str(), "%x", &byte);
      out.push_back(static_cast<char>(byte));
      i += 2;
      changed = true;
    } else {
      out.push_back(in[i]);
    }
  }
  return changed;
}

bool binary_bits_decode(const std::string& in, std::string& out) {
  std::string bits;
  for (unsigned char c : in) {
    if (c == '0' || c == '1') bits.push_back(static_cast<char>(c));
    else if (!std::isspace(c)) return false;
  }
  if (bits.size() < 16 || (bits.size() % 8) != 0) return false;
  out.clear();
  for (size_t i = 0; i < bits.size(); i += 8) {
    uint8_t byte = 0;
    for (size_t b = 0; b < 8; ++b) byte = static_cast<uint8_t>((byte << 1) | (bits[i + b] - '0'));
    out.push_back(static_cast<char>(byte));
  }
  return true;
}

double score_english_text(std::string_view s) {
  if (s.empty()) return -1e9;
  static constexpr std::array<double, 26> kFreq = {
      0.0817, 0.0149, 0.0278, 0.0425, 0.1270, 0.0223, 0.0202, 0.0609, 0.0697,
      0.0015, 0.0077, 0.0403, 0.0241, 0.0675, 0.0751, 0.0193, 0.0010, 0.0599,
      0.0633, 0.0906, 0.0276, 0.0098, 0.0236, 0.0015, 0.0197, 0.0007};
  double score = 0.0;
  size_t printable = 0;
  size_t alpha = 0;
  for (unsigned char c : s) {
    if (c >= 32 && c <= 126) ++printable;
    else if (c == '\n' || c == '\t') ++printable;
    else score -= 6.0;

    if (c == ' ') score += 1.8;
    else if (c >= 'a' && c <= 'z') {
      ++alpha;
      score += 1.0 + kFreq[static_cast<size_t>(c - 'a')] * 14.0;
    } else if (c >= 'A' && c <= 'Z') {
      ++alpha;
      score += 0.8 + kFreq[static_cast<size_t>(c - 'A')] * 12.0;
    } else if (c >= '0' && c <= '9') {
      score += 0.3;
    } else if (c == ',' || c == '.' || c == '\'' || c == '!' || c == '?' || c == ':') {
      score += 0.4;
    } else if (c != ' ') {
      score -= 0.7;
    }
  }
  if (static_cast<double>(printable) / static_cast<double>(s.size()) < 0.85) return -1e6;
  return score / static_cast<double>(s.size()) + (alpha > 0 ? 0.5 : -2.0);
}

std::string caesar_shift(std::string_view in, int shift) {
  std::string out(in);
  const int k = ((shift % 26) + 26) % 26;
  for (char& ch : out) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>('a' + (ch - 'a' + k) % 26);
    else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>('A' + (ch - 'A' + k) % 26);
  }
  return out;
}

}  // namespace

struct MathsEngine::GrimoireState {
  io::MmapReadonlyTable table;
};

MathsEngine& MathsEngine::instance() {
  static MathsEngine eng;
  return eng;
}

bool MathsEngine::load_grimoire(const char* mmap_path) {
  if (!grimoire_state_) grimoire_state_ = std::make_unique<GrimoireState>();
  return grimoire_state_->table.open_file(mmap_path, /*expected_version=*/1);
}

std::string_view MathsEngine::lookup_formula(std::string_view key) const noexcept {
  if (grimoire_state_) {
    auto hit = grimoire_state_->table.find(key);
    if (!hit.empty()) return hit;
  }
  for (const auto& entry : kBuiltinGrimoire) {
    if (key == entry.key) return entry.formula;
  }
  return {};
}

std::vector<std::string> MathsEngine::search_grimoire_domain(const std::string& prompt, size_t max_hits) const {
  if (max_hits == 0 || prompt.empty()) return {};
  const std::string lower = to_lower_ascii(prompt);
  std::vector<std::string> hits;
  for (const auto& entry : kBuiltinGrimoire) {
    if (lower.find(entry.key) != std::string::npos ||
        (std::string_view(entry.key) == "arm64_abi" && (lower.find("arm64") != std::string::npos || lower.find("aapcs") != std::string::npos)) ||
        (std::string_view(entry.key) == "page_align" && lower.find("align") != std::string::npos) ||
        (std::string_view(entry.key) == "crypto_magic" && (lower.find("crypto") != std::string::npos || lower.find("magic") != std::string::npos)) ||
        (std::string_view(entry.key) == "frame_budget" && (lower.find("120hz") != std::string::npos || lower.find("fps") != std::string::npos)) ||
        (std::string_view(entry.key) == "gguf_ram" && lower.find("gguf") != std::string::npos) ||
        (std::string_view(entry.key) == "blender_cli" && (lower.find("blender") != std::string::npos || lower.find("bpy") != std::string::npos)) ||
        (std::string_view(entry.key) == "blender_rig" && (lower.find("rig") != std::string::npos || lower.find("armature") != std::string::npos || lower.find("vrm") != std::string::npos)) ||
        (std::string_view(entry.key) == "godot_cli" && (lower.find("godot") != std::string::npos || lower.find("doctool") != std::string::npos || lower.find("gdscript") != std::string::npos)) ||
        (std::string_view(entry.key) == "godot_avatar" && (lower.find("skeleton3d") != std::string::npos || lower.find("vrm") != std::string::npos || lower.find("godot") != std::string::npos))) {
      hits.push_back(std::string("[") + entry.domain + "/" + entry.key + "] " + entry.formula);
      if (hits.size() >= max_hits) break;
    }
  }
  return hits;
}

EvalResult MathsEngine::evaluate_scalar_with_svg(
    const std::string& expression,
    double x_val,
    double x_min,
    double x_max) const {
  auto compiled = ExprCache::instance().get_or_compile(expression);
  if (!compiled) return {};

  constexpr int kSamples = 120;
  std::vector<double> xs(kSamples + 1);
  std::vector<double> ys(kSamples + 1);
  std::vector<double> finite_ys;
  finite_ys.reserve(kSamples + 1);

  double probe_val = 0.0;
  {
    std::lock_guard<std::mutex> lock(compiled->eval_mu);
    compiled->x = x_val;
    probe_val = compiled->expr.value();

    for (int i = 0; i <= kSamples; ++i) {
      const double cx = x_min + ((x_max - x_min) * i) / kSamples;
      compiled->x = cx;
      const double cy = compiled->expr.value();
      xs[i] = cx;
      ys[i] = cy;
      if (std::isfinite(cy) && std::abs(cy) < 1e6) {
        finite_ys.push_back(cy);
      }
    }
  }

  double y_min = -1.0;
  double y_max = 1.0;
  if (!finite_ys.empty()) {
    std::sort(finite_ys.begin(), finite_ys.end());
    y_min = finite_ys[finite_ys.size() / 20];
    y_max = finite_ys[(finite_ys.size() * 19) / 20];
    if (std::abs(y_max - y_min) < 1e-6) {
      y_min -= 1.0;
      y_max += 1.0;
    } else {
      const double pad = (y_max - y_min) * 0.14;
      y_min -= pad;
      y_max += pad;
    }
  }

  const auto map_x = [&](double cx) { return 40.0 + ((cx - x_min) / std::max(1e-9, x_max - x_min)) * 540.0; };
  const auto map_y = [&](double cy) { return 180.0 - ((cy - y_min) / std::max(1e-9, y_max - y_min)) * 160.0; };

  std::ostringstream svg;
  svg << "<svg viewBox=\"0 0 600 200\" xmlns=\"http://www.w3.org/2000/svg\">"
      << "<rect width=\"600\" height=\"200\" fill=\"#0b1120\" rx=\"8\"/>";

  for (int g = 0; g <= 4; ++g) {
    const double gy = 20.0 + g * 40.0;
    svg << "<line x1=\"40\" y1=\"" << gy << "\" x2=\"580\" y2=\"" << gy
        << "\" stroke=\"#1e293b\" stroke-width=\"1\"/>";
  }
  if (x_min <= 0.0 && x_max >= 0.0) {
    const double zx = map_x(0.0);
    svg << "<line x1=\"" << zx << "\" y1=\"20\" x2=\"" << zx
        << "\" y2=\"180\" stroke=\"#475569\" stroke-width=\"1.2\" stroke-dasharray=\"3,3\"/>";
  }
  if (y_min <= 0.0 && y_max >= 0.0) {
    const double zy = map_y(0.0);
    svg << "<line x1=\"40\" y1=\"" << zy << "\" x2=\"580\" y2=\"" << zy
        << "\" stroke=\"#475569\" stroke-width=\"1.2\" stroke-dasharray=\"3,3\"/>";
  }

  std::ostringstream path;
  bool pen_down = false;
  double prev_y = 0.0;
  const double span = y_max - y_min;
  for (int i = 0; i <= kSamples; ++i) {
    const double cy = ys[i];
    if (!std::isfinite(cy) || cy < y_min - span * 0.5 || cy > y_max + span * 0.5 ||
        (pen_down && std::abs(cy - prev_y) > span * 1.8)) {
      pen_down = false;
      continue;
    }
    const double px = map_x(xs[i]);
    const double py = map_y(cy);
    path << (pen_down ? " L " : " M ") << px << "," << py;
    pen_down = true;
    prev_y = cy;
  }

  svg << "<path d=\"" << path.str() << "\" fill=\"none\" stroke=\"#38bdf8\" stroke-width=\"2\"/>";
  if (std::isfinite(probe_val) && x_val >= x_min && x_val <= x_max && probe_val >= y_min && probe_val <= y_max) {
    svg << "<circle cx=\"" << map_x(x_val) << "\" cy=\"" << map_y(probe_val)
        << "\" r=\"4\" fill=\"#f43f5e\"/>";
  }
  svg << "<text x=\"44\" y=\"32\" fill=\"#94a3b8\" font-size=\"10\">max " << fmt_num(y_max) << "</text>"
      << "<text x=\"44\" y=\"176\" fill=\"#94a3b8\" font-size=\"10\">min " << fmt_num(y_min) << "</text>"
      << "</svg>";

  const double d_dx = numerical_derivative(expression, x_val);
  const double integ = numerical_integral(expression, x_min, x_max);

  nlohmann::json tab = {
      {"pluginId", "lilith-maths-engine"},
      {"title", "Maths Graph & Solver"},
      {"layout", "form"},
      {"fields",
       {
           {{"id", "expr"}, {"type", "text"}, {"label", "Expression"}, {"value", expression}},
           {{"id", "val"}, {"type", "text"}, {"label", "f(" + fmt_num(x_val) + ")"}, {"value", fmt_num(probe_val)}},
           {{"id", "deriv"}, {"type", "text"}, {"label", "f'(x) Central Diff"}, {"value", fmt_num(d_dx)}},
           {{"id", "integral"}, {"type", "text"}, {"label", "Integral [" + fmt_num(x_min) + ", " + fmt_num(x_max) + "]"}, {"value", fmt_num(integ)}},
           {{"id", "svg"}, {"type", "text"}, {"label", "Plot SVG"}, {"value", svg.str()}},
       }},
  };

  std::string summary = expression + " @ x=" + fmt_num(x_val) + " -> " + fmt_num(probe_val) +
                        " (f'=" + fmt_num(d_dx) + ")";
  return {true, probe_val, "", std::move(summary), svg.str(), tab.dump()};
}

double MathsEngine::numerical_derivative(const std::string& expression, double x_val, double h) const {
  auto compiled = ExprCache::instance().get_or_compile(expression);
  if (!compiled) return std::numeric_limits<double>::quiet_NaN();
  std::lock_guard<std::mutex> lock(compiled->eval_mu);
  auto f = [&](double xv) {
    compiled->x = xv;
    return compiled->expr.value();
  };
  return (-f(x_val + 2.0 * h) + 8.0 * f(x_val + h) - 8.0 * f(x_val - h) + f(x_val - 2.0 * h)) / (12.0 * h);
}

double MathsEngine::numerical_integral(const std::string& expression, double a, double b, int panels) const {
  auto compiled = ExprCache::instance().get_or_compile(expression);
  if (!compiled) return std::numeric_limits<double>::quiet_NaN();
  int n = std::max(4, panels + (panels % 2));
  const double h = (b - a) / n;
  std::lock_guard<std::mutex> lock(compiled->eval_mu);
  double sum = 0.0;
  for (int i = 0; i <= n; ++i) {
    compiled->x = a + i * h;
    const double y = compiled->expr.value();
    const double w = (i == 0 || i == n) ? 1.0 : ((i % 2 == 1) ? 4.0 : 2.0);
    sum += w * y;
  }
  return (h / 3.0) * sum;
}

double MathsEngine::solve_root_newton(const std::string& expression, double initial_guess, int max_iter) const {
  auto compiled = ExprCache::instance().get_or_compile(expression);
  if (!compiled) return std::numeric_limits<double>::quiet_NaN();
  double cur = initial_guess;
  for (int i = 0; i < max_iter; ++i) {
    double fx = 0.0;
    {
      std::lock_guard<std::mutex> lock(compiled->eval_mu);
      compiled->x = cur;
      fx = compiled->expr.value();
    }
    if (!std::isfinite(fx) || std::abs(fx) < 1e-10) return cur;
    const double dfx = numerical_derivative(expression, cur);
    if (!std::isfinite(dfx) || std::abs(dfx) < 1e-12) break;
    cur -= fx / dfx;
  }
  return cur;
}

std::string MathsEngine::solve_linear_system(const std::vector<std::vector<double>>& a, const std::vector<double>& b) const {
  const size_t n = b.size();
  if (n == 0 || a.size() != n) return "Invalid matrix dimensions";
  Eigen::MatrixXd mat(static_cast<Eigen::Index>(n), static_cast<Eigen::Index>(n));
  Eigen::VectorXd rhs(static_cast<Eigen::Index>(n));
  for (size_t r = 0; r < n; ++r) {
    if (a[r].size() != n) return "Matrix must be square";
    rhs(static_cast<Eigen::Index>(r)) = b[r];
    for (size_t c = 0; c < n; ++c) mat(static_cast<Eigen::Index>(r), static_cast<Eigen::Index>(c)) = a[r][c];
  }
  Eigen::VectorXd sol = mat.colPivHouseholderQr().solve(rhs);
  const double err = (mat * sol - rhs).norm();
  std::ostringstream os;
  os << "Solution=[";
  for (Eigen::Index i = 0; i < sol.size(); ++i) {
    if (i > 0) os << ", ";
    os << fmt_num(sol(i));
  }
  os << "] residual=" << fmt_num(err);
  return os.str();
}

std::string MathsEngine::kinematics_projectile(double speed_mps, double angle_deg, double g) const {
  const float rad = glm::radians(static_cast<float>(angle_deg));
  const glm::dvec2 v0(speed_mps * std::cos(rad), speed_mps * std::sin(rad));
  const double t_flight = (2.0 * v0.y) / std::max(1e-6, g);
  const double range_m = v0.x * t_flight;
  const double max_h_m = (v0.y * v0.y) / (2.0 * std::max(1e-6, g));
  std::ostringstream os;
  os << "Projectile(v0=" << fmt_num(speed_mps) << " m/s, angle=" << fmt_num(angle_deg)
     << " deg): range=" << fmt_num(range_m) << " m, apex=" << fmt_num(max_h_m)
     << " m, flight_time=" << fmt_num(t_flight) << " s";
  return os.str();
}

EvalResult MathsEngine::convert_units(double val, const std::string& from_unit, const std::string& to_unit) const {
  const std::string f = to_lower_ascii(from_unit);
  const std::string t = to_lower_ascii(to_unit);
  double out = val;
  bool ok = true;

  if (f == "deg" && t == "rad") out = val * glm::pi<double>() / 180.0;
  else if (f == "rad" && t == "deg") out = val * 180.0 / glm::pi<double>();
  else if (f == "m/s" && t == "km/h") out = val * 3.6;
  else if (f == "km/h" && t == "m/s") out = val / 3.6;
  else if (f == "mph" && t == "m/s") out = val * 0.44704;
  else if (f == "m/s" && t == "mph") out = val / 0.44704;
  else if (f == "c" && t == "f") out = (val * 9.0 / 5.0) + 32.0;
  else if (f == "f" && t == "c") out = (val - 32.0) * 5.0 / 9.0;
  else if (f == "c" && t == "k") out = val + 273.15;
  else if (f == "k" && t == "c") out = val - 273.15;
  else if (f == "ev" && t == "j") out = val * 1.602176634e-19;
  else if (f == "j" && t == "ev") out = val / 1.602176634e-19;
  else if (f == "km" && t == "mi") out = val * 0.621371192;
  else if (f == "mi" && t == "km") out = val / 0.621371192;
  else ok = false;

  if (!ok) return {};
  return {true, out, to_unit, fmt_num(val) + " " + from_unit + " = " + fmt_num(out) + " " + to_unit, "", ""};
}

std::string MathsEngine::identify_crypto_magic(uint32_t magic) const {
  switch (magic) {
    case 0x9E3779B9U: return "TEA / Golden Ratio Delta (0x9E3779B9)";
    case 0xEDB88320U: return "CRC-32 Reflected Polynomial (0xEDB88320)";
    case 0x67452301U: return "MD5 / SHA-1 Initial Vector H0 (0x67452301)";
    case 0x6A09E667U: return "SHA-256 Initial Vector H0 (0x6A09E667)";
    case 0x61707865U: return "ChaCha20 / Salsa20 Constant 'expa' (0x61707865)";
    case 0x7F454C46U: return "ELF Binary Header Magic (\\x7FELF)";
    default: return "";
  }
}

EvalResult MathsEngine::inspect_binary_value(uint64_t val) const {
  const uint32_t low32 = static_cast<uint32_t>(val & 0xFFFFFFFFULL);
  const uint32_t bswap32 = __builtin_bswap32(low32);
  float f32 = 0.0f;
  std::memcpy(&f32, &low32, sizeof(float));
  const uint64_t align_4k = (val + 4095ULL) & ~4095ULL;
  const uint64_t align_16k = (val + 16383ULL) & ~16383ULL;
  const std::string magic = identify_crypto_magic(low32);

  std::ostringstream os;
  os << "0x" << std::hex << std::uppercase << val << std::dec
     << " | u64=" << val
     << " | i32=" << static_cast<int32_t>(low32)
     << " | bswap32=0x" << std::hex << std::uppercase << bswap32 << std::dec
     << " | f32=" << fmt_num(f32)
     << " | align4K=0x" << std::hex << align_4k
     << " | align16K=0x" << align_16k << std::dec
     << " | bin=" << std::bitset<32>(low32).to_string();
  if (!magic.empty()) os << " | Crypto/Header=" << magic;

  return {true, static_cast<double>(val), "binary", os.str(), "", ""};
}

EvalResult MathsEngine::decode_arm64_offset(uint64_t pc, int64_t imm, bool is_adrp) const {
  const uint64_t base = is_adrp ? (pc & ~4095ULL) : pc;
  const int64_t delta = is_adrp ? (imm * 4096LL) : imm;
  const uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(base) + delta);
  std::ostringstream os;
  os << (is_adrp ? "ADRP" : "ADR/B") << "(PC=0x" << std::hex << pc
     << ", imm=" << std::dec << imm << ") -> target=0x" << std::hex << target;
  return {true, static_cast<double>(target), "addr", os.str(), "", ""};
}

double MathsEngine::shannon_entropy(const std::vector<uint8_t>& bytes) const {
  if (bytes.empty()) return 0.0;
  std::array<size_t, 256> counts{};
  for (uint8_t b : bytes) ++counts[b];
  double h = 0.0;
  const double inv_n = 1.0 / static_cast<double>(bytes.size());
  for (size_t c : counts) {
    if (c == 0) continue;
    const double p = static_cast<double>(c) * inv_n;
    h -= p * std::log2(p);
  }
  return h;
}

double MathsEngine::solve_root_brent(const std::string& expression, double a, double b, double tol, int max_iter) const {
  auto compiled = ExprCache::instance().get_or_compile(expression);
  if (!compiled) return std::numeric_limits<double>::quiet_NaN();
  std::lock_guard<std::mutex> lock(compiled->eval_mu);
  auto f = [&](double xv) {
    compiled->x = xv;
    return compiled->expr.value();
  };
  double fa = f(a);
  double fb = f(b);
  if (!std::isfinite(fa) || !std::isfinite(fb) || fa * fb > 0.0) {
    return solve_root_newton(expression, 0.5 * (a + b), max_iter);
  }
  if (std::abs(fa) < std::abs(fb)) {
    std::swap(a, b);
    std::swap(fa, fb);
  }
  double c = a, fc = fa, d = b - a, e = d;
  for (int iter = 0; iter < max_iter; ++iter) {
    if (std::abs(fb) < tol || std::abs(b - a) < tol) return b;
    if (std::abs(fa - fc) > 1e-14 && std::abs(fb - fc) > 1e-14) {
      const double s = (a * fb * fc) / ((fa - fb) * (fa - fc)) +
                       (b * fa * fc) / ((fb - fa) * (fb - fc)) +
                       (c * fa * fb) / ((fc - fa) * (fc - fb));
      if (s > std::min((3.0 * a + b) / 4.0, b) && s < std::max((3.0 * a + b) / 4.0, b)) {
        d = s - b;
      } else {
        d = 0.5 * (a - b);
      }
    } else {
      d = (std::abs(fa - fb) > 1e-14) ? (-fb * (b - a) / (fb - fa)) : 0.5 * (a - b);
    }
    (void)e;
    double nb = b + d;
    double fnb = f(nb);
    if (!std::isfinite(fnb)) nb = 0.5 * (a + b), fnb = f(nb);
    c = b;
    fc = fb;
    if (fa * fnb < 0.0) {
      b = nb;
      fb = fnb;
    } else {
      a = nb;
      fa = fnb;
    }
    if (std::abs(fa) < std::abs(fb)) {
      std::swap(a, b);
      std::swap(fa, fb);
    }
  }
  return b;
}

EvalResult MathsEngine::solve_quadratic_with_steps(double a, double b, double c) const {
  if (std::abs(a) < 1e-12) {
    if (std::abs(b) < 1e-12) return {false, 0.0, "", "Degenerate equation (a=0, b=0)", "", ""};
    const double x = -c / b;
    std::ostringstream os;
    os << "Linear step: " << fmt_num(b) << "*x + (" << fmt_num(c) << ") = 0 => x = " << fmt_num(x);
    return {true, x, "root", os.str(), "", ""};
  }
  const double disc = b * b - 4.0 * a * c;
  std::ostringstream os;
  os << "Step 1 (Coefficients): a=" << fmt_num(a) << ", b=" << fmt_num(b) << ", c=" << fmt_num(c)
     << " | Step 2 (Discriminant): Δ = b² - 4ac = " << fmt_num(disc);
  if (disc >= 0.0) {
    const double sd = std::sqrt(disc);
    const double x1 = (-b + sd) / (2.0 * a);
    const double x2 = (-b - sd) / (2.0 * a);
    os << " | Step 3 (Formula): x = (-b ± √Δ)/(2a) => x1=" << fmt_num(x1) << ", x2=" << fmt_num(x2);
    return {true, x1, "roots", os.str(), "", ""};
  }
  const double real_p = -b / (2.0 * a);
  const double imag_p = std::sqrt(-disc) / (2.0 * a);
  os << " | Step 3 (Complex roots): x = " << fmt_num(real_p) << " ± " << fmt_num(imag_p) << "i";
  return {true, real_p, "complex_roots", os.str(), "", ""};
}

EvalResult MathsEngine::solve_polynomial_companion(const std::vector<double>& coeffs_desc) const {
  if (coeffs_desc.size() < 2 || std::abs(coeffs_desc[0]) < 1e-12) return {};
  const size_t deg = coeffs_desc.size() - 1;
  if (deg == 2) return solve_quadratic_with_steps(coeffs_desc[0], coeffs_desc[1], coeffs_desc[2]);

  Eigen::MatrixXd comp = Eigen::MatrixXd::Zero(static_cast<Eigen::Index>(deg), static_cast<Eigen::Index>(deg));
  for (size_t i = 1; i < deg; ++i) {
    comp(static_cast<Eigen::Index>(i), static_cast<Eigen::Index>(i - 1)) = 1.0;
  }
  const double lead = coeffs_desc[0];
  for (size_t i = 0; i < deg; ++i) {
    comp(0, static_cast<Eigen::Index>(i)) = -coeffs_desc[i + 1] / lead;
  }
  Eigen::EigenSolver<Eigen::MatrixXd> es(comp, false);
  if (es.info() != Eigen::Success) return {};
  const auto& vals = es.eigenvalues();
  std::ostringstream os;
  os << "Companion Matrix Eigenvalue Roots (degree " << deg << "): [";
  double first_real = 0.0;
  for (Eigen::Index i = 0; i < vals.size(); ++i) {
    if (i > 0) os << ", ";
    const double re = vals(i).real();
    const double im = vals(i).imag();
    if (i == 0) first_real = re;
    if (std::abs(im) < 1e-8) os << fmt_num(re);
    else os << fmt_num(re) << (im >= 0 ? "+" : "-") << fmt_num(std::abs(im)) << "i";
  }
  os << "]";
  return {true, first_real, "roots", os.str(), "", ""};
}

EvalResult MathsEngine::solve_modular_pow(
    const std::string& base_dec,
    const std::string& exp_dec,
    const std::string& mod_dec) const {
  const BigUInt b = BigUInt::from_dec(base_dec);
  const BigUInt e = BigUInt::from_dec(exp_dec);
  const BigUInt m = BigUInt::from_dec(mod_dec);
  if (m.is_zero()) return {false, 0.0, "mod", "Modulus cannot be zero", "", ""};
  const BigUInt ans = BigUInt::pow_mod(b, e, m);
  const std::string dec = ans.to_dec();
  std::ostringstream os;
  os << "Exact BigInt Square-and-Multiply: (" << base_dec << "^" << exp_dec << ") mod " << mod_dec << " = " << dec;
  return {true, std::strtod(dec.c_str(), nullptr), "mod", os.str(), "", ""};
}

EvalResult MathsEngine::solve_mod_inverse(const std::string& a_dec, const std::string& mod_dec) const {
  const uint64_t a0 = std::strtoull(a_dec.c_str(), nullptr, 10);
  const uint64_t m0 = std::strtoull(mod_dec.c_str(), nullptr, 10);
  if (m0 <= 1) return {};
  int64_t r0 = static_cast<int64_t>(m0);
  int64_t r1 = static_cast<int64_t>(a0 % m0);
  int64_t t0 = 0;
  int64_t t1 = 1;
  while (r1 != 0) {
    const int64_t q = r0 / r1;
    const int64_t nr = r0 - q * r1;
    const int64_t nt = t0 - q * t1;
    r0 = r1;
    r1 = nr;
    t0 = t1;
    t1 = nt;
  }
  if (r0 != 1) {
    return {true, 0.0, "modinv", "No inverse: gcd(" + a_dec + ", " + mod_dec + ") = " + std::to_string(r0), "", ""};
  }
  const int64_t inv = (t0 % static_cast<int64_t>(m0) + static_cast<int64_t>(m0)) % static_cast<int64_t>(m0);
  std::ostringstream os;
  os << "Extended GCD: " << a_dec << "^(-1) mod " << mod_dec << " = " << inv
     << " (check: (" << a_dec << " * " << inv << ") mod " << mod_dec << " = 1)";
  return {true, static_cast<double>(inv), "modinv", os.str(), "", ""};
}

EvalResult MathsEngine::factor_integer_steps(uint64_t n) const {
  if (n < 2) return {false, 0.0, "factor", "Integer must be >= 2", "", ""};
  std::vector<uint64_t> facs;
  factor_u64_rec(n, facs);
  std::sort(facs.begin(), facs.end());
  std::ostringstream os;
  os << "Miller-Rabin + Pollard Rho Factorization of " << n << " = ";
  for (size_t i = 0; i < facs.size(); ++i) {
    if (i > 0) os << " * ";
    os << facs[i];
  }
  if (facs.size() == 1) os << " (PRIME)";
  return {true, static_cast<double>(facs.front()), "factors", os.str(), "", ""};
}

EvalResult MathsEngine::solve_crt_steps(const std::vector<std::pair<int64_t, int64_t>>& congruences) const {
  if (congruences.empty()) return {};
  int64_t x = congruences[0].first;
  int64_t m = congruences[0].second;
  if (m <= 0) return {};
  x = ((x % m) + m) % m;
  for (size_t i = 1; i < congruences.size(); ++i) {
    const int64_t a2 = congruences[i].first;
    const int64_t m2 = congruences[i].second;
    if (m2 <= 0) return {};
    const int64_t g = std::gcd(m, m2);
    if ((a2 - x) % g != 0) {
      return {true, 0.0, "crt", "CRT inconsistent system (no solution)", "", ""};
    }
    const int64_t mod_step = m2 / g;
    int64_t r0 = mod_step, r1 = ((m / g) % mod_step + mod_step) % mod_step, t0 = 0, t1 = 1;
    while (r1 != 0) {
      const int64_t q = r0 / r1;
      const int64_t nr = r0 - q * r1;
      const int64_t nt = t0 - q * t1;
      r0 = r1; r1 = nr; t0 = t1; t1 = nt;
    }
    const int64_t inv = ((t0 % mod_step) + mod_step) % mod_step;
    const int64_t k = ((((a2 - x) / g) % mod_step + mod_step) % mod_step * inv) % mod_step;
    x += m * k;
    m *= mod_step;
    x = ((x % m) + m) % m;
  }
  std::ostringstream os;
  os << "Chinese Remainder Theorem: x ≡ " << x << " (mod " << m << ")";
  return {true, static_cast<double>(x), "crt", os.str(), "", ""};
}

EvalResult MathsEngine::auto_decipher(const std::string& input) const {
  if (input.empty()) return {};
  std::string current = input;
  while (!current.empty() && std::isspace(static_cast<unsigned char>(current.back()))) current.pop_back();
  while (!current.empty() && std::isspace(static_cast<unsigned char>(current.front()))) current.erase(current.begin());

  std::vector<std::string> trace;
  for (int layer = 0; layer < 5; ++layer) {
    std::string decoded;
    if (url_decode(current, decoded) && decoded != current) {
      trace.push_back("URL-Decode -> " + decoded);
      current = std::move(decoded);
      continue;
    }
    if (binary_bits_decode(current, decoded)) {
      trace.push_back("8-bit Binary -> " + decoded);
      current = std::move(decoded);
      continue;
    }
    if (hex_decode(current, decoded) && score_english_text(decoded) > -50.0) {
      trace.push_back("Hex -> " + decoded);
      current = std::move(decoded);
      continue;
    }
    if (base64_decode_any(current, decoded) && score_english_text(decoded) > -50.0) {
      trace.push_back("Base64 -> " + decoded);
      current = std::move(decoded);
      continue;
    }
    if (base32_decode(current, decoded) && score_english_text(decoded) > -50.0) {
      trace.push_back("Base32 -> " + decoded);
      current = std::move(decoded);
      continue;
    }
    break;
  }

  // Try Classical Caesar/ROT-N and Single-Byte XOR frequency attacks on text/hex payloads
  const double base_score = score_english_text(current);
  double best_rot_score = base_score;
  int best_rot = 0;
  std::string best_rot_text;
  for (int shift = 1; shift < 26; ++shift) {
    std::string cand = caesar_shift(current, shift);
    const double sc = score_english_text(cand);
    if (sc > best_rot_score + 0.15) {
      best_rot_score = sc;
      best_rot = shift;
      best_rot_text = std::move(cand);
    }
  }

  std::string xor_src = current;
  std::string hex_raw;
  if (hex_decode(current, hex_raw)) xor_src = hex_raw;

  double best_xor_score = base_score;
  uint8_t best_xor_key = 0;
  std::string best_xor_text;
  if (xor_src.size() >= 6) {
    for (int key = 1; key <= 255; ++key) {
      std::string cand = xor_src;
      for (char& ch : cand) ch = static_cast<char>(static_cast<uint8_t>(ch) ^ static_cast<uint8_t>(key));
      const double sc = score_english_text(cand);
      if (sc > best_xor_score + 0.35) {
        best_xor_score = sc;
        best_xor_key = static_cast<uint8_t>(key);
        best_xor_text = std::move(cand);
      }
    }
  }

  if (!best_xor_text.empty() && best_xor_score >= best_rot_score) {
    trace.push_back("Single-Byte XOR (key=0x" + to_hex_lower(&best_xor_key, 1) + ") -> " + best_xor_text);
    current = best_xor_text;
  } else if (!best_rot_text.empty()) {
    trace.push_back("Caesar/ROT+" + std::to_string(best_rot) + " -> " + best_rot_text);
    current = best_rot_text;
  }

  if (trace.empty()) return {};
  std::ostringstream os;
  os << "Auto-Decipher (" << trace.size() << " layer(s)): ";
  for (size_t i = 0; i < trace.size(); ++i) {
    if (i > 0) os << " || ";
    os << trace[i];
  }
  return {true, static_cast<double>(trace.size()), "decipher", os.str(), "", ""};
}

EvalResult MathsEngine::identify_and_verify_hash(const std::string& hash_or_jwt, const std::string& candidate) const {
  if (hash_or_jwt.empty()) return {};
  // 1. JWT Header.Payload.Sig decoder
  const size_t d1 = hash_or_jwt.find('.');
  const size_t d2 = (d1 == std::string::npos) ? std::string::npos : hash_or_jwt.find('.', d1 + 1);
  if (d1 != std::string::npos && d2 != std::string::npos) {
    std::string hdr, pay;
    if (base64_decode_any(hash_or_jwt.substr(0, d1), hdr) &&
        base64_decode_any(hash_or_jwt.substr(d1 + 1, d2 - d1 - 1), pay)) {
      return {true, 1.0, "jwt", "JWT Decoded -> Header: " + hdr + " | Payload: " + pay, "", ""};
    }
  }

  bool all_hex = !hash_or_jwt.empty();
  for (unsigned char c : hash_or_jwt) {
    if (!std::isxdigit(c)) {
      all_hex = false;
      break;
    }
  }

  std::string kind = "Unknown";
  if (hash_or_jwt.rfind("$argon2id$", 0) == 0) kind = "Argon2id";
  else if (hash_or_jwt.rfind("$2a$", 0) == 0 || hash_or_jwt.rfind("$2b$", 0) == 0 || hash_or_jwt.rfind("$2y$", 0) == 0) kind = "bcrypt";
  else if (all_hex && hash_or_jwt.size() == 32) kind = "MD5 / NTLM (128-bit)";
  else if (all_hex && hash_or_jwt.size() == 40) kind = "SHA-1 (160-bit)";
  else if (all_hex && hash_or_jwt.size() == 64) kind = "SHA-256 / BLAKE2s-256 (256-bit)";
  else if (all_hex && hash_or_jwt.size() == 128) kind = "SHA-512 / BLAKE2b-512 (512-bit)";

  std::string verify_note;
  if (!candidate.empty()) {
    uint8_t b2[32]{};
    crypto_generichash(b2, sizeof(b2), reinterpret_cast<const unsigned char*>(candidate.data()), candidate.size(), nullptr, 0);
    const std::string b2_hex = to_hex_lower(b2, sizeof(b2));
#if defined(LILITH_HAS_OPENSSL)
    uint8_t s256[32]{};
    unsigned int s_len = 0;
    EVP_Digest(candidate.data(), candidate.size(), s256, &s_len, EVP_sha256(), nullptr);
    const std::string s256_hex = to_hex_lower(s256, s_len);
    const std::string low_h = to_lower_ascii(hash_or_jwt);
    if (low_h == s256_hex) verify_note = " | VERIFIED MATCH (SHA-256)";
    else if (low_h == b2_hex) verify_note = " | VERIFIED MATCH (BLAKE2b-256)";
    else verify_note = " | Mismatch vs candidate";
#else
    if (to_lower_ascii(hash_or_jwt) == b2_hex) verify_note = " | VERIFIED MATCH (BLAKE2b-256)";
#endif
  }

  return {true, static_cast<double>(hash_or_jwt.size() * 4), "hash", "Hash Type: " + kind + verify_note, "", ""};
}

EvalResult MathsEngine::encrypt_xchacha20_argon2(const std::string& plaintext, const std::string& passphrase) const {
  if (sodium_init() < 0 || plaintext.empty() || passphrase.empty()) return {};
  std::vector<uint8_t> salt(crypto_pwhash_SALTBYTES);
  std::vector<uint8_t> nonce(crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
  randombytes_buf(salt.data(), salt.size());
  randombytes_buf(nonce.data(), nonce.size());

  uint8_t key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES]{};
  if (crypto_pwhash(
          key,
          sizeof(key),
          passphrase.data(),
          passphrase.size(),
          salt.data(),
          crypto_pwhash_OPSLIMIT_INTERACTIVE,
          crypto_pwhash_MEMLIMIT_INTERACTIVE,
          crypto_pwhash_ALG_ARGON2ID13) != 0) {
    return {};
  }

  std::vector<uint8_t> ct(plaintext.size() + crypto_aead_xchacha20poly1305_ietf_ABYTES);
  unsigned long long ct_len = 0;
  crypto_aead_xchacha20poly1305_ietf_encrypt(
      ct.data(),
      &ct_len,
      reinterpret_cast<const unsigned char*>(plaintext.data()),
      plaintext.size(),
      nullptr,
      0,
      nullptr,
      nonce.data(),
      key);
  sodium_memzero(key, sizeof(key));

  std::string packed;
  packed.append(reinterpret_cast<const char*>(salt.data()), salt.size());
  packed.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
  packed.append(reinterpret_cast<const char*>(ct.data()), static_cast<size_t>(ct_len));
  const std::string b64 = base64_encode(packed);
  return {true, static_cast<double>(ct_len), "xchacha20", "XChaCha20-Poly1305 (Argon2id): " + b64, "", ""};
}

EvalResult MathsEngine::decrypt_xchacha20_argon2(const std::string& b64_blob, const std::string& passphrase) const {
  std::string packed;
  if (sodium_init() < 0 || passphrase.empty() || !base64_decode_any(b64_blob, packed)) return {};
  const size_t min_len = crypto_pwhash_SALTBYTES + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES +
                         crypto_aead_xchacha20poly1305_ietf_ABYTES;
  if (packed.size() < min_len) return {};

  const uint8_t* p = reinterpret_cast<const uint8_t*>(packed.data());
  const uint8_t* salt = p;
  const uint8_t* nonce = p + crypto_pwhash_SALTBYTES;
  const uint8_t* ct = nonce + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
  const size_t ct_len = packed.size() - crypto_pwhash_SALTBYTES - crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;

  uint8_t key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES]{};
  if (crypto_pwhash(
          key,
          sizeof(key),
          passphrase.data(),
          passphrase.size(),
          salt,
          crypto_pwhash_OPSLIMIT_INTERACTIVE,
          crypto_pwhash_MEMLIMIT_INTERACTIVE,
          crypto_pwhash_ALG_ARGON2ID13) != 0) {
    return {};
  }

  std::string pt(ct_len, '\0');
  unsigned long long pt_len = 0;
  const int rc = crypto_aead_xchacha20poly1305_ietf_decrypt(
      reinterpret_cast<unsigned char*>(pt.data()),
      &pt_len,
      nullptr,
      ct,
      ct_len,
      nullptr,
      0,
      nonce,
      key);
  sodium_memzero(key, sizeof(key));
  if (rc != 0) return {false, 0.0, "xchacha20", "Decryption failed (wrong passphrase or tampered ciphertext)", "", ""};
  pt.resize(static_cast<size_t>(pt_len));
  return {true, static_cast<double>(pt_len), "plaintext", "Decrypted XChaCha20-Poly1305: " + pt, "", ""};
}

EvalResult MathsEngine::scan_blob_entropy(const std::string& file_path, size_t window_size) const {
  std::ifstream ifs(file_path, std::ios::binary);
  if (!ifs.is_open()) return {false, 0.0, "entropy", "Cannot open file: " + file_path, "", ""};
  const size_t w = std::max<size_t>(64, std::min<size_t>(window_size, 4096));
  std::vector<uint8_t> buf(w);
  size_t offset = 0;
  size_t high_entropy_blocks = 0;
  double max_h = 0.0;
  double sum_h = 0.0;
  size_t blocks = 0;
  size_t first_high_off = 0;

  while (ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(w)) || ifs.gcount() > 0) {
    const size_t got = static_cast<size_t>(ifs.gcount());
    if (got < 32) break;
    std::vector<uint8_t> slice(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(got));
    const double h = shannon_entropy(slice);
    sum_h += h;
    max_h = std::max(max_h, h);
    if (h >= 7.2) {
      if (high_entropy_blocks == 0) first_high_off = offset;
      ++high_entropy_blocks;
    }
    ++blocks;
    offset += got;
    if (blocks >= 4096) break;
  }
  if (blocks == 0) return {};
  const double avg_h = sum_h / static_cast<double>(blocks);
  std::ostringstream os;
  os << "Entropy Scan (" << file_path << "): windows=" << blocks << ", avg=" << fmt_num(avg_h)
     << " b/B, max=" << fmt_num(max_h) << " b/B, packed/encrypted(H>=7.2)=" << high_entropy_blocks;
  if (high_entropy_blocks > 0) os << " (first @ 0x" << std::hex << first_high_off << std::dec << ")";
  return {true, max_h, "bits/byte", os.str(), "", ""};
}

// ---------------------------------------------------------------------------
// Asymmetric Key Signer, Signature Verifier & Key/Envelope Decryption
// ---------------------------------------------------------------------------
EvalResult MathsEngine::generate_ed25519_keypair(const std::string& wrap_passphrase) const {
  if (sodium_init() < 0) return {};
  uint8_t pk[crypto_sign_PUBLICKEYBYTES]{};
  uint8_t sk[crypto_sign_SECRETKEYBYTES]{};
  uint8_t x25519_pk[crypto_scalarmult_curve25519_BYTES]{};
  crypto_sign_keypair(pk, sk);
  (void)crypto_sign_ed25519_pk_to_curve25519(x25519_pk, pk);

  const std::string pk_b64 = base64_encode(std::string(reinterpret_cast<const char*>(pk), sizeof(pk)));
  const std::string xpk_b64 = base64_encode(std::string(reinterpret_cast<const char*>(x25519_pk), sizeof(x25519_pk)));
  const std::string sk_raw(reinterpret_cast<const char*>(sk), sizeof(sk));
  sodium_memzero(sk, sizeof(sk));

  std::string sk_field;
  std::string sk_label;
  if (!wrap_passphrase.empty()) {
    std::vector<uint8_t> salt(crypto_pwhash_SALTBYTES);
    std::vector<uint8_t> nonce(crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
    randombytes_buf(salt.data(), salt.size());
    randombytes_buf(nonce.data(), nonce.size());
    uint8_t wrap_key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES]{};
    const int krc = crypto_pwhash(
        wrap_key, sizeof(wrap_key), wrap_passphrase.data(), wrap_passphrase.size(), salt.data(),
        crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE, crypto_pwhash_ALG_ARGON2ID13);
    if (krc == 0) {
      std::vector<uint8_t> ct(sk_raw.size() + crypto_aead_xchacha20poly1305_ietf_ABYTES);
      unsigned long long ct_len = 0;
      crypto_aead_xchacha20poly1305_ietf_encrypt(
          ct.data(), &ct_len, reinterpret_cast<const unsigned char*>(sk_raw.data()), sk_raw.size(),
          nullptr, 0, nullptr, nonce.data(), wrap_key);
      std::string packed;
      packed.append(reinterpret_cast<const char*>(salt.data()), salt.size());
      packed.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
      packed.append(reinterpret_cast<const char*>(ct.data()), static_cast<size_t>(ct_len));
      sk_field = "LILITHKEY:" + base64_encode(packed);
      sk_label = "wrapped_sk";
    }
    sodium_memzero(wrap_key, sizeof(wrap_key));
  }
  if (sk_field.empty()) {
    sk_field = base64_encode(sk_raw);
    sk_label = "sk_b64";
  }

  std::ostringstream os;
  os << "Ed25519 Keypair Generated | pk_b64=" << pk_b64
     << " | x25519_pk_b64=" << xpk_b64
     << " | " << sk_label << "=" << sk_field;
  return {true, 256.0, "ed25519", os.str(), "", ""};
}

EvalResult MathsEngine::sign_payload(
    const std::string& message,
    const std::string& key_or_wrapped_or_pem,
    const std::string& passphrase) const {
  if (sodium_init() < 0 || message.empty() || key_or_wrapped_or_pem.empty()) return {};

  // 1. HMAC-SHA256 when prefixed with "hmac:"
  if (key_or_wrapped_or_pem.rfind("hmac:", 0) == 0) {
    const std::string secret = key_or_wrapped_or_pem.substr(5);
#if defined(LILITH_HAS_OPENSSL)
    unsigned char mac[EVP_MAX_MD_SIZE]{};
    unsigned int mac_len = 0;
    HMAC(EVP_sha256(), secret.data(), static_cast<int>(secret.size()),
         reinterpret_cast<const unsigned char*>(message.data()), message.size(), mac, &mac_len);
    const std::string hex = to_hex_lower(mac, mac_len);
    const std::string b64 = base64_encode(std::string(reinterpret_cast<const char*>(mac), mac_len));
    sodium_memzero(mac, sizeof(mac));
    return {true, static_cast<double>(mac_len * 8), "hmac-sha256",
            "Signed (HMAC-SHA256, " + std::to_string(message.size()) + " B) | sig_b64=" + b64 + " | sig_hex=" + hex,
            "", ""};
#else
    return {};
#endif
  }

  // 2. OpenSSL PEM Private Key (RSA / ECDSA / Ed25519)
  if (key_or_wrapped_or_pem.find("-----BEGIN") != std::string::npos) {
#if defined(LILITH_HAS_OPENSSL)
    BIO* bio = BIO_new_mem_buf(key_or_wrapped_or_pem.data(), static_cast<int>(key_or_wrapped_or_pem.size()));
    if (!bio) return {};
    EVP_PKEY* pkey = PEM_read_bio_PrivateKey(
        bio, nullptr, nullptr, passphrase.empty() ? nullptr : const_cast<char*>(passphrase.c_str()));
    BIO_free(bio);
    if (!pkey) return {false, 0.0, "pem_sign", "Failed to read PEM private key (check key format/passphrase)", "", ""};
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    size_t sig_len = 0;
    std::string sig_b64;
    if (ctx) {
      const int pkey_id = EVP_PKEY_base_id(pkey);
      const EVP_MD* md = (pkey_id == EVP_PKEY_ED25519 || pkey_id == EVP_PKEY_ED448) ? nullptr : EVP_sha256();
      if (EVP_DigestSignInit(ctx, nullptr, md, nullptr, pkey) == 1 &&
          EVP_DigestSign(ctx, nullptr, &sig_len, reinterpret_cast<const unsigned char*>(message.data()), message.size()) == 1) {
        std::vector<uint8_t> sig(sig_len);
        if (EVP_DigestSign(ctx, sig.data(), &sig_len, reinterpret_cast<const unsigned char*>(message.data()), message.size()) == 1) {
          sig_b64 = base64_encode(std::string(reinterpret_cast<const char*>(sig.data()), sig_len));
        }
      }
      EVP_MD_CTX_free(ctx);
    }
    const int bits = EVP_PKEY_bits(pkey);
    EVP_PKEY_free(pkey);
    if (sig_b64.empty()) return {false, 0.0, "pem_sign", "OpenSSL EVP_DigestSign failed", "", ""};
    return {true, static_cast<double>(bits), "pem_sig",
            "Signed (" + std::to_string(bits) + "-bit PEM key, " + std::to_string(message.size()) + " B) | sig_b64=" + sig_b64,
            "", ""};
#else
    return {false, 0.0, "pem_sign", "OpenSSL unavailable in current build", "", ""};
#endif
  }

  // 3. Raw or LILITHKEY-wrapped Ed25519 secret key
  std::string sk_bytes;
  if (key_or_wrapped_or_pem.rfind("LILITHKEY:", 0) == 0) {
    if (passphrase.empty()) return {false, 0.0, "ed25519", "Passphrase required for LILITHKEY-wrapped signing key", "", ""};
    const auto dec = decrypt_xchacha20_argon2(key_or_wrapped_or_pem.substr(10), passphrase);
    if (!dec.ok) return {false, 0.0, "ed25519", "Wrapped key decryption failed", "", ""};
    const size_t pos = dec.latexOrSummary.find(": ");
    if (pos != std::string::npos) sk_bytes = dec.latexOrSummary.substr(pos + 2);
  } else if (!base64_decode_any(key_or_wrapped_or_pem, sk_bytes)) {
    hex_decode(key_or_wrapped_or_pem, sk_bytes);
  }

  if (sk_bytes.size() == crypto_sign_SEEDBYTES) {
    uint8_t pk[crypto_sign_PUBLICKEYBYTES]{};
    uint8_t sk[crypto_sign_SECRETKEYBYTES]{};
    crypto_sign_seed_keypair(pk, sk, reinterpret_cast<const unsigned char*>(sk_bytes.data()));
    sk_bytes.assign(reinterpret_cast<const char*>(sk), sizeof(sk));
    sodium_memzero(sk, sizeof(sk));
  }
  if (sk_bytes.size() != crypto_sign_SECRETKEYBYTES) {
    if (!sk_bytes.empty()) sodium_memzero(sk_bytes.data(), sk_bytes.size());
    return {false, 0.0, "ed25519", "Invalid Ed25519 secret key length (expected 64-byte sk or 32-byte seed)", "", ""};
  }

  uint8_t sig[crypto_sign_BYTES]{};
  unsigned long long sig_len = 0;
  crypto_sign_detached(sig, &sig_len,
                       reinterpret_cast<const unsigned char*>(message.data()), message.size(),
                       reinterpret_cast<const unsigned char*>(sk_bytes.data()));
  sodium_memzero(sk_bytes.data(), sk_bytes.size());

  const std::string sig_b64 = base64_encode(std::string(reinterpret_cast<const char*>(sig), static_cast<size_t>(sig_len)));
  const std::string sig_hex = to_hex_lower(sig, static_cast<size_t>(sig_len));
  return {true, static_cast<double>(sig_len * 8), "ed25519",
          "Signed (Ed25519, " + std::to_string(message.size()) + " B) | sig_b64=" + sig_b64 + " | sig_hex=" + sig_hex,
          "", ""};
}

EvalResult MathsEngine::verify_signature(
    const std::string& message,
    const std::string& sig_b64_or_hex,
    const std::string& pub_key_or_pem) const {
  if (sodium_init() < 0 || message.empty() || sig_b64_or_hex.empty() || pub_key_or_pem.empty()) return {};

  std::string sig_bytes;
  if (!hex_decode(sig_b64_or_hex, sig_bytes) && !base64_decode_any(sig_b64_or_hex, sig_bytes)) {
    return {false, 0.0, "verify", "Signature must be valid Base64 or Hex", "", ""};
  }

  if (pub_key_or_pem.rfind("hmac:", 0) == 0) {
#if defined(LILITH_HAS_OPENSSL)
    const std::string secret = pub_key_or_pem.substr(5);
    unsigned char mac[EVP_MAX_MD_SIZE]{};
    unsigned int mac_len = 0;
    HMAC(EVP_sha256(), secret.data(), static_cast<int>(secret.size()),
         reinterpret_cast<const unsigned char*>(message.data()), message.size(), mac, &mac_len);
    const bool ok = (sig_bytes.size() == mac_len) &&
                    (sodium_memcmp(sig_bytes.data(), mac, mac_len) == 0);
    sodium_memzero(mac, sizeof(mac));
    return {true, ok ? 1.0 : 0.0, "verify", ok ? "HMAC-SHA256 VALID (Match)" : "HMAC-SHA256 INVALID", "", ""};
#else
    return {};
#endif
  }

  if (pub_key_or_pem.find("-----BEGIN") != std::string::npos) {
#if defined(LILITH_HAS_OPENSSL)
    BIO* bio = BIO_new_mem_buf(pub_key_or_pem.data(), static_cast<int>(pub_key_or_pem.size()));
    if (!bio) return {};
    EVP_PKEY* pkey = PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!pkey) return {false, 0.0, "verify", "Failed to parse PEM public key", "", ""};
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    int rc = 0;
    if (ctx) {
      const int pkey_id = EVP_PKEY_base_id(pkey);
      const EVP_MD* md = (pkey_id == EVP_PKEY_ED25519 || pkey_id == EVP_PKEY_ED448) ? nullptr : EVP_sha256();
      if (EVP_DigestVerifyInit(ctx, nullptr, md, nullptr, pkey) == 1) {
        rc = EVP_DigestVerify(ctx, reinterpret_cast<const unsigned char*>(sig_bytes.data()), sig_bytes.size(),
                              reinterpret_cast<const unsigned char*>(message.data()), message.size());
      }
      EVP_MD_CTX_free(ctx);
    }
    EVP_PKEY_free(pkey);
    const bool ok = (rc == 1);
    return {true, ok ? 1.0 : 0.0, "verify", ok ? "PEM Signature VALID" : "PEM Signature INVALID", "", ""};
#else
    return {};
#endif
  }

  std::string pk_bytes;
  if (!hex_decode(pub_key_or_pem, pk_bytes) && !base64_decode_any(pub_key_or_pem, pk_bytes)) {
    return {false, 0.0, "verify", "Public key must be Base64, Hex, or PEM", "", ""};
  }
  if (pk_bytes.size() != crypto_sign_PUBLICKEYBYTES || sig_bytes.size() != crypto_sign_BYTES) {
    return {false, 0.0, "verify", "Invalid Ed25519 key (32 B) or signature (64 B) size", "", ""};
  }
  const int rc = crypto_sign_verify_detached(
      reinterpret_cast<const unsigned char*>(sig_bytes.data()),
      reinterpret_cast<const unsigned char*>(message.data()),
      message.size(),
      reinterpret_cast<const unsigned char*>(pk_bytes.data()));
  const bool ok = (rc == 0);
  return {true, ok ? 1.0 : 0.0, "verify", ok ? "Ed25519 Signature VALID" : "Ed25519 Signature INVALID", "", ""};
}

EvalResult MathsEngine::seal_for_public_key(const std::string& plaintext, const std::string& recipient_pub_b64) const {
  if (sodium_init() < 0 || plaintext.empty() || recipient_pub_b64.empty()) return {};
  std::string pk_bytes;
  if (!hex_decode(recipient_pub_b64, pk_bytes) && !base64_decode_any(recipient_pub_b64, pk_bytes)) return {};
  if (pk_bytes.size() != crypto_box_PUBLICKEYBYTES) return {};

  // Accept either Curve25519 X25519 pk directly or try converting if explicitly marked Ed25519 via prefix
  uint8_t seal_pk[crypto_box_PUBLICKEYBYTES]{};
  std::memcpy(seal_pk, pk_bytes.data(), crypto_box_PUBLICKEYBYTES);

  std::vector<uint8_t> sealed(plaintext.size() + crypto_box_SEALBYTES);
  if (crypto_box_seal(sealed.data(), reinterpret_cast<const unsigned char*>(plaintext.data()),
                      plaintext.size(), seal_pk) != 0) {
    return {};
  }
  const std::string out_b64 = base64_encode(std::string(reinterpret_cast<const char*>(sealed.data()), sealed.size()));
  return {true, static_cast<double>(sealed.size()), "sealed_box", "X25519 Sealed-Box: " + out_b64, "", ""};
}

EvalResult MathsEngine::decrypt_with_private_key(
    const std::string& b64_sealed_or_wrapped_key,
    const std::string& key_or_passphrase,
    const std::string& pub_b64_opt) const {
  if (sodium_init() < 0 || b64_sealed_or_wrapped_key.empty() || key_or_passphrase.empty()) return {};

  // Mode 1: Decrypt an encrypted PEM private key -> extract algorithm, bit strength, and SHA-256 SPKI fingerprint
  if (b64_sealed_or_wrapped_key.find("-----BEGIN") != std::string::npos) {
#if defined(LILITH_HAS_OPENSSL)
    BIO* bio = BIO_new_mem_buf(b64_sealed_or_wrapped_key.data(), static_cast<int>(b64_sealed_or_wrapped_key.size()));
    if (!bio) return {};
    EVP_PKEY* pkey = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, const_cast<char*>(key_or_passphrase.c_str()));
    BIO_free(bio);
    if (!pkey) return {false, 0.0, "key_decrypt", "PEM private key decryption failed (bad passphrase or format)", "", ""};
    const int bits = EVP_PKEY_bits(pkey);
    unsigned char spki_digest[32]{};
    unsigned int spki_dlen = 0;
    int der_len = i2d_PUBKEY(pkey, nullptr);
    if (der_len > 0) {
      std::vector<unsigned char> der(static_cast<size_t>(der_len));
      unsigned char* p = der.data();
      i2d_PUBKEY(pkey, &p);
      EVP_Digest(der.data(), der.size(), spki_digest, &spki_dlen, EVP_sha256(), nullptr);
    }
    // Export unencrypted PKCS8 PEM into temporary memory BIO if user explicitly unwraps keystore
    BIO* out_bio = BIO_new(BIO_s_mem());
    std::string unencrypted_pem;
    if (out_bio && PEM_write_bio_PrivateKey(out_bio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1) {
      BUF_MEM* bptr = nullptr;
      BIO_get_mem_ptr(out_bio, &bptr);
      if (bptr && bptr->data && bptr->length > 0) {
        unencrypted_pem.assign(bptr->data, bptr->length);
      }
    }
    if (out_bio) BIO_free(out_bio);
    EVP_PKEY_free(pkey);
    const std::string fp_hex = to_hex_lower(spki_digest, spki_dlen);
    std::ostringstream os;
    os << "Decrypted PEM Private Key (" << bits << "-bit, SPKI SHA-256=" << fp_hex << ")\n" << unencrypted_pem;
    if (!unencrypted_pem.empty()) OPENSSL_cleanse(unencrypted_pem.data(), unencrypted_pem.size());
    return {true, static_cast<double>(bits), "pem_key", os.str(), "", ""};
#else
    return {false, 0.0, "key_decrypt", "OpenSSL unavailable for PEM key decryption", "", ""};
#endif
  }

  // Mode 2: Decrypt LILITHKEY: Argon2id + XChaCha20-Poly1305 wrapped key blob
  if (b64_sealed_or_wrapped_key.rfind("LILITHKEY:", 0) == 0) {
    const auto res = decrypt_xchacha20_argon2(b64_sealed_or_wrapped_key.substr(10), key_or_passphrase);
    if (!res.ok) return {false, 0.0, "key_decrypt", "Wrapped key unwrap failed (wrong passphrase)", "", ""};
    const size_t pos = res.latexOrSummary.find(": ");
    const std::string raw_sk = (pos != std::string::npos) ? res.latexOrSummary.substr(pos + 2) : res.latexOrSummary;
    const std::string raw_b64 = base64_encode(raw_sk);
    return {true, static_cast<double>(raw_sk.size() * 8), "unwrapped_key",
            "Decrypted Key (" + std::to_string(raw_sk.size()) + " B) | key_b64=" + raw_b64, "", ""};
  }

  // Mode 3: Decrypt X25519 / Ed25519 Sealed Box (crypto_box_seal_open)
  std::string cipher_bytes, sk_bytes;
  if (!base64_decode_any(b64_sealed_or_wrapped_key, cipher_bytes) || cipher_bytes.size() < crypto_box_SEALBYTES) {
    return {false, 0.0, "seal_open", "Invalid sealed-box ciphertext", "", ""};
  }
  if (!hex_decode(key_or_passphrase, sk_bytes) && !base64_decode_any(key_or_passphrase, sk_bytes)) {
    return {false, 0.0, "seal_open", "Invalid X25519/Ed25519 private key encoding", "", ""};
  }

  uint8_t x_pk[crypto_box_PUBLICKEYBYTES]{};
  uint8_t x_sk[crypto_box_SECRETKEYBYTES]{};
  if (sk_bytes.size() == crypto_sign_SECRETKEYBYTES) {
    (void)crypto_sign_ed25519_sk_to_curve25519(x_sk, reinterpret_cast<const unsigned char*>(sk_bytes.data()));
    crypto_scalarmult_base(x_pk, x_sk);
  } else if (sk_bytes.size() == crypto_box_SECRETKEYBYTES) {
    std::memcpy(x_sk, sk_bytes.data(), crypto_box_SECRETKEYBYTES);
    if (!pub_b64_opt.empty()) {
      std::string pk_dec;
      if ((hex_decode(pub_b64_opt, pk_dec) || base64_decode_any(pub_b64_opt, pk_dec)) &&
          pk_dec.size() == crypto_box_PUBLICKEYBYTES) {
        std::memcpy(x_pk, pk_dec.data(), crypto_box_PUBLICKEYBYTES);
      } else {
        crypto_scalarmult_base(x_pk, x_sk);
      }
    } else {
      crypto_scalarmult_base(x_pk, x_sk);
    }
  } else {
    sodium_memzero(sk_bytes.data(), sk_bytes.size());
    return {false, 0.0, "seal_open", "Expected 32-byte X25519 sk or 64-byte Ed25519 sk", "", ""};
  }
  sodium_memzero(sk_bytes.data(), sk_bytes.size());

  std::string pt(cipher_bytes.size() - crypto_box_SEALBYTES, '\0');
  const int rc = crypto_box_seal_open(
      reinterpret_cast<unsigned char*>(pt.data()),
      reinterpret_cast<const unsigned char*>(cipher_bytes.data()),
      cipher_bytes.size(), x_pk, x_sk);
  sodium_memzero(x_sk, sizeof(x_sk));
  if (rc != 0) return {false, 0.0, "seal_open", "Sealed-box decryption failed (key mismatch or tampered data)", "", ""};
  return {true, static_cast<double>(pt.size()), "plaintext", "Decrypted Sealed-Box: " + pt, "", ""};
}

// ---------------------------------------------------------------------------
// Reverse Engineering & Kali Defensive Analysis Modules (REA / Craft / Net)
// ---------------------------------------------------------------------------
EvalResult MathsEngine::decode_arm64_instruction(uint32_t insn, uint64_t pc) const {
  std::ostringstream os;
  os << "ARM64 0x" << std::hex << std::setw(8) << std::setfill('0') << insn << std::dec << ": ";

  auto sign_ext = [](uint32_t v, int bits) -> int64_t {
    const uint32_t mask = 1U << (bits - 1);
    return static_cast<int64_t>((v ^ mask) - mask);
  };

  if (insn == 0xD503201FU) {
    os << "NOP";
    return {true, 0.0, "arm64", os.str(), "", ""};
  }
  if ((insn & 0xFFFFFC1FU) == 0xD65F0000U) {
    const uint32_t rn = (insn >> 5) & 0x1FU;
    os << "RET X" << rn << (rn == 30 ? " (LR)" : "");
    return {true, static_cast<double>(rn), "arm64", os.str(), "", ""};
  }
  if ((insn & 0xFFE0001FU) == 0xD4000001U) {
    const uint32_t imm16 = (insn >> 5) & 0xFFFFU;
    os << "SVC #0x" << std::hex << imm16 << std::dec;
    return {true, static_cast<double>(imm16), "arm64", os.str(), "", ""};
  }
  // B / BL unconditional branch: op[31], 00101[30:26], imm26[25:0]
  if ((insn & 0x7C000000U) == 0x14000000U) {
    const bool is_bl = (insn >> 31) != 0;
    const int64_t off = sign_ext(insn & 0x03FFFFFFU, 26) * 4LL;
    const uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(pc) + off);
    os << (is_bl ? "BL" : "B") << " rel=" << (off >= 0 ? "+" : "") << off
       << " (target=0x" << std::hex << target << std::dec << ")";
    return {true, static_cast<double>(target), "arm64", os.str(), "", ""};
  }
  // ADR / ADRP: op[31], immlo[30:29], 10000[28:24], immhi[23:5], Rd[4:0]
  if ((insn & 0x1F000000U) == 0x10000000U) {
    const bool is_adrp = (insn >> 31) != 0;
    const uint32_t rd = insn & 0x1FU;
    const uint32_t imm21 = (((insn >> 5) & 0x7FFFFU) << 2) | ((insn >> 29) & 0x3U);
    const int64_t simm = sign_ext(imm21, 21);
    const uint64_t base = is_adrp ? (pc & ~4095ULL) : pc;
    const uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(base) + (is_adrp ? simm * 4096LL : simm));
    os << (is_adrp ? "ADRP" : "ADR") << " X" << rd << ", page_target=0x" << std::hex << target << std::dec;
    return {true, static_cast<double>(target), "arm64", os.str(), "", ""};
  }
  // B.cond: 01010100[31:24], imm19[23:5], 0[4], cond[3:0]
  if ((insn & 0xFF000010U) == 0x54000000U) {
    static constexpr const char* kCond[16] = {
        "EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC", "HI", "LS", "GE", "LT", "GT", "LE", "AL", "NV"};
    const uint32_t cond = insn & 0xFU;
    const int64_t off = sign_ext((insn >> 5) & 0x7FFFFU, 19) * 4LL;
    const uint64_t target = static_cast<uint64_t>(static_cast<int64_t>(pc) + off);
    os << "B." << kCond[cond] << " rel=" << (off >= 0 ? "+" : "") << off
       << " (target=0x" << std::hex << target << std::dec << ")";
    return {true, static_cast<double>(target), "arm64", os.str(), "", ""};
  }
  // MOVZ / MOVK / MOVN (sf[31], opc[30:29], 100101[28:23], hw[22:21], imm16[20:5], Rd[4:0])
  if ((insn & 0x1F800000U) == 0x12800000U) {
    const bool sf = (insn >> 31) != 0;
    const uint32_t opc = (insn >> 29) & 0x3U;
    const uint32_t hw = (insn >> 21) & 0x3U;
    const uint32_t imm16 = (insn >> 5) & 0xFFFFU;
    const uint32_t rd = insn & 0x1FU;
    const char* mnem = (opc == 0) ? "MOVN" : (opc == 2 ? "MOVZ" : (opc == 3 ? "MOVK" : "MOV?"));
    os << mnem << " " << (sf ? "X" : "W") << rd << ", #0x" << std::hex << imm16 << std::dec
       << ", LSL #" << (hw * 16);
    return {true, static_cast<double>(imm16), "arm64", os.str(), "", ""};
  }
  // ADD / SUB immediate: sf[31], op[30], S[29], 100010[28:23], sh[22], imm12[21:10], Rn[9:5], Rd[4:0]
  if ((insn & 0x1F800000U) == 0x11000000U) {
    const bool sf = (insn >> 31) != 0;
    const bool is_sub = ((insn >> 30) & 1U) != 0;
    const bool set_flags = ((insn >> 29) & 1U) != 0;
    const uint32_t imm12 = ((insn >> 10) & 0xFFFU) << (((insn >> 22) & 1U) ? 12 : 0);
    const uint32_t rn = (insn >> 5) & 0x1FU;
    const uint32_t rd = insn & 0x1FU;
    const char reg = sf ? 'X' : 'W';
    os << (is_sub ? "SUB" : "ADD") << (set_flags ? "S " : " ")
       << reg << rd << ", " << reg << rn << ", #0x" << std::hex << imm12 << std::dec;
    return {true, static_cast<double>(imm12), "arm64", os.str(), "", ""};
  }
  os << "Unmatched AArch64 opcode class (route multi-insn blobs to Proot Capstone disasm)";
  return {true, static_cast<double>(insn), "arm64", os.str(), "", ""};
}

EvalResult MathsEngine::encode_arm64_branch(uint64_t pc, uint64_t target, bool link) const {
  const int64_t delta = static_cast<int64_t>(target) - static_cast<int64_t>(pc);
  if ((delta & 3LL) != 0 || delta < -(1LL << 27) || delta >= (1LL << 27)) {
    return {false, 0.0, "arm64", "ARM64 B/BL target out of +-128MB range or not 4-byte aligned", "", ""};
  }
  const uint32_t imm26 = static_cast<uint32_t>(delta >> 2) & 0x03FFFFFFU;
  const uint32_t insn = (link ? 0x94000000U : 0x14000000U) | imm26;
  const uint8_t le[4] = {
      static_cast<uint8_t>(insn & 0xFFU),
      static_cast<uint8_t>((insn >> 8) & 0xFFU),
      static_cast<uint8_t>((insn >> 16) & 0xFFU),
      static_cast<uint8_t>((insn >> 24) & 0xFFU)};
  std::ostringstream os;
  os << (link ? "BL" : "B") << " (0x" << std::hex << pc << " -> 0x" << target << ") = 0x"
     << std::setw(8) << std::setfill('0') << insn << " | LE bytes=" << to_hex_lower(le, 4);
  return {true, static_cast<double>(insn), "arm64_enc", os.str(), "", ""};
}

EvalResult MathsEngine::analyze_elf_pe_file(const std::string& file_path, uint64_t query_addr, uint64_t aslr_base) const {
  std::ifstream ifs(file_path, std::ios::binary);
  if (!ifs.is_open()) return {false, 0.0, "binary_hdr", "Cannot open binary: " + file_path, "", ""};
  std::vector<uint8_t> hdr(65536, 0);
  ifs.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
  const size_t sz = static_cast<size_t>(ifs.gcount());
  if (sz < 64) return {false, 0.0, "binary_hdr", "File too small for ELF/PE header", "", ""};

  auto rd16 = [&](size_t off) -> uint16_t {
    return static_cast<uint16_t>(hdr[off]) | (static_cast<uint16_t>(hdr[off + 1]) << 8);
  };
  auto rd32 = [&](size_t off) -> uint32_t {
    return static_cast<uint32_t>(hdr[off]) | (static_cast<uint32_t>(hdr[off + 1]) << 8) |
           (static_cast<uint32_t>(hdr[off + 2]) << 16) | (static_cast<uint32_t>(hdr[off + 3]) << 24);
  };
  auto rd64 = [&](size_t off) -> uint64_t {
    return static_cast<uint64_t>(rd32(off)) | (static_cast<uint64_t>(rd32(off + 4)) << 32);
  };

  // ELF64 parser
  if (hdr[0] == 0x7F && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F' && hdr[4] == 2) {
    const uint16_t machine = rd16(18);
    const uint64_t entry = rd64(24);
    const uint64_t phoff = rd64(32);
    const uint16_t phentsize = rd16(54);
    const uint16_t phnum = rd16(56);
    bool android_16k_ok = true;
    uint64_t mapped_fo = 0;
    bool fo_found = false;
    int load_segs = 0;
    for (uint16_t i = 0; i < phnum; ++i) {
      const size_t off = static_cast<size_t>(phoff) + static_cast<size_t>(i) * phentsize;
      if (off + 56 > sz) break;
      const uint32_t p_type = rd32(off);
      if (p_type == 1U) {  // PT_LOAD
        ++load_segs;
        const uint64_t p_offset = rd64(off + 8);
        const uint64_t p_vaddr = rd64(off + 16);
        const uint64_t p_filesz = rd64(off + 32);
        const uint64_t p_memsz = rd64(off + 40);
        const uint64_t p_align = rd64(off + 48);
        if (p_align < 0x4000ULL) android_16k_ok = false;
        const uint64_t rel_va = (aslr_base > 0 && query_addr >= aslr_base) ? (query_addr - aslr_base) : query_addr;
        if (query_addr > 0 && rel_va >= p_vaddr && rel_va < p_vaddr + std::max(p_filesz, p_memsz)) {
          mapped_fo = p_offset + (rel_va - p_vaddr);
          fo_found = true;
        }
      }
    }
    std::ostringstream os;
    os << "ELF64 (" << (machine == 0xB7 ? "AArch64" : (machine == 0x3E ? "x86_64" : "machine=" + std::to_string(machine)))
       << "): entry=0x" << std::hex << entry << std::dec << ", PT_LOAD=" << load_segs
       << ", Android_16KB_Align=" << (android_16k_ok ? "PASS (>=0x4000)" : "FAIL (<0x4000)");
    if (fo_found) os << ", VA->FO=0x" << std::hex << mapped_fo << std::dec;
    return {true, static_cast<double>(entry), "elf64", os.str(), "", ""};
  }

  // PE32 / PE32+ parser
  if (hdr[0] == 'M' && hdr[1] == 'Z') {
    const uint32_t pe_off = rd32(0x3C);
    if (pe_off + 24 < sz && hdr[pe_off] == 'P' && hdr[pe_off + 1] == 'E') {
      const uint16_t nsec = rd16(pe_off + 6);
      const uint16_t opt_sz = rd16(pe_off + 20);
      const size_t opt = pe_off + 24;
      const uint16_t magic = rd16(opt);
      const bool pe64 = (magic == 0x20B);
      const uint32_t ep_rva = rd32(opt + 16);
      const uint64_t img_base = pe64 ? rd64(opt + 24) : rd32(opt + 28);
      uint64_t fo = 0;
      bool fo_ok = false;
      const size_t sec_tbl = opt + opt_sz;
      for (uint16_t s = 0; s < nsec; ++s) {
        const size_t so = sec_tbl + static_cast<size_t>(s) * 40;
        if (so + 40 > sz) break;
        const uint32_t va = rd32(so + 12);
        const uint32_t rsz = rd32(so + 16);
        const uint32_t rptr = rd32(so + 20);
        const uint64_t rva = (query_addr >= img_base) ? (query_addr - img_base) : query_addr;
        if (query_addr > 0 && rva >= va && rva < va + rsz) {
          fo = rptr + (rva - va);
          fo_ok = true;
        }
      }
      std::ostringstream os;
      os << (pe64 ? "PE32+" : "PE32") << ": image_base=0x" << std::hex << img_base
         << ", entry_rva=0x" << ep_rva << std::dec << ", sections=" << nsec;
      if (fo_ok) os << ", VA->FO=0x" << std::hex << fo << std::dec;
      return {true, static_cast<double>(ep_rva), "pe", os.str(), "", ""};
    }
  }
  return {false, 0.0, "binary_hdr", "Unsupported binary header (expected ELF64 or PE32/PE32+)", "", ""};
}

EvalResult MathsEngine::analyze_struct_layout(const std::string& fields_spec, bool packed) const {
  if (fields_spec.empty()) return {};
  struct FieldInfo { std::string name; size_t sz; size_t align; size_t offset; };
  std::vector<FieldInfo> fields;
  std::istringstream iss(fields_spec);
  std::string token;
  size_t idx = 0;
  auto resolve_type = [](const std::string& raw_t) -> std::pair<size_t, size_t> {
    const std::string t = to_lower_ascii(raw_t);
    if (t == "u8" || t == "i8" || t == "uint8_t" || t == "int8_t" || t == "char" || t == "bool") return {1, 1};
    if (t == "u16" || t == "i16" || t == "uint16_t" || t == "int16_t" || t == "short" || t == "f16") return {2, 2};
    if (t == "u32" || t == "i32" || t == "uint32_t" || t == "int32_t" || t == "int" || t == "float" || t == "f32") return {4, 4};
    if (t == "u64" || t == "i64" || t == "uint64_t" || t == "int64_t" || t == "double" || t == "f64" || t == "ptr" || t == "void*" || t == "size_t") return {8, 8};
    if (t == "vec3" || t == "float3") return {12, 4};
    if (t == "vec4" || t == "quat" || t == "u128" || t == "i128") return {16, 16};
    return {4, 4};
  };

  while (std::getline(iss, token, ',')) {
    std::istringstream fss(token);
    std::string type_tok, name_tok;
    fss >> type_tok >> name_tok;
    if (type_tok.empty()) continue;
    if (name_tok.empty()) name_tok = "f" + std::to_string(idx);
    auto [sz, al] = resolve_type(type_tok);
    size_t count = 1;
    const size_t lb = name_tok.find('[');
    const size_t rb = name_tok.find(']');
    if (lb != std::string::npos && rb != std::string::npos && rb > lb + 1) {
      count = std::max<size_t>(1, std::strtoull(name_tok.substr(lb + 1, rb - lb - 1).c_str(), nullptr, 10));
    }
    fields.push_back({name_tok, sz * count, packed ? 1 : al, 0});
    ++idx;
  }
  if (fields.empty()) return {};

  size_t cur = 0;
  size_t max_align = 1;
  size_t sum_raw = 0;
  for (auto& f : fields) {
    max_align = std::max(max_align, f.align);
    cur = (cur + f.align - 1) & ~(f.align - 1);
    f.offset = cur;
    cur += f.sz;
    sum_raw += f.sz;
  }
  const size_t total_sz = (cur + max_align - 1) & ~(max_align - 1);
  const size_t pad_bytes = total_sz - sum_raw;

  std::vector<FieldInfo> sorted = fields;
  std::sort(sorted.begin(), sorted.end(), [](const FieldInfo& a, const FieldInfo& b) { return a.align > b.align; });
  size_t opt_cur = 0;
  for (const auto& f : sorted) {
    opt_cur = (opt_cur + f.align - 1) & ~(f.align - 1);
    opt_cur += f.sz;
  }
  const size_t opt_sz = (opt_cur + max_align - 1) & ~(max_align - 1);

  std::ostringstream os;
  os << "Struct sizeof=" << total_sz << " B (align=" << max_align << ", padding=" << pad_bytes
     << " B, reordered_min=" << opt_sz << " B) | Offsets: ";
  for (size_t i = 0; i < fields.size(); ++i) {
    if (i > 0) os << ", ";
    os << fields[i].name << "@0x" << std::hex << fields[i].offset << std::dec;
  }
  return {true, static_cast<double>(total_sz), "bytes", os.str(), "", ""};
}

EvalResult MathsEngine::convert_fixed_point_ieee754(const std::string& value_str, const std::string& fmt) const {
  const std::string f = to_lower_ascii(fmt);
  const bool is_hex = (value_str.rfind("0x", 0) == 0 || value_str.rfind("0X", 0) == 0);
  std::ostringstream os;
  if (f == "f16") {
    if (is_hex) {
      const uint16_t h = static_cast<uint16_t>(std::strtoul(value_str.c_str(), nullptr, 16));
      const uint32_t s = (h >> 15) & 1U;
      const uint32_t e = (h >> 10) & 0x1FU;
      const uint32_t m = h & 0x3FFU;
      uint32_t fbits = 0;
      if (e == 0) fbits = (m == 0) ? (s << 31) : 0;  // zero/subnormal fast handling
      else if (e == 31) fbits = (s << 31) | 0x7F800000U | (m << 13);
      else fbits = (s << 31) | ((e + 112U) << 23) | (m << 13);
      float out = 0.0f;
      std::memcpy(&out, &fbits, sizeof(out));
      os << "IEEE-754 f16(0x" << std::hex << h << std::dec << ") = " << fmt_num(out);
      return {true, out, "f16", os.str(), "", ""};
    }
    const float fv = std::strtof(value_str.c_str(), nullptr);
    uint32_t fbits = 0;
    std::memcpy(&fbits, &fv, sizeof(fbits));
    const uint16_t s = static_cast<uint16_t>((fbits >> 16) & 0x8000U);
    const int32_t e = static_cast<int32_t>((fbits >> 23) & 0xFFU) - 112;
    const uint16_t m = static_cast<uint16_t>((fbits >> 13) & 0x03FFU);
    const uint16_t h = (e <= 0) ? s : (e >= 31 ? static_cast<uint16_t>(s | 0x7C00U) : static_cast<uint16_t>(s | (e << 10) | m));
    os << fmt_num(fv) << " -> IEEE-754 f16 = 0x" << std::hex << std::setw(4) << std::setfill('0') << h << std::dec;
    return {true, static_cast<double>(h), "f16_hex", os.str(), "", ""};
  }
  const int frac_bits = (f == "q15") ? 15 : ((f == "q31") ? 31 : 16);
  const double scale = static_cast<double>(1ULL << frac_bits);
  if (is_hex) {
    const int64_t raw = static_cast<int64_t>(std::strtoull(value_str.c_str(), nullptr, 16));
    const int32_t signed_val = (frac_bits == 15) ? static_cast<int16_t>(raw) : static_cast<int32_t>(raw);
    const double val = static_cast<double>(signed_val) / scale;
    os << f << "(" << value_str << ") = " << fmt_num(val);
    return {true, val, f, os.str(), "", ""};
  }
  const double dv = std::strtod(value_str.c_str(), nullptr);
  const int64_t q = static_cast<int64_t>(std::llround(dv * scale));
  os << fmt_num(dv) << " -> " << f << " = " << q << " (0x" << std::hex << static_cast<uint32_t>(q) << std::dec << ")";
  return {true, static_cast<double>(q), f, os.str(), "", ""};
}

EvalResult MathsEngine::crc_match_and_compute(const std::string& hex_or_ascii, const std::string& target_crc_hex) const {
  if (hex_or_ascii.empty()) return {};
  std::string bytes;
  if (!hex_decode(hex_or_ascii, bytes)) bytes = hex_or_ascii;

  auto crc16_fn = [&](uint16_t poly, uint16_t init, bool refin, bool refout, uint16_t xorout) -> uint16_t {
    uint16_t crc = init;
    for (unsigned char b : bytes) {
      uint8_t cur = b;
      if (refin) {
        crc ^= cur;
        for (int i = 0; i < 8; ++i) crc = (crc & 1U) ? ((crc >> 1) ^ poly) : (crc >> 1);
      } else {
        crc ^= static_cast<uint16_t>(cur) << 8;
        for (int i = 0; i < 8; ++i) crc = (crc & 0x8000U) ? ((crc << 1) ^ poly) : (crc << 1);
      }
    }
    (void)refout;
    return crc ^ xorout;
  };
  auto crc32_fn = [&](uint32_t poly_ref, uint32_t init, uint32_t xorout) -> uint32_t {
    uint32_t crc = init;
    for (unsigned char b : bytes) {
      crc ^= b;
      for (int i = 0; i < 8; ++i) crc = (crc & 1U) ? ((crc >> 1) ^ poly_ref) : (crc >> 1);
    }
    return crc ^ xorout;
  };

  const uint16_t c_ccitt = crc16_fn(0x1021U, 0xFFFFU, false, false, 0x0000U);
  const uint16_t c_modbus = crc16_fn(0xA001U, 0xFFFFU, true, true, 0x0000U);
  const uint16_t c_xmodem = crc16_fn(0x1021U, 0x0000U, false, false, 0x0000U);
  const uint32_t c_ieee = crc32_fn(0xEDB88320U, 0xFFFFFFFFU, 0xFFFFFFFFU);
  const uint32_t c_crc32c = crc32_fn(0x82F63B78U, 0xFFFFFFFFU, 0xFFFFFFFFU);

  std::string matched;
  if (!target_crc_hex.empty()) {
    const uint64_t tgt = std::strtoull(target_crc_hex.c_str(), nullptr, 16);
    if (tgt == c_ieee) matched = "MATCH: CRC-32/IEEE (poly=0xEDB88320)";
    else if (tgt == c_crc32c) matched = "MATCH: CRC-32C/Castagnoli (poly=0x82F63B78)";
    else if (tgt == c_modbus) matched = "MATCH: CRC-16/MODBUS (poly=0x8005 reflected)";
    else if (tgt == c_ccitt) matched = "MATCH: CRC-16/CCITT-FALSE (poly=0x1021)";
    else if (tgt == c_xmodem) matched = "MATCH: CRC-16/XMODEM (poly=0x1021 init=0)";
    else matched = "No standard CRC-16/32 polynomial matched target 0x" + target_crc_hex;
  }

  std::ostringstream os;
  if (!matched.empty()) os << matched << " | ";
  os << std::hex << std::uppercase
     << "CRC-32/IEEE=0x" << c_ieee << ", CRC-32C=0x" << c_crc32c
     << ", CRC-16/CCITT=0x" << c_ccitt << ", CRC-16/MODBUS=0x" << c_modbus
     << ", CRC-16/XMODEM=0x" << c_xmodem << std::dec;
  return {true, static_cast<double>(c_ieee), "crc", os.str(), "", ""};
}

EvalResult MathsEngine::inspect_lcg_sequence(const std::vector<uint64_t>& samples, uint64_t modulus) const {
  if (samples.size() < 3) return {false, 0.0, "lcg", "Need >= 3 consecutive samples to inspect LCG", "", ""};
  const uint64_t m = modulus > 1 ? modulus : (1ULL << 31);
  const int64_t dx0 = static_cast<int64_t>((samples[1] - samples[0] + m) % m);
  const int64_t dx1 = static_cast<int64_t>((samples[2] - samples[1] + m) % m);
  int64_t r0 = static_cast<int64_t>(m), r1 = dx0, t0 = 0, t1 = 1;
  while (r1 != 0) {
    const int64_t q = r0 / r1;
    const int64_t nr = r0 - q * r1;
    const int64_t nt = t0 - q * t1;
    r0 = r1; r1 = nr; t0 = t1; t1 = nt;
  }
  if (r0 != 1) return {false, 0.0, "lcg", "Non-invertible difference mod m (gcd != 1); try specifying modulus", "", ""};
  const uint64_t inv = static_cast<uint64_t>((t0 % static_cast<int64_t>(m) + static_cast<int64_t>(m)) % static_cast<int64_t>(m));
  const uint64_t a = static_cast<uint64_t>((static_cast<unsigned __int128>(dx1) * inv) % m);
  const uint64_t c = static_cast<uint64_t>((samples[1] + m - static_cast<uint64_t>((static_cast<unsigned __int128>(a) * samples[0]) % m)) % m);
  const uint64_t next = static_cast<uint64_t>((static_cast<unsigned __int128>(a) * samples.back() + c) % m);
  std::ostringstream os;
  os << "LCG Inspector (mod " << m << "): a=" << a << ", c=" << c << " -> next state=" << next;
  return {true, static_cast<double>(next), "lcg", os.str(), "", ""};
}

EvalResult MathsEngine::split_network_subnets(const std::string& spec) const {
  // Check IPv6 CIDR (contains ':') vs IPv4 VLSM ("base_cidr -> h1,h2,...")
  if (spec.find(':') != std::string::npos) {
    const size_t slash = spec.find('/');
    const std::string addr = (slash == std::string::npos) ? spec : spec.substr(0, slash);
    const unsigned int prefix = (slash == std::string::npos)
        ? 64U
        : static_cast<unsigned int>(std::strtoul(spec.substr(slash + 1).c_str(), nullptr, 10));
    if (prefix > 128U) return {};
    const unsigned int host_bits = 128U - prefix;
    std::ostringstream os;
    os << "IPv6 Prefix " << addr << "/" << prefix << ": host_bits=" << host_bits
       << ", /64_subnets=" << (prefix <= 64 ? ("2^" + std::to_string(64 - prefix)) : "0 (leaf)");
    return {true, static_cast<double>(prefix), "ipv6", os.str(), "", ""};
  }

  const size_t arrow = spec.find("->");
  if (arrow == std::string::npos) return parse_cidr_subnet(spec);
  std::string base = spec.substr(0, arrow);
  while (!base.empty() && std::isspace(static_cast<unsigned char>(base.back()))) base.pop_back();
  unsigned int a = 0, b = 0, c = 0, d = 0, p = 24;
  if (std::sscanf(base.c_str(), "%u.%u.%u.%u/%u", &a, &b, &c, &d, &p) != 5 || p > 30) return {};
  uint32_t cur_ip = ((a << 24) | (b << 16) | (c << 8) | d) & (0xFFFFFFFFU << (32U - p));
  const uint32_t end_ip = cur_ip | ~(0xFFFFFFFFU << (32U - p));

  std::vector<uint32_t> reqs;
  std::istringstream hss(spec.substr(arrow + 2));
  std::string tok;
  while (std::getline(hss, tok, ',')) {
    const uint32_t h = static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 10));
    if (h > 0) reqs.push_back(h);
  }
  std::sort(reqs.rbegin(), reqs.rend());
  auto fmt_ip = [](uint32_t v) {
    return std::to_string((v >> 24) & 0xFF) + "." + std::to_string((v >> 16) & 0xFF) + "." +
           std::to_string((v >> 8) & 0xFF) + "." + std::to_string(v & 0xFF);
  };
  std::ostringstream os;
  os << "VLSM Allocation inside " << base << ": ";
  for (size_t i = 0; i < reqs.size(); ++i) {
    uint32_t block = 4;
    unsigned int sp = 30;
    while (block - 2 < reqs[i] && sp > p) { block <<= 1; --sp; }
    if (cur_ip + block - 1 > end_ip) { os << " [OVERFLOW at " << reqs[i] << " hosts]"; break; }
    if (i > 0) os << " | ";
    os << reqs[i] << "h->" << fmt_ip(cur_ip) << "/" << sp;
    cur_ip += block;
  }
  return {true, static_cast<double>(reqs.size()), "vlsm", os.str(), "", ""};
}

EvalResult MathsEngine::analyze_timing_jitter(const std::vector<double>& iat_ms) const {
  if (iat_ms.size() < 3) return {false, 0.0, "jitter", "Need >= 3 inter-arrival samples (ms)", "", ""};
  double sum = 0.0;
  for (double v : iat_ms) sum += v;
  const double mean = sum / static_cast<double>(iat_ms.size());
  double var = 0.0;
  for (double v : iat_ms) var += (v - mean) * (v - mean);
  const double stddev = std::sqrt(var / static_cast<double>(iat_ms.size()));
  const double cv = (std::abs(mean) > 1e-9) ? (stddev / mean) : 0.0;
  const char* verdict = cv < 0.12 ? "PERIODIC / BEACON-LIKE (low jitter)" : (cv < 0.45 ? "SEMI-REGULAR" : "BURSTY / INTERACTIVE");
  std::ostringstream os;
  os << "Timing Jitter (" << iat_ms.size() << " IATs): mean=" << fmt_num(mean)
     << " ms, stddev=" << fmt_num(stddev) << " ms, CV=" << fmt_num(cv) << " -> " << verdict;
  return {true, cv, "cv", os.str(), "", ""};
}

EvalResult MathsEngine::check_redos_complexity(const std::string& pattern) const {
  if (pattern.empty()) return {};
  int paren_depth = 0;
  std::vector<int> star_in_group(32, 0);
  bool nested_quantifier = false;
  bool overlapping_alt = false;
  int unbounded_wildcards = 0;

  for (size_t i = 0; i < pattern.size(); ++i) {
    const char c = pattern[i];
    if (c == '\\') { ++i; continue; }
    if (c == '(') {
      ++paren_depth;
      if (paren_depth < 32) star_in_group[paren_depth] = 0;
    } else if (c == ')') {
      const bool next_q = (i + 1 < pattern.size()) && (pattern[i + 1] == '+' || pattern[i + 1] == '*' || pattern[i + 1] == '{');
      if (next_q && paren_depth > 0 && paren_depth < 32 && star_in_group[paren_depth] > 0) {
        nested_quantifier = true;
      }
      if (paren_depth > 0) --paren_depth;
    } else if (c == '+' || c == '*') {
      for (int d = 1; d <= std::min(paren_depth, 31); ++d) ++star_in_group[d];
      if (i > 0 && pattern[i - 1] == '.') ++unbounded_wildcards;
    } else if (c == '|' && paren_depth > 0 && paren_depth < 32) {
      if (star_in_group[paren_depth] > 0 || (i + 1 < pattern.size() && pattern[i + 1] == pattern[i - 1])) {
        overlapping_alt = true;
      }
    }
  }

  RE2 compiled(pattern, RE2::Quiet);
  const std::string risk = (nested_quantifier || (overlapping_alt && unbounded_wildcards > 0))
      ? "CRITICAL (Exponential O(2^n) backtracking risk)"
      : (unbounded_wildcards >= 2 ? "MEDIUM (Quadratic O(n^2) wildcard scan)" : "LOW (Linear-safe)");
  std::ostringstream os;
  os << "ReDoS Audit: risk=" << risk << " | nested_quant=" << (nested_quantifier ? "YES" : "NO")
     << " | multi_dot_star=" << unbounded_wildcards
     << " | RE2_linear_compile=" << (compiled.ok() ? "OK" : "UNSUPPORTED_BACKREF_OR_ERR");
  return {true, nested_quantifier ? 3.0 : (unbounded_wildcards >= 2 ? 2.0 : 1.0), "redos_risk", os.str(), "", ""};
}

EvalResult MathsEngine::inspect_gltf_budget(const std::string& gltf_or_glb_path) const {
  tinygltf::Model model;
  tinygltf::TinyGLTF loader;
  std::string err;
  std::string warn;
  const bool is_glb = gltf_or_glb_path.size() >= 4 &&
                        to_lower_ascii(gltf_or_glb_path.substr(gltf_or_glb_path.size() - 4)) == ".glb";
  const bool ok = is_glb ? loader.LoadBinaryFromFile(&model, &err, &warn, gltf_or_glb_path)
                         : loader.LoadASCIIFromFile(&model, &err, &warn, gltf_or_glb_path);
  if (!ok) {
    return {false, 0.0, "gltf", "tinygltf inspect failed: " + err, "", ""};
  }

  size_t vertices = 0;
  size_t triangles = 0;
  for (const auto& mesh : model.meshes) {
    for (const auto& prim : mesh.primitives) {
      if (auto pos_it = prim.attributes.find("POSITION"); pos_it != prim.attributes.end()) {
        vertices += model.accessors[pos_it->second].count;
      }
      if (prim.indices >= 0 && static_cast<size_t>(prim.indices) < model.accessors.size()) {
        triangles += model.accessors[prim.indices].count / 3;
      }
    }
  }
  std::ostringstream os;
  os << "glTF Budget (" << gltf_or_glb_path << "): meshes=" << model.meshes.size()
     << ", vertices=" << vertices << ", triangles=" << triangles
     << ", animations=" << model.animations.size() << ", skins=" << model.skins.size();
  return {true, static_cast<double>(triangles), "triangles", os.str(), "", ""};
}

EvalResult MathsEngine::ray_aabb_test(
    float ox, float oy, float oz,
    float dx, float dy, float dz,
    float minx, float miny, float minz,
    float maxx, float maxy, float maxz) const {
  const glm::vec3 orig(ox, oy, oz);
  const glm::vec3 dir = glm::normalize(glm::vec3(dx, dy, dz));
  const glm::vec3 inv_dir = 1.0f / glm::vec3(
      std::abs(dir.x) < 1e-6f ? 1e-6f : dir.x,
      std::abs(dir.y) < 1e-6f ? 1e-6f : dir.y,
      std::abs(dir.z) < 1e-6f ? 1e-6f : dir.z);
  const glm::vec3 t0 = (glm::vec3(minx, miny, minz) - orig) * inv_dir;
  const glm::vec3 t1 = (glm::vec3(maxx, maxy, maxz) - orig) * inv_dir;
  const glm::vec3 tsmall = glm::min(t0, t1);
  const glm::vec3 tbig = glm::max(t0, t1);
  const float t_enter = std::max({tsmall.x, tsmall.y, tsmall.z});
  const float t_exit = std::min({tbig.x, tbig.y, tbig.z});
  const bool hit = t_exit >= std::max(0.0f, t_enter);
  const float dist = hit ? std::max(0.0f, t_enter) : -1.0f;

  std::ostringstream os;
  os << (hit ? "HIT" : "MISS") << " Ray-AABB (t_enter=" << fmt_num(t_enter) << ", t_exit=" << fmt_num(t_exit) << ")";
  return {true, static_cast<double>(dist), hit ? "hit" : "miss", os.str(), "", ""};
}

EvalResult MathsEngine::damped_spring_with_svg(double stiffness, double damping, double mass) const {
  const double m = std::max(1e-4, mass);
  const double omega_n = std::sqrt(std::max(1e-4, stiffness) / m);
  const double zeta = damping / (2.0 * std::sqrt(std::max(1e-4, stiffness) * m));
  double x = 1.0;
  double v = 0.0;
  constexpr double kDt = 0.025;
  constexpr int kSteps = 120;  // 3.0 seconds total

  std::ostringstream path;
  for (int i = 0; i <= kSteps; ++i) {
    const double px = 30.0 + (static_cast<double>(i) / kSteps) * 540.0;
    const double py = 100.0 - std::clamp(x, -1.2, 1.2) * 70.0;
    path << (i == 0 ? "M " : " L ") << px << "," << py;
    const double a = (-stiffness * x - damping * v) / m;
    v += a * kDt;
    x += v * kDt;
  }

  std::ostringstream svg;
  svg << "<svg viewBox=\"0 0 600 200\" xmlns=\"http://www.w3.org/2000/svg\">"
      << "<rect width=\"600\" height=\"200\" fill=\"#0b1120\" rx=\"8\"/>"
      << "<line x1=\"30\" y1=\"100\" x2=\"570\" y2=\"100\" stroke=\"#475569\" stroke-dasharray=\"3,3\"/>"
      << "<path d=\"" << path.str() << "\" fill=\"none\" stroke=\"#22d3ee\" stroke-width=\"2\"/>"
      << "</svg>";

  const std::string regime = zeta < 0.98 ? "underdamped" : (zeta <= 1.02 ? "critically damped" : "overdamped");
  std::ostringstream summary;
  summary << "Spring(k=" << fmt_num(stiffness) << ", c=" << fmt_num(damping) << ", m=" << fmt_num(m)
          << "): zeta=" << fmt_num(zeta) << " (" << regime << "), omega_n=" << fmt_num(omega_n) << " rad/s";
  return {true, zeta, "zeta", summary.str(), svg.str(), ""};
}

EvalResult MathsEngine::estimate_gguf_ram_mb(double params_b, int bits_per_weight, int ctx_len, int layers) const {
  const double weights_mb = (params_b * 1000.0 * static_cast<double>(bits_per_weight)) / 8.0;
  // Q8_0 KV estimate assuming ~8 KV heads * 128 dim * K+V * 1.06 scale factor
  const double kv_mb = (2.0 * static_cast<double>(layers) * 8.0 * 128.0 * static_cast<double>(ctx_len) * 1.06) / (1024.0 * 1024.0);
  const double total_mb = weights_mb + kv_mb + 280.0;  // +compute buffer/runtime overhead
  std::ostringstream os;
  os << "GGUF Footprint (" << fmt_num(params_b) << "B @ " << bits_per_weight << "-bit, ctx=" << ctx_len
     << "): weights=" << fmt_num(weights_mb) << " MB + Q8_0 KV=" << fmt_num(kv_mb)
     << " MB + runtime ~ 280 MB => Total ~ " << fmt_num(total_mb) << " MB";
  return {true, total_mb, "MB", os.str(), "", ""};
}

EvalResult MathsEngine::android_dp_to_px(double dp, const std::string& density_bucket) const {
  const std::string b = to_lower_ascii(density_bucket);
  double scale = 3.0;
  if (b == "mdpi") scale = 1.0;
  else if (b == "hdpi") scale = 1.5;
  else if (b == "xhdpi") scale = 2.0;
  else if (b == "xxhdpi") scale = 3.0;
  else if (b == "xxxhdpi") scale = 4.0;
  const double px = dp * scale;
  std::ostringstream os;
  os << fmt_num(dp) << " dp @ " << b << " (" << fmt_num(scale) << "x) = " << fmt_num(px) << " px";
  return {true, px, "px", os.str(), "", ""};
}

EvalResult MathsEngine::parse_cidr_subnet(const std::string& cidr) const {
  unsigned int a = 0, b = 0, c = 0, d = 0, prefix = 24;
  if (std::sscanf(cidr.c_str(), "%u.%u.%u.%u/%u", &a, &b, &c, &d, &prefix) != 5 ||
      a > 255 || b > 255 || c > 255 || d > 255 || prefix > 32) {
    return {};
  }
  const uint32_t ip = (a << 24) | (b << 16) | (c << 8) | d;
  const uint32_t mask = prefix == 0 ? 0U : (0xFFFFFFFFU << (32U - prefix));
  const uint32_t net = ip & mask;
  const uint32_t bcast = net | ~mask;
  const uint64_t hosts = prefix >= 31 ? (prefix == 32 ? 1ULL : 2ULL) : ((1ULL << (32U - prefix)) - 2ULL);
  auto fmt_ip = [](uint32_t v) {
    return std::to_string((v >> 24) & 0xFF) + "." + std::to_string((v >> 16) & 0xFF) + "." +
           std::to_string((v >> 8) & 0xFF) + "." + std::to_string(v & 0xFF);
  };
  std::ostringstream os;
  os << "CIDR " << cidr << ": net=" << fmt_ip(net) << ", bcast=" << fmt_ip(bcast)
     << ", mask=" << fmt_ip(mask) << ", usable_hosts=" << hosts;
  return {true, static_cast<double>(hosts), "hosts", os.str(), "", ""};
}

EvalResult MathsEngine::convert_file(const std::string& src_path, const std::string& dst_path_or_ext) const {
  if (src_path.empty() || dst_path_or_ext.empty()) return {};
  if (!std::filesystem::exists(src_path)) {
    return {false, 0.0, "convert", "Source file not found: " + src_path, "", ""};
  }

  const std::filesystem::path src_p(src_path);
  std::filesystem::path dst_p;
  if (dst_path_or_ext.find('/') == std::string::npos && dst_path_or_ext.find('\\') == std::string::npos) {
    std::string ext = to_lower_ascii(dst_path_or_ext);
    if (ext.front() != '.') ext = "." + ext;
    if (dst_path_or_ext.find('.') == std::string::npos || dst_path_or_ext.front() == '.') {
      dst_p = src_p;
      dst_p.replace_extension(ext);
    } else {
      dst_p = src_p.parent_path() / dst_path_or_ext;
    }
  } else {
    dst_p = std::filesystem::path(dst_path_or_ext);
  }

  if (dst_p.has_parent_path()) std::filesystem::create_directories(dst_p.parent_path());
  const std::string src_ext = to_lower_ascii(src_p.extension().string());
  const std::string dst_ext = to_lower_ascii(dst_p.extension().string());
  const std::string dst_str = dst_p.string();

  auto is_native_img_in = [](const std::string& e) {
    return e == ".jpg" || e == ".jpeg" || e == ".png" || e == ".bmp" || e == ".tga" || e == ".gif" || e == ".psd" || e == ".hdr" || e == ".pnm";
  };
  auto is_native_img_out = [](const std::string& e) {
    return e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".bmp" || e == ".tga";
  };

  // 1. Native <20ms Image Conversion via stb_image + stb_image_write / miniz PNG
  if (is_native_img_in(src_ext) && is_native_img_out(dst_ext)) {
#if defined(LILITH_HAS_STB_IMAGE_DEC)
    int w = 0, h = 0, comp = 0;
    unsigned char* pixels = stbi_load(src_path.c_str(), &w, &h, &comp, 0);
    if (!pixels || w <= 0 || h <= 0) {
      return {false, 0.0, "convert_img", "Failed to decode source image: " + src_path, "", ""};
    }
    bool ok = false;
    if (dst_ext == ".png") {
#  if defined(LILITH_HAS_STB_IMAGE_WRITE)
      ok = stbi_write_png(dst_str.c_str(), w, h, comp, pixels, w * comp) != 0;
#  else
      size_t png_bytes = 0;
      void* mem = tdefl_write_image_to_png_file_in_memory(pixels, w, h, comp, &png_bytes);
      if (mem && png_bytes > 0) {
        std::ofstream ofs(dst_str, std::ios::binary);
        ofs.write(static_cast<const char*>(mem), static_cast<std::streamsize>(png_bytes));
        ok = ofs.good();
        MZ_FREE(mem);
      }
#  endif
    } else {
#  if defined(LILITH_HAS_STB_IMAGE_WRITE)
      if (dst_ext == ".jpg" || dst_ext == ".jpeg") {
        // Strip alpha for JPEG if 4-channel RGBA
        if (comp == 4) {
          std::vector<uint8_t> rgb(static_cast<size_t>(w) * static_cast<size_t>(h) * 3U);
          for (size_t i = 0, n = static_cast<size_t>(w) * static_cast<size_t>(h); i < n; ++i) {
            rgb[i * 3 + 0] = pixels[i * 4 + 0];
            rgb[i * 3 + 1] = pixels[i * 4 + 1];
            rgb[i * 3 + 2] = pixels[i * 4 + 2];
          }
          ok = stbi_write_jpg(dst_str.c_str(), w, h, 3, rgb.data(), 92) != 0;
        } else {
          ok = stbi_write_jpg(dst_str.c_str(), w, h, comp, pixels, 92) != 0;
        }
      } else if (dst_ext == ".bmp") {
        ok = stbi_write_bmp(dst_str.c_str(), w, h, comp, pixels) != 0;
      } else if (dst_ext == ".tga") {
        ok = stbi_write_tga(dst_str.c_str(), w, h, comp, pixels) != 0;
      }
#  endif
    }
    stbi_image_free(pixels);
    if (ok) {
      ::chmod(dst_str.c_str(), 0644);
      std::ostringstream os;
      os << "Converted Image (" << w << "x" << h << ", " << comp << "ch): " << src_path << " -> " << dst_str;
      return {true, static_cast<double>(w * h), "image_convert", os.str(), "", ""};
    }
#endif
  }

  // 2. Native WAV <-> raw 16-bit PCM Audio Conversion via dr_wav
#if defined(LILITH_HAS_DR_WAV)
  if ((src_ext == ".wav" && (dst_ext == ".pcm" || dst_ext == ".raw")) ||
      ((src_ext == ".pcm" || src_ext == ".raw") && dst_ext == ".wav")) {
    if (src_ext == ".wav") {
      drwav wav;
      if (drwav_init_file(&wav, src_path.c_str(), nullptr)) {
        std::vector<drwav_int16> pcm(wav.totalPCMFrameCount * wav.channels);
        const drwav_uint64 read_frames = drwav_read_pcm_frames_s16(&wav, wav.totalPCMFrameCount, pcm.data());
        drwav_uninit(&wav);
        std::ofstream ofs(dst_str, std::ios::binary);
        ofs.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(read_frames * wav.channels * sizeof(drwav_int16)));
        if (ofs.good()) {
          ::chmod(dst_str.c_str(), 0644);
          return {true, static_cast<double>(read_frames), "audio_convert",
                  "Converted WAV -> PCM (" + std::to_string(wav.sampleRate) + "Hz): " + dst_str, "", ""};
        }
      }
    } else {
      std::ifstream ifs(src_path, std::ios::binary);
      std::vector<char> raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
      drwav_data_format fmt{};
      fmt.container = drwav_container_riff;
      fmt.format = DR_WAVE_FORMAT_PCM;
      fmt.channels = 1;
      fmt.sampleRate = 16000;
      fmt.bitsPerSample = 16;
      drwav wav;
      if (!raw.empty() && drwav_init_file_write(&wav, dst_str.c_str(), &fmt, nullptr)) {
        const drwav_uint64 frames = raw.size() / 2;
        drwav_write_pcm_frames(&wav, frames, raw.data());
        drwav_uninit(&wav);
        ::chmod(dst_str.c_str(), 0644);
        return {true, static_cast<double>(frames), "audio_convert",
                "Converted 16kHz Mono PCM -> WAV: " + dst_str, "", ""};
      }
    }
  }
#endif

  // 3. Native CSV <-> JSON Structured Data Conversion
  if ((src_ext == ".csv" && dst_ext == ".json") || (src_ext == ".json" && dst_ext == ".csv")) {
    if (src_ext == ".csv") {
      std::ifstream ifs(src_path);
      std::string line;
      auto split_csv = [](const std::string& row) {
        std::vector<std::string> cols;
        std::string cur;
        bool in_q = false;
        for (size_t i = 0; i < row.size(); ++i) {
          char c = row[i];
          if (c == '"') { in_q = !in_q; continue; }
          if (c == ',' && !in_q) { cols.push_back(cur); cur.clear(); continue; }
          if (c != '\r') cur.push_back(c);
        }
        cols.push_back(cur);
        return cols;
      };
      if (std::getline(ifs, line)) {
        const auto headers = split_csv(line);
        nlohmann::json arr = nlohmann::json::array();
        while (std::getline(ifs, line)) {
          if (line.empty()) continue;
          const auto vals = split_csv(line);
          nlohmann::json obj = nlohmann::json::object();
          for (size_t i = 0; i < headers.size(); ++i) {
            obj[headers[i]] = (i < vals.size()) ? vals[i] : "";
          }
          arr.push_back(std::move(obj));
        }
        std::ofstream ofs(dst_str);
        ofs << arr.dump(2) << "\n";
        if (ofs.good()) {
          ::chmod(dst_str.c_str(), 0644);
          return {true, static_cast<double>(arr.size()), "data_convert",
                  "Converted CSV (" + std::to_string(arr.size()) + " rows) -> JSON: " + dst_str, "", ""};
        }
      }
    } else {
      try {
        std::ifstream ifs(src_path);
        nlohmann::json arr = nlohmann::json::parse(ifs);
        if (arr.is_array() && !arr.empty() && arr[0].is_object()) {
          std::vector<std::string> keys;
          for (const auto& [k, _] : arr[0].items()) keys.push_back(k);
          std::ofstream ofs(dst_str);
          for (size_t i = 0; i < keys.size(); ++i) ofs << (i ? "," : "") << keys[i];
          ofs << "\n";
          for (const auto& row : arr) {
            for (size_t i = 0; i < keys.size(); ++i) {
              std::string cell = row.contains(keys[i])
                  ? (row[keys[i]].is_string() ? row[keys[i]].get<std::string>() : row[keys[i]].dump())
                  : "";
              if (cell.find(',') != std::string::npos) cell = "\"" + cell + "\"";
              ofs << (i ? "," : "") << cell;
            }
            ofs << "\n";
          }
          if (ofs.good()) {
            ::chmod(dst_str.c_str(), 0644);
            return {true, static_cast<double>(arr.size()), "data_convert",
                    "Converted JSON (" + std::to_string(arr.size()) + " rows) -> CSV: " + dst_str, "", ""};
          }
        }
      } catch (...) {
      }
    }
  }

  return {false, 0.0, "proot_convert_needed", "Format pair requires Proot file_convert.py (" + src_ext + " -> " + dst_ext + ")", "", ""};
}

std::string MathsEngine::evaluate_sympy_proot(
    const std::string& sympy_expr,
    const std::string& op,
    const std::string& vars) const {
  auto send_and_read = [](const char* sock_path, const std::string& payload) -> std::string {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return {};
    struct timeval tv{2, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      ::close(fd);
      return {};
    }
    ::send(fd, payload.data(), payload.size(), 0);
    ::shutdown(fd, SHUT_WR);
    std::string out;
    char buf[512];
    ssize_t n = 0;
    while ((n = ::recv(fd, buf, sizeof(buf), 0)) > 0) {
      out.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
  };

  // 1. Prefer <15ms persistent warm SymPy/SciPy/Z3/gmpy2 daemon
  nlohmann::json req = {{"op", op}, {"expr", sympy_expr}, {"vars", vars}};
  std::string warm = send_and_read("/tmp/lilith_maths_daemon.sock", req.dump() + "\n");
  if (!warm.empty()) return warm;

  // 2. Fallback to general Proot worker socket
  const std::string b64_expr = base64_encode(sympy_expr);
  const std::string b64_op = base64_encode(op);
  const std::string worker_cmd =
      "python3 -c \"import base64,sympy as sp; "
      "expr=sp.sympify(base64.b64decode('" + b64_expr + "').decode()); "
      "op=base64.b64decode('" + b64_op + "').decode(); "
      "x=sp.Symbol('x'); "
      "res={'simplify':sp.simplify,'diff':lambda e:sp.diff(e,x),'integrate':lambda e:sp.integrate(e,x),'solve':lambda e:sp.solve(e,x)}.get(op,sp.simplify)(expr); "
      "print(res)\"\n";
  std::string cold = send_and_read("/tmp/lilith_proot_worker.sock", worker_cmd);
  return cold.empty() ? "Proot Maths/SymPy worker offline (/tmp/lilith_maths_daemon.sock)" : cold;
}

EvalResult MathsEngine::try_pre_llm_solve(const std::string& prompt) const {
  if (!needs_math_or_domain_scan(prompt)) return {};

  {
    std::lock_guard<std::mutex> lock(cache_mu_);
    if (prompt == last_prompt_ && last_result_.ok) {
      return last_result_;
    }
  }

  EvalResult out;

  // 0a. Asymmetric Keygen, Payload Signer, Verifier & Sealed-Box / Key Decryption
  {
    std::string m_arg, k_arg, p_arg;
    static const RE2 kKeygenRx("(?i)(?:keygen|generate ed25519)(?:\\s+(?:wrap|passphrase)\\s+([^\\s]+))?");
    static const RE2 kSignRx("(?i)sign\\s+\"([^\"]{1,1024})\"\\s+(?:with|key)\\s+([^\\s]+)(?:\\s+passphrase\\s+([^\\s]+))?");
    static const RE2 kVerifyRx("(?i)verify\\s+sig(?:nature)?\\s+([A-Za-z0-9+/=_-]{16,1024})\\s+(?:on|msg)\\s+\"([^\"]{1,1024})\"\\s+(?:with|pubkey|key)\\s+([^\\s]+)");
    static const RE2 kSealRx("(?i)seal\\s+\"([^\"]{1,1024})\"\\s+(?:for|pubkey|key)\\s+([A-Za-z0-9+/=_-]{32,128})");
    static const RE2 kKeyDecRx("(?i)(?:decrypt key|unseal|open sealed)\\s+([^\\s]{16,4096})\\s+(?:with|key|passphrase)\\s+([^\\s]+)");
    if (RE2::PartialMatch(prompt, kKeygenRx, &p_arg)) {
      out = generate_ed25519_keypair(p_arg);
    } else if (RE2::PartialMatch(prompt, kSignRx, &m_arg, &k_arg, &p_arg)) {
      out = sign_payload(m_arg, k_arg, p_arg);
    } else if (RE2::PartialMatch(prompt, kVerifyRx, &k_arg, &m_arg, &p_arg)) {
      out = verify_signature(m_arg, k_arg, p_arg);
    } else if (RE2::PartialMatch(prompt, kSealRx, &m_arg, &k_arg)) {
      out = seal_for_public_key(m_arg, k_arg);
    } else if (RE2::PartialMatch(prompt, kKeyDecRx, &m_arg, &k_arg)) {
      out = decrypt_with_private_key(m_arg, k_arg);
    }
  }

  // 0b. ELF64/PE Layout, ARM64 Instruction Encode/Decode, Struct Layout, Fixed-Point, CRC, LCG, VLSM, Jitter, ReDoS
  if (!out.ok) {
    std::string a1, a2;
    uint64_t u1 = 0, u2 = 0;
    static const RE2 kArmDecRx("(?i)(?:decode|disasm)\\s+arm64\\s+0[xX]([0-9a-fA-F]{8})(?:\\s+pc\\s*=\\s*0[xX]([0-9a-fA-F]+))?");
    static const RE2 kArmEncRx("(?i)encode\\s+arm64\\s+(b|bl)\\s+0[xX]([0-9a-fA-F]+)\\s*->\\s*0[xX]([0-9a-fA-F]+)");
    static const RE2 kElfPeRx("(?i)(?:elf|pe|binary)\\s+(?:info|layout|map)\\s+([A-Za-z0-9_./\\-]+)(?:\\s+va\\s*=\\s*0[xX]([0-9a-fA-F]+))?");
    static const RE2 kStructRx("(?i)(?:struct|sizeof)\\s+layout\\s*:?\\s*([^\\n]{3,240})");
    static const RE2 kFixedRx("(?i)(?:convert|fixed)\\s+(0[xX][0-9a-fA-F]+|[-+]?\\d*\\.?\\d+)\\s+(?:to|from)?\\s*(f16|q15|q31|q16)");
    static const RE2 kCrcRx("(?i)crc\\s+(?:match\\s+)?([0-9a-fA-F]{4,512})(?:\\s+(?:target|==|=)\\s*0?[xX]?([0-9a-fA-F]{4,8}))?");
    static const RE2 kRedosRx("(?i)redos\\s+(?:check\\s+)?([^\\n]{2,180})");
    static const RE2 kVlsmRx("(?i)vlsm\\s+(\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}/\\d{1,2}\\s*->\\s*[0-9,\\s]+)");
    std::string a3;
    if (RE2::PartialMatch(prompt, kArmDecRx, &a1, &a2)) {
      u1 = std::strtoull(a1.c_str(), nullptr, 16);
      u2 = a2.empty() ? 0ULL : std::strtoull(a2.c_str(), nullptr, 16);
      out = decode_arm64_instruction(static_cast<uint32_t>(u1), u2);
    } else if (RE2::PartialMatch(prompt, kArmEncRx, &a1, &a2, &a3)) {
      u1 = std::strtoull(a2.c_str(), nullptr, 16);
      u2 = std::strtoull(a3.c_str(), nullptr, 16);
      out = encode_arm64_branch(u1, u2, to_lower_ascii(a1) == "bl");
    } else if (RE2::PartialMatch(prompt, kElfPeRx, &a1, &a2)) {
      u1 = a2.empty() ? 0ULL : std::strtoull(a2.c_str(), nullptr, 16);
      out = analyze_elf_pe_file(a1, u1);
    } else if (RE2::PartialMatch(prompt, kStructRx, &a1)) {
      out = analyze_struct_layout(a1);
    } else if (RE2::PartialMatch(prompt, kFixedRx, &a1, &a2)) {
      out = convert_fixed_point_ieee754(a1, a2);
    } else if (RE2::PartialMatch(prompt, kCrcRx, &a1, &a2)) {
      out = crc_match_and_compute(a1, a2);
    } else if (RE2::PartialMatch(prompt, kRedosRx, &a1)) {
      out = check_redos_complexity(a1);
    } else if (RE2::PartialMatch(prompt, kVlsmRx, &a1)) {
      out = split_network_subnets(a1);
    }
  }

  // 0c. Auto-Decipher / Decode (Base64, Base32, Hex, URL, Binary, Caesar/ROT-N, XOR frequency cracker)
  if (!out.ok) {
    std::string cipher_payload;
    static const RE2 kDecipherRx("(?i)(?:decipher|decode|crack cipher|caesar|rot13|base64|xor)\\s+(?:this|text|:)?\\s*([^\\n]{4,240})");
    if (RE2::PartialMatch(prompt, kDecipherRx, &cipher_payload)) {
      out = auto_decipher(cipher_payload);
    }
  }

  // 0d. JWT / Hash Classifier & Verifier
  if (!out.ok) {
    std::string jwt_tok;
    static const RE2 kJwtRx("(eyJ[A-Za-z0-9_-]{4,}\\.[A-Za-z0-9_-]{4,}\\.[A-Za-z0-9_-]*)");
    if (RE2::PartialMatch(prompt, kJwtRx, &jwt_tok)) {
      out = identify_and_verify_hash(jwt_tok);
    } else {
      std::string hash_tok;
      static const RE2 kHashRx("(?i)(?:identify hash|hash)\\s+([0-9a-fA-F]{32,128}|\\$argon2id\\$[^\\s]+|\\$2[aby]\\$[^\\s]+)");
      if (RE2::PartialMatch(prompt, kHashRx, &hash_tok)) {
        out = identify_and_verify_hash(hash_tok);
      }
    }
  }

  // 0e. Native libsodium XChaCha20-Poly1305 + Argon2id Encrypt/Decrypt
  if (!out.ok) {
    std::string pt, key_str;
    static const RE2 kEncRx("(?i)encrypt\\s+\"([^\"]{1,512})\"\\s+(?:with|key|passphrase)\\s+([^\\s]{2,128})");
    static const RE2 kDecRx("(?i)decrypt\\s+([A-Za-z0-9+/=]{16,1024})\\s+(?:with|key|passphrase)\\s+([^\\s]{2,128})");
    if (RE2::PartialMatch(prompt, kEncRx, &pt, &key_str)) {
      out = encrypt_xchacha20_argon2(pt, key_str);
    } else if (RE2::PartialMatch(prompt, kDecRx, &pt, &key_str)) {
      out = decrypt_xchacha20_argon2(pt, key_str);
    }
  }

  // 0f. Binary / APK / ELF sliding-window entropy scanner
  if (!out.ok) {
    std::string bin_path;
    static const RE2 kEntRx("(?i)entropy\\s+(?:scan\\s+)?([A-Za-z0-9_./\\-]+)");
    if (RE2::PartialMatch(prompt, kEntRx, &bin_path)) {
      out = scan_blob_entropy(bin_path);
    }
  }

  // 0g. Number theory & step-by-step algebra (powmod, modinv, factor, quadratic, warm SymPy/Z3)
  if (!out.ok) {
    std::string a_str, e_str, m_str;
    static const RE2 kPowModRx("(?i)powmod\\(\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*\\)");
    static const RE2 kModInvRx("(?i)modinv\\(\\s*(\\d+)\\s*,\\s*(\\d+)\\s*\\)");
    static const RE2 kFactorRx("(?i)factor\\s+(\\d{2,19})\\b");
    uint64_t fac_n = 0;
    if (RE2::PartialMatch(prompt, kPowModRx, &a_str, &e_str, &m_str)) {
      out = solve_modular_pow(a_str, e_str, m_str);
    } else if (RE2::PartialMatch(prompt, kModInvRx, &a_str, &m_str)) {
      out = solve_mod_inverse(a_str, m_str);
    } else if (RE2::PartialMatch(prompt, kFactorRx, &fac_n)) {
      out = factor_integer_steps(fac_n);
    }
  }

  // 1. Hex / binary / IEEE-754 / page-align reverse engineering check (e.g., 0x9e3779b9)
  if (!out.ok) {
    std::string hex_str;
    static const RE2 kHexRx("0[xX]([0-9a-fA-F]{1,16})");
    if (RE2::PartialMatch(prompt, kHexRx, &hex_str)) {
      uint64_t val = std::strtoull(hex_str.c_str(), nullptr, 16);
      out = inspect_binary_value(val);
    }
  }

  // 2. glTF / GLB 3D asset budget inspection
  if (!out.ok) {
    std::string gltf_path;
    static const RE2 kGltfRx("([A-Za-z0-9_./\\-]+\\.(?:glb|gltf))");
    if (RE2::PartialMatch(prompt, kGltfRx, &gltf_path)) {
      out = inspect_gltf_budget(gltf_path);
    }
  }

  // 3. IPv4 CIDR / IPv6 Prefix subnet calculator
  if (!out.ok) {
    std::string cidr_str;
    static const RE2 kCidrRx("(\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}/\\d{1,2})");
    static const RE2 kIpv6Rx("([0-9a-fA-F:]{2,39}/\\d{1,3})");
    if (RE2::PartialMatch(prompt, kCidrRx, &cidr_str)) {
      out = parse_cidr_subnet(cidr_str);
    } else if (RE2::PartialMatch(prompt, kIpv6Rx, &cidr_str) && cidr_str.find(':') != std::string::npos) {
      out = split_network_subnets(cidr_str);
    }
  }

  // 4. Android DP -> PX density conversion
  if (!out.ok) {
    double dp_val = 0.0;
    std::string bucket;
    static const RE2 kDpRx("(?i)(\\d*\\.?\\d+)\\s*dp\\s+(?:at|@|in|to)?\\s*(mdpi|hdpi|xhdpi|xxhdpi|xxxhdpi)");
    if (RE2::PartialMatch(prompt, kDpRx, &dp_val, &bucket)) {
      out = android_dp_to_px(dp_val, bucket);
    }
  }

  // 5. GGUF RAM footprint estimator
  if (!out.ok) {
    double params_b = 0.0;
    int q_bits = 4;
    static const RE2 kGgufRx("(?i)(\\d*\\.?\\d+)\\s*[bB]\\s+(?:q|@)?([2-8])");
    if (prompt.find("gguf") != std::string::npos || prompt.find("GGUF") != std::string::npos) {
      if (RE2::PartialMatch(prompt, kGgufRx, &params_b, &q_bits)) {
        out = estimate_gguf_ram_mb(params_b, q_bits);
      }
    }
  }

  // 6. Damped spring simulation (game/UI animation physics)
  if (!out.ok) {
    double k_val = 0.0;
    double c_val = 0.0;
    static const RE2 kSpringRx("(?i)spring\\s+k\\s*=\\s*([-+]?\\d*\\.?\\d+)\\s*,?\\s*c\\s*=\\s*([-+]?\\d*\\.?\\d+)");
    if (RE2::PartialMatch(prompt, kSpringRx, &k_val, &c_val)) {
      out = damped_spring_with_svg(k_val, c_val);
    }
  }

  // 7. Unit conversion
  if (!out.ok) {
    double unit_val = 0.0;
    std::string from_u;
    std::string to_u;
    static const RE2 kUnitRx("(?i)convert\\s+([-+]?\\d*\\.?\\d+)\\s*([a-z/]+)\\s+(?:to|in)\\s+([a-z/]+)");
    if (RE2::PartialMatch(prompt, kUnitRx, &unit_val, &from_u, &to_u)) {
      out = convert_units(unit_val, from_u, to_u);
    }
  }

  // 8. Symbolic / Step-by-Step / Capstone Proot Daemon (differentiate, integrate, z3, sympy, steps, capstone disasm)
  if (!out.ok) {
    std::string sym_expr, arch_hint;
    static const RE2 kDiffRx("(?i)(?:differentiate|derivative of)\\s+([^\\n]{2,120})");
    static const RE2 kIntegRx("(?i)(?:integrate|integral of)\\s+([^\\n]{2,120})");
    static const RE2 kStepsEqRx("(?i)(?:solve|steps for|sympy)\\s+([^\\n]{2,120}=[^\\n]{1,60})");
    static const RE2 kZ3Rx("(?i)z3\\s+([^\\n]{3,160})");
    static const RE2 kCapstoneRx("(?i)(?:capstone|disasm)\\s+(?:(arm64|x86_64|arm)\\s+)?([0-9a-fA-F\\s]{4,256})");
    if (RE2::PartialMatch(prompt, kCapstoneRx, &arch_hint, &sym_expr)) {
      const std::string ans = evaluate_sympy_proot(sym_expr, "disasm", arch_hint.empty() ? "arm64" : arch_hint);
      if (ans.find("offline") == std::string::npos) out = {true, 0.0, "capstone", ans, "", ""};
    } else if (RE2::PartialMatch(prompt, kDiffRx, &sym_expr)) {
      const std::string ans = evaluate_sympy_proot(sym_expr, "diff");
      if (ans.find("offline") == std::string::npos) out = {true, 0.0, "symbolic", ans, "", ""};
    } else if (RE2::PartialMatch(prompt, kIntegRx, &sym_expr)) {
      const std::string ans = evaluate_sympy_proot(sym_expr, "integrate");
      if (ans.find("offline") == std::string::npos) out = {true, 0.0, "symbolic", ans, "", ""};
    } else if (RE2::PartialMatch(prompt, kZ3Rx, &sym_expr)) {
      const std::string ans = evaluate_sympy_proot(sym_expr, "z3_solve", "x,y,z");
      if (ans.find("offline") == std::string::npos) out = {true, 0.0, "z3", ans, "", ""};
    } else if (RE2::PartialMatch(prompt, kStepsEqRx, &sym_expr)) {
      const std::string ans = evaluate_sympy_proot(sym_expr, "steps");
      if (ans.find("offline") == std::string::npos) out = {true, 0.0, "steps", ans, "", ""};
    }
  }

  // 9. ExprTK formula & asymptote-safe SVG graph
  if (!out.ok) {
    std::string formula_expr;
    static const RE2 kCalcRx("(?i)(?:calculate|evaluate|solve|plot|graph|what is)\\s+([0-9a-zA-Z_+\\-*/^().,\\s]{3,80})");
    if (RE2::PartialMatch(prompt, kCalcRx, &formula_expr)) {
      while (!formula_expr.empty() && (formula_expr.back() == '?' || formula_expr.back() == ' ')) {
        formula_expr.pop_back();
      }
      out = evaluate_scalar_with_svg(formula_expr, 1.0, -6.0, 6.0);
    }
  }

  if (out.ok) {
    std::lock_guard<std::mutex> lock(cache_mu_);
    last_prompt_ = prompt;
    last_result_ = out;
  }
  return out;
}

}  // namespace lilith::maths
