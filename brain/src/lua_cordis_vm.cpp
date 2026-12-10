#include "brain_subsystems.hpp"

#include <lua.hpp>
#include <cerrno>
#include <dlfcn.h>
#include <seccomp.h>
#include <spdlog/spdlog.h>
#include <unordered_map>
#include <utility>

namespace lilith::plugins {

struct CordisLuaVm::Impl {
  lua_State* L = nullptr;
  TabSchemaCallback on_tab;
  std::string active_plugin_;
  bool seccomp_armed_ = false;
  std::unordered_map<std::string, void*> loaded_so;

  static int lua_emit_tab(lua_State* L) {
    auto* self = static_cast<Impl*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* title = luaL_checkstring(L, 1);
    const char* schema_json = luaL_checkstring(L, 2);
    if (self && self->on_tab) self->on_tab(title, schema_json);
    return 0;
  }

  static int lua_register_command(lua_State* L) {
    const char* cmd_name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_getglobal(L, "ctx");
    lua_getfield(L, -1, "_commands");
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, cmd_name);
    lua_pop(L, 2);
    return 0;
  }

  static int lua_dispose_all(lua_State* L) {
    lua_getglobal(L, "ctx");
    lua_newtable(L);
    lua_setfield(L, -2, "_commands");
    lua_pop(L, 1);
    return 0;
  }

  static int lua_maths_solve(lua_State* L) {
    const char* expr = luaL_checkstring(L, 1);
    const auto res = maths::MathsEngine::instance().try_pre_llm_solve(expr);
    if (res.ok) {
      lua_pushstring(L, res.latexOrSummary.c_str());
    } else {
      const auto ev = maths::MathsEngine::instance().evaluate_scalar_with_svg(expr);
      lua_pushstring(L, ev.ok ? ev.latexOrSummary.c_str() : "Expression error");
    }
    return 1;
  }

  static int lua_maths_decipher(lua_State* L) {
    const char* input = luaL_checkstring(L, 1);
    const auto res = maths::MathsEngine::instance().auto_decipher(input);
    lua_pushstring(L, res.ok ? res.latexOrSummary.c_str() : "No decipher match");
    return 1;
  }

  static int lua_maths_entropy_scan(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const auto res = maths::MathsEngine::instance().scan_blob_entropy(path);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 1;
  }

  static int lua_maths_sign(lua_State* L) {
    const char* msg = luaL_checkstring(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const char* pass = luaL_optstring(L, 3, "");
    const auto res = maths::MathsEngine::instance().sign_payload(msg, key, pass);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 1;
  }

  static int lua_maths_verify(lua_State* L) {
    const char* msg = luaL_checkstring(L, 1);
    const char* sig = luaL_checkstring(L, 2);
    const char* pub = luaL_checkstring(L, 3);
    const auto res = maths::MathsEngine::instance().verify_signature(msg, sig, pub);
    lua_pushboolean(L, res.ok && res.value > 0.5);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 2;
  }

  static int lua_maths_decrypt_key(lua_State* L) {
    const char* blob = luaL_checkstring(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const char* pub = luaL_optstring(L, 3, "");
    const auto res = maths::MathsEngine::instance().decrypt_with_private_key(blob, key, pub);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 1;
  }

  static int lua_maths_decode_arm64(lua_State* L) {
    const uint32_t insn = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const uint64_t pc = static_cast<uint64_t>(luaL_optinteger(L, 2, 0));
    const auto res = maths::MathsEngine::instance().decode_arm64_instruction(insn, pc);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 1;
  }

  static int lua_maths_struct_layout(lua_State* L) {
    const char* spec = luaL_checkstring(L, 1);
    const bool packed = lua_toboolean(L, 2) != 0;
    const auto res = maths::MathsEngine::instance().analyze_struct_layout(spec, packed);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 1;
  }

  static int lua_maths_crc_match(lua_State* L) {
    const char* data = luaL_checkstring(L, 1);
    const char* tgt = luaL_optstring(L, 2, "");
    const auto res = maths::MathsEngine::instance().crc_match_and_compute(data, tgt);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 1;
  }

  static int lua_maths_convert(lua_State* L) {
    const char* src = luaL_checkstring(L, 1);
    const char* dst = luaL_checkstring(L, 2);
    const auto res = maths::MathsEngine::instance().convert_file(src, dst);
    lua_pushboolean(L, res.ok ? 1 : 0);
    lua_pushstring(L, res.latexOrSummary.c_str());
    return 2;
  }
};

CordisLuaVm::CordisLuaVm(TabSchemaCallback on_tab) : impl_(std::make_unique<Impl>()) {
  impl_->on_tab = std::move(on_tab);
  impl_->L = luaL_newstate();
  luaL_openlibs(impl_->L);

  lua_newtable(impl_->L);

  lua_pushlightuserdata(impl_->L, impl_.get());
  lua_pushcclosure(impl_->L, &Impl::lua_emit_tab, 1);
  lua_setfield(impl_->L, -2, "tab");

  lua_pushlightuserdata(impl_->L, impl_.get());
  lua_pushcclosure(impl_->L, &Impl::lua_register_command, 1);
  lua_setfield(impl_->L, -2, "command");

  lua_pushlightuserdata(impl_->L, impl_.get());
  lua_pushcclosure(impl_->L, &Impl::lua_dispose_all, 1);
  lua_setfield(impl_->L, -2, "dispose_all");

  lua_newtable(impl_->L);
  lua_setfield(impl_->L, -2, "_commands");

  lua_newtable(impl_->L);
  lua_pushcfunction(impl_->L, &Impl::lua_maths_solve);
  lua_setfield(impl_->L, -2, "solve");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_decipher);
  lua_setfield(impl_->L, -2, "decipher");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_entropy_scan);
  lua_setfield(impl_->L, -2, "entropy_scan");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_sign);
  lua_setfield(impl_->L, -2, "sign");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_verify);
  lua_setfield(impl_->L, -2, "verify");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_decrypt_key);
  lua_setfield(impl_->L, -2, "decrypt_key");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_decode_arm64);
  lua_setfield(impl_->L, -2, "decode_arm64");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_struct_layout);
  lua_setfield(impl_->L, -2, "struct_layout");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_crc_match);
  lua_setfield(impl_->L, -2, "crc_match");
  lua_pushcfunction(impl_->L, &Impl::lua_maths_convert);
  lua_setfield(impl_->L, -2, "convert");
  lua_setfield(impl_->L, -2, "maths");

  lua_pushstring(impl_->L, "");
  lua_setfield(impl_->L, -2, "workspace");

  lua_setglobal(impl_->L, "ctx");
}

