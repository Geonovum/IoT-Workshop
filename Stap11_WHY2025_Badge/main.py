# IoT Workshop - Stap 11: WHY2025 badge -> SensorThings API 2.0 (FROST)
#
# - Verbindt met WiFi
# - Leest de BME690 en BMI270 van de badge uit (zie sensors.py)
# - Stuurt elke meting als Observation naar de FROST-server van de workshop

import network
import time

try:
    import requests
except ImportError:
    import urequests as requests

import sensors

# --- Instellingen ----------------------------------------------------------

WIFI_SSID = "jouw-wifi"
WIFI_PASS = "jouw-wachtwoord"

SERVICE = "https://stapi.delathouwer.me/FROST-Server/v2.0"

# Datastream-id's van jouw badge. Die krijg je met Bruno:
# ODATA v2 > Sensing > WHY2025 Badge > "4 Datastreams of WHY2025 badge"
# Laat een id op None staan om die meting niet te versturen.
DATASTREAMS = {
    "temp": None,   # Air Temperature DS
    "hum": None,    # Rel. Humidity DS
    "press": None,  # Pressure DS
    "gas": None,    # Gas Resistance DS
    "ax": None,     # Acceleration X DS
    "ay": None,     # Acceleration Y DS
    "az": None,     # Acceleration Z DS
}

INTERVAL_S = 60  # om de hoeveel seconden meten en versturen

# ---------------------------------------------------------------------------


def connect_wifi():
    wlan = network.WLAN(network.STA_IF)
    wlan.active(True)
    mac = ":".join("{:02X}".format(b) for b in wlan.config("mac"))
    print("[WiFi] MAC-adres (gebruik dit als naam van je Thing):", mac)

    if not wlan.isconnected():
        print("[WiFi] verbinden met", WIFI_SSID, end="")
        wlan.connect(WIFI_SSID, WIFI_PASS)
        while not wlan.isconnected():
            print(".", end="")
            time.sleep(0.5)
        print()
    print("[WiFi] verbonden, IP:", wlan.ifconfig()[0])
    return wlan


def transmit_value(value, datastream_id):
    url = "{}/Datastreams({})/Observations".format(SERVICE, datastream_id)
    try:
        r = requests.post(url, json={"result": value})
        # 201 Created = gelukt
        print("[HTTP] POST {} result={} -> {}".format(url, value, r.status_code))
        r.close()
    except Exception as e:
        print("[HTTP] fout bij versturen:", e)


def main():
    wlan = connect_wifi()

    if all(v is None for v in DATASTREAMS.values()):
        print("[SYS ] Vul eerst DATASTREAMS in main.py in!")
        return

    while True:
        if not wlan.isconnected():
            wlan = connect_wifi()

        values = {}
        values.update(sensors.read_environment())
        values.update(sensors.read_motion())

        for key, value in values.items():
            ds_id = DATASTREAMS.get(key)
            if ds_id is not None and value is not None:
                transmit_value(value, ds_id)

        time.sleep(INTERVAL_S)


main()
