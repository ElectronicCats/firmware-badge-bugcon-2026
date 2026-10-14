/**
 * @file about.h
 * @brief "Acerca de": nombre, versión del firmware, MAC del badge, licencia y
 *        URL del código fuente. Debajo, el texto cifrado de la etapa 1 de
 *        N3 (F9.4), si el vestidor lo trae.
 */
#pragma once

#include "../ui/app_manager.h"

namespace about {
extern const app_manager::App APP;
} // namespace about
