/**
 * @file log.h
 * @brief Macros de registro (log) por puerto serie con etiqueta de módulo.
 *
 * Uso: LOG_I("leds", "brillo=%u", valor);
 * El nivel se fija en tiempo de compilación con BADGE_LOG_LEVEL; los mensajes
 * por debajo del nivel no generan código. Para cambiarlo sin tocar fuentes:
 *   arduino-cli compile --build-property
 * "build.extra_flags=-DBADGE_LOG_LEVEL=4"
 */
#pragma once

#include <Arduino.h>

#define BADGE_LOG_NONE 0
#define BADGE_LOG_ERROR 1
#define BADGE_LOG_WARN 2
#define BADGE_LOG_INFO 3
#define BADGE_LOG_DEBUG 4

#ifndef BADGE_LOG_LEVEL
#define BADGE_LOG_LEVEL BADGE_LOG_INFO
#endif

#define BADGE_LOG(level, letter, tag, fmt, ...)                                \
  do {                                                                         \
    if (BADGE_LOG_LEVEL >= (level)) {                                          \
      Serial.printf("[%7lu][" letter "][%s] " fmt "\r\n", millis(), tag,       \
                    ##__VA_ARGS__);                                            \
    }                                                                          \
  } while (0)

#define LOG_E(tag, fmt, ...)                                                   \
  BADGE_LOG(BADGE_LOG_ERROR, "E", tag, fmt, ##__VA_ARGS__)
#define LOG_W(tag, fmt, ...)                                                   \
  BADGE_LOG(BADGE_LOG_WARN, "W", tag, fmt, ##__VA_ARGS__)
#define LOG_I(tag, fmt, ...)                                                   \
  BADGE_LOG(BADGE_LOG_INFO, "I", tag, fmt, ##__VA_ARGS__)
#define LOG_D(tag, fmt, ...)                                                   \
  BADGE_LOG(BADGE_LOG_DEBUG, "D", tag, fmt, ##__VA_ARGS__)
