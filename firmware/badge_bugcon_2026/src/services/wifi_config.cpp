/**
 * @file wifi_config.cpp
 * @brief SoftAP + esp_http_server bajo demanda para editar la estampa.
 */
#include "wifi_config.h"

#include <Arduino.h>
#include <atomic>
#include <bootloader_random.h>
#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../utils/log.h"
#include "card.h"
#include "identity.h"
#include "power.h"
#include "wifi_page.h"

namespace wifi_config {
namespace {

constexpr const char *TAG = "wifi";

// Trabajo que una petición (tarea del servidor) deja al loop. Las peticiones
// se atienden una por una (una sola tarea), así que al llegar una el trabajo
// siempre está en IDLE.
enum Job : uint8_t { IDLE, READ, WRITE, BUSY, DONE };
std::atomic<uint8_t> job{IDLE};
SemaphoreHandle_t jobDone = nullptr;
uint8_t jobData[sizeof(card::Card)]; // Entrada de WRITE (48 B), salida de READ
card::Edit jobResult = card::Edit::Ok;

esp_netif_t *netif = nullptr;
httpd_handle_t server = nullptr;
char ssidText[sizeof(wifi_ap_config_t::ssid) + 1] = "";
char passwordText[cfg::wifi::PASSWORD_LENGTH + 1] = "";
std::atomic<uint32_t> lastRequestAt{0};
bool closing = false; // Guardó: se apaga SAVED_LINGER_MS después de savedAt
uint32_t savedAt = 0;
uint32_t savedCount = 0;

void makeCredentials() {
  const uint16_t no = card::get().badgeNo;
  const uint8_t *mac = identity::mac();
  if (no != 0) {
    snprintf(ssidText, sizeof(ssidText), "%s%04u", cfg::wifi::SSID_PREFIX, no);
  } else {
    snprintf(ssidText, sizeof(ssidText), "%s%02X%02X", cfg::wifi::SSID_PREFIX,
             mac[4], mac[5]);
  }
  // Con el radio apagado, esp_random() solo es verdaderamente aleatorio con
  // la fuente interna de entropía (no se usa el ADC).
  const size_t letters = strlen(cfg::wifi::PASSWORD_ALPHABET);
  bootloader_random_enable();
  for (size_t i = 0; i < cfg::wifi::PASSWORD_LENGTH; ++i) {
    passwordText[i] = cfg::wifi::PASSWORD_ALPHABET[esp_random() % letters];
  }
  bootloader_random_disable();
  passwordText[cfg::wifi::PASSWORD_LENGTH] = '\0';
}

// Deja `kind` al loop y espera a que lo haga; false si no lo tomó a tiempo
// (entonces no hizo nada).
bool runInLoop(Job kind) {
  lastRequestAt = millis();
  job = kind;
  if (xSemaphoreTake(jobDone, pdMS_TO_TICKS(cfg::wifi::JOB_TIMEOUT_MS)) !=
      pdTRUE) {
    uint8_t pending = kind;
    if (job.compare_exchange_strong(pending, IDLE)) {
      return false;
    }
    xSemaphoreTake(jobDone, portMAX_DELAY); // Ya lo tomó: termina enseguida
  }
  job = IDLE;
  return true;
}

// En el loop: hace el trabajo pendiente y despierta a la petición.
void serveJob() {
  uint8_t kind = job.load();
  if ((kind != READ && kind != WRITE) ||
      !job.compare_exchange_strong(kind, BUSY)) {
    return;
  }
  if (kind == READ) {
    memcpy(jobData, &card::get(), sizeof(card::Card));
  } else {
    jobResult = card::setFields(jobData);
    if (jobResult == card::Edit::Ok) {
      ++savedCount;
      closing = true;
      savedAt = millis();
    }
  }
  job = DONE;
  xSemaphoreGive(jobDone);
}

esp_err_t sendText(httpd_req_t *req, const char *status, const char *text) {
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, text);
}

esp_err_t getPage(httpd_req_t *req) {
  lastRequestAt = millis();
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  return httpd_resp_send(req, reinterpret_cast<const char *>(wifi_page::GZ),
                         sizeof(wifi_page::GZ));
}

esp_err_t getCard(httpd_req_t *req) {
  if (!runInLoop(READ)) {
    return sendText(req, "503 Service Unavailable", "ERR busy");
  }
  httpd_resp_set_type(req, "application/octet-stream");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, reinterpret_cast<const char *>(jobData),
                         sizeof(card::Card));
}

esp_err_t postCard(httpd_req_t *req) {
  lastRequestAt = millis();
  if (req->content_len != identity::SIGNED_BYTES) {
    return sendText(req, "400 Bad Request", "ERR badsize");
  }
  size_t received = 0;
  while (received < identity::SIGNED_BYTES) {
    const int n =
        httpd_req_recv(req, reinterpret_cast<char *>(jobData) + received,
                       identity::SIGNED_BYTES - received);
    if (n <= 0) {
      return ESP_FAIL; // Cierra la conexión
    }
    received += n;
  }
  if (!runInLoop(WRITE)) {
    return sendText(req, "503 Service Unavailable", "ERR busy");
  }
  if (jobResult == card::Edit::Ok) {
    return sendText(req, "200 OK", "OK");
  }
  char reply[16];
  snprintf(reply, sizeof(reply), "ERR %s", card::editReason(jobResult));
  return sendText(req, "400 Bad Request", reply);
}

