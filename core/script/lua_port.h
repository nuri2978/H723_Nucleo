/**
 * @file    lua_port.h
 * @brief   Lua çekirdeği için platform ayarları (Lua kaynaklarına -include ile eklenir).
 */
#ifndef LUA_PORT_H
#define LUA_PORT_H

/* C özyineleme derinliği (ayrıştırıcı iç içe ifadeler, pcall zinciri).
 * ScriptTask stack'i sınırlı olduğu için varsayılan 200 yerine 40. */
#define LUAI_MAXCCALLS 40

/* Hash tohumu: zaman yerine donanım RNG'si. */
unsigned int lua_port_seed(void);
#define luai_makeseed(L) lua_port_seed()

#endif /* LUA_PORT_H */
