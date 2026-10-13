/**
 * @file accelerometer.cpp
 * @brief Implementación del driver LIS2DH.
 */
#include "accelerometer.h"

#include <Arduino.h>
#include <Wire.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../drivers/shared_bus.h"
#include "../utils/log.h"

namespace accelerometer {
namespace {

constexpr const char *TAG = "accel";

// Registros del LIS2DH (datasheet ST, sección 8).
namespace reg {
constexpr uint8_t WHO_AM_I = 0x0F;
constexpr uint8_t CTRL_REG1 = 0x20;
constexpr uint8_t CTRL_REG2 = 0x21;
constexpr uint8_t CTRL_REG3 = 0x22;
constexpr uint8_t CTRL_REG4 = 0x23;
constexpr uint8_t REFERENCE = 0x26;
constexpr uint8_t OUT_X_L = 0x28;
constexpr uint8_t INT1_CFG = 0x30;
constexpr uint8_t INT1_THS = 0x32;
constexpr uint8_t INT1_DUR = 0x33;
constexpr uint8_t AUTO_INC =
    0x80; // Bit de autoincremento en lecturas múltiples
} // namespace reg

// Low-power a 10 Hz (F4.4): ~3 µA contra ~11 µA a 100 Hz en alta resolución
// (VERIFICAR en F1.3); basta para el movimiento de INT1 y la gravedad de `acc`.
constexpr uint8_t CTRL1_10HZ_LP_XYZ = 0x2F; // ODR = 10 Hz, LPen, X/Y/Z on
constexpr uint8_t CTRL4_BDU_2G = 0x80;      // BDU, ±2 g (sin alta resolución)
constexpr uint8_t CTRL2_HP_IA1 = 0x01;      // Filtro pasa-altos hacia INT1
constexpr uint8_t CTRL3_I1_IA1 = 0x40;      // Evento IA1 enrutado a INT1
constexpr uint8_t INT1_CFG_XYZ_HIGH = 0x2A; // OR de XH, YH, ZH
constexpr uint16_t THS_MG_PER_LSB = 16;     // A ±2 g

uint8_t i2cAddress = 0;
bool simulated = false;
Sample simulatedSample = {};

bool writeRegister(uint8_t addr, uint8_t value) {
  if (!shared_bus::acquire(shared_bus::Mode::I2C)) {
    return false;
  }
  Wire.beginTransmission(i2cAddress);
  Wire.write(addr);
  Wire.write(value);
  const bool ok = Wire.endTransmission() == 0;
  shared_bus::release();
  return ok;
}

bool readRegisters(uint8_t device, uint8_t addr, uint8_t *buffer,
                   size_t length) {
  if (!shared_bus::acquire(shared_bus::Mode::I2C)) {
    return false;
  }
  bool ok = false;
  Wire.beginTransmission(device);
  Wire.write(length > 1 ? (addr | reg::AUTO_INC) : addr);
  if (Wire.endTransmission(false) == 0 &&
      Wire.requestFrom(device, length) == length) {
    for (size_t i = 0; i < length; ++i) {
      buffer[i] = Wire.read();
    }
    ok = true;
  }
  shared_bus::release();
  return ok;
}

void ARDUINO_ISR_ATTR onInt1() {
  event_bus::publishFromISR(EventType::MotionDetected);
}

} // namespace

bool init() {
  for (uint8_t candidate : cfg::accel::I2C_ADDRESSES) {
    uint8_t id = 0;
    if (readRegisters(candidate, reg::WHO_AM_I, &id, 1) &&
        id == cfg::accel::WHO_AM_I_VALUE) {
      i2cAddress = candidate;
      break;
    }
  }
  if (i2cAddress == 0) {
    LOG_E(TAG, "LIS2DH no encontrado");
    return false;
  }

  const bool ok = writeRegister(reg::CTRL_REG1, CTRL1_10HZ_LP_XYZ) &&
                  writeRegister(reg::CTRL_REG4, CTRL4_BDU_2G);
  pinMode(cfg::pins::ACCEL_INT1, INPUT);
  LOG_I(TAG, "LIS2DH en 0x%02X %s", i2cAddress,
        ok ? "listo" : "con error de config");
  return ok;
}

bool isPresent() { return i2cAddress != 0; }

uint8_t address() { return i2cAddress; }

bool verifyConfig() {
  uint8_t id = 0;
  uint8_t ctrl1 = 0;
  uint8_t ctrl4 = 0;
  return isPresent() && readRegisters(i2cAddress, reg::WHO_AM_I, &id, 1) &&
         readRegisters(i2cAddress, reg::CTRL_REG1, &ctrl1, 1) &&
         readRegisters(i2cAddress, reg::CTRL_REG4, &ctrl4, 1) &&
         id == cfg::accel::WHO_AM_I_VALUE && ctrl1 == CTRL1_10HZ_LP_XYZ &&
         ctrl4 == CTRL4_BDU_2G;
}

bool read(Sample &out) {
  if (simulated) {
    out = simulatedSample;
    return true;
  }
  uint8_t raw[6];
  if (!isPresent() ||
      !readRegisters(i2cAddress, reg::OUT_X_L, raw, sizeof(raw))) {
    return false;
  }
  // Low-power: 8 bits justificados a la izquierda, 16 mg/dígito a ±2 g; el
  // valor de 16 bits / 16 da mg (igual en alta resolución, 12 bits a 1 mg).
  out.xMg = static_cast<int16_t>(raw[0] | (raw[1] << 8)) >> 4;
  out.yMg = static_cast<int16_t>(raw[2] | (raw[3] << 8)) >> 4;
  out.zMg = static_cast<int16_t>(raw[4] | (raw[5] << 8)) >> 4;
  return true;
}

void simulate(const Sample *sample) {
  simulated = sample != nullptr;
  if (simulated) {
    simulatedSample = *sample;
  }
}

bool enableMotionInterrupt(uint16_t thresholdMg) {
  if (!isPresent()) {
    return false;
  }
  const uint8_t threshold = min<uint16_t>(thresholdMg / THS_MG_PER_LSB, 0x7F);
  uint8_t dummy;
  const bool ok = writeRegister(reg::CTRL_REG2, CTRL2_HP_IA1) &&
                  readRegisters(i2cAddress, reg::REFERENCE, &dummy,
                                1) && // Resetea el filtro
                  writeRegister(reg::INT1_THS, threshold) &&
                  writeRegister(reg::INT1_DUR, 0) &&
                  writeRegister(reg::INT1_CFG, INT1_CFG_XYZ_HIGH) &&
                  writeRegister(reg::CTRL_REG3, CTRL3_I1_IA1);
  if (ok) {
    attachInterrupt(digitalPinToInterrupt(cfg::pins::ACCEL_INT1), onInt1,
                    RISING);
  }
  return ok;
}

void disableMotionInterrupt() {
  detachInterrupt(digitalPinToInterrupt(cfg::pins::ACCEL_INT1));
  writeRegister(reg::CTRL_REG3, 0);
}

} // namespace accelerometer
