/**
 * @file storage.h
 * @brief Almacenamiento persistente: LittleFS (partición "littlefs") y NVS.
 *
 * Archivos (estampa, álbum, partidas, retos): registros completos que se
 * guardan y se leen de una vez. Cada uno lleva una cabecera con versión de
 * formato, longitud y CRC-32, y se escribe de forma atómica (archivo .tmp y
 * renombrado): un corte de energía deja la versión anterior o la nueva, nunca
 * una mezcla.
 *
 * Migración: load() devuelve la versión con la que se guardó el registro. Si
 * es menor que la actual, quien lo usa lo convierte y lo vuelve a guardar; el
 * servicio no conoce el contenido.
 *
 * NVS: blobs por clave en el namespace cfg::storage::NVS_NAMESPACE, solo para
 * datos que se escriben una vez (identidad de la provisión). En la prueba de
 * reinicios a media escritura, NVS perdió por completo un blob que se estaba
 * reescribiendo; LittleFS no perdió nada. Lo que cambia durante el evento
 * (ajustes, nickname) va en un registro de LittleFS.
 *
 * Los nombres son relativos a la raíz del sistema de archivos ("album.bin").
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace storage {

/**
 * Monta LittleFS (lo formatea si no tiene formato o es de otro tamaño) y abre
 * el namespace de NVS. Devuelve false si alguno de los dos falla.
 */
bool init();

/** true si LittleFS quedó montado. */
bool mounted();

/** true si init() tuvo que formatear LittleFS (se perdió lo anterior). */
bool formattedOnBoot();

/** Bytes totales y usados de LittleFS. */
bool fsInfo(size_t &total, size_t &used);

/** Guarda un registro de forma atómica. */
bool save(const char *name, uint16_t version, const void *data, size_t length);

/**
 * Lee un registro. Devuelve los bytes leídos, o -1 si no existe, no cabe en
 * `capacity` o la cabecera/CRC no son válidos. `version` recibe la versión
 * con la que se guardó.
 */
int32_t load(const char *name, uint16_t &version, void *data, size_t capacity);

/**
 * Lee `length` bytes de los datos del registro desde `offset`, sin verificar el
 * CRC (solo el magic y que alcancen): para armar un índice con las cabeceras
 * de un registro grande sin leerlo completo. Lo que se use de verdad se
 * verifica con load().
 */
bool peek(const char *name, size_t offset, void *data, size_t length);

bool exists(const char *name);
bool remove(const char *name);

/**
 * Llama a `fn` con el nombre de cada archivo de la raíz (una sola lectura del
 * directorio, más rápido que un exists() por nombre). `fn` no debe crear ni
 * borrar archivos.
 */
void list(void (*fn)(const char *name, void *ctx), void *ctx);

/** Lee la clave `key` de NVS; false si no existe o no mide `length`. */
bool getBlob(const char *key, void *data, size_t length);
bool setBlob(const char *key, const void *data, size_t length);
bool eraseKey(const char *key);

} // namespace storage
