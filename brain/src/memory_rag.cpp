#include "brain_subsystems.hpp"

#include <lmdb.h>
#include <sqlite3.h>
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
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace lilith::memory {

namespace {

// Persistent SQLite WAL + FTS5 + optional sqlite-vec connection cache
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

void warmup_sqlite_wal(const std::string& sqlite_path) {
  std::unique_lock<std::mutex> lock;
  (void)SqliteWalPool::instance().acquire_locked(sqlite_path, lock);
}

void checkpoint_sqlite_wal(const std::string& sqlite_path) {
  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(sqlite_path, lock);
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
};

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
      "(?i)\\b(i hate|i love|my favorite|my dog|my cat|my partner|my wife|my husband|i prefer)\\b");
  static const RE2 kEpisodic(
      "(?i)\\b(today i|rough day|rough shift|funny story|remember when|that joke|inside joke|earlier today)\\b");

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
    extracted.push_back({tier, label, "Model Extracted", SpokenAckPolicy::SilentCapture, infer_slot_key(fact), false, sal, fact, ""});
  }
  RE2::GlobalReplace(&raw_reply, "\\[MEM:(SHORT|HIPPOCAMPUS|LONG)\\].*?\\[/MEM\\]", "");
  return extracted;
}

void MemoryRouter::persist_route(const MemoryRouteResult& route, const std::string& sqlite_path) const {
  if (route.tier == MemoryTier::ShortTermRam || route.extractedFact.empty()) return;

  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(sqlite_path, lock);
  if (!db) return;

  int64_t inserted_id = 0;
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "INSERT INTO memories (tier, category, slot_key, salience, fact, zstd_blob) VALUES (?, ?, ?, ?, ?, ?);",
          -1,
          &stmt,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_text(stmt, 1, route.tierLabel.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, route.category.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, route.slotKey.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 4, route.salience);
    sqlite3_bind_text(stmt, 5, route.extractedFact.c_str(), -1, SQLITE_TRANSIENT);
    if (route.tier == MemoryTier::HippocampusZstd) {
      HippocampusCompressor comp;
      auto blob = comp.compress_episode(route.extractedFact);
      sqlite3_bind_blob(stmt, 6, blob.data(), static_cast<int>(blob.size()), SQLITE_TRANSIENT);
    } else {
      sqlite3_bind_null(stmt, 6);
    }
    if (sqlite3_step(stmt) == SQLITE_DONE) {
      inserted_id = sqlite3_last_insert_rowid(db);
    }
    sqlite3_finalize(stmt);
  }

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

std::vector<std::string> MemoryRouter::recall_relevant(
    const std::string& prompt,
    const std::string& sqlite_path,
    size_t limit) const {
  std::vector<std::string> out;
  if (limit == 0 || !std::filesystem::exists(sqlite_path)) return out;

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

  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(sqlite_path, lock);
  if (!db) return out;

  struct ScoredMem {
    double score;
    std::string formatted;
  };
  std::vector<ScoredMem> hits;

  // 1. Primary recall via SQLite FTS5 BM25 + salience ranking
  if (!keywords.empty()) {
    std::string fts_query;
    for (size_t i = 0; i < keywords.size(); ++i) {
      if (i > 0) fts_query += " OR ";
      fts_query += keywords[i] + "*";
    }
    sqlite3_stmt* fts_stmt = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "SELECT m.tier, m.slot_key, m.salience, m.fact, bm25(memories_fts) AS rank "
            "FROM memories_fts JOIN memories m ON m.id = memories_fts.rowid "
            "WHERE memories_fts MATCH ? AND m.archived = 0 "
            "ORDER BY (rank - m.salience * 2.0) ASC LIMIT ?;",
            -1,
            &fts_stmt,
            nullptr) == SQLITE_OK) {
      sqlite3_bind_text(fts_stmt, 1, fts_query.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int(fts_stmt, 2, static_cast<int>(limit * 2));
      while (sqlite3_step(fts_stmt) == SQLITE_ROW) {
        const char* tier_c = reinterpret_cast<const char*>(sqlite3_column_text(fts_stmt, 0));
        const char* slot_c = reinterpret_cast<const char*>(sqlite3_column_text(fts_stmt, 1));
        const double salience = sqlite3_column_double(fts_stmt, 2);
        const char* fact_c = reinterpret_cast<const char*>(sqlite3_column_text(fts_stmt, 3));
        const double bm25_rank = sqlite3_column_double(fts_stmt, 4);
        if (!fact_c) continue;
        hits.push_back({
            salience + std::max(0.1, -bm25_rank),
            "[" + std::string(tier_c ? tier_c : "Memory") + "|" + std::string(slot_c ? slot_c : "general") + "] " + fact_c,
        });
      }
      sqlite3_finalize(fts_stmt);
    }
  }

  // 2. Fallback salience + keyword overlap scan if FTS5 yielded fewer than limit rows
  if (hits.size() < limit) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "SELECT tier, slot_key, salience, fact FROM memories "
            "WHERE archived = 0 ORDER BY salience DESC, id DESC LIMIT 32;",
            -1,
            &stmt,
            nullptr) == SQLITE_OK) {
      while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* tier_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        const char* slot_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        const double salience = sqlite3_column_double(stmt, 2);
        const char* fact_c = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
        if (!fact_c) continue;

        std::string fact = fact_c;
        std::string low_fact = fact;
        std::transform(low_fact.begin(), low_fact.end(), low_fact.begin(), [](unsigned char c) {
          return static_cast<char>(std::tolower(c));
        });

        double overlap = 0.0;
        for (const auto& kw : keywords) {
          if (low_fact.find(kw) != std::string::npos) overlap += 0.35;
        }
        hits.push_back({
            salience + overlap,
            "[" + std::string(tier_c ? tier_c : "Memory") + "|" + std::string(slot_c ? slot_c : "general") + "] " + fact,
        });
      }
      sqlite3_finalize(stmt);
    }
  }

  const size_t n = std::min(limit, hits.size());
  std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(n), hits.end(),
                    [](const ScoredMem& a, const ScoredMem& b) { return a.score > b.score; });
  for (size_t i = 0; i < n; ++i) {
    out.push_back(std::move(hits[i].formatted));
  }
  return out;
}

