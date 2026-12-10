#include "brain_subsystems.hpp"

#include <lmdb.h>
#include <sqlite3.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#if defined(__has_include)
#  if __has_include(<mimalloc.h>)
#    define LILITH_HAS_MIMALLOC_HEADER 1
#    include <mimalloc.h>
#  endif
#endif
#if defined(LILITH_ENABLE_SQLITE_VEC) && defined(__has_include)
#  if __has_include(<sqlite-vec.h>)
#    define LILITH_HAS_SQLITE_VEC_HEADER 1
#    include <sqlite-vec.h>
#  endif
#endif
#if defined(LILITH_ENABLE_TREESITTER) && defined(__has_include)
#  if __has_include(<tree_sitter/api.h>)
#    define LILITH_HAS_TREESITTER_HEADER 1
#    include <tree_sitter/api.h>
#  endif
#endif
#include <re2/re2.h>
#include <zstd.h>
#include <Eigen/Dense>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace lilith::memory {

namespace {

constexpr int kEmbedDims = 384;

std::string normalize_ascii_lower(const std::string& in) {
  std::string out;
  out.reserve(in.size());
  bool prev_space = true;
  for (unsigned char ch : in) {
    if (std::isalnum(ch)) {
      out.push_back(static_cast<char>(std::tolower(ch)));
      prev_space = false;
    } else if (!prev_space) {
      out.push_back(' ');
      prev_space = true;
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

uint32_t fnv1a_32(const char* data, size_t len, uint32_t seed = 2166136261u) {
  uint32_t h = seed;
  for (size_t i = 0; i < len; ++i) {
    h ^= static_cast<uint8_t>(data[i]);
    h *= 16777619u;
  }
  return h;
}

// Fast 384-d L2-normalized semantic projection (word + char 3-gram feature hashing)
// compatible with sqlite-vec vec0 float[384] and Eigen cosine scoring on mobile CPUs.
Eigen::VectorXf compute_384d_embedding(const std::string& text) {
  Eigen::VectorXf vec = Eigen::VectorXf::Zero(kEmbedDims);
  const std::string norm = normalize_ascii_lower(text);
  if (norm.empty()) return vec;

  std::istringstream iss(norm);
  std::string tok;
  while (iss >> tok) {
    const uint32_t h1 = fnv1a_32(tok.data(), tok.size(), 2166136261u);
    const float sign1 = (h1 & 1u) ? 1.0f : -1.0f;
    vec[static_cast<int>(h1 % kEmbedDims)] += 1.6f * sign1;

    if (tok.size() >= 3) {
      for (size_t i = 0; i + 3 <= tok.size(); ++i) {
        const uint32_t hg = fnv1a_32(tok.data() + i, 3, 2166136261u ^ 0x9e3779b9u);
        const float sg = (hg & 1u) ? 1.0f : -1.0f;
        vec[static_cast<int>(hg % kEmbedDims)] += 0.65f * sg;
      }
    }
  }
  const float nrm = vec.norm();
  if (nrm > 1e-6f) vec /= nrm;
  return vec;
}

// Persistent SQLite WAL + FTS5 + sqlite-vec connection cache with schema migrations
class SqliteWalPool {
 public:
  static SqliteWalPool& instance() {
    static SqliteWalPool pool;
    return pool;
  }

  sqlite3* acquire_locked(const std::string& path, std::unique_lock<std::mutex>& out_lock) {
    out_lock = std::unique_lock<std::mutex>(mu_);
    auto it = conns_.find(path);
    if (it != conns_.end() && it->second != nullptr) {
      return it->second;
    }

    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
      if (db) sqlite3_close(db);
      return nullptr;
    }

#if defined(LILITH_HAS_SQLITE_VEC_HEADER)
    sqlite3_vec_init(db, nullptr, nullptr);
#endif

    sqlite3_exec(
        db,
        "PRAGMA journal_mode=WAL;"
        "PRAGMA synchronous=NORMAL;"
        "PRAGMA temp_store=MEMORY;"
        "PRAGMA mmap_size=67108864;"
        "PRAGMA busy_timeout=1500;",
        nullptr,
        nullptr,
        nullptr);

    sqlite3_exec(
        db,
        "CREATE TABLE IF NOT EXISTS memories ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "tier TEXT NOT NULL, "
        "category TEXT NOT NULL, "
        "slot_key TEXT NOT NULL DEFAULT 'general', "
        "salience REAL NOT NULL, "
        "fact TEXT NOT NULL, "
        "zstd_blob BLOB, "
        "embedding_blob BLOB, "
        "bot_name TEXT NOT NULL DEFAULT 'global', "
        "workspace_id TEXT NOT NULL DEFAULT '', "
        "access_count INTEGER NOT NULL DEFAULT 0, "
        "last_accessed_at DATETIME DEFAULT CURRENT_TIMESTAMP, "
        "archived INTEGER NOT NULL DEFAULT 0, "
        "superseded_by INTEGER, "
        "consolidated INTEGER NOT NULL DEFAULT 0, "
        "created_at DATETIME DEFAULT CURRENT_TIMESTAMP);"
        "CREATE VIRTUAL TABLE IF NOT EXISTS memories_fts USING fts5("
        "fact, slot_key, tier, content='memories', content_rowid='id', tokenize='porter unicode61');"
        "CREATE TRIGGER IF NOT EXISTS memories_ai AFTER INSERT ON memories BEGIN "
        "INSERT INTO memories_fts(rowid, fact, slot_key, tier) VALUES (new.id, new.fact, new.slot_key, new.tier); "
        "END;"
        "CREATE TRIGGER IF NOT EXISTS memories_ad AFTER DELETE ON memories BEGIN "
        "INSERT INTO memories_fts(memories_fts, rowid, fact, slot_key, tier) VALUES ('delete', old.id, old.fact, old.slot_key, old.tier); "
        "END;"
        "CREATE TRIGGER IF NOT EXISTS memories_au AFTER UPDATE ON memories BEGIN "
        "INSERT INTO memories_fts(memories_fts, rowid, fact, slot_key, tier) VALUES ('delete', old.id, old.fact, old.slot_key, old.tier); "
        "INSERT INTO memories_fts(rowid, fact, slot_key, tier) VALUES (new.id, new.fact, new.slot_key, new.tier); "
        "END;",
        nullptr,
        nullptr,
        nullptr);

    // Persistent workspace AST chunk cache keyed by canonical root + rel_path + file mtime
    sqlite3_exec(
        db,
        "CREATE TABLE IF NOT EXISTS workspace_ast_chunks ("
        "workspace_root TEXT NOT NULL, "
        "rel_path TEXT NOT NULL, "
        "mtime_ns INTEGER NOT NULL, "
        "chunk_idx INTEGER NOT NULL, "
        "symbol_name TEXT NOT NULL DEFAULT '', "
        "block_text TEXT NOT NULL, "
        "PRIMARY KEY(workspace_root, rel_path, chunk_idx));"
        "CREATE TABLE IF NOT EXISTS short_term_sessions ("
        "session_key TEXT PRIMARY KEY, "
        "summary TEXT NOT NULL DEFAULT '', "
        "turns_json TEXT NOT NULL DEFAULT '[]', "
        "updated_at INTEGER NOT NULL DEFAULT 0);",
        nullptr,
        nullptr,
        nullptr);

    // Safe additive column migrations for pre-existing on-device memory.db files
    static constexpr const char* kMigrations[] = {
        "ALTER TABLE memories ADD COLUMN embedding_blob BLOB;",
        "ALTER TABLE memories ADD COLUMN bot_name TEXT NOT NULL DEFAULT 'global';",
        "ALTER TABLE memories ADD COLUMN workspace_id TEXT NOT NULL DEFAULT '';",
        "ALTER TABLE memories ADD COLUMN access_count INTEGER NOT NULL DEFAULT 0;",
        "ALTER TABLE memories ADD COLUMN last_accessed_at DATETIME DEFAULT CURRENT_TIMESTAMP;",
    };
    for (const char* sql : kMigrations) {
      sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
    }

#if defined(LILITH_HAS_SQLITE_VEC_HEADER)
    sqlite3_exec(
        db,
        "CREATE VIRTUAL TABLE IF NOT EXISTS memories_vec USING vec0("
        "memory_id INTEGER PRIMARY KEY, embedding float[384]);",
        nullptr,
        nullptr,
        nullptr);
#endif

    conns_[path] = db;
    return db;
  }

  ~SqliteWalPool() {
    for (auto& [_, db] : conns_) {
      if (db) sqlite3_close(db);
    }
  }

 private:
  SqliteWalPool() = default;
  std::mutex mu_;
  std::unordered_map<std::string, sqlite3*> conns_;
};

}  // namespace

struct ShortTermMemoryBuffer::Impl {
  struct SessionData {
    std::string rollingSummary;
    std::deque<ShortTermTurn> turns;
    int64_t lastTouchedMs = 0;
    bool loadedFromDisk = false;
  };
  std::mutex mu;
  std::unordered_map<std::string, SessionData> sessions;
};

ShortTermMemoryBuffer::Impl& ShortTermMemoryBuffer::state() {
  static Impl inst;
  return inst;
}

ShortTermMemoryBuffer& ShortTermMemoryBuffer::instance() {
  static ShortTermMemoryBuffer buf;
  return buf;
}

void ShortTermMemoryBuffer::push_turn(const std::string& session_key, const std::string& role, const std::string& content) {
  if (content.empty()) return;
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
  std::lock_guard<std::mutex> lock(state().mu);
  auto& sess = state().sessions[key];
  sess.turns.push_back(ShortTermTurn{role, content, now_ms});
  sess.lastTouchedMs = now_ms;
  while (sess.turns.size() > 24) sess.turns.pop_front();
}

std::vector<ShortTermTurn> ShortTermMemoryBuffer::recent_turns(
    const std::string& session_key,
    size_t max_turns,
    size_t max_chars) const {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::lock_guard<std::mutex> lock(state().mu);
  auto it = state().sessions.find(key);
  if (it == state().sessions.end() || it->second.turns.empty()) return {};

  std::vector<ShortTermTurn> selected;
  size_t total_chars = 0;
  const auto& dq = it->second.turns;
  for (auto rit = dq.rbegin(); rit != dq.rend() && selected.size() < max_turns; ++rit) {
    const size_t sz = rit->content.size();
    if (!selected.empty() && total_chars + sz > max_chars) break;
    selected.push_back(*rit);
    total_chars += sz;
  }
  std::reverse(selected.begin(), selected.end());
  return selected;
}

std::string ShortTermMemoryBuffer::session_summary(const std::string& session_key) const {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::lock_guard<std::mutex> lock(state().mu);
  auto it = state().sessions.find(key);
  return it == state().sessions.end() ? std::string{} : it->second.rollingSummary;
}

size_t ShortTermMemoryBuffer::session_chars(const std::string& session_key) const {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::lock_guard<std::mutex> lock(state().mu);
  auto it = state().sessions.find(key);
  if (it == state().sessions.end()) return 0;
  size_t total = it->second.rollingSummary.size();
  for (const auto& t : it->second.turns) total += t.content.size();
  return total;
}

size_t ShortTermMemoryBuffer::session_turn_count(const std::string& session_key) const {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::lock_guard<std::mutex> lock(state().mu);
  auto it = state().sessions.find(key);
  return it == state().sessions.end() ? 0 : it->second.turns.size();
}

std::vector<ShortTermTurn> ShortTermMemoryBuffer::pop_oldest_for_compaction(
    const std::string& session_key,
    size_t keep_recent_turns,
    size_t max_pop_turns) {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::lock_guard<std::mutex> lock(state().mu);
  auto it = state().sessions.find(key);
  if (it == state().sessions.end() || it->second.turns.empty()) return {};

  auto& dq = it->second.turns;
  if (dq.size() <= keep_recent_turns) return {};
  const size_t excess = dq.size() - keep_recent_turns;
  const size_t pop_n = std::min(excess, max_pop_turns);
  std::vector<ShortTermTurn> popped;
  popped.reserve(pop_n);
  for (size_t i = 0; i < pop_n; ++i) {
    popped.push_back(std::move(dq.front()));
    dq.pop_front();
  }
  return popped;
}

void ShortTermMemoryBuffer::apply_compacted_summary(const std::string& session_key, const std::string& digest) {
  if (digest.empty()) return;
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::lock_guard<std::mutex> lock(state().mu);
  auto& sess = state().sessions[key];
  sess.rollingSummary = digest.size() > 820 ? (digest.substr(0, 817) + "...") : digest;
  sess.lastTouchedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
}

void ShortTermMemoryBuffer::save_session_to_sqlite(const std::string& session_key, const std::string& sqlite_path) const {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  std::string summary_copy;
  std::vector<ShortTermTurn> turns_copy;
  int64_t touched_ms = 0;
  {
    std::lock_guard<std::mutex> lock(state().mu);
    auto it = state().sessions.find(key);
    if (it == state().sessions.end()) return;
    summary_copy = it->second.rollingSummary;
    turns_copy.assign(it->second.turns.begin(), it->second.turns.end());
    touched_ms = it->second.lastTouchedMs;
  }

  nlohmann::json arr = nlohmann::json::array();
  for (const auto& t : turns_copy) {
    arr.push_back({{"role", t.role}, {"content", t.content}, {"ts", t.timestampMs}});
  }
  const std::string turns_json = arr.dump();
  const std::string resolved_db = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  std::unique_lock<std::mutex> db_lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved_db, db_lock);
  if (!db) return;

  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "INSERT OR REPLACE INTO short_term_sessions (session_key, summary, turns_json, updated_at) "
          "VALUES (?, ?, ?, ?);",
          -1,
          &stmt,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, summary_copy.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, turns_json.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, touched_ms);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
  }
}

