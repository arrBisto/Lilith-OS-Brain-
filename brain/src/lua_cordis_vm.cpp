#include "brain_subsystems.hpp"

#include <lua.hpp>
#include <dlfcn.h>
#include <seccomp.h>
#include <spdlog/spdlog.h>
#include <unordered_map>

namespace lilith::plugins {

struct CordisLuaVm::Impl {
  lua_State* L = nullptr;
  TabSchemaCallback on_tab;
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

  lua_setglobal(impl_->L, "ctx");
}

CordisLuaVm::~CordisLuaVm() {
  for (auto& [path, handle] : impl_->loaded_so) {
    if (handle) ::dlclose(handle);
  }
  if (impl_->L) lua_close(impl_->L);
}

bool CordisLuaVm::hot_swap_plugin(const std::string& lua_path) {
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
  return true;
}

bool CordisLuaVm::load_arm64_extension(const std::string& so_path) {
  void* handle = ::dlopen(so_path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    spdlog::error("Native Extension Bridge dlopen failed: {}", ::dlerror());
    return false;
  }
  impl_->loaded_so_[so_path] = handle;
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
