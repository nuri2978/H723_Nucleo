/**
 * @file    api_routes.c
 * @brief   Tüm HTTP uçlarının tablosu (index.html içindeki `real` nesnesiyle birebir).
 */
#include "api/api.h"

const http_route_t g_api_routes[] = {
    { HTTP_GET,  "/",             ROUTE_PUBLIC, api_web_index },
    { HTTP_GET,  "/index.html",   ROUTE_PUBLIC, api_web_index },

    { HTTP_POST,   "/api/login",     ROUTE_PUBLIC,  api_login },
    { HTTP_POST,   "/api/logout",    ROUTE_SESSION, api_logout },
    { HTTP_POST,   "/api/password",  ROUTE_SESSION, api_password },

    { HTTP_GET,    "/api/health",    "dash",        api_health },
    { HTTP_GET,    "/api/tasks",     "dash",        api_tasks },

    { HTTP_GET,    "/api/scripts",       "script_view", api_scripts_list },
    { HTTP_GET,    "/api/scripts/*",     "script_view", api_scripts_get },
    { HTTP_POST,   "/api/scripts",       "script_edit", api_scripts_save },
    { HTTP_PUT,    "/api/scripts/*/bin", "script_edit", api_scripts_put_bin },
    { HTTP_DELETE, "/api/scripts/*",     "script_edit", api_scripts_delete },
    { HTTP_POST,   "/api/script/run",    "script_run",  api_script_run },
    { HTTP_POST,   "/api/script/stop",   "script_run",  api_script_stop },
    { HTTP_GET,    "/api/script/status", "script_view", api_script_status },

    { HTTP_GET,    "/api/users",     "users",       api_users_list },
    { HTTP_POST,   "/api/users",     "users",       api_users_add },
    { HTTP_PUT,    "/api/users/*",   "users",       api_users_update },
    { HTTP_DELETE, "/api/users/*",   "users",       api_users_delete },
    { HTTP_GET,    "/api/roles",     "users",       api_roles_get },
    { HTTP_PUT,    "/api/roles",     "users",       api_roles_put },

    { HTTP_GET,    "/api/net",       "net",         api_net_get },
    { HTTP_PUT,    "/api/net",       "net",         api_net_put },
};

const size_t g_api_route_count = sizeof g_api_routes / sizeof g_api_routes[0];
