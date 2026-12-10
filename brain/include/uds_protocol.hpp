#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>

namespace lilith::uds {

inline constexpr const char* kAbstractNamespace = "@lilith_brain_uds";
inline constexpr const char* kFallbackSocketName = "lilith_brain_uds.sock";
inline constexpr const char* kEngineName = "lilith-cpp-brain";
inline constexpr const char* kEngineVersion = "1.0";

struct ActiveSkill {
  std::string name;
  std::string triggerCommand;
  std::string category;
};

struct GotchaContext {
  int64_t id = 0;
  std::string title;
  std::string errorSignature;
  std::string mitigationRule;
};

struct Attachment {
  std::string displayName;
  bool isImage = false;
  uint64_t sizeBytes = 0;
  std::string textSnippet;
};

struct InferRequest {
  std::string requestId;
  std::string prompt;
  std::string mode = "Standard";          // Standard | REA | Craft
  std::string reasoningMode = "Fast";     // Fast | Deep Think | Agentic
  std::string modelId;
  std::string swarmMode = "Relay";        // Relay | Parallel | Hybrid | Failover
  std::string harnessTab;                 // avatar_chat | agent_chat | projects | coding | build
  std::string soulPreset;                 // optional preset id override (e.g. velvet-vixen)
  std::string witMode;                    // optional wit mode override (e.g. Dark Humor)
  std::string activeProjectName;
  std::string workspaceRoot;
  bool soulBanterEnabled = false;
  bool lilithNsfw = false;
  bool unrestrictedMode = false;
  bool thermalThrottled = false;
  bool allowDeviceActions = false;        // Must be explicitly armed by Harness on user screen/web command
  int loopBreakerMaxAttempts = 3;
  int ttsSpeakerId = -1;                  // -1 = auto from voiceGender (0..10 in kokoro-en-v0_19)
  std::string voiceGender = "female";     // female (standard -> speaker 0) | male (-> speaker 7) | named kokoro voice
  std::string activeBotName;
  std::string activeBotPrompt;
  std::vector<std::string> activeDirectives;
  std::vector<ActiveSkill> activeSkills;
  std::vector<std::string> ragSnippets;
  std::vector<GotchaContext> gotchas;
  std::vector<Attachment> attachments;
  std::string scratchpad;
};

struct VaultSecretResponse {
  std::string requestId;
  std::string alias;
  std::string secret;
  bool found = false;
};

struct DeviceActionResponse {
  std::string requestId;
  std::string actionId;
  std::string actionType;
  bool approved = false;
  bool ok = false;
  std::string observation;
  std::string screenshotPath;
};

template <typename T>
inline T safe_val(const nlohmann::json& j, const char* key, T fallback) {
  auto it = j.find(key);
  if (it == j.end() || it->is_null()) return fallback;
  return it->get<T>();
}

inline void from_json(const nlohmann::json& j, ActiveSkill& s) {
  s.name = safe_val<std::string>(j, "name", "");
  s.triggerCommand = safe_val<std::string>(j, "triggerCommand", "");
  s.category = safe_val<std::string>(j, "category", "");
}

inline void from_json(const nlohmann::json& j, GotchaContext& g) {
  g.id = safe_val<int64_t>(j, "id", 0);
  g.title = safe_val<std::string>(j, "title", "");
  g.errorSignature = safe_val<std::string>(j, "errorSignature", "");
  g.mitigationRule = safe_val<std::string>(j, "mitigationRule", "");
}

inline void from_json(const nlohmann::json& j, Attachment& a) {
  a.displayName = safe_val<std::string>(j, "displayName", "");
  a.isImage = safe_val<bool>(j, "isImage", false);
  a.sizeBytes = safe_val<uint64_t>(j, "sizeBytes", 0);
  a.textSnippet = safe_val<std::string>(j, "textSnippet", "");
}

inline InferRequest parse_infer_request(const nlohmann::json& j) {
  InferRequest req;
  req.requestId = safe_val<std::string>(j, "requestId", "");
  req.prompt = safe_val<std::string>(j, "prompt", "");
  req.mode = safe_val<std::string>(j, "mode", "Standard");
  req.reasoningMode = safe_val<std::string>(j, "reasoningMode", "Fast");
  req.modelId = safe_val<std::string>(j, "modelId", "");
  req.swarmMode = safe_val<std::string>(j, "swarmMode", "Relay");
  req.harnessTab = safe_val<std::string>(j, "harnessTab", "");
  req.soulPreset = safe_val<std::string>(j, "soulPreset", "");
  req.witMode = safe_val<std::string>(j, "witMode", "");
  req.activeProjectName = safe_val<std::string>(j, "activeProjectName", "");
  req.workspaceRoot = safe_val<std::string>(j, "workspaceRoot", "");
  req.soulBanterEnabled = safe_val<bool>(j, "soulBanterEnabled", false);
  req.lilithNsfw = safe_val<bool>(j, "lilithNsfw", false);
  req.unrestrictedMode = safe_val<bool>(j, "unrestrictedMode", false);
  if (req.lilithNsfw) req.soulBanterEnabled = true;
  req.thermalThrottled = safe_val<bool>(j, "thermalThrottled", false);
  req.allowDeviceActions = safe_val<bool>(j, "allowDeviceActions", false);
  req.loopBreakerMaxAttempts = safe_val<int>(j, "loopBreakerMaxAttempts", 3);
  req.ttsSpeakerId = safe_val<int>(j, "ttsSpeakerId", -1);
  req.voiceGender = safe_val<std::string>(j, "voiceGender", "");
  if (req.voiceGender.empty()) {
    req.voiceGender = safe_val<std::string>(j, "voiceId", "female");
  }
  req.activeBotName = safe_val<std::string>(j, "activeBotName", "Lilith");
  req.activeBotPrompt = safe_val<std::string>(j, "activeBotPrompt", "");
  req.activeDirectives = safe_val<std::vector<std::string>>(j, "activeDirectives", {});
  req.activeSkills = safe_val<std::vector<ActiveSkill>>(j, "activeSkills", {});
  req.ragSnippets = safe_val<std::vector<std::string>>(j, "ragSnippets", {});
  req.gotchas = safe_val<std::vector<GotchaContext>>(j, "gotchas", {});
  req.attachments = safe_val<std::vector<Attachment>>(j, "attachments", {});
  req.scratchpad = safe_val<std::string>(j, "scratchpad", "");
  return req;
}

inline std::string encode_pong() {
  return nlohmann::json{{"type", "PONG"}, {"engine", kEngineName}, {"version", kEngineVersion}}.dump() + "\n";
}

inline std::string encode_task_event(const std::string& type, const std::string& detail) {
  return nlohmann::json{{"type", type}, {"detail", detail}}.dump() + "\n";
}

inline std::string encode_token_delta(const std::string& delta) {
  return nlohmann::json{{"type", "TOKEN_DELTA"}, {"delta", delta}}.dump() + "\n";
}

inline std::string encode_vault_request(const std::string& alias, const std::string& requestId = "") {
  nlohmann::json j{{"type", "VAULT_SECRET_REQUEST"}, {"alias", alias}};
  if (!requestId.empty()) j["requestId"] = requestId;
  return j.dump() + "\n";
}

inline std::string encode_action_request(
    const std::string& requestId,
    const std::string& actionId,
    const std::string& actionType,
    const std::string& target,
    const std::string& textOrUrl = "",
    int x = -1,
    int y = -1) {
  nlohmann::json j{
      {"type", "ACTION_REQUEST"},
      {"requestId", requestId},
      {"actionId", actionId},
      {"actionType", actionType},
      {"target", target},
      {"textOrUrl", textOrUrl},
      {"x", x},
      {"y", y},
  };
  return j.dump() + "\n";
}

inline std::string encode_dynamic_tab(const std::string& title, const std::string& schemaJson) {
  return nlohmann::json{{"type", "DYNAMIC_TAB_SCHEMA"}, {"title", title}, {"schemaJson", schemaJson}}.dump() + "\n";
}

inline std::string encode_image_generated(
    const std::string& requestId,
    const std::string& modelPath,
    const std::string& imagePath,
    int width,
    int height,
    const std::string& prompt) {
  return nlohmann::json{
      {"type", "IMAGE_GENERATED"},
      {"requestId", requestId},
      {"modelPath", modelPath},
      {"imagePath", imagePath},
      {"width", width},
      {"height", height},
      {"prompt", prompt},
  }.dump() + "\n";
}

inline std::string encode_scratchpad_update(const std::string& text) {
  return nlohmann::json{{"type", "SCRATCHPAD_UPDATE"}, {"text", text}}.dump() + "\n";
}

inline std::string encode_gotcha_record(
    const std::string& title,
    const std::string& errorSignature,
    const std::string& rootCause,
    const std::string& mitigationRule,
    const std::string& severity) {
  return nlohmann::json{
      {"type", "GOTCHA_RECORD"},
      {"title", title},
      {"errorSignature", errorSignature},
      {"rootCause", rootCause},
      {"mitigationRule", mitigationRule},
      {"severity", severity},
  }.dump() + "\n";
}

inline std::string encode_workspace_write(const std::string& path, const std::string& content) {
  return nlohmann::json{{"type", "WORKSPACE_WRITE"}, {"path", path}, {"content", content}}.dump() + "\n";
}

inline std::string encode_workspace_refresh() {
  return nlohmann::json{{"type", "WORKSPACE_REFRESH"}}.dump() + "\n";
}

inline std::string encode_task_failed(const std::string& error) {
  return nlohmann::json{{"type", "TASK_FAILED"}, {"error", error}}.dump() + "\n";
}

struct SkillCatalogEntry {
  std::string name;
  std::string triggerCommand;
  std::string category;
  bool installed = false;
  std::string description;
  int scriptCount = 0;
};

inline std::string encode_skills_catalog(
    const std::string& repo,
    const std::string& installDir,
    const std::vector<SkillCatalogEntry>& entries) {
  nlohmann::json arr = nlohmann::json::array();
  int installed_count = 0;
  for (const auto& e : entries) {
    if (e.installed) ++installed_count;
    arr.push_back({
        {"name", e.name},
        {"triggerCommand", e.triggerCommand},
        {"category", e.category},
        {"installed", e.installed},
        {"description", e.description},
        {"scriptCount", e.scriptCount},
    });
  }
  return nlohmann::json{
      {"type", "SKILLS_CATALOG"},
      {"repo", repo},
      {"installDir", installDir},
      {"installedCount", installed_count},
      {"totalCount", static_cast<int>(entries.size())},
      {"skills", std::move(arr)},
  }.dump() + "\n";
}

inline std::string encode_tts_audio_frame(
    const std::string& requestId,
    const std::string& wavPath,
    int sampleRate,
    int prePauseMs,
    float pitchScale,
    float timeRatio,
    const std::string& stinger,
    const std::string& emotionTag,
    const std::string& text) {
  return nlohmann::json{
      {"type", "TTS_AUDIO_FRAME"},
      {"requestId", requestId},
      {"wavPath", wavPath},
      {"sampleRate", sampleRate},
      {"prePauseMs", prePauseMs},
      {"pitchScale", pitchScale},
      {"timeRatio", timeRatio},
      {"stinger", stinger},
      {"emotionTag", emotionTag},
      {"text", text},
  }.dump() + "\n";
}

}  // namespace lilith::uds
