# Sensoren van de WHY2025 badge
#
# Op de badge zitten twee Bosch-sensoren op de I2C-bus:
#   - BME690: temperatuur, luchtvochtigheid, luchtdruk, gasweerstand (adres 0x76 of 0x77)
#   - BMI270: versnelling en gyroscoop (adres 0x68 of 0x69)
#
# De BME690 wordt uitgelezen met de driver in bme690.py.
# De BMI270 geeft nog dummy-waarden (net als Dummy.h in Stap 7).

import math
import time

from machine import I2C, Pin

from bme690 import BME690

# --- I2C-bus van de badge --------------------------------------------------
# Laat SDA_PIN en SCL_PIN op None staan om de standaardpinnen van de bus te
# gebruiken. Wordt de BME690 niet gevonden, vul dan de GPIO-nummers van de
# interne I2C-bus in (zie het schema in github.com/badgeteam/why2025-hardware)
# en controleer met scan_i2c() welke adressen er op de bus zitten.
I2C_ID = 0
SDA_PIN = None
SCL_PIN = None
I2C_FREQ = 400000

USE_DUMMY_ENVIRONMENT = False  # True = BME690 niet uitlezen, dummy-waarden sturen
USE_DUMMY_MOTION = True        # BMI270 is nog niet geimplementeerd

_i2c = None
_bme690 = None


def get_i2c():
    global _i2c
    if _i2c is None:
        if SDA_PIN is not None and SCL_PIN is not None:
            _i2c = I2C(I2C_ID, sda=Pin(SDA_PIN), scl=Pin(SCL_PIN), freq=I2C_FREQ)
        else:
            _i2c = I2C(I2C_ID, freq=I2C_FREQ)
    return _i2c


def scan_i2c():
    """Print de adressen op de I2C-bus, handig om te zien of de sensoren gevonden worden."""
    addresses = get_i2c().scan()
    print("[I2C ] gevonden:", [hex(a) for a in addresses])
    return addresses


def _dummy_wave(offset, amplitude, period_s=300):
    t = time.time()
    return offset + amplitude * math.sin(2 * math.pi * t / period_s)


def read_environment():
    """Geeft een dict met temp (°C), hum (% rH), press (hPa) en gas (Ohm of None)."""
    global _bme690
    if USE_DUMMY_ENVIRONMENT:
        return {
            "temp": round(_dummy_wave(21.0, 2.0), 2),
            "hum": round(_dummy_wave(45.0, 5.0), 1),
            "press": round(_dummy_wave(1013.0, 3.0), 1),
            "gas": round(_dummy_wave(50000, 5000)),
        }

    if _bme690 is None:
        _bme690 = BME690(get_i2c())
        print("[BME ] BME690 gevonden op adres 0x%02X" % _bme690.address)
    return _bme690.read()


def read_motion():
    """Geeft een dict met ax, ay, az (m/s²)."""
    if USE_DUMMY_MOTION:
        return {"ax": 0.0, "ay": 0.0, "az": 9.81}

    # TODO: vervang door het uitlezen van de BMI270, bijvoorbeeld:
    #   imu = BMI270(get_i2c())
    #   ax, ay, az = imu.acceleration
    #   return {"ax": ax, "ay": ay, "az": az}
    raise NotImplementedError("Vul read_motion() in voor de BMI270")