void ShortTermMemoryBuffer::save_all_to_sqlite(const std::string& sqlite_path) const {
  std::vector<std::string> keys;
  {
    std::lock_guard<std::mutex> lock(state().mu);
    keys.reserve(state().sessions.size());
    for (const auto& [k, _] : state().sessions) keys.push_back(k);
  }
  for (const auto& k : keys) {
    save_session_to_sqlite(k, sqlite_path);
  }
}

void ShortTermMemoryBuffer::load_session_from_sqlite(const std::string& session_key, const std::string& sqlite_path) {
  const std::string key = session_key.empty() ? std::string("default") : session_key;
  {
    std::lock_guard<std::mutex> lock(state().mu);
    auto it = state().sessions.find(key);
    if (it != state().sessions.end() && it->second.loadedFromDisk) return;
  }

  const std::string resolved_db = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  if (!std::filesystem::exists(resolved_db)) return;
  std::unique_lock<std::mutex> db_lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved_db, db_lock);
  if (!db) return;

  std::string summary;
  std::deque<ShortTermTurn> loaded_turns;
  int64_t updated_at = 0;
  bool found = false;

  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "SELECT summary, turns_json, updated_at FROM short_term_sessions WHERE session_key = ?;",
          -1,
          &stmt,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      found = true;
      const char* sum_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
      const char* json_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
      updated_at = sqlite3_column_int64(stmt, 2);
      if (sum_c) summary = sum_c;
      if (json_c) {
        auto arr = nlohmann::json::parse(json_c, nullptr, false);
        if (arr.is_array()) {
          for (const auto& item : arr) {
            ShortTermTurn t;
            t.role = item.value("role", "user");
            t.content = item.value("content", "");
            t.timestampMs = item.value("ts", int64_t{0});
            if (!t.content.empty()) loaded_turns.push_back(std::move(t));
          }
        }
      }
    }
    sqlite3_finalize(stmt);
  }

  std::lock_guard<std::mutex> lock(state().mu);
  auto& sess = state().sessions[key];
  sess.loadedFromDisk = true;
  if (found && sess.turns.empty() && sess.rollingSummary.empty()) {
    sess.rollingSummary = std::move(summary);
    sess.turns = std::move(loaded_turns);
    sess.lastTouchedMs = updated_at;
  }
}

void ShortTermMemoryBuffer::warmup_all_from_sqlite(const std::string& sqlite_path) {
  const std::string resolved_db = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  if (!std::filesystem::exists(resolved_db)) return;
  std::unique_lock<std::mutex> db_lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved_db, db_lock);
  if (!db) return;

  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "SELECT session_key, summary, turns_json, updated_at FROM short_term_sessions ORDER BY updated_at DESC LIMIT 12;",
          -1,
          &stmt,
          nullptr) == SQLITE_OK) {
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      const char* key_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
      const char* sum_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
      const char* json_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
      const int64_t updated_at = sqlite3_column_int64(stmt, 3);
      if (!key_c) continue;

      std::deque<ShortTermTurn> loaded_turns;
      if (json_c) {
        auto arr = nlohmann::json::parse(json_c, nullptr, false);
        if (arr.is_array()) {
          for (const auto& item : arr) {
            ShortTermTurn t;
            t.role = item.value("role", "user");
            t.content = item.value("content", "");
            t.timestampMs = item.value("ts", int64_t{0});
            if (!t.content.empty()) loaded_turns.push_back(std::move(t));
          }
        }
      }
      std::lock_guard<std::mutex> lock(state().mu);
      auto& sess = state().sessions[key_c];
      sess.loadedFromDisk = true;
      if (sess.turns.empty() && sess.rollingSummary.empty()) {
        if (sum_c) sess.rollingSummary = sum_c;
        sess.turns = std::move(loaded_turns);
        sess.lastTouchedMs = updated_at;
      }
    }
    sqlite3_finalize(stmt);
  }
}

void ShortTermMemoryBuffer::clear_session(const std::string& session_key) {
  std::lock_guard<std::mutex> lock(state().mu);
  state().sessions.erase(session_key);
}

size_t ShortTermMemoryBuffer::prune_idle_sessions(int64_t max_idle_ms) {
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
  std::vector<std::string> stale_keys;
  {
    std::lock_guard<std::mutex> lock(state().mu);
    for (const auto& [k, sess] : state().sessions) {
      const int64_t last_ts = !sess.turns.empty() ? sess.turns.back().timestampMs : sess.lastTouchedMs;
      if (sess.turns.empty() || (now_ms - last_ts > max_idle_ms)) {
        stale_keys.push_back(k);
      }
    }
  }
  for (const auto& k : stale_keys) {
    save_session_to_sqlite(k);
  }
  std::lock_guard<std::mutex> lock(state().mu);
  size_t erased = 0;
  for (const auto& k : stale_keys) {
    erased += state().sessions.erase(k);
  }
  return erased;
}

void warmup_sqlite_wal(const std::string& sqlite_path) {
  const std::string resolved = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  std::unique_lock<std::mutex> lock;
  (void)SqliteWalPool::instance().acquire_locked(resolved, lock);
}

void checkpoint_sqlite_wal(const std::string& sqlite_path) {
  const std::string resolved = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved, lock);
  if (db) {
    sqlite3_wal_checkpoint_v2(db, nullptr, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
  }
}

struct RagHit {
  std::string docId;
  std::string chunk;
  float hybridScore = 0.0f;
};

class HippocampusCompressor {
 public:
  std::vector<uint8_t> compress_episode(const std::string& raw_text) const {
    const size_t max_dst = ZSTD_compressBound(raw_text.size());
    std::vector<uint8_t> compressed(max_dst);
    size_t written = ZSTD_compress(compressed.data(), max_dst, raw_text.data(), raw_text.size(), 3);
    if (ZSTD_isError(written)) return {};
    compressed.resize(written);
    return compressed;
  }

  std::string decompress_episode(const void* data, size_t size) const {
    if (!data || size == 0) return {};
    const unsigned long long raw_sz = ZSTD_getFrameContentSize(data, size);
    if (raw_sz == ZSTD_CONTENTSIZE_ERROR || raw_sz == ZSTD_CONTENTSIZE_UNKNOWN || raw_sz > 65536) {
      return {};
    }
    std::string out(static_cast<size_t>(raw_sz), '\0');
    const size_t dec = ZSTD_decompress(out.data(), out.size(), data, size);
    if (ZSTD_isError(dec)) return {};
    out.resize(dec);
    return out;
  }
};

