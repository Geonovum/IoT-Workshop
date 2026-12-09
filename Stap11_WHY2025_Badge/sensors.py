# Sensoren van de WHY2025 badge
#
# Op de badge zitten twee Bosch-sensoren op de I2C-bus:
#   - BME690: temperatuur, luchtvochtigheid, luchtdruk, gasweerstand (adres 0x76 of 0x77)
#   - BMI270: versnelling en gyroscoop (adres 0x68 of 0x69)
#
# Hoe je ze precies uitleest hangt af van de MicroPython-firmware op je badge.
# Zie de talk "Getting Started: Reading Bosch Sensor Data on the Badge with MicroPython":
#   https://media.ccc.de/v/why2025-280-getting-started-reading-bosch-sensor-data-on-the-badge-with-micropython
#
# Zolang read_environment() en read_motion() nog niet echt meten, geven ze
# dummy-waarden terug (net als Dummy.h in Stap 7). Zo kun je de hele keten
# badge -> WiFi -> FROST al testen voordat het uitlezen werkt.

import math
import time

USE_DUMMY = True  # zet op False zodra je de echte uitleescode hieronder hebt ingevuld


def scan_i2c(i2c):
    """Print de adressen op de I2C-bus, handig om te zien of de sensoren gevonden worden."""
    addresses = i2c.scan()
    print("[I2C ] gevonden:", [hex(a) for a in addresses])
    return addresses


def _dummy_wave(offset, amplitude, period_s=300):
    t = time.time()
    return offset + amplitude * math.sin(2 * math.pi * t / period_s)


def read_environment():
    """Geeft een dict met temp (°C), hum (% rH), press (hPa) en gas (Ohm)."""
    if USE_DUMMY:
        return {
            "temp": round(_dummy_wave(21.0, 2.0), 2),
            "hum": round(_dummy_wave(45.0, 5.0), 1),
            "press": round(_dummy_wave(1013.0, 3.0), 1),
            "gas": round(_dummy_wave(50000, 5000)),
        }

    # TODO: vervang door het uitlezen van de BME690, bijvoorbeeld:
    #   bme = BME690(i2c)
    #   return {"temp": bme.temperature, "hum": bme.humidity,
    #           "press": bme.pressure, "gas": bme.gas}
    raise NotImplementedError("Vul read_environment() in voor de BME690")


def read_motion():
    """Geeft een dict met ax, ay, az (m/s²)."""
    if USE_DUMMY:
        return {"ax": 0.0, "ay": 0.0, "az": 9.81}

    # TODO: vervang door het uitlezen van de BMI270, bijvoorbeeld:
    #   imu = BMI270(i2c)
    #   ax, ay, az = imu.acceleration
    #   return {"ax": ax, "ay": ay, "az": az}
    raise NotImplementedError("Vul read_motion() in voor de BMI270")
