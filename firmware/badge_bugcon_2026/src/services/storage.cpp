/**
 * @file storage.cpp
 * @brief Implementación del almacenamiento (LittleFS por el VFS y NVS).
 *
 * No usa el wrapper LittleFS del core: LittleFS.begin() monta con
 * grow_on_mount = true y littlefs aborta (assert en lfs_fs_grow_) si en la
 * partición quedó un sistema de archivos más grande, p. ej. el de 1536 KB de
 * la tabla default_8MB. Sin grow, littlefs lo monta con el tamaño de su
 * superbloque y escribiría fuera de la partición; por eso init() formatea si
 * el tamaño no coincide. Los archivos se manejan con stdio sobre el VFS.
 */
#include "storage.h"

#include <dirent.h>
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <nvs.h>
#include <stdio.h>

#include "../config/badge_config.h"
#include "../utils/log.h"

namespace storage {
namespace {

constexpr const char *TAG = "storage";

// Cabecera de cada registro. Solo crece al final para no romper los
// archivos ya guardados.
struct Header {
  uint32_t magic;
  uint16_t version;
  uint16_t reserved;
  uint32_t length; // Bytes de datos tras la cabecera
  uint32_t crc;    // CRC-32 de los datos
};

bool isMounted = false;
bool wasFormatted = false;
nvs_handle_t nvsHandle = 0;

bool buildPath(char *out, const char *name, const char *suffix = "") {
  const int n = snprintf(out, cfg::storage::MAX_PATH, "%s/%s%s",
                         cfg::storage::FS_BASE_PATH, name, suffix);
  return n > 0 && static_cast<size_t>(n) < cfg::storage::MAX_PATH;
}

uint32_t crc32(const void *data, size_t length) {
  return esp_rom_crc32_le(0, static_cast<const uint8_t *>(data), length);
}

bool mountLittleFs() {
  const esp_partition_t *partition = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS,
      cfg::storage::FS_LABEL);
  if (partition == nullptr) {
    LOG_E(TAG, "no hay partición '%s' (¿se grabó partitions.csv?)",
          cfg::storage::FS_LABEL);
    return false;
  }
  esp_vfs_littlefs_conf_t conf = {};
  conf.base_path = cfg::storage::FS_BASE_PATH;
  conf.partition_label = cfg::storage::FS_LABEL;
  conf.grow_on_mount = false;

  if (esp_vfs_littlefs_register(&conf) == ESP_OK) {
    size_t total = 0;
    size_t used = 0;
    esp_littlefs_info(cfg::storage::FS_LABEL, &total, &used);
    if (total == partition->size) {
      return true;
    }
    LOG_W(TAG, "littlefs de otro tamaño (%u KB): se formatea",
          static_cast<unsigned>(total / 1024));
    esp_vfs_littlefs_unregister(cfg::storage::FS_LABEL);
  } else {
    LOG_W(TAG, "littlefs sin formato válido: se formatea");
  }
  wasFormatted = true;
  return esp_littlefs_format(cfg::storage::FS_LABEL) == ESP_OK &&
         esp_vfs_littlefs_register(&conf) == ESP_OK;
}

} // namespace

bool init() {
  isMounted = mountLittleFs();
  // El core ya ejecutó nvs_flash_init() antes de setup().
  const bool nvsOk = nvs_open(cfg::storage::NVS_NAMESPACE, NVS_READWRITE,
                              &nvsHandle) == ESP_OK;
  if (!nvsOk) {
    LOG_E(TAG, "no se pudo abrir el namespace NVS '%s'",
          cfg::storage::NVS_NAMESPACE);
  }
  return isMounted && nvsOk;
}

bool mounted() { return isMounted; }

bool formattedOnBoot() { return wasFormatted; }

bool fsInfo(size_t &total, size_t &used) {
  return isMounted &&
         esp_littlefs_info(cfg::storage::FS_LABEL, &total, &used) == ESP_OK;
}

