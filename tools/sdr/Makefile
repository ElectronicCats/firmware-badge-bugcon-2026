# Pruebas de host de la capa de protocolo del SDR (sin hardware).
# SPDX-License-Identifier: GPL-3.0-or-later
#
# gcc plano contra el Unity de ESP-IDF; no usa el sistema de build de IDF.
# Las fuentes bajo prueba no deben incluir encabezados de ESP-IDF: eso es lo
# que garantiza que corran sin placa.
#
#   make -C tools/sdr            # compila y corre las tres suites
#   make -C tools/sdr UNITY=<dir con unity.c>

UNITY ?= $(firstword $(wildcard $(HOME)/esp/esp-idf/components/unity/unity/src \
         $(HOME)/.arduino15/internal/esp32_esp32s3-libs_*/include/unity/unity/src))
SDR   := ../../firmware/badge_bugcon_2026/src/services/sdr

CFLAGS := -std=gnu99 -Wall -Wextra -Werror -g -I. -I$(SDR) -I$(UNITY)

run-tests: build/run-osmosdr-port build/run-esdr-burst build/run-esdr-spectrum
	./build/run-osmosdr-port
	./build/run-esdr-burst
	./build/run-esdr-spectrum

build/run-osmosdr-port: $(SDR)/osmosdr_serial.c $(SDR)/iq_pack.c test_osmosdr_port.c
	@mkdir -p build
	$(CC) $(CFLAGS) $^ $(UNITY)/unity.c -o $@

build/run-esdr-burst: $(SDR)/esdr_burst_proto.c test_esdr_burst_proto.c
	@mkdir -p build
	$(CC) $(CFLAGS) $^ $(UNITY)/unity.c -o $@

build/run-esdr-spectrum: $(SDR)/esdr_spectrum.c $(SDR)/esdr_burst_proto.c test_esdr_spectrum.c
	@mkdir -p build
	$(CC) $(CFLAGS) $^ $(UNITY)/unity.c -lm -o $@

clean:
	rm -rf build

.PHONY: run-tests clean