class SharedScratchpad {
 public:
  void set(std::string next_state) {
    std::lock_guard<std::mutex> lock(mu_);
    state_ = std::move(next_state);
  }
  std::string get() const {
    std::lock_guard<std::mutex> lock(mu_);
    return state_;
  }

 private:
  mutable std::mutex mu_;
  std::string state_;
};

class HybridRagEngine {
 public:
  // Combines normalized all-MiniLM-L6-v2 (384-d Q8_0) cosine similarity with lexical term overlap
  std::vector<RagHit> query(
      const Eigen::VectorXf& query_embedding,
      const std::string& lexical_query,
      const std::vector<Eigen::VectorXf>& corpus_embeddings,
      const std::vector<std::string>& corpus_chunks,
      size_t top_k = 5) const {
    std::vector<RagHit> hits;
    hits.reserve(corpus_chunks.size());

    for (size_t i = 0; i < corpus_chunks.size(); ++i) {
      float cosine = query_embedding.dot(corpus_embeddings[i]);
      float lexical = corpus_chunks[i].find(lexical_query) != std::string::npos ? 0.18f : 0.0f;
      hits.push_back(RagHit{"doc_" + std::to_string(i), corpus_chunks[i], 0.82f * cosine + lexical});
    }

    if (hits.empty()) return hits;
    const size_t k = std::min(top_k, hits.size());
    std::partial_sort(
        hits.begin(),
        hits.begin() + static_cast<std::ptrdiff_t>(k),
        hits.end(),
        [](const RagHit& a, const RagHit& b) { return a.hybridScore > b.hybridScore; });

    hits.resize(k);
    return hits;
  }
};

class GotchaInterceptor {
 public:
  bool matches_known_signature(const std::string& stderr_log, const std::string& pattern) const {
    RE2 compiled(pattern, RE2::Quiet);
    return compiled.ok() && RE2::PartialMatch(stderr_log, compiled);
  }

  GotchaMatch diagnose(const std::string& tool_output, const std::vector<uds::GotchaContext>& known_gotchas) const {
    if (tool_output.empty()) return {};
    for (const auto& g : known_gotchas) {
      if (!g.errorSignature.empty() && matches_known_signature(tool_output, g.errorSignature)) {
        return {true, g.title.empty() ? "Known Gotcha Signature" : g.title, g.errorSignature, g.mitigationRule, "HIGH"};
      }
    }

    struct BuiltinRule {
      const char* rx;
      const char* title;
      const char* mitigation;
      const char* severity;
    };
    static constexpr BuiltinRule kBuiltins[] = {
        {"(?i)(AttributeError:.*fcurves|Channelbag|BLENDER_VERSION)",
         "Blender 4.x / 5.2 Action API Drift",
         "Guard bpy animation access across action.fcurves (4.x) and layered channelbag APIs (5.2+).",
         "MEDIUM"},
        {"(?i)(Unable to open a display|DISPLAY.*not set|EGL_BAD|X11|glfwInit)",
         "Headless Display Context Leak",
         "Force --background --factory-startup or --headless CLI flags inside Proot Kali.",
         "HIGH"},
        {"(?i)(proot.*daemon not reachable|Connection refused|/tmp/lilith_proot_worker)",
         "Proot Worker Socket Offline",
         "Start /opt/lilith/scripts/proot_worker.sh inside Kali Proot before retrying tool call.",
         "HIGH"},
        {"(?i)(OutOfMemoryError|Java heap space|Killed|SIGKILL|Cannot allocate memory)",
         "Android LMK / JVM Heap Exhaustion",
         "Unload resident LLM, pass --max-workers=1 / -Xmx512m, or switch Offline APK Compiler to aapt2-direct.",
         "CRITICAL"},
        {"(?i)(aapt2: not found|d8: not found|android\\.jar.*missing|Could not resolve.*offline mode)",
         "Missing Offline Android SDK Artifact",
         "Run setup_wizard_proot.sh while online once to cache aapt2/d8/android.jar, or retry with aapt2-direct mode.",
         "HIGH"},
        {"(?i)(No export template|export_presets\\.cfg.*not found)",
         "Godot Export Preset / Template Missing",
         "Verify export_presets.cfg or downgrade verification to --check-only headless syntax pass.",
         "MEDIUM"},
        {"(?i)(Compatibility with CMake < 3\\.5 has been removed)",
         "CMake 4.0+ Rejects Legacy Subprojects (< 3.5 Policy)",
         "Export CMAKE_POLICY_VERSION_MINIMUM=3.5 and pass -DCMAKE_POLICY_VERSION_MINIMUM=3.5 to subproject CMake.",
         "HIGH"},
        {"(?i)(backtrace_symbols.*was not declared|backward\\.hpp.*execinfo\\.h)",
         "backward-cpp v1.6 backtrace_symbols Undeclared on Android API 29",
         "Define BACKWARD_SYSTEM_UNKNOWN before #include <backward.hpp> when __ANDROID__ and __ANDROID_API__ < 33.",
         "CRITICAL"},
        {"(?i)(mtmd_input_text.*has no member named 'text_len'|no member named 'text_len' in 'mtmd_input_text')",
         "C++20 Non-Template if constexpr Fails on mtmd_input_text::text_len",
         "Wrap requires/if constexpr checks in a generic (auto&) lambda so missing fields on pinned llama.cpp b6000 do not fail.",
         "CRITICAL"},
        {"(?i)(NeuralNetworks\\.h|nnapi_implementation\\.cc|sherpa-onnx build failed)",
         "Sherpa-ONNX NNAPI Header / Build Mismatch on Android NDK",
         "Build sherpa-onnx with -DANDROID_PLATFORM=android-21, -DSHERPA_ONNX_ENABLE_RKNN=OFF, and -DSHERPA_ONNX_ENABLE_QNN=OFF.",
         "HIGH"},
        {"(?i)(SIGILL|Illegal instruction.*(i8mm|smmla|usmmla))",
         "ARMv8.6 i8mm SIGILL on Snapdragon 888+",
         "Disable i8mm (-DLILITH_ARM_I8MM=OFF) and keep baseline -march=armv8.2-a+dotprod+fp16.",
         "CRITICAL"},
        {"(?i)(undefined symbol: vkResetQueryPool)",
         "ld.lld Undefined vkResetQueryPool Linking ggml-vulkan Against Android API 29",
         "Resolve vkResetQueryPool dynamically via vkGetDeviceProcAddr/dlopen(\"libvulkan.so\") in an Android shim.",
         "CRITICAL"},
    };
    for (const auto& r : kBuiltins) {
      if (matches_known_signature(tool_output, r.rx)) {
        std::string sig = tool_output.substr(0, std::min<size_t>(160, tool_output.size()));
        std::replace(sig.begin(), sig.end(), '\n', ' ');
        return {true, r.title, sig, r.mitigation, r.severity};
      }
    }

    static const RE2 kGenericErr("(?i)(?:ERR:|FATAL|Traceback \\(most recent call last\\)|Segmentation fault|exit code [1-9])");
    if (RE2::PartialMatch(tool_output, kGenericErr)) {
      std::istringstream iss(tool_output);
      std::string line;
      std::string snippet;
      while (std::getline(iss, line)) {
        if (RE2::PartialMatch(line, kGenericErr)) {
          snippet = line.substr(0, 160);
          break;
        }
      }
      if (snippet.empty()) snippet = tool_output.substr(0, std::min<size_t>(160, tool_output.size()));
      return {true, "Proot / Tool Execution Error", snippet,
              "Inspect stderr trace, adjust flags/workspace inputs, and avoid repeating failing args.", "MEDIUM"};
    }
    return {};
  }
};

GotchaMatch inspect_tool_failure(
    const std::string& tool_output,
    const std::vector<uds::GotchaContext>& known_gotchas) {
  GotchaInterceptor interceptor;
  return interceptor.diagnose(tool_output, known_gotchas);
}

std::string MemoryRouter::infer_slot_key(const std::string& utterance) const {
  static const RE2 kBeverage("(?i)\\b(coffee|espresso|matcha|tea|drink|beverage|latte)\\b");
  static const RE2 kLocation("(?i)\\b(live in|moved to|city|town|apartment|house|address)\\b");
  static const RE2 kPet("(?i)\\b(dog|cat|pet|puppy|kitten)\\b");
  static const RE2 kToolchain("(?i)\\b(editor|ide|neovim|vscode|vim|emacs|compiler|cmake|rust|c\\+\\+)\\b");
  static const RE2 kAllergy("(?i)\\b(allergic|allergy)\\b");
  static const RE2 kIdentity("(?i)\\b(name is|call me)\\b");
  if (RE2::PartialMatch(utterance, kBeverage)) return "beverage";
  if (RE2::PartialMatch(utterance, kLocation)) return "location";
  if (RE2::PartialMatch(utterance, kPet)) return "pet";
  if (RE2::PartialMatch(utterance, kToolchain)) return "toolchain";
  if (RE2::PartialMatch(utterance, kAllergy)) return "allergy";
  if (RE2::PartialMatch(utterance, kIdentity)) return "identity";
  return "general";
}

