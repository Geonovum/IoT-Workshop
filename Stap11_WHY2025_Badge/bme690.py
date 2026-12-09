# MicroPython-driver voor de Bosch BME690 (temperatuur, luchtvochtigheid, luchtdruk, gas)
#
# Omgezet uit de officiele Bosch BME690 SensorAPI (floating-point variant):
#   https://github.com/boschsensortec/BME690_SensorAPI
# Let op: de compensatieformules van de BME690 zijn anders dan die van de BME680/BME688.
#
# Gebruik:
#   from machine import I2C
#   from bme690 import BME690
#   bme = BME690(I2C(0))
#   print(bme.read())  # {'temp': 21.4, 'hum': 44.9, 'press': 1012.8, 'gas': 52341.0}

import time

CHIP_ID = 0x61
I2C_ADDRESSES = (0x76, 0x77)

REG_COEFF3 = 0x00
REG_FIELD0 = 0x1D
REG_RES_HEAT0 = 0x5A
REG_GAS_WAIT0 = 0x64
REG_CTRL_GAS_0 = 0x70
REG_CTRL_GAS_1 = 0x71
REG_CTRL_HUM = 0x72
REG_CTRL_MEAS = 0x74
REG_CONFIG = 0x75
REG_COEFF1 = 0x8A
REG_CHIP_ID = 0xD0
REG_SOFT_RESET = 0xE0
REG_COEFF2 = 0xE1

SOFT_RESET_CMD = 0xB6

# Oversampling: 0=uit, 1=1x, 2=2x, 3=4x, 4=8x, 5=16x
OS_1X, OS_2X, OS_4X, OS_8X, OS_16X = 1, 2, 3, 4, 5
_OS_CYCLES = (0, 1, 2, 4, 8, 16)

SLEEP_MODE = 0
FORCED_MODE = 1


def _s8(v):
    return v - 256 if v > 127 else v


def _u16(msb, lsb):
    return (msb << 8) | lsb


def _s16(msb, lsb):
    v = (msb << 8) | lsb
    return v - 65536 if v > 32767 else v


def _set_bits(reg, mask, pos, value):
    return (reg & ~mask & 0xFF) | ((value << pos) & mask)


