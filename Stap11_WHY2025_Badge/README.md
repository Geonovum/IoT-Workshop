# Stap 11: de WHY2025 badge als Thing

Heb je een WHY2025 badge? Daar zitten al twee sensoren op, dus je hoeft niets aan te sluiten:

| Sensor | Meet | Datastreams |
|--------|------|-------------|
| Bosch BME690 | temperatuur, luchtvochtigheid, luchtdruk, gasweerstand | 4 |
| Bosch BMI270 | versnelling (en gyroscoop) | 3 (X, Y, Z) |

In deze stap meld je de badge aan bij de SensorThings API 2.0-server van de workshop en stuur je de metingen ernaartoe. Het werkt net als bij de XIAO in [Stap 6](../Stap6_STAPI/README.md) en [Stap 7](../Stap7_Send/README.md). Het verschil: we programmeren de badge in **MicroPython** in plaats van met de Arduino IDE.

Server: `https://stapi.delathouwer.me/FROST-Server/v2.0`

## 1. MicroPython op de badge

Zet MicroPython op je badge. Gebruik daarvoor de [MicroPython-port voor de WHY2025 badge](https://codeberg.org/Peetz0r/micropython-why2025-badge). Kopieer daarna `main.py`, `sensors.py` en `bme690.py` naar de badge, bijvoorbeeld met `mpremote` of Thonny:

```
mpremote cp main.py sensors.py bme690.py :
```

Vul in `main.py` je WiFi-naam en -wachtwoord in en start de badge opnieuw. Op de seriële console zie je het **MAC-adres** van de badge. Dat heb je zo nodig.

## 2. Thing aanmaken met Bruno

Open in Bruno de collectie uit Stap 6 en kies de omgeving `IotWorkshop`. In de map **ODATA v2 > Sensing > WHY2025 Badge** staan vier requests. Voer ze op volgorde uit:

1. **new Sensor BME-690**: maakt de sensor aan en onthoudt het id in `bme690SensorId`.
2. **new Sensor BMI-270**: idem, in `bmi270SensorId`.
3. **new Thing WHY2025 badge**: vervang eerst `"name"` door het MAC-adres van je badge en pas eventueel de locatie aan. Deze request maakt het Thing met 7 Datastreams aan.
4. **Datastreams of WHY2025 badge**: toont de Datastream-id's.

> Heeft iemand anders de BME-690 en BMI-270 al aangemaakt? Dan hoef je dat niet nog een keer te doen. Zoek de id's op met `GET {{Endpoint}}/Sensors` en zet ze in request 3 in plaats van `{{bme690SensorId}}` en `{{bmi270SensorId}}`.

## 3. Datastream-id's invullen

Zet de id's uit request 4 in `DATASTREAMS` in `main.py`:

```python
DATASTREAMS = {
    "temp": 101,   # Air Temperature DS
    "hum": 102,    # Rel. Humidity DS
    ...
}
```

Kopieer `main.py` opnieuw naar de badge. In de console zie je nu regels zoals:

```
[HTTP] POST https://stapi.delathouwer.me/FROST-Server/v2.0/Datastreams(101)/Observations result=21.3 -> 201
```

`201` betekent dat de meting is opgeslagen. Controleer het in Bruno met `GET {{Endpoint}}/Datastreams(101)/Observations`.

## 4. De sensoren

**BME690**: `bme690.py` is een MicroPython-driver voor de BME690, omgezet uit de officiële [Bosch BME690 SensorAPI](https://github.com/boschsensortec/BME690_SensorAPI). Hij zoekt de sensor zelf op adres 0x76 of 0x77 en doet bij elke `read()` één meting van temperatuur (°C), luchtvochtigheid (% rH), luchtdruk (hPa) en gasweerstand (Ohm). Zolang de gas-heater nog niet stabiel is, is de gaswaarde `None` en wordt hij niet verstuurd.

Wordt de BME690 niet gevonden? Kijk dan met `sensors.scan_i2c()` welke adressen er op de bus zitten. Staat 0x76 of 0x77 er niet bij, vul dan in `sensors.py` bij `I2C_ID`, `SDA_PIN` en `SCL_PIN` de interne I2C-bus van de badge in. Die vind je in het [schema van de badge](https://github.com/badgeteam/why2025-hardware). Wil je eerst alleen WiFi en de server testen, zet dan `USE_DUMMY_ENVIRONMENT = True`.

> De gasweerstand is een ruwe waarde: hoe lager, hoe meer vluchtige stoffen (VOC's) in de lucht. Na het aanzetten heeft de sensor een tijdje nodig om stabiel te worden.

**BMI270**: de versnellingssensor stuurt nog **dummywaarden** (`USE_DUMMY_MOTION = True`), net als `Dummy.h` in Stap 7. Vul `read_motion()` zelf in. Hoe je de BMI270 uitleest, wordt uitgelegd in de WHY2025-talk [Getting Started: Reading Bosch Sensor Data on the Badge with MicroPython](https://media.ccc.de/v/why2025-280-getting-started-reading-bosch-sensor-data-on-the-badge-with-micropython).

## Problemen?

- **Fout bij versturen**: controleer of de badge met WiFi verbonden is en of `SERVICE` klopt. Werkt HTTPS niet, kijk dan of je firmware de module `ssl` heeft.
- **`400 Bad Request`**: het Datastream-id bestaat niet. Controleer het met request 4.
- **Geen `requests`-module**: `main.py` probeert automatisch `urequests`. Ontbreken ze allebei, installeer er dan een met `mpremote mip install requests`.