MemoryRouteResult MemoryRouter::route_user_utterance(const std::string& utterance) const {
  static const RE2 kExplicitLong(
      "(?i)\\b(remember that|remember my|don't forget|dont forget|my name is|call me|allergic to|my birthday|i live in|always remember)\\b");
  static const RE2 kCorrection(
      "(?i)\\b(actually i switched|actually my|i moved to|i no longer|changed my|switched from|not .* anymore|instead of)\\b");
  static const RE2 kPreferenceLong(
      "(?i)\\b(i hate|i love|my favorite|my dog|my cat|my partner|my wife|my husband|i prefer|i work on|i usually)\\b");
  static const RE2 kEpisodic(
      "(?i)\\b(today i|rough day|rough shift|funny story|remember when|that joke|inside joke|earlier today|yesterday i)\\b");

  std::string stripped = utterance;
  RE2::Replace(&stripped, "(?i)^\\s*(hey lilith,?\\s*)?(please\\s*)?(remember that|don't forget|dont forget|actually\\s+)\\s*", "");

  const std::string slot_key = infer_slot_key(utterance);
  const bool explicit_cue = RE2::PartialMatch(utterance, kExplicitLong);
  const bool is_correction = RE2::PartialMatch(utterance, kCorrection);
  const SpokenAckPolicy ack = explicit_cue ? SpokenAckPolicy::ExplicitCasualAck : SpokenAckPolicy::SilentCapture;

  if (is_correction) {
    return {
        MemoryTier::LongTermSqlite,
        "Long-Term (SQLite + RAG)",
        "Correction / Update",
        ack,
        slot_key,
        true,
        0.98f,
        stripped.empty() ? utterance : stripped,
        utterance,
        "global",
        "",
    };
  }

  if (explicit_cue || RE2::PartialMatch(utterance, kPreferenceLong)) {
    return {
        MemoryTier::LongTermSqlite,
        "Long-Term (SQLite + RAG)",
        "Fact / Preference",
        ack,
        slot_key,
        false,
        explicit_cue ? 0.96f : 0.88f,
        stripped.empty() ? utterance : stripped,
        utterance,
        "global",
        "",
    };
  }
  if (RE2::PartialMatch(utterance, kEpisodic)) {
    return {
        MemoryTier::HippocampusZstd,
        "Hippocampus (zstd)",
        "Episodic / Inside Joke",
        SpokenAckPolicy::SilentCapture,
        slot_key,
        false,
        0.72f,
        stripped.empty() ? utterance : stripped,
        utterance,
        "global",
        "",
    };
  }
  return {
      MemoryTier::ShortTermRam,
      "Short-Term RAM",
      "Transient",
      SpokenAckPolicy::SilentCapture,
      "general",
      false,
      0.34f,
      stripped.empty() ? utterance : stripped,
      utterance,
      "global",
      "",
  };
}

std::vector<MemoryRouteResult> MemoryRouter::extract_and_strip_model_tags(std::string& raw_reply) const {
  std::vector<MemoryRouteResult> extracted;
  static const RE2 kMemTag("\\[MEM:(SHORT|HIPPOCAMPUS|LONG)\\](.*?)\\[/MEM\\]");
  std::string tier_str;
  std::string fact;
  re2::StringPiece input(raw_reply);
  while (RE2::FindAndConsume(&input, kMemTag, &tier_str, &fact)) {
    MemoryTier tier = MemoryTier::ShortTermRam;
    std::string label = "Short-Term RAM";
    float sal = 0.40f;
    if (tier_str == "LONG") {
      tier = MemoryTier::LongTermSqlite;
      label = "Long-Term (SQLite + RAG)";
      sal = 0.95f;
    } else if (tier_str == "HIPPOCAMPUS") {
      tier = MemoryTier::HippocampusZstd;
      label = "Hippocampus (zstd)";
      sal = 0.74f;
    }
    extracted.push_back({tier, label, "Model Extracted", SpokenAckPolicy::SilentCapture, infer_slot_key(fact), false, sal, fact, "", "global", ""});
  }
  RE2::GlobalReplace(&raw_reply, "\\[MEM:(SHORT|HIPPOCAMPUS|LONG)\\].*?\\[/MEM\\]", "");
  return extracted;
}

void MemoryRouter::persist_route(
    const MemoryRouteResult& route,
    const std::string& sqlite_path,
    const std::string& bot_name,
    const std::string& workspace_id) const {
  if (route.tier == MemoryTier::ShortTermRam || route.extractedFact.empty()) return;

  // Keep user identity & core personal preferences global so Avatar & Coding remember the user consistently
  const bool is_global_fact =
      route.slotKey == "identity" || route.slotKey == "allergy" || route.slotKey == "beverage" ||
      route.slotKey == "location" || route.slotKey == "pet";
  const std::string effective_bot = is_global_fact ? "global" : (bot_name.empty() ? route.botName : bot_name);
  const std::string effective_ws = is_global_fact ? "" : (workspace_id.empty() ? route.workspaceId : workspace_id);

  // Store compact summary in FTS/fact column for Hippocampus while retaining full raw text inside zstd_blob
  std::string indexed_fact = route.extractedFact;
  const size_t max_hippo_chars = (route.category == "Session Compaction") ? 720 : 220;
  if (route.tier == MemoryTier::HippocampusZstd && indexed_fact.size() > max_hippo_chars) {
    indexed_fact = indexed_fact.substr(0, max_hippo_chars - 3) + "...";
  }

  const std::string resolved_db = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved_db, lock);
  if (!db) return;

  // Deduplicate / reinforce matching active facts before inserting a duplicate row
  const Eigen::VectorXf vec = compute_384d_embedding(indexed_fact);
  const std::string norm_new = normalize_ascii_lower(indexed_fact);
  int64_t duplicate_id = 0;
  sqlite3_stmt* dup_stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "SELECT id, fact, embedding_blob FROM memories "
          "WHERE archived = 0 AND slot_key = ? AND (bot_name = ? OR bot_name = 'global') "
          "ORDER BY id DESC LIMIT 16;",
          -1,
          &dup_stmt,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_text(dup_stmt, 1, route.slotKey.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(dup_stmt, 2, effective_bot.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(dup_stmt) == SQLITE_ROW) {
      const int64_t row_id = sqlite3_column_int64(dup_stmt, 0);
      const char* row_fact_c = reinterpret_cast<const char*>(sqlite3_column_text(dup_stmt, 1));
      const void* blob_ptr = sqlite3_column_blob(dup_stmt, 2);
      const int blob_bytes = sqlite3_column_bytes(dup_stmt, 2);
      if (row_fact_c && normalize_ascii_lower(row_fact_c) == norm_new) {
        duplicate_id = row_id;
        break;
      }
      if (!route.isCorrection && blob_ptr && blob_bytes == kEmbedDims * static_cast<int>(sizeof(float))) {
        Eigen::Map<const Eigen::VectorXf> existing_vec(static_cast<const float*>(blob_ptr), kEmbedDims);
        if (vec.dot(existing_vec) >= 0.92f) {
          duplicate_id = row_id;
          break;
        }
      }
    }
    sqlite3_finalize(dup_stmt);
  }

  if (duplicate_id > 0) {
    sqlite3_stmt* reinforce = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "UPDATE memories SET salience = MIN(1.0, MAX(salience, ?) + 0.05), "
            "access_count = access_count + 1, last_accessed_at = CURRENT_TIMESTAMP WHERE id = ?;",
            -1,
            &reinforce,
            nullptr) == SQLITE_OK) {
      sqlite3_bind_double(reinforce, 1, route.salience);
      sqlite3_bind_int64(reinforce, 2, duplicate_id);
      sqlite3_step(reinforce);
      sqlite3_finalize(reinforce);
    }
    return;
  }

  int64_t inserted_id = 0;
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "INSERT INTO memories (tier, category, slot_key, salience, fact, zstd_blob, embedding_blob, bot_name, workspace_id) "
          "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);",
          -1,
          &stmt,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, route.tierLabel.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, route.category.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, route.slotKey.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 4, route.salience);
    sqlite3_bind_text(stmt, 5, indexed_fact.c_str(), -1, SQLITE_TRANSIENT);
    if (route.tier == MemoryTier::HippocampusZstd) {
      HippocampusCompressor comp;
      auto blob = comp.compress_episode(route.extractedFact);
      sqlite3_bind_blob(stmt, 6, blob.data(), static_cast<int>(blob.size()), SQLITE_TRANSIENT);
    } else {
      sqlite3_bind_null(stmt, 6);
    }
    sqlite3_bind_blob(stmt, 7, vec.data(), kEmbedDims * static_cast<int>(sizeof(float)), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, effective_bot.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, effective_ws.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_DONE) {
      inserted_id = sqlite3_last_insert_rowid(db);
    }
    sqlite3_finalize(stmt);
  }

#if defined(LILITH_HAS_SQLITE_VEC_HEADER)
  if (inserted_id > 0) {
    sqlite3_stmt* vec_ins = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "INSERT OR REPLACE INTO memories_vec(memory_id, embedding) VALUES (?, ?);",
            -1,
            &vec_ins,
            nullptr) == SQLITE_OK) {
      sqlite3_bind_int64(vec_ins, 1, inserted_id);
      sqlite3_bind_blob(vec_ins, 2, vec.data(), kEmbedDims * static_cast<int>(sizeof(float)), SQLITE_TRANSIENT);
      sqlite3_step(vec_ins);
      sqlite3_finalize(vec_ins);
    }
  }
#endif

  // Supersede contradicting memories on matching slot_key (archived = 1) so stale facts never resurface
  if (inserted_id > 0 && (route.isCorrection || (route.slotKey != "general" && route.tier == MemoryTier::LongTermSqlite))) {
    sqlite3_stmt* upd = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "UPDATE memories SET archived = 1, superseded_by = ? "
            "WHERE id != ? AND archived = 0 AND slot_key = ? AND slot_key != 'general';",
            -1,
            &upd,
            nullptr) == SQLITE_OK) {
      sqlite3_bind_int64(upd, 1, inserted_id);
      sqlite3_bind_int64(upd, 2, inserted_id);
      sqlite3_bind_text(upd, 3, route.slotKey.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_step(upd);
      sqlite3_finalize(upd);
    }
  }
}