CordisLuaVm::~CordisLuaVm() {
  for (auto& [path, handle] : impl_->loaded_so) {
    if (handle) ::dlclose(handle);
  }
  if (impl_->L) lua_close(impl_->L);
}

void CordisLuaVm::set_tab_callback(TabSchemaCallback on_tab) {
  impl_->on_tab = std::move(on_tab);
}

void CordisLuaVm::set_workspace(const std::string& workspace_root) {
  lua_getglobal(impl_->L, "ctx");
  lua_pushstring(impl_->L, workspace_root.c_str());
  lua_setfield(impl_->L, -2, "workspace");
  lua_pop(impl_->L, 1);
}

const std::string& CordisLuaVm::active_plugin() const noexcept {
  return impl_->active_plugin_;
}

bool CordisLuaVm::hot_swap_plugin(const std::string& lua_path) {
  if (!impl_->active_plugin_.empty() && impl_->active_plugin_ == lua_path) {
    return true;
  }

  lua_getglobal(impl_->L, "ctx");
  lua_getfield(impl_->L, -1, "dispose_all");
  if (lua_isfunction(impl_->L, -1)) lua_pcall(impl_->L, 0, 0, 0);
  lua_pop(impl_->L, 1);

  if (luaL_dofile(impl_->L, lua_path.c_str()) != LUA_OK) {
    spdlog::error("Lua plugin error ({}): {}", lua_path, lua_tostring(impl_->L, -1));
    lua_pop(impl_->L, 1);
    return false;
  }

  // Expect plugin module table with apply(ctx)
  if (lua_istable(impl_->L, -1)) {
    lua_getfield(impl_->L, -1, "apply");
    if (lua_isfunction(impl_->L, -1)) {
      lua_getglobal(impl_->L, "ctx");
      if (lua_pcall(impl_->L, 1, 0, 0) != LUA_OK) {
        spdlog::error("Lua plugin apply() error: {}", lua_tostring(impl_->L, -1));
        lua_pop(impl_->L, 1);
      }
    } else {
      lua_pop(impl_->L, 1);
    }
  }
  lua_pop(impl_->L, 1);
  impl_->active_plugin_ = lua_path;
  return true;
}

bool CordisLuaVm::load_arm64_extension(const std::string& so_path) {
  if (!impl_->seccomp_armed_) {
    scmp_filter_ctx ctx = seccomp_init(SCMP_ACT_ALLOW);
    if (!ctx) {
      spdlog::error("libseccomp init failed before loading {}", so_path);
      return false;
    }
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(ptrace), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(kexec_load), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(init_module), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(finit_module), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(mount), 0);
    seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EPERM), SCMP_SYS(umount2), 0);
    if (seccomp_load(ctx) == 0) {
      impl_->seccomp_armed_ = true;
    } else {
      spdlog::warn("libseccomp filter load deferred/unsupported in current sandbox for {}", so_path);
    }
    seccomp_release(ctx);
  }

  void* handle = ::dlopen(so_path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    spdlog::error("Native Extension Bridge dlopen failed: {}", ::dlerror());
    return false;
  }
  impl_->loaded_so[so_path] = handle;
  return true;
}

std::string CordisLuaVm::invoke_command(const std::string& cmd_name, const std::string& arg1, const std::string& arg2) {
  lua_getglobal(impl_->L, "ctx");
  lua_getfield(impl_->L, -1, "_commands");
  lua_getfield(impl_->L, -1, cmd_name.c_str());
  if (!lua_isfunction(impl_->L, -1)) {
    lua_pop(impl_->L, 3);
    return "Command not registered: " + cmd_name;
  }
  lua_pushstring(impl_->L, arg1.c_str());
  lua_pushstring(impl_->L, arg2.c_str());
  if (lua_pcall(impl_->L, 2, 1, 0) != LUA_OK) {
    std::string err = lua_tostring(impl_->L, -1);
    lua_pop(impl_->L, 3);
    return err;
  }
  std::string out;
  if (lua_istable(impl_->L, -1)) {
    lua_getfield(impl_->L, -1, "stdout");
    if (lua_isstring(impl_->L, -1)) out = lua_tostring(impl_->L, -1);
    lua_pop(impl_->L, 1);
  }
  lua_pop(impl_->L, 3);
  return out;
}

}  // namespace lilith::plugins
