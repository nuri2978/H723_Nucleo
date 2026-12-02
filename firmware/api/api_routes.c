/**
 * @file    api_routes.c
 * @brief   Tüm HTTP uçlarının tablosu (index.html içindeki `real` nesnesiyle birebir).
 */
#include "api/api.h"

const http_route_t g_api_routes[] = {
    { HTTP_GET,  "/",             ROUTE_PUBLIC, api_web_index },
    { HTTP_GET,  "/index.html",   ROUTE_PUBLIC, api_web_index },

    { HTTP_GET,  "/api/health",   "dash",       api_health },
    { HTTP_GET,  "/api/tasks",    "dash",       api_tasks },
};

const size_t g_api_route_count = sizeof g_api_routes / sizeof g_api_routes[0];