std::vector<std::string> MemoryRouter::extract_durable_facts_from_turns(
    const std::vector<ShortTermTurn>& turns,
    const std::string& digest) const {
  static const RE2 kDecisionCue(
      "(?i)\\b(decided|we will use|switched to|using |architecture|endpoint|socket|fixed |root cause|constraint|always |never )\\b");
  std::vector<std::string> out;
  auto push_unique = [&](std::string candidate) {
    while (!candidate.empty() && std::isspace(static_cast<unsigned char>(candidate.front()))) candidate.erase(candidate.begin());
    while (!candidate.empty() && std::isspace(static_cast<unsigned char>(candidate.back()))) candidate.pop_back();
    if (candidate.size() < 12) return;
    if (candidate.size() > 220) candidate = candidate.substr(0, 217) + "...";
    const std::string norm = normalize_ascii_lower(candidate);
    for (const auto& existing : out) {
      if (normalize_ascii_lower(existing) == norm) return;
    }
    if (out.size() < 6) out.push_back(std::move(candidate));
  };

  for (const auto& t : turns) {
    if (t.role == "user") {
      auto routed = route_user_utterance(t.content);
      if (routed.tier == MemoryTier::LongTermSqlite) {
        push_unique(routed.extractedFact);
        continue;
      }
    }
    std::istringstream iss(t.content);
    std::string line;
    while (std::getline(iss, line)) {
      if (RE2::PartialMatch(line, kDecisionCue)) {
        push_unique(line);
      }
    }
  }

  std::istringstream diss(digest);
  std::string dline;
  while (std::getline(diss, dline)) {
    if (RE2::PartialMatch(dline, kDecisionCue)) {
      push_unique(dline);
    }
  }
  return out;
}

size_t MemoryRouter::persist_compaction_digest(
    const std::string& session_key,
    const std::string& digest,
    const std::vector<ShortTermTurn>& archived_turns,
    const std::string& sqlite_path,
    const std::string& bot_name,
    const std::string& workspace_id) const {
  if (digest.empty()) return 0;

  std::time_t now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm local_tm{};
  ::localtime_r(&now_t, &local_tm);
  char date_buf[32]{};
  std::strftime(date_buf, sizeof(date_buf), "%Y-%m-%d %H:%M", &local_tm);

  std::string raw_transcript = std::string("[Session ") + session_key + " @ " + date_buf + "]\nDigest: " + digest + "\n";
  for (const auto& t : archived_turns) {
    raw_transcript += (t.role == "assistant" ? "Assistant: " : "User: ") + t.content.substr(0, 400) + "\n";
  }

  std::string hippo_fact = std::string("[") + date_buf + "] " + digest;
  if (hippo_fact.size() > 720) hippo_fact = hippo_fact.substr(0, 717) + "...";

  const std::string resolved_db = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  const std::string effective_bot = bot_name.empty() ? "global" : bot_name;
  {
    std::unique_lock<std::mutex> lock;
    sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved_db, lock);
    if (db) {
      HippocampusCompressor comp;
      const auto blob = comp.compress_episode(raw_transcript);
      const Eigen::VectorXf vec = compute_384d_embedding(hippo_fact);
      int64_t inserted_id = 0;
      sqlite3_stmt* stmt = nullptr;
      if (sqlite3_prepare_v2(
              db,
              "INSERT INTO memories (tier, category, slot_key, salience, fact, zstd_blob, embedding_blob, bot_name, workspace_id) "
              "VALUES ('Hippocampus (zstd)', 'Session Compaction', ?, 0.78, ?, ?, ?, ?, ?);",
              -1,
              &stmt,
              nullptr) == SQLITE_OK) {
        const std::string slot = "session_digest:" + session_key;
        sqlite3_bind_text(stmt, 1, slot.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, hippo_fact.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_blob(stmt, 3, blob.data(), static_cast<int>(blob.size()), SQLITE_TRANSIENT);
        sqlite3_bind_blob(stmt, 4, vec.data(), kEmbedDims * static_cast<int>(sizeof(float)), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, effective_bot.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
          inserted_id = sqlite3_last_insert_rowid(db);
        }
        sqlite3_finalize(stmt);
      }
      (void)inserted_id;
#if defined(LILITH_HAS_SQLITE_VEC_HEADER)
      if (inserted_id > 0) {
        sqlite3_stmt* vec_ins = nullptr;
        if (sqlite3_prepare_v2(
                db,
                "INSERT OR REPLACE INTO memories_vec(memory_id, embedding) VALUES (?, ?);",
                -1,
                &vec_ins,
                nullptr) == SQLITE_OK) {
          sqlite3_bind_int64(vec_ins, 1, inserted_id);
          sqlite3_bind_blob(vec_ins, 2, vec.data(), kEmbedDims * static_cast<int>(sizeof(float)), SQLITE_TRANSIENT);
          sqlite3_step(vec_ins);
          sqlite3_finalize(vec_ins);
        }
      }
#endif
    }
  }

  const auto facts = extract_durable_facts_from_turns(archived_turns, digest);
  for (const auto& f : facts) {
    MemoryRouteResult lt{
        MemoryTier::LongTermSqlite,
        "Long-Term (SQLite + RAG)",
        "Compacted Decision/Fact",
        SpokenAckPolicy::SilentCapture,
        infer_slot_key(f),
        false,
        0.90f,
        f,
        "",
        effective_bot,
        workspace_id};
    persist_route(lt, resolved_db, effective_bot, workspace_id);
  }
  return facts.size();
}

std::vector<std::string> MemoryRouter::recall_relevant(
    const std::string& prompt,
    const std::string& sqlite_path,
    size_t limit,
    const std::string& bot_name,
    const std::string& workspace_id) const {
  std::vector<std::string> out;
  const std::string resolved_db = sqlite_path.empty() ? core::get_memory_db_path() : sqlite_path;
  if (limit == 0 || !std::filesystem::exists(resolved_db)) return out;

  std::vector<std::string> keywords;
  std::string cur;
  for (unsigned char ch : prompt) {
    if (std::isalnum(ch)) {
      cur.push_back(static_cast<char>(std::tolower(ch)));
    } else if (!cur.empty()) {
      if (cur.size() >= 3) keywords.push_back(cur);
      cur.clear();
    }
  }
  if (cur.size() >= 3) keywords.push_back(cur);

  const Eigen::VectorXf query_vec = compute_384d_embedding(prompt);
  const std::string effective_bot = bot_name.empty() ? "global" : bot_name;

  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(resolved_db, lock);
  if (!db) return out;

  struct ScoredMem {
    int64_t id = 0;
    double rrfScore = 0.0;
    std::string formatted;
  };
  std::unordered_map<int64_t, ScoredMem> merged;

  auto add_candidate = [&](int64_t id, const std::string& formatted, double contribution) {
    auto& entry = merged[id];
    entry.id = id;
    if (entry.formatted.empty()) entry.formatted = formatted;
    entry.rrfScore += contribution;
  };

  // 1. Sparse FTS5 BM25 + Ebbinghaus recency decay + access boost
  if (!keywords.empty()) {
    std::string fts_query;
    for (size_t i = 0; i < keywords.size(); ++i) {
      if (i > 0) fts_query += " OR ";
      fts_query += keywords[i] + "*";
    }
    sqlite3_stmt* fts_stmt = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "SELECT m.id, m.tier, m.slot_key, m.salience, m.fact, bm25(memories_fts) AS rank, "
            "m.access_count, (julianday('now') - julianday(COALESCE(m.last_accessed_at, m.created_at))) AS age_days "
            "FROM memories_fts JOIN memories m ON m.id = memories_fts.rowid "
            "WHERE memories_fts MATCH ? AND m.archived = 0 "
            "AND (m.bot_name = ? OR m.bot_name = 'global') "
            "AND (m.workspace_id = ? OR m.workspace_id = '') "
            "ORDER BY (rank - m.salience * 2.0) ASC LIMIT ?;",
            -1,
            &fts_stmt,
            nullptr) == SQLITE_OK) {
      sqlite3_bind_text(fts_stmt, 1, fts_query.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(fts_stmt, 2, effective_bot.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(fts_stmt, 3, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int(fts_stmt, 4, static_cast<int>(limit * 3));
      int rrank = 1;
      while (sqlite3_step(fts_stmt) == SQLITE_ROW) {
        const int64_t id = sqlite3_column_int64(fts_stmt, 0);
        const char* tier_c = reinterpret_cast<const char*>(sqlite3_column_text(fts_stmt, 1));
        const char* slot_c = reinterpret_cast<const char*>(sqlite3_column_text(fts_stmt, 2));
        const double salience = sqlite3_column_double(fts_stmt, 3);
        const char* fact_c = reinterpret_cast<const char*>(sqlite3_column_text(fts_stmt, 4));
        const int access_count = sqlite3_column_int(fts_stmt, 6);
        const double age_days = std::max(0.0, sqlite3_column_double(fts_stmt, 7));
        if (!fact_c) continue;
        const double decay = std::exp(-0.04 * age_days);
        const double access_boost = std::log1p(std::max(0, access_count)) * 0.12;
        const double rrf = (1.0 / (25.0 + rrank)) + (salience * decay) + access_boost;
        add_candidate(
            id,
            "[" + std::string(tier_c ? tier_c : "Memory") + "|" + std::string(slot_c ? slot_c : "general") + "] " + fact_c,
            rrf);
        ++rrank;
      }
      sqlite3_finalize(fts_stmt);
    }
  }

  // 2. Dense semantic vector recall (sqlite-vec MATCH when available, else Eigen cosine on embedding_blob)
  struct VecCand {
    int64_t id;
    double cosine;
    std::string formatted;
    double metaBonus;
  };
  std::vector<VecCand> vec_cands;

  sqlite3_stmt* vec_stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "SELECT id, tier, slot_key, salience, fact, embedding_blob, access_count, "
          "(julianday('now') - julianday(COALESCE(last_accessed_at, created_at))) AS age_days "
          "FROM memories WHERE archived = 0 "
          "AND (bot_name = ? OR bot_name = 'global') "
          "AND (workspace_id = ? OR workspace_id = '') "
          "ORDER BY salience DESC, id DESC LIMIT 64;",
          -1,
          &vec_stmt,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_text(vec_stmt, 1, effective_bot.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(vec_stmt, 2, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(vec_stmt) == SQLITE_ROW) {
      const int64_t id = sqlite3_column_int64(vec_stmt, 0);
      const char* tier_c = reinterpret_cast<const char*>(sqlite3_column_text(vec_stmt, 1));
      const char* slot_c = reinterpret_cast<const char*>(sqlite3_column_text(vec_stmt, 2));
      const double salience = sqlite3_column_double(vec_stmt, 3);
      const char* fact_c = reinterpret_cast<const char*>(sqlite3_column_text(vec_stmt, 4));
      const void* blob_ptr = sqlite3_column_blob(vec_stmt, 5);
      const int blob_bytes = sqlite3_column_bytes(vec_stmt, 5);
      const int access_count = sqlite3_column_int(vec_stmt, 6);
      const double age_days = std::max(0.0, sqlite3_column_double(vec_stmt, 7));
      if (!fact_c) continue;

      double cos_sim = 0.0;
      if (blob_ptr && blob_bytes == kEmbedDims * static_cast<int>(sizeof(float))) {
        Eigen::Map<const Eigen::VectorXf> mem_vec(static_cast<const float*>(blob_ptr), kEmbedDims);
        cos_sim = static_cast<double>(query_vec.dot(mem_vec));
      } else {
        cos_sim = static_cast<double>(query_vec.dot(compute_384d_embedding(fact_c)));
      }
      const double decay = std::exp(-0.04 * age_days);
      const double bonus = (salience * 0.55 * decay) + std::log1p(std::max(0, access_count)) * 0.08;
      vec_cands.push_back({
          id,
          cos_sim,
          "[" + std::string(tier_c ? tier_c : "Memory") + "|" + std::string(slot_c ? slot_c : "general") + "] " + fact_c,
          bonus,
      });
    }
    sqlite3_finalize(vec_stmt);
  }

  std::sort(vec_cands.begin(), vec_cands.end(), [](const VecCand& a, const VecCand& b) {
    return (a.cosine + a.metaBonus) > (b.cosine + b.metaBonus);
  });
  for (size_t i = 0; i < vec_cands.size() && i < limit * 3; ++i) {
    const double rrf = (1.0 / (25.0 + static_cast<double>(i + 1))) + std::max(0.0, vec_cands[i].cosine) + vec_cands[i].metaBonus;
    add_candidate(vec_cands[i].id, vec_cands[i].formatted, rrf);
  }

  std::vector<ScoredMem> final_hits;
  final_hits.reserve(merged.size());
  for (auto& [_, item] : merged) {
    final_hits.push_back(std::move(item));
  }

  const size_t n = std::min(limit, final_hits.size());
  std::partial_sort(final_hits.begin(), final_hits.begin() + static_cast<std::ptrdiff_t>(n), final_hits.end(),
                    [](const ScoredMem& a, const ScoredMem& b) { return a.rrfScore > b.rrfScore; });

  std::vector<int64_t> recalled_ids;
  for (size_t i = 0; i < n; ++i) {
    recalled_ids.push_back(final_hits[i].id);
    out.push_back(std::move(final_hits[i].formatted));
  }

  // Reinforce access_count & last_accessed_at on recalled memories so active knowledge stays warm
  if (!recalled_ids.empty()) {
    sqlite3_stmt* bump = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "UPDATE memories SET access_count = access_count + 1, last_accessed_at = CURRENT_TIMESTAMP WHERE id = ?;",
            -1,
            &bump,
            nullptr) == SQLITE_OK) {
      for (int64_t id : recalled_ids) {
        sqlite3_bind_int64(bump, 1, id);
        sqlite3_step(bump);
        sqlite3_reset(bump);
      }
      sqlite3_finalize(bump);
    }
  }

  return out;
}

