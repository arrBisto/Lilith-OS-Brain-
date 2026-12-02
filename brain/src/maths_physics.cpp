#include "brain_subsystems.hpp"
#include "mmap_table.hpp"

#include <exprtk.hpp>
#include <Eigen/Dense>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <nlohmann/json.hpp>
#include <re2/re2.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace lilith::maths {

namespace {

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
  if (!grimoire_state_) return {};
  return grimoire_state_->table.find(key);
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

  // Subtle horizontal gridlines & zero axes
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

  // Discontinuity-safe polyline path (breaks cleanly across poles like 1/x or tan(x))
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

std::string MathsEngine::evaluate_sympy_proot(const std::string& sympy_expr, const std::string& op) const {
  // Base64-encode expression and transmit directly over persistent AF_UNIX worker socket (zero shell injection)
  const std::string b64_expr = base64_encode(sympy_expr);
  const std::string b64_op = base64_encode(op);
  const std::string worker_cmd =
      "python3 -c \"import base64,sympy as sp; "
      "expr=sp.sympify(base64.b64decode('" + b64_expr + "').decode()); "
      "op=base64.b64decode('" + b64_op + "').decode(); "
      "x=sp.Symbol('x'); "
      "res={'simplify':sp.simplify,'diff':lambda e:sp.diff(e,x),'integrate':lambda e:sp.integrate(e,x),'solve':lambda e:sp.solve(e,x)}.get(op,sp.simplify)(expr); "
      "print(res)\"\n";

  const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return "Socket creation failed";

  struct timeval tv{2, 0};  // 2s hard guard against pathological symbolic integrals
  ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::snprintf(addr.sun_path, sizeof(addr.sun_path), "/tmp/lilith_proot_worker.sock");

  if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    ::close(fd);
    return "Proot SymPy worker offline (/tmp/lilith_proot_worker.sock)";
  }

  ::send(fd, worker_cmd.data(), worker_cmd.size(), 0);
  ::shutdown(fd, SHUT_WR);

  std::string out;
  char buf[512];
  ssize_t n = 0;
  while ((n = ::recv(fd, buf, sizeof(buf), 0)) > 0) {
    out.append(buf, static_cast<size_t>(n));
  }
  ::close(fd);
  return out.empty() ? "SymPy returned empty result or timed out" : out;
}

EvalResult MathsEngine::try_pre_llm_solve(const std::string& prompt) const {
  double unit_val = 0.0;
  std::string from_u;
  std::string to_u;
  static const RE2 kUnitRx("(?i)convert\\s+([-+]?\\d*\\.?\\d+)\\s*([a-z/]+)\\s+(?:to|in)\\s+([a-z/]+)");
  if (RE2::PartialMatch(prompt, kUnitRx, &unit_val, &from_u, &to_u)) {
    auto res = convert_units(unit_val, from_u, to_u);
    if (res.ok) return res;
  }

  std::string formula_expr;
  static const RE2 kCalcRx("(?i)(?:calculate|evaluate|solve|plot|graph|what is)\\s+([0-9a-zA-Z_+\\-*/^().,\\s]{3,80})");
  if (RE2::PartialMatch(prompt, kCalcRx, &formula_expr)) {
    while (!formula_expr.empty() && (formula_expr.back() == '?' || formula_expr.back() == ' ')) {
      formula_expr.pop_back();
    }
    auto res = evaluate_scalar_with_svg(formula_expr, 1.0, -6.0, 6.0);
    if (res.ok) return res;
  }

  return {};
}

}  // namespace lilith::maths
