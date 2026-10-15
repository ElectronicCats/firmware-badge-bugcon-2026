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
// Click: 0x38-0x3D iguales en el LIS2DH12 y el LIS3DH del DevKit (VERIFICAR
// con el datasheet del U10 de la PCB en F7.12).
constexpr uint8_t CLICK_CFG = 0x38;
constexpr uint8_t CLICK_SRC = 0x39;
constexpr uint8_t CLICK_THS = 0x3A;
constexpr uint8_t TIME_LIMIT = 0x3B;
constexpr uint8_t TIME_LATENCY = 0x3C;
constexpr uint8_t TIME_WINDOW = 0x3D;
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

// Modo juego (F7.10): 100 Hz low-power (corriente: VERIFICAR en F7.12) y
// click simple en Z con el pasa-altos solo hacia el click.
constexpr uint8_t CTRL1_100HZ_LP_XYZ = 0x5F; // ODR = 100 Hz, LPen, X/Y/Z on
constexpr uint32_t GAME_ODR_HZ = 100;        // TIME_* cuentan en 1/ODR
constexpr uint8_t CTRL2_HP_CLICK = 0x04;     // HPCLICK
constexpr uint8_t CLICK_CFG_ZS = 0x10;       // Click simple en Z
// LIR_Click: IA se queda hasta leer CLICK_SRC. Si el U10 no lo tuviera, IA
// dura TIME_LATENCY y readClick() igual ve el flanco.
constexpr uint8_t CLICK_THS_LIR = 0x80;
constexpr uint8_t CLICK_SRC_IA = 0x40;
// Leer CLICK_SRC mientras dura el golpe lo anula (medido en el LIS3DH del
// DevKit: con lecturas cada 5-10 ms nunca llega IA). El click va a INT1 y
// readClick() solo mira el pin; CLICK_SRC se lee en el flanco (suelta IA).
constexpr uint8_t CTRL3_I1_CLICK = 0x80;
// Autotest 0: fuerza electrostática de ~+380 mg en Z en el LIS3DH del DevKit
// (+400 en X/Y): un pulso corto es un golpe sin nadie que golpee.
constexpr uint8_t CTRL4_ST0 = 0x02;

uint8_t i2cAddress = 0;
bool simulated = false;
Sample simulatedSample = {};
bool gameOn = false;
bool clickHigh = false;  // INT1 (click) en la lectura anterior
bool tapPending = false; // `acc tap`

uint8_t ticksAtGameOdr(uint32_t ms) {
  return min<uint32_t>(ms * GAME_ODR_HZ / 1000, 0xFF);
}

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

  // Un reinicio del ESP (p. ej. a medio partido) no reinicia el sensor: el
  // click del modo juego se apaga aquí.
  const bool ok = writeRegister(reg::CTRL_REG1, CTRL1_10HZ_LP_XYZ) &&
                  writeRegister(reg::CTRL_REG4, CTRL4_BDU_2G) &&
                  writeRegister(reg::CLICK_CFG, 0);
  pinMode(cfg::pins::ACCEL_INT1, INPUT);
  LOG_I(TAG, "LIS2DH en 0x%02X %s", i2cAddress,
        ok ? "listo" : "con error de config");
  return ok;
}

bool isPresent() { return i2cAddress != 0; }

uint8_t address() { return i2cAddress; }

bool verifyConfig() {
  uint8_t id = 0;
  uint8_t ctrl[4] = {}; // CTRL_REG1..4
  uint8_t click = 0;
  return isPresent() && readRegisters(i2cAddress, reg::WHO_AM_I, &id, 1) &&
         readRegisters(i2cAddress, reg::CTRL_REG1, ctrl, sizeof(ctrl)) &&
         readRegisters(i2cAddress, reg::CLICK_CFG, &click, 1) &&
         id == cfg::accel::WHO_AM_I_VALUE && ctrl[3] == CTRL4_BDU_2G &&
         (gameOn ? ctrl[0] == CTRL1_100HZ_LP_XYZ && ctrl[2] == CTRL3_I1_CLICK &&
                       click == CLICK_CFG_ZS
                 : ctrl[0] == CTRL1_10HZ_LP_XYZ && ctrl[2] == CTRL3_I1_IA1 &&
                       click == 0);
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

bool setGameMode(bool on, uint16_t clickThsMg) {
  if (!isPresent()) {
    return false;
  }
  if (!on) {
    gameOn = false;
    const bool ok = writeRegister(reg::CLICK_CFG, 0) &&
                    writeRegister(reg::CTRL_REG1, CTRL1_10HZ_LP_XYZ) &&
                    enableMotionInterrupt(cfg::accel::MOTION_THRESHOLD_MG);
    LOG_I(TAG, "modo normal (10 Hz, INT1)%s", ok ? "" : ": error de I2C");
    return ok;
  }
  const uint16_t mg = clickThsMg ? clickThsMg : cfg::futbolito::CLICK_THS_MG;
  const uint8_t threshold = min<uint16_t>(mg / THS_MG_PER_LSB, 0x7F);
  uint8_t dummy;
  disableMotionInterrupt();
  gameOn = writeRegister(reg::CTRL_REG1, CTRL1_100HZ_LP_XYZ) &&
           writeRegister(reg::CTRL_REG2, CTRL2_HP_CLICK) &&
           readRegisters(i2cAddress, reg::REFERENCE, &dummy, 1) && // Filtro a 0
           writeRegister(reg::CLICK_THS, CLICK_THS_LIR | threshold) &&
           writeRegister(reg::TIME_LIMIT,
                         ticksAtGameOdr(cfg::futbolito::CLICK_LIMIT_MS)) &&
           writeRegister(reg::TIME_LATENCY,
                         ticksAtGameOdr(cfg::futbolito::CLICK_LATENCY_MS)) &&
           writeRegister(reg::TIME_WINDOW, 0) && // Sin doble click
           writeRegister(reg::CLICK_CFG, CLICK_CFG_ZS) &&
           readRegisters(i2cAddress, reg::CLICK_SRC, &dummy, 1) && // Suelta IA
           writeRegister(reg::CTRL_REG3, CTRL3_I1_CLICK);
  clickHigh = false;
  if (!gameOn) {
    LOG_E(TAG, "no se pudo entrar al modo juego");
    setGameMode(false);
    return false;
  }
  LOG_I(TAG, "modo juego (100 Hz, click Z >= %u mg)",
        static_cast<unsigned>(threshold * THS_MG_PER_LSB));
  return true;
}

bool gameMode() { return gameOn; }

bool readClick() {
  uint8_t src = 0;
  bool tap = false;
  if (tapPending) {
    tapPending = false;
    tap = true;
    src = CLICK_SRC_IA;
  } else if (gameOn && !simulated) {
    // Solo el flanco: sin LIR_Click, INT1 sigue en alto toda la latencia.
    const bool high = digitalRead(cfg::pins::ACCEL_INT1);
    tap = high && !clickHigh &&
          readRegisters(i2cAddress, reg::CLICK_SRC, &src, 1);
    clickHigh = high;
  }
  if (tap) {
    event_bus::publish(EventType::Tap, 0, src);
  }
  return tap;
}

void simulateTap() { tapPending = true; }

bool pulseSelfTest() {
  if (!gameOn) {
    return false;
  }
  const bool ok = writeRegister(reg::CTRL_REG4, CTRL4_BDU_2G | CTRL4_ST0);
  delay(cfg::futbolito::SELF_TEST_TAP_MS);
  return writeRegister(reg::CTRL_REG4, CTRL4_BDU_2G) && ok;
}

} // namespace accelerometer