SleepConsolidationStats SleepConsolidator::run_idle_pass(
    const std::string& sqlite_path,
    const std::function<bool()>& should_abort,
    size_t max_batch,
    bool device_charging,
    const std::string& runtime_root) const {
  SleepConsolidationStats stats;
  if (should_abort()) return stats;

  namespace fs = std::filesystem;

  // 1. Self-heal SQLite integrity, FTS5 desyncs, missing embeddings & orphaned vec0 entries
  if (fs::exists(sqlite_path)) {
    std::unique_lock<std::mutex> lock;
    sqlite3* db = SqliteWalPool::instance().acquire_locked(sqlite_path, lock);
    if (db) {
      bool quick_ok = true;
      sqlite3_stmt* qc = nullptr;
      if (sqlite3_prepare_v2(db, "PRAGMA quick_check(1);", -1, &qc, nullptr) == SQLITE_OK) {
        if (sqlite3_step(qc) == SQLITE_ROW) {
          const char* res = reinterpret_cast<const char*>(sqlite3_column_text(qc, 0));
          quick_ok = (res != nullptr && std::string(res) == "ok");
        }
        sqlite3_finalize(qc);
      }
      if (!quick_ok) {
        sqlite3_exec(db, "REINDEX;", nullptr, nullptr, nullptr);
        sqlite3_exec(db, "INSERT INTO memories_fts(memories_fts) VALUES('rebuild');", nullptr, nullptr, nullptr);
        ++stats.healedRows;
      }

      // Backfill any rows missing 384-d vectors (e.g. migrated from older schema or interrupted write)
      sqlite3_stmt* missing = nullptr;
      std::vector<std::pair<int64_t, std::string>> backfill;
      if (sqlite3_prepare_v2(
              db,
              "SELECT id, fact FROM memories WHERE archived = 0 AND (embedding_blob IS NULL OR length(embedding_blob) = 0) LIMIT 24;",
              -1,
              &missing,
              nullptr) == SQLITE_OK) {
        while (sqlite3_step(missing) == SQLITE_ROW) {
          const int64_t id = sqlite3_column_int64(missing, 0);
          const char* fc = reinterpret_cast<const char*>(sqlite3_column_text(missing, 1));
          if (fc) backfill.emplace_back(id, fc);
        }
        sqlite3_finalize(missing);
      }
      if (!backfill.empty() && !should_abort()) {
        sqlite3_stmt* fix = nullptr;
        if (sqlite3_prepare_v2(db, "UPDATE memories SET embedding_blob = ? WHERE id = ?;", -1, &fix, nullptr) == SQLITE_OK) {
          for (const auto& [bid, bfact] : backfill) {
            const Eigen::VectorXf vec = compute_384d_embedding(bfact);
            sqlite3_bind_blob(fix, 1, vec.data(), kEmbedDims * static_cast<int>(sizeof(float)), SQLITE_TRANSIENT);
            sqlite3_bind_int64(fix, 2, bid);
            if (sqlite3_step(fix) == SQLITE_DONE) ++stats.healedRows;
            sqlite3_reset(fix);
          }
          sqlite3_finalize(fix);
        }
      }

#if defined(LILITH_HAS_SQLITE_VEC_HEADER)
      sqlite3_exec(
          db,
          "DELETE FROM memories_vec WHERE memory_id NOT IN (SELECT id FROM memories WHERE archived = 0);",
          nullptr,
          nullptr,
          nullptr);
      stats.healedRows += static_cast<size_t>(std::max(0, sqlite3_changes(db)));
#endif

      // 2. Consolidate high-salience / frequently-recalled Hippocampus episodes into Long-Term RAG
      struct EpisodeRow {
        int64_t id = 0;
        std::string slotKey;
        std::string botName;
        std::string fullText;
      };
      std::vector<EpisodeRow> candidates;
      HippocampusCompressor comp;

      sqlite3_stmt* sel = nullptr;
      if (sqlite3_prepare_v2(
              db,
              "SELECT id, slot_key, bot_name, fact, zstd_blob FROM memories "
              "WHERE tier = 'Hippocampus (zstd)' AND archived = 0 AND consolidated = 0 "
              "AND (salience >= 0.70 OR access_count >= 2) "
              "ORDER BY slot_key ASC, id ASC LIMIT ?;",
              -1,
              &sel,
              nullptr) == SQLITE_OK) {
        sqlite3_bind_int(sel, 1, static_cast<int>(max_batch));
        while (sqlite3_step(sel) == SQLITE_ROW) {
          if (should_abort()) {
            stats.abortedEarly = true;
            break;
          }
          const int64_t id = sqlite3_column_int64(sel, 0);
          const char* slot_c = reinterpret_cast<const char*>(sqlite3_column_text(sel, 1));
          const char* bot_c = reinterpret_cast<const char*>(sqlite3_column_text(sel, 2));
          const char* fact_c = reinterpret_cast<const char*>(sqlite3_column_text(sel, 3));
          const void* z_ptr = sqlite3_column_blob(sel, 4);
          const int z_bytes = sqlite3_column_bytes(sel, 4);
          std::string text = comp.decompress_episode(z_ptr, static_cast<size_t>(std::max(0, z_bytes)));
          if (text.empty() && fact_c) text = fact_c;
          candidates.push_back({id, slot_c ? slot_c : "general", bot_c ? bot_c : "global", text});
        }
        sqlite3_finalize(sel);
      }

      if (!stats.abortedEarly && !candidates.empty()) {
        sqlite3_exec(db, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr);
        sqlite3_stmt* upd = nullptr;
        sqlite3_stmt* arch = nullptr;
        const bool upd_ok = sqlite3_prepare_v2(
            db,
            "UPDATE memories SET tier = 'Long-Term (SQLite + RAG)', category = 'Consolidated Episode', "
            "fact = ?, embedding_blob = ?, consolidated = 1, salience = MAX(salience, 0.90) WHERE id = ?;",
            -1,
            &upd,
            nullptr) == SQLITE_OK;
        const bool arch_ok = sqlite3_prepare_v2(
            db,
            "UPDATE memories SET archived = 1, consolidated = 1, superseded_by = ? WHERE id = ?;",
            -1,
            &arch,
            nullptr) == SQLITE_OK;

        if (upd_ok && arch_ok) {
          size_t i = 0;
          while (i < candidates.size()) {
            if (should_abort()) {
              stats.abortedEarly = true;
              break;
            }
            size_t j = i + 1;
            std::string merged_text = candidates[i].fullText;
            while (j < candidates.size() &&
                   candidates[j].slotKey != "general" &&
                   candidates[j].slotKey == candidates[i].slotKey &&
                   candidates[j].botName == candidates[i].botName) {
              if (merged_text.size() + candidates[j].fullText.size() < 420) {
                merged_text += " | " + candidates[j].fullText;
              }
              ++j;
            }

            const Eigen::VectorXf vec = compute_384d_embedding(merged_text);
            sqlite3_bind_text(upd, 1, merged_text.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_blob(upd, 2, vec.data(), kEmbedDims * static_cast<int>(sizeof(float)), SQLITE_TRANSIENT);
            sqlite3_bind_int64(upd, 3, candidates[i].id);
            if (sqlite3_step(upd) == SQLITE_DONE) ++stats.promotedCount;
            sqlite3_reset(upd);

            for (size_t k = i + 1; k < j; ++k) {
              sqlite3_bind_int64(arch, 1, candidates[i].id);
              sqlite3_bind_int64(arch, 2, candidates[k].id);
              sqlite3_step(arch);
              sqlite3_reset(arch);
            }
            i = j;
          }
        }
        if (upd) sqlite3_finalize(upd);
        if (arch) sqlite3_finalize(arch);

        if (stats.abortedEarly) {
          sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
          stats.promotedCount = 0;
        } else {
          sqlite3_exec(db, "COMMIT;", nullptr, nullptr, nullptr);
        }
      }

      if (!stats.abortedEarly) {
        sqlite3_exec(
            db,
            "DELETE FROM memories WHERE (archived = 1 AND created_at < datetime('now', '-14 days')) "
            "OR (salience < 0.45 AND access_count = 0 AND created_at < datetime('now', '-7 days'));",
            nullptr,
            nullptr,
            nullptr);
        stats.prunedCount = static_cast<size_t>(std::max(0, sqlite3_changes(db)));
        sqlite3_exec(db, "PRAGMA optimize;", nullptr, nullptr, nullptr);

        // Self-heal WAL bloat: truncate if WAL exceeds 16 MB or when device is charging
        std::error_code wal_ec;
        const auto wal_bytes = fs::exists(sqlite_path + "-wal", wal_ec) ? fs::file_size(sqlite_path + "-wal", wal_ec) : 0;
        const int ckpt_mode = (device_charging || wal_bytes > (16ULL * 1024ULL * 1024ULL))
                                  ? SQLITE_CHECKPOINT_TRUNCATE
                                  : SQLITE_CHECKPOINT_PASSIVE;
        sqlite3_wal_checkpoint_v2(db, nullptr, ckpt_mode, nullptr, nullptr);
        if (device_charging) {
          sqlite3_exec(db, "PRAGMA incremental_vacuum(64);", nullptr, nullptr, nullptr);
        }
      }

      sqlite3_db_release_memory(db);
    }
  }

  const std::string root_dir = runtime_root.empty() ? core::get_app_data_root() : runtime_root;

  // 3. LMDB stale reader-lock recovery (prevents Android killed PIDs from blocking Soul/Gotcha writes)
  if (!should_abort()) {
    const std::string lmdb_dir = root_dir + "/soul_lmdb";
    std::error_code ec;
    if (fs::exists(lmdb_dir, ec)) {
      MDB_env* env = nullptr;
      if (mdb_env_create(&env) == 0 && env) {
        mdb_env_set_mapsize(env, 16ULL * 1024ULL * 1024ULL);
        if (mdb_env_open(env, lmdb_dir.c_str(), 0, 0600) == 0) {
          int dead = 0;
          if (mdb_reader_check(env, &dead) == 0 && dead > 0) {
            stats.clearedStaleLocks = static_cast<size_t>(dead);
          }
          mdb_env_sync(env, 0);
        }
        mdb_env_close(env);
      }
    }
  }

  // 4. Trim RAM short-term session history (>2h idle) + LRU-evict oversized KV cache (>256 MB) & stale temp artifacts
  (void)ShortTermMemoryBuffer::instance().prune_idle_sessions(7200000);

  if (!should_abort()) {
    std::error_code ec;
    const std::string kv_dir = root_dir + "/kv_cache";
    if (fs::exists(kv_dir, ec)) {
      struct KvFile {
        fs::path path;
        uintmax_t size;
        fs::file_time_type mtime;
      };
      std::vector<KvFile> kv_files;
      uintmax_t total_kv_bytes = 0;
      for (const auto& entry : fs::directory_iterator(kv_dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const uintmax_t sz = entry.file_size(ec);
        total_kv_bytes += sz;
        kv_files.push_back({entry.path(), sz, entry.last_write_time(ec)});
      }
      constexpr uintmax_t kMaxKvCacheBytes = 256ULL * 1024ULL * 1024ULL;
      if (total_kv_bytes > kMaxKvCacheBytes) {
        std::sort(kv_files.begin(), kv_files.end(), [](const KvFile& a, const KvFile& b) {
          return a.mtime < b.mtime;
        });
        for (const auto& kf : kv_files) {
          if (total_kv_bytes <= (192ULL * 1024ULL * 1024ULL)) break;
          if (fs::remove(kf.path, ec)) {
            total_kv_bytes -= kf.size;
            ++stats.cleanedFiles;
          }
        }
      }
    }

    auto prune_older_than = [&](const std::string& dir, std::chrono::hours age) {
      if (!fs::exists(dir, ec)) return;
      const auto cutoff = fs::file_time_type::clock::now() - age;
      for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.last_write_time(ec) < cutoff) {
          if (fs::remove(entry.path(), ec)) ++stats.cleanedFiles;
        }
      }
    };
    prune_older_than(root_dir + "/generated", std::chrono::hours(24));
    prune_older_than(root_dir + "/checkpoints", std::chrono::hours(24));
    prune_older_than(root_dir + "/tts_cache", std::chrono::hours(2));
  }

  // 5. Probe Proot worker health & auto-restart Maths daemon if socket fell asleep while charging
  if (!should_abort()) {
    auto ping_sock = [](const char* path) {
      const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
      if (fd < 0) return false;
      struct timeval tv{0, 250000};
      ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
      sockaddr_un addr{};
      addr.sun_family = AF_UNIX;
      std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
      const bool ok = (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
      ::close(fd);
      return ok;
    };
    const bool proot_ok = ping_sock("/tmp/lilith_proot_worker.sock");
    const bool maths_ok = ping_sock("/tmp/lilith_maths_daemon.sock");
    stats.workerHealthy = proot_ok && maths_ok;
    if (proot_ok && !maths_ok && device_charging) {
      const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
      if (fd >= 0) {
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::snprintf(addr.sun_path, sizeof(addr.sun_path), "/tmp/lilith_proot_worker.sock");
        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
          const char* cmd = "nohup python3 /opt/lilith/scripts/proot_maths_daemon.py >/tmp/lilith_maths.log 2>&1 &\n";
          ::send(fd, cmd, std::strlen(cmd), 0);
          stats.workerHealthy = true;
        }
        ::close(fd);
      }
    }
  }

  // 6. Release fragmented native mimalloc arenas back to Android OS cleanly
#if defined(LILITH_HAS_MIMALLOC_HEADER)
  mi_collect(true);
  stats.heapTrimmed = true;
#endif

  return stats;
}