bool save(const char *name, uint16_t version, const void *data, size_t length) {
  char path[cfg::storage::MAX_PATH];
  char tmpPath[cfg::storage::MAX_PATH];
  if (!isMounted || !buildPath(path, name) ||
      !buildPath(tmpPath, name, ".tmp")) {
    return false;
  }
  const Header header = {cfg::storage::FILE_MAGIC, version, 0,
                         static_cast<uint32_t>(length), crc32(data, length)};
  FILE *file = fopen(tmpPath, "wb");
  if (file == nullptr) {
    LOG_E(TAG, "no se pudo crear %s", tmpPath);
    return false;
  }
  bool ok = fwrite(&header, sizeof(header), 1, file) == 1 &&
            (length == 0 || fwrite(data, length, 1, file) == 1);
  ok = fclose(file) == 0 && ok; // fclose hace el commit en littlefs
  // lfs_rename reemplaza el destino de forma atómica.
  if (!ok || rename(tmpPath, path) != 0) {
    LOG_E(TAG, "no se pudo guardar %s", name);
    ::remove(tmpPath);
    return false;
  }
  return true;
}

int32_t load(const char *name, uint16_t &version, void *data, size_t capacity) {
  char path[cfg::storage::MAX_PATH];
  if (!isMounted || !buildPath(path, name)) {
    return -1;
  }
  FILE *file = fopen(path, "rb");
  if (file == nullptr) {
    return -1; // No existe: normal antes de la primera escritura
  }
  Header header = {};
  bool ok = fread(&header, sizeof(header), 1, file) == 1 &&
            header.magic == cfg::storage::FILE_MAGIC &&
            header.length <= capacity &&
            (header.length == 0 || fread(data, header.length, 1, file) == 1);
  fclose(file);
  ok = ok && crc32(data, header.length) == header.crc;
  if (!ok) {
    LOG_W(TAG, "%s inválido (cabecera, tamaño o CRC)", name);
    return -1;
  }
  version = header.version;
  return static_cast<int32_t>(header.length);
}

bool peek(const char *name, size_t offset, void *data, size_t length) {
  char path[cfg::storage::MAX_PATH];
  if (!isMounted || !buildPath(path, name)) {
    return false;
  }
  FILE *file = fopen(path, "rb");
  if (file == nullptr) {
    return false;
  }
  Header header = {};
  const bool ok = fread(&header, sizeof(header), 1, file) == 1 &&
                  header.magic == cfg::storage::FILE_MAGIC &&
                  offset + length <= header.length &&
                  fseek(file, offset, SEEK_CUR) == 0 &&
                  fread(data, length, 1, file) == 1;
  fclose(file);
  return ok;
}

bool exists(const char *name) {
  char path[cfg::storage::MAX_PATH];
  if (!isMounted || !buildPath(path, name)) {
    return false;
  }
  FILE *file = fopen(path, "rb");
  if (file != nullptr) {
    fclose(file);
  }
  return file != nullptr;
}

bool remove(const char *name) {
  char path[cfg::storage::MAX_PATH];
  return isMounted && buildPath(path, name) && ::remove(path) == 0;
}

void list(void (*fn)(const char *name, void *ctx), void *ctx) {
  DIR *dir = isMounted ? opendir(cfg::storage::FS_BASE_PATH) : nullptr;
  if (dir == nullptr) {
    return;
  }
  for (dirent *entry = readdir(dir); entry != nullptr; entry = readdir(dir)) {
    fn(entry->d_name, ctx);
  }
  closedir(dir);
}

bool getBlob(const char *key, void *data, size_t length) {
  size_t stored = length;
  return nvsHandle != 0 &&
         nvs_get_blob(nvsHandle, key, data, &stored) == ESP_OK &&
         stored == length;
}

bool setBlob(const char *key, const void *data, size_t length) {
  return nvsHandle != 0 &&
         nvs_set_blob(nvsHandle, key, data, length) == ESP_OK &&
         nvs_commit(nvsHandle) == ESP_OK;
}

bool eraseKey(const char *key) {
  return nvsHandle != 0 && nvs_erase_key(nvsHandle, key) == ESP_OK &&
         nvs_commit(nvsHandle) == ESP_OK;
}

} // namespace storage