SleepConsolidationStats SleepConsolidator::run_idle_pass(
    const std::string& sqlite_path,
    const std::function<bool()>& should_abort,
    size_t max_batch) const {
  SleepConsolidationStats stats;
  if (should_abort() || !std::filesystem::exists(sqlite_path)) return stats;

  // Lightweight SQLite WAL pass (<4 MB RSS): never maps GGUF or MiniLM weights during background idle
  std::unique_lock<std::mutex> lock;
  sqlite3* db = SqliteWalPool::instance().acquire_locked(sqlite_path, lock);
  if (!db) return stats;

  std::vector<int64_t> promote_ids;
  sqlite3_stmt* sel = nullptr;
  if (sqlite3_prepare_v2(
          db,
          "SELECT id FROM memories "
          "WHERE tier = 'Hippocampus (zstd)' AND archived = 0 AND consolidated = 0 AND salience >= 0.70 "
          "ORDER BY id ASC LIMIT ?;",
          -1,
          &sel,
          nullptr) == SQLITE_OK) {
    sqlite3_bind_int(sel, 1, static_cast<int>(max_batch));
    while (sqlite3_step(sel) == SQLITE_ROW) {
      if (should_abort()) {
        stats.abortedEarly = true;
        break;
      }
      promote_ids.push_back(sqlite3_column_int64(sel, 0));
    }
    sqlite3_finalize(sel);
  }

  if (!stats.abortedEarly && !promote_ids.empty()) {
    sqlite3_exec(db, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr);
    sqlite3_stmt* upd = nullptr;
    if (sqlite3_prepare_v2(
            db,
            "UPDATE memories SET tier = 'Long-Term (SQLite + RAG)', category = 'Consolidated Episode', "
            "consolidated = 1, salience = MAX(salience, 0.90) WHERE id = ?;",
            -1,
            &upd,
            nullptr) == SQLITE_OK) {
      for (int64_t id : promote_ids) {
        if (should_abort()) {
          stats.abortedEarly = true;
          break;
        }
        sqlite3_bind_int64(upd, 1, id);
        if (sqlite3_step(upd) == SQLITE_DONE) ++stats.promotedCount;
        sqlite3_reset(upd);
      }
      sqlite3_finalize(upd);
    }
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
        "DELETE FROM memories WHERE archived = 1 AND created_at < datetime('now', '-14 days');",
        nullptr,
        nullptr,
        nullptr);
    stats.prunedCount = static_cast<size_t>(sqlite3_changes(db));
    sqlite3_exec(db, "PRAGMA optimize;", nullptr, nullptr, nullptr);
    sqlite3_wal_checkpoint_v2(db, nullptr, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
  }

  sqlite3_db_release_memory(db);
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
      low.find("doctool") != std::string::npos;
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

  struct ScoredSnippet {
    int score;
    std::string text;
  };
  std::vector<ScoredSnippet> hits;

  auto extract_symbol_chunks = [](const std::string& source) -> std::vector<std::string> {
    static const RE2 kDeclRx(
        "(?:^|\n)\s*(?:class|struct|enum|fun|func|def|fn|void|int|bool|auto|template|extends|const\s+auto)\b[^\n]{0,100}");
    std::vector<std::string> blocks;
    re2::StringPiece sp(source);
    std::istringstream iss(source);
    std::string line;
    std::string cur_block;
    while (std::getline(iss, line)) {
      const bool is_decl = RE2::PartialMatch(line, kDeclRx);
      if (is_decl && cur_block.size() >= 80) {
        blocks.push_back(cur_block);
        cur_block.clear();
      }
      if (cur_block.size() < 420) {
        if (!cur_block.empty()) cur_block.push_back(' ');
        size_t first_ns = line.find_first_not_of(" \t");
        if (first_ns != std::string::npos) cur_block += line.substr(first_ns);
      }
    }
    if (!cur_block.empty()) blocks.push_back(cur_block);
    if (blocks.empty() && !source.empty()) blocks.push_back(source.substr(0, 260));
    return blocks;
  };

  size_t files_scanned = 0;
  for (fs::recursive_directory_iterator it(workspace_root, fs::directory_options::skip_permission_denied, ec);
       it != fs::recursive_directory_iterator();
       it.increment(ec)) {
    if (ec || files_scanned >= 96) break;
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

    std::ifstream ifs(it->path());
    if (!ifs.is_open()) continue;
    std::string content(std::min<size_t>(static_cast<size_t>(sz), 8192), '\0');
    ifs.read(content.data(), static_cast<std::streamsize>(content.size()));
    content.resize(static_cast<size_t>(ifs.gcount()));

    const std::string rel = fs::relative(it->path(), workspace_root, ec).string();
    const std::string file_tag = rel.empty() ? name : rel;
    for (const auto& block : extract_symbol_chunks(content)) {
      std::string hay = file_tag + " " + block;
      std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      int score = 1;
      for (const auto& t : terms) {
        if (hay.find(t) != std::string::npos) score += 2;
      }
      std::string compact = block.substr(0, 260);
      std::replace(compact.begin(), compact.end(), '\n', ' ');
      hits.push_back({score, "[AST Symbol · " + file_tag + "] " + compact});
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