std::vector<std::string> query_tool_rag(
    const std::string& prompt,
    const std::string& jsonl_path,
    size_t limit) {
  std::vector<std::string> out;
  if (limit == 0 || prompt.empty()) return out;

  std::string low = prompt;
  std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });

  const bool relevant =
      low.find("godot") != std::string::npos || low.find("gdscript") != std::string::npos ||
      low.find("blender") != std::string::npos || low.find("bpy") != std::string::npos ||
      low.find("vrm") != std::string::npos || low.find("glb") != std::string::npos ||
      low.find("gltf") != std::string::npos || low.find("rig") != std::string::npos ||
      low.find("skeleton") != std::string::npos || low.find("armature") != std::string::npos ||
      low.find("doctool") != std::string::npos || low.find("retopo") != std::string::npos ||
      low.find("unwrap") != std::string::npos || low.find("pbr") != std::string::npos ||
      low.find("bake") != std::string::npos || low.find("decimate") != std::string::npos ||
      low.find("geometry node") != std::string::npos || low.find("manifold") != std::string::npos ||
      low.find("qa_check") != std::string::npos || low.find(".obj") != std::string::npos ||
      low.find(".fbx") != std::string::npos || low.find(".stl") != std::string::npos ||
      low.find("apk") != std::string::npos || low.find("convert") != std::string::npos;
  if (!relevant || !std::filesystem::exists(jsonl_path)) return out;

  std::vector<std::string> terms;
  std::string cur;
  for (unsigned char ch : low) {
    if (std::isalnum(ch) || ch == '_') {
      cur.push_back(static_cast<char>(ch));
    } else if (!cur.empty()) {
      if (cur.size() >= 3) terms.push_back(cur);
      cur.clear();
    }
  }
  if (cur.size() >= 3) terms.push_back(cur);

  struct ScoredDoc {
    int score;
    std::string line;
  };
  std::vector<ScoredDoc> hits;
  std::ifstream ifs(jsonl_path);
  std::string raw_line;
  while (std::getline(ifs, raw_line)) {
    if (raw_line.empty()) continue;
    auto j = nlohmann::json::parse(raw_line, nullptr, false);
    if (j.is_discarded()) continue;
    const std::string tool = j.value("tool", "");
    const std::string topic = j.value("topic", "");
    const std::string text = j.value("text", "");
    if (text.empty()) continue;

    std::string hay = tool + " " + topic + " " + text;
    std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });

    int score = 0;
    for (const auto& t : terms) {
      if (hay.find(t) != std::string::npos) score += 2;
    }
    if (score > 0) {
      hits.push_back({score, "[Tool RAG · " + topic + "] " + text});
    }
  }

  const size_t n = std::min(limit, hits.size());
  std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(n), hits.end(),
                    [](const ScoredDoc& a, const ScoredDoc& b) { return a.score > b.score; });
  for (size_t i = 0; i < n; ++i) {
    out.push_back(std::move(hits[i].line));
  }
  return out;
}

