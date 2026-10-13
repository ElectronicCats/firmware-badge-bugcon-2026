/**
 * @file challenges.h
 * @brief App "Retos" (F9.1): las etapas de N3 con su estado y la pista de la
 * elegida (services/challenge_engine). Arriba/abajo eligen la etapa; la flag
 * se entrega por USB con `FLAG <texto>`.
 */
#pragma once

#include "../ui/app_manager.h"

namespace challenges {
extern const app_manager::App APP;
} // namespace challenges