class BME690:
    def __init__(self, i2c, address=None, os_temp=OS_2X, os_pres=OS_4X, os_hum=OS_2X,
                 heater_temp=300, heater_ms=100):
        """
        i2c         : machine.I2C-object
        address     : 0x76 of 0x77; None = automatisch zoeken
        heater_temp : temperatuur van de gas-heater in °C (max 400)
        heater_ms   : hoe lang de heater opwarmt voor de gasmeting, in ms
        """
        self.i2c = i2c
        self.address = address if address is not None else self._find_address()
        self.os_temp, self.os_pres, self.os_hum = os_temp, os_pres, os_hum
        self.heater_temp, self.heater_ms = heater_temp, heater_ms
        self.amb_temp = 25  # wordt na elke meting bijgewerkt voor een nauwkeurigere heater

        self._write(REG_SOFT_RESET, SOFT_RESET_CMD)
        time.sleep_ms(10)
        chip_id = self._read(REG_CHIP_ID, 1)[0]
        if chip_id != CHIP_ID:
            raise OSError("Geen BME690 op adres 0x%02X (chip-id 0x%02X)" % (self.address, chip_id))

        self._read_calibration()
        self._configure()

    # --- I2C ---------------------------------------------------------------

    def _find_address(self):
        found = self.i2c.scan()
        for addr in I2C_ADDRESSES:
            if addr in found:
                try:
                    if self.i2c.readfrom_mem(addr, REG_CHIP_ID, 1)[0] == CHIP_ID:
                        return addr
                except OSError:
                    pass
        raise OSError("Geen BME690 gevonden op de I2C-bus (gevonden: %s)" % [hex(a) for a in found])

    def _read(self, reg, n):
        return self.i2c.readfrom_mem(self.address, reg, n)

    def _write(self, reg, value):
        self.i2c.writeto_mem(self.address, reg, bytes([value & 0xFF]))

    # --- Kalibratie --------------------------------------------------------

    def _read_calibration(self):
        c = bytes(self._read(REG_COEFF1, 23)) + bytes(self._read(REG_COEFF2, 14)) + bytes(self._read(REG_COEFF3, 5))

        # Temperatuur
        self.par_t1 = _u16(c[32], c[31])
        self.par_t2 = _u16(c[1], c[0])
        self.par_t3 = _s8(c[2])

        # Druk
        self.par_p5 = _s16(c[5], c[4])
        self.par_p6 = _s16(c[7], c[6])
        self.par_p7 = _s8(c[8])
        self.par_p8 = _s8(c[9])
        self.par_p1 = _u16(c[11], c[10])
        self.par_p2 = _u16(c[13], c[12])
        self.par_p3 = _s8(c[14])
        self.par_p4 = _s8(c[15])
        self.par_p9 = _s16(c[19], c[18])
        self.par_p10 = _s8(c[20])
        self.par_p11 = _s8(c[21])

        # Luchtvochtigheid (12-bit waarden met teken)
        h5 = (c[23] << 4) | (c[24] >> 4)
        self.par_h5 = h5 - 4096 if h5 > 2047 else h5
        h1 = (c[25] << 4) | (c[24] & 0x0F)
        self.par_h1 = h1 - 4096 if h1 > 2047 else h1
        self.par_h2 = _s8(c[26])
        self.par_h4 = _s8(c[27])
        self.par_h3 = c[28]
        self.par_h6 = c[29]

        # Gas-heater
        self.par_g1 = _s8(c[35])
        self.par_g2 = _s16(c[34], c[33])
        self.par_g3 = _s8(c[36])
        self.res_heat_range = (c[39] & 0x30) >> 4
        self.res_heat_val = _s8(c[37])

    # --- Configuratie ------------------------------------------------------

    def _set_sleep(self):
        for _ in range(10):
            meas = self._read(REG_CTRL_MEAS, 1)[0]
            if meas & 0x03 == SLEEP_MODE:
                return meas
            self._write(REG_CTRL_MEAS, meas & ~0x03)
            time.sleep_ms(10)
        raise OSError("BME690 gaat niet in slaapstand")

    def _configure(self):
        meas = self._set_sleep()

        # Oversampling
        hum = self._read(REG_CTRL_HUM, 1)[0]
        self._write(REG_CTRL_HUM, _set_bits(hum, 0x07, 0, self.os_hum))
        meas = _set_bits(meas, 0xE0, 5, self.os_temp)
        meas = _set_bits(meas, 0x1C, 2, self.os_pres)
        self._write(REG_CTRL_MEAS, meas)
        # IIR-filter uit (heeft geen zin bij losse metingen)
        cfg = self._read(REG_CONFIG, 1)[0]
        self._write(REG_CONFIG, _set_bits(cfg, 0x1C, 2, 0))

        # Heater: profiel 0, aanzetten en gasmeting inschakelen
        self._write(REG_RES_HEAT0, self._calc_res_heat(self.heater_temp))
        self._write(REG_GAS_WAIT0, self._calc_gas_wait(self.heater_ms))
        gas0 = self._read(REG_CTRL_GAS_0, 1)[0]
        self._write(REG_CTRL_GAS_0, _set_bits(gas0, 0x08, 3, 0))  # 0 = heater aan
        gas1 = self._read(REG_CTRL_GAS_1, 1)[0]
        gas1 = _set_bits(gas1, 0x0F, 0, 0)   # nb_conv = profiel 0
        gas1 = _set_bits(gas1, 0x30, 5, 1)   # run_gas aan
        self._write(REG_CTRL_GAS_1, gas1)

    def _calc_res_heat(self, temp):
        temp = min(temp, 400)
        var1 = self.par_g1 / 16.0 + 49.0
        var2 = (self.par_g2 / 32768.0) * 0.0005 + 0.00235
        var3 = self.par_g3 / 1024.0
        var4 = var1 * (1.0 + var2 * temp)
        var5 = var4 + var3 * self.amb_temp
        res = 3.4 * ((var5 * (4 / (4 + self.res_heat_range)) *
                      (1 / (1 + self.res_heat_val * 0.002))) - 25)
        return max(0, min(255, int(res)))

    @staticmethod
    def _calc_gas_wait(dur):
        if dur >= 0xFC0:
            return 0xFF
        factor = 0
        while dur > 0x3F:
            dur //= 4
            factor += 1
        return dur + factor * 64

    def _measure_duration_ms(self):
        cycles = _OS_CYCLES[self.os_temp] + _OS_CYCLES[self.os_pres] + _OS_CYCLES[self.os_hum]
        us = cycles * 1963 + 477 * 4 + 477 * 5 + 1000
        return us // 1000 + 1 + self.heater_ms

    # --- Compensatie (Bosch, floating point) -------------------------------

    def _calc_temperature(self, adc):
        do1 = self.par_t1 << 8
        dtk1 = self.par_t2 / 2 ** 30
        dtk2 = self.par_t3 / 2 ** 48
        cf = adc - do1
        return cf * dtk1 + cf * cf * dtk2

    def _calc_pressure(self, adc, t):
        o = self.par_p1 * 8
        tk10 = self.par_p2 / 2 ** 6
        tk20 = self.par_p3 / 2 ** 8
        tk30 = self.par_p4 / 2 ** 15
        s = (self.par_p5 - 2 ** 14) / 2 ** 20
        tk1s = (self.par_p6 - 2 ** 14) / 2 ** 29
        tk2s = self.par_p7 / 2 ** 32
        tk3s = self.par_p8 / 2 ** 37
        nls = self.par_p9 / 2 ** 48
        tknls = self.par_p10 / 2 ** 48
        nls3 = self.par_p11 / (2.0 ** 35 * 2.0 ** 30)

        tmp1 = o + tk10 * t + tk20 * t * t + tk30 * t * t * t
        tmp2 = adc * (s + tk1s * t + tk2s * t * t + tk3s * t * t * t)
        tmp3 = adc * adc * (nls + tknls * t)
        tmp4 = adc * adc * adc * nls3
        return tmp1 + tmp2 + tmp3 + tmp4  # Pascal

    def _calc_humidity(self, adc, t):
        temp_comp = t * 5120 - 76800
        oh = self.par_h1 * 2 ** 6
        sh = self.par_h5 / 2 ** 16
        tk10h = self.par_h2 / 2 ** 14
        tk1sh = self.par_h4 / 2 ** 26
        tk2sh = self.par_h3 / 2 ** 26
        hlin2 = self.par_h6 / 2 ** 19

        hoff = adc - (oh + tk10h * temp_comp)
        hsens = hoff * sh * (1 + tk1sh * temp_comp + tk1sh * tk2sh * temp_comp * temp_comp)
        hum = hsens * (1 - hlin2 * hsens)
        return min(100.0, max(0.0, hum))

    @staticmethod
    def _calc_gas_resistance(adc, gas_range):
        var1 = 262144 >> gas_range
        var2 = 4096 + (adc - 512) * 3
        return 1000000.0 * var1 / var2  # Ohm

    # --- Meten -------------------------------------------------------------

    def read(self):
        """
        Doet een meting en geeft een dict terug:
          temp  : °C
          hum   : % rH
          press : hPa
          gas   : Ohm (None als de heater nog niet stabiel was)
        """
        # Heater bijstellen op de laatst gemeten temperatuur
        meas = self._set_sleep()
        self._write(REG_RES_HEAT0, self._calc_res_heat(self.heater_temp))

        # Een enkele meting starten (forced mode)
        self._write(REG_CTRL_MEAS, (meas & ~0x03) | FORCED_MODE)
        time.sleep_ms(self._measure_duration_ms())

        for _ in range(10):
            b = self._read(REG_FIELD0, 17)
            if b[0] & 0x80:  # nieuwe data
                break
            time.sleep_ms(10)
        else:
            raise OSError("BME690 geeft geen nieuwe meting")

        adc_pres = (b[2] << 16) | (b[3] << 8) | b[4]
        adc_temp = (b[5] << 16) | (b[6] << 8) | b[7]
        adc_hum = (b[8] << 8) | b[9]
        adc_gas = (b[15] << 2) | (b[16] >> 6)
        gas_range = b[16] & 0x0F
        gas_valid = b[16] & 0x20
        heat_stable = b[16] & 0x10

        temp = self._calc_temperature(adc_temp)
        press = self._calc_pressure(adc_pres, temp)
        hum = self._calc_humidity(adc_hum, temp)
        gas = self._calc_gas_resistance(adc_gas, gas_range) if (gas_valid and heat_stable) else None

        self.amb_temp = int(temp)

        return {
            "temp": round(temp, 2),
            "hum": round(hum, 1),
            "press": round(press / 100, 2),
            "gas": round(gas) if gas is not None else None,
        }