const httpd_uri_t ROUTES[] = {
    {"/", HTTP_GET, getPage, nullptr},
    {"/card", HTTP_GET, getCard, nullptr},
    {"/card", HTTP_POST, postCard, nullptr},
};

bool startRadio() {
  static bool stackReady = false; // lwIP y el loop de eventos no se liberan
  if (!stackReady) {
    const esp_err_t loop = esp_event_loop_create_default();
    stackReady = esp_netif_init() == ESP_OK &&
                 (loop == ESP_OK || loop == ESP_ERR_INVALID_STATE);
    if (!stackReady) {
      return false;
    }
  }
  netif = esp_netif_create_default_wifi_ap();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  init.static_rx_buf_num = cfg::wifi::STATIC_RX_BUFFERS;
  init.static_tx_buf_num = cfg::wifi::STATIC_TX_BUFFERS;
  init.mgmt_sbuf_num = cfg::wifi::MGMT_SHORT_BUFFERS;
  init.ampdu_rx_enable = cfg::wifi::AMPDU;
  init.ampdu_tx_enable = cfg::wifi::AMPDU;
  wifi_config_t ap = {};
  memcpy(ap.ap.ssid, ssidText, strlen(ssidText));
  ap.ap.ssid_len = strlen(ssidText);
  memcpy(ap.ap.password, passwordText, cfg::wifi::PASSWORD_LENGTH);
  ap.ap.channel = cfg::wifi::CHANNEL;
  ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
  ap.ap.max_connection = cfg::wifi::MAX_CLIENTS;
  // WIFI_STORAGE_RAM: sin escribir la configuración en NVS en cada sesión.
  return netif != nullptr && esp_wifi_init(&init) == ESP_OK &&
         esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK &&
         esp_wifi_set_mode(WIFI_MODE_AP) == ESP_OK &&
         esp_wifi_set_config(WIFI_IF_AP, &ap) == ESP_OK &&
         esp_wifi_start() == ESP_OK &&
         esp_wifi_set_max_tx_power(cfg::wifi::TX_POWER_QDBM) == ESP_OK;
}

bool startServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_open_sockets = cfg::wifi::HTTP_MAX_SOCKETS;
  config.lru_purge_enable = true; // Un teléfono más deja fuera al más viejo
  if (httpd_start(&server, &config) != ESP_OK) {
    server = nullptr;
    return false;
  }
  for (const httpd_uri_t &route : ROUTES) {
    if (httpd_register_uri_handler(server, &route) != ESP_OK) {
      return false;
    }
  }
  return true;
}

} // namespace

bool init() {
  jobDone = xSemaphoreCreateBinary();
  return jobDone != nullptr;
}

bool start() {
  if (active()) {
    return true;
  }
  if (jobDone == nullptr) {
    return false;
  }
  makeCredentials();
  job = IDLE;
  closing = false;
  savedCount = 0;
  lastRequestAt = millis();
  if (!startRadio() || !startServer()) {
    LOG_E(TAG, "no se pudo levantar el AP o el servidor HTTP");
    stop();
    return false;
  }
  power::holdAwake(power::Hold::Wifi); // Sin sueño con el AP encendido
  LOG_I(TAG, "AP %s en el canal %u", ssidText, cfg::wifi::CHANNEL);
  return true;
}

void stop() {
  if (server == nullptr && netif == nullptr) {
    return;
  }
  if (server != nullptr) {
    // Espera a la petición en curso (a lo más JOB_TIMEOUT_MS: el loop está
    // aquí, así que no la atiende y la cancela).
    httpd_stop(server);
    server = nullptr;
  }
  esp_wifi_stop(); // Fallan sin daño si el radio no llegó a iniciarse
  esp_wifi_deinit();
  if (netif != nullptr) {
    esp_netif_destroy_default_wifi(netif);
    netif = nullptr;
  }
  job = IDLE;
  closing = false;
  ssidText[0] = '\0';
  passwordText[0] = '\0';
  power::release(power::Hold::Wifi);
  LOG_I(TAG, "radio apagado (%lu guardadas)",
        static_cast<unsigned long>(savedCount));
}

bool active() { return server != nullptr; }

const char *ssid() { return ssidText; }

const char *password() { return passwordText; }

uint8_t clients() {
  wifi_sta_list_t list = {};
  return active() && esp_wifi_ap_get_sta_list(&list) == ESP_OK ? list.num : 0;
}

uint32_t remainingMs() {
  if (!active()) {
    return 0;
  }
  const uint32_t limit =
      closing ? cfg::wifi::SAVED_LINGER_MS : cfg::wifi::IDLE_TIMEOUT_MS;
  // Primero el inicio y luego millis(): una petición que llega en medio no
  // da un lapso "negativo" (enorme) que apague el radio.
  const uint32_t from = closing ? savedAt : lastRequestAt.load();
  const uint32_t since = millis() - from;
  return since >= limit ? 0 : limit - since;
}

uint32_t saves() { return savedCount; }

void update() {
  if (!active()) {
    return;
  }
  serveJob();
  if (remainingMs() == 0) {
    LOG_I(TAG, "%s", closing ? "estampa guardada" : "sin peticiones");
    stop();
  }
}

} // namespace wifi_config
