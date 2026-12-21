#pragma once
#include "motion.hpp"
#include <lua.hpp>
namespace rift::motion {
// Called only inside the theme VM's protected load; no nontrivial local
// objects survive a Lua error/longjmp.
void decode_tracks(lua_State*, Settings&);
}