std::vector<std::string> query_workspace_rag(
    const std::string& workspace_root,
    const std::string& prompt,
    size_t limit) {
  namespace fs = std::filesystem;
  std::vector<std::string> out;
  if (limit == 0 || workspace_root.empty()) return out;
  std::error_code ec;
  if (!fs::exists(workspace_root, ec)) return out;

#if defined(LILITH_HAS_TREESITTER_HEADER)
  // Verify live tree-sitter parser lifecycle handle when linked via Setup Wizard
  TSParser* ts_guard = ts_parser_new();
  const bool ts_runtime_ok = (ts_guard != nullptr);
  if (ts_guard) ts_parser_delete(ts_guard);
#else
  const bool ts_runtime_ok = false;
#endif

  std::string low = prompt;
  std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  std::vector<std::string> terms;
  std::string cur;
  for (unsigned char ch : low) {
    if (std::isalnum(ch) || ch == '_') {
      cur.push_back(static_cast<char>(ch));
    } else if (!cur.empty()) {
      if (cur.size() >= 3) terms.push_back(cur);
      cur.clear();
    }
  }
  if (cur.size() >= 3) terms.push_back(cur);

  struct AstChunk {
    std::string symbol;
    std::string body;
  };
  struct ScoredSnippet {
    int score;
    std::string text;
  };
  std::vector<ScoredSnippet> hits;

  auto extract_ast_blocks = [](const std::string& source, const std::string& ext) -> std::vector<AstChunk> {
    static const RE2 kDeclRx(
        "^\\s*(?:export\\s+)?(?:async\\s+|public\\s+|private\\s+|protected\\s+|static\\s+|inline\\s+)?"
        "(?:class|struct|enum|interface|fun|func|def|fn|function|impl|trait|extends|template|void|int|bool|auto|const\\s+auto)\\b([^\\n]{0,96})");
    const bool indent_lang = (ext == ".py" || ext == ".gd" || ext == ".yaml" || ext == ".yml");
    std::vector<AstChunk> blocks;
    std::istringstream iss(source);
    std::string line;
    std::string cur_sym = "top_level";
    std::string cur_body;
    int brace_depth = 0;
    bool in_block = false;
    int base_indent = -1;

    auto flush_block = [&]() {
      if (!cur_body.empty()) {
        blocks.push_back({cur_sym, cur_body});
        cur_body.clear();
      }
      in_block = false;
      brace_depth = 0;
      base_indent = -1;
    };

    while (std::getline(iss, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      size_t first_ns = line.find_first_not_of(" \t");
      if (first_ns == std::string::npos) continue;
      const int indent = static_cast<int>(first_ns);

      std::string decl_tail;
      const bool is_decl = RE2::PartialMatch(line, kDeclRx, &decl_tail);
      if (is_decl && (!in_block || cur_body.size() >= 96 || (indent_lang && indent <= base_indent))) {
        flush_block();
        in_block = true;
        base_indent = indent;
        cur_sym = line.substr(first_ns);
        if (cur_sym.size() > 64) cur_sym.resize(64);
      }

      if (cur_body.size() < 480) {
        if (!cur_body.empty()) cur_body.push_back(' ');
        cur_body += line.substr(first_ns);
      }

      if (!indent_lang) {
        bool in_sq = false;
        bool in_dq = false;
        for (size_t i = 0; i < line.size(); ++i) {
          char ch = line[i];
          if (ch == '\\' && i + 1 < line.size()) {
            ++i;
            continue;
          }
          if (ch == '\'' && !in_dq) in_sq = !in_sq;
          else if (ch == '"' && !in_sq) in_dq = !in_dq;
          else if (!in_sq && !in_dq) {
            if (ch == '{') ++brace_depth;
            else if (ch == '}' && brace_depth > 0) --brace_depth;
          }
        }
        if (in_block && brace_depth == 0 && cur_body.find('{') != std::string::npos && cur_body.size() >= 48) {
          flush_block();
        }
      } else if (cur_body.size() >= 420) {
        flush_block();
      }
    }
    flush_block();
    if (blocks.empty() && !source.empty()) blocks.push_back({"module", source.substr(0, 280)});
    return blocks;
  };

  std::unique_lock<std::mutex> db_lock;
  sqlite3* cache_db = SqliteWalPool::instance().acquire_locked(core::get_memory_db_path(), db_lock);

  size_t files_scanned = 0;
  for (fs::recursive_directory_iterator it(workspace_root, fs::directory_options::skip_permission_denied, ec);
       it != fs::recursive_directory_iterator();
       it.increment(ec)) {
    if (ec || files_scanned >= 128) break;
    const std::string name = it->path().filename().string();
    // Explicitly skip .lilith_project.json Harness metadata and build/vcs directories
    if (it->is_directory(ec)) {
      if (name == ".git" || name == "build" || name == ".gradle" || name == "node_modules" || name == "target") {
        it.disable_recursion_pending();
      }
      continue;
    }
    if (!it->is_regular_file(ec) || name == ".lilith_project.json") continue;
    const auto sz = it->file_size(ec);
    if (ec || sz == 0 || sz > 262144) continue;
    ++files_scanned;

    const std::string rel = fs::relative(it->path(), workspace_root, ec).string();
    const std::string file_tag = rel.empty() ? name : rel;
    const auto mtime_tp = it->last_write_time(ec);
    const int64_t mtime_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(mtime_tp.time_since_epoch()).count();

    std::vector<AstChunk> blocks;
    if (cache_db) {
      sqlite3_stmt* q_stmt = nullptr;
      if (sqlite3_prepare_v2(
              cache_db,
              "SELECT mtime_ns, symbol_name, block_text FROM workspace_ast_chunks "
              "WHERE workspace_root = ? AND rel_path = ? ORDER BY chunk_idx ASC;",
              -1,
              &q_stmt,
              nullptr) == SQLITE_OK) {
        sqlite3_bind_text(q_stmt, 1, workspace_root.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q_stmt, 2, file_tag.c_str(), -1, SQLITE_TRANSIENT);
        bool mtime_ok = true;
        while (sqlite3_step(q_stmt) == SQLITE_ROW) {
          if (sqlite3_column_int64(q_stmt, 0) != mtime_ns) {
            mtime_ok = false;
            blocks.clear();
            break;
          }
          const char* sym_c = reinterpret_cast<const char*>(sqlite3_column_text(q_stmt, 1));
          const char* body_c = reinterpret_cast<const char*>(sqlite3_column_text(q_stmt, 2));
          if (body_c) blocks.push_back({sym_c ? sym_c : "", body_c});
        }
        sqlite3_finalize(q_stmt);
        if (!mtime_ok) blocks.clear();
      }
    }

    if (blocks.empty()) {
      std::ifstream ifs(it->path());
      if (!ifs.is_open()) continue;
      std::string content(std::min<size_t>(static_cast<size_t>(sz), 16384), '\0');
      ifs.read(content.data(), static_cast<std::streamsize>(content.size()));
      content.resize(static_cast<size_t>(ifs.gcount()));

      std::string ext = it->path().extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      blocks = extract_ast_blocks(content, ext);

      if (cache_db && !blocks.empty()) {
        sqlite3_stmt* del_stmt = nullptr;
        if (sqlite3_prepare_v2(
                cache_db,
                "DELETE FROM workspace_ast_chunks WHERE workspace_root = ? AND rel_path = ?;",
                -1,
                &del_stmt,
                nullptr) == SQLITE_OK) {
          sqlite3_bind_text(del_stmt, 1, workspace_root.c_str(), -1, SQLITE_TRANSIENT);
          sqlite3_bind_text(del_stmt, 2, file_tag.c_str(), -1, SQLITE_TRANSIENT);
          sqlite3_step(del_stmt);
          sqlite3_finalize(del_stmt);
        }
        sqlite3_stmt* ins_stmt = nullptr;
        if (sqlite3_prepare_v2(
                cache_db,
                "INSERT OR REPLACE INTO workspace_ast_chunks "
                "(workspace_root, rel_path, mtime_ns, chunk_idx, symbol_name, block_text) VALUES (?, ?, ?, ?, ?, ?);",
                -1,
                &ins_stmt,
                nullptr) == SQLITE_OK) {
          for (size_t idx = 0; idx < blocks.size(); ++idx) {
            sqlite3_bind_text(ins_stmt, 1, workspace_root.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins_stmt, 2, file_tag.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ins_stmt, 3, mtime_ns);
            sqlite3_bind_int(ins_stmt, 4, static_cast<int>(idx));
            sqlite3_bind_text(ins_stmt, 5, blocks[idx].symbol.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins_stmt, 6, blocks[idx].body.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(ins_stmt);
            sqlite3_reset(ins_stmt);
          }
          sqlite3_finalize(ins_stmt);
        }
      }
    }

    const std::string tag_prefix = ts_runtime_ok ? "[TreeSitter AST · " : "[AST Block · ";
    for (const auto& block : blocks) {
      std::string hay = file_tag + " " + block.symbol + " " + block.body;
      std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      int score = 1;
      for (const auto& t : terms) {
        if (hay.find(t) != std::string::npos) score += 2;
      }
      std::string compact = block.body.substr(0, 260);
      std::replace(compact.begin(), compact.end(), '\n', ' ');
      hits.push_back({score, tag_prefix + file_tag + (block.symbol.empty() ? "" : (" :: " + block.symbol)) + "] " + compact});
    }
  }

  const size_t n = std::min(limit, hits.size());
  std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(n), hits.end(),
                    [](const ScoredSnippet& a, const ScoredSnippet& b) { return a.score > b.score; });
  for (size_t i = 0; i < n; ++i) {
    out.push_back(std::move(hits[i].text));
  }
  return out;
}

}  // namespace lilith::memory
