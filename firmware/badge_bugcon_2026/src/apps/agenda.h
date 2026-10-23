/**
 * @file agenda.h
 * @brief App "Agenda": el programa del evento (services/agenda) con la
 * charla en curso o la próxima según el reloj (`TIME` por USB) marcada con
 * ">" y elegida al abrir. Arriba/abajo recorren la lista y A abre la charla.
 */
#pragma once

#include "../ui/app_manager.h"

namespace agenda_app {
extern const app_manager::App APP;
} // namespace agenda_app
