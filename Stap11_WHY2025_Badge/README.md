# Stap 11: de WHY2025 badge als Thing

Heb je een WHY2025 badge? Daar zitten al twee sensoren op, dus je hoeft niets aan te sluiten:

| Sensor | Meet | Datastreams |
|--------|------|-------------|
| Bosch BME690 | temperatuur, luchtvochtigheid, luchtdruk, gasweerstand | 4 |
| Bosch BMI270 | stand van de badge (0/90/180/270°) | 1 |

In deze stap meld je de badge aan bij de SensorThings API 2.0-server van de workshop en stuur je de metingen ernaartoe. Het idee is hetzelfde als bij de XIAO in [Stap 6](../Stap6_STAPI/README.md) en [Stap 7](../Stap7_Send/README.md).

Server: `https://stapi.delathouwer.me/FROST-Server/v2.0`

## De app: een keer installeren, daarna doet hij alles zelf

In [badgevms_app/frost_bme690](badgevms_app/frost_bme690/main.c) staat een native BadgeVMS-app in C. Na het starten:

1. maakt hij verbinding met de WiFi die je in de instellingen van de badge hebt ingevoerd;
2. meldt hij zich aan bij FROST: hij zoekt de Sensor `BME-690` en een Thing `WHY2025-<MAC-adres>` en maakt ze aan als ze nog niet bestaan, met een Datastream voor temperatuur, luchtvochtigheid, luchtdruk, gasweerstand en de stand van de badge;
3. meet hij elke minuut en post hij de waarden als Observations.

Op het scherm zie je de laatste meetwaarden, de Datastream-id's en wat de app doet. Afsluiten doe je met ESC. Dezelfde meldingen verschijnen ook op de seriële poort (USB).

> De BMI270 levert in BadgeVMS alleen de stand van de badge, geen versnelling. Daarom is er een Datastream "Orientation DS" (ObservedProperty Angle) in plaats van drie versnellings-Datastreams.

### App downloaden

De app wordt automatisch gebouwd door GitHub Actions (workflow *Build WHY2025 badge app*). Open op GitHub het tabblad **Actions**, kies de laatste geslaagde run en download het artifact **frost_bme690-sdcard**. Daarin zit de map `BADGEVMS`.

Zelf bouwen kan ook, met ESP-IDF 5.5 en de [BadgeVMS-firmware](https://gitlab.com/why2025/team-badge/firmware). Kijk in [build-badge-app.yml](../.github/workflows/build-badge-app.yml) hoe dat gaat.

### Installeren via een microSD-kaart

1. Formatteer een microSD-kaart als FAT32.
2. Pak het artifact uit en kopieer de map `BADGEVMS` naar de kaart. Je krijgt dan:
   ```
   BADGEVMS/APPS/ogc_sensorthingapi_2_0_sensor.json
   BADGEVMS/APPS/ogc_sensorthingapi_2_0_sensor/frost_bme690.elf
   ```
3. Steek de kaart in de badge en herstart hem. De app staat nu in het menu als **FROST BME690**.
4. Controleer dat WiFi is ingesteld in de instellingen van de badge, en start de app.

### Installeren via USB (complete firmware)

Geen microSD-kaart? Dan kun je ook een complete BadgeVMS-firmware flashen waar de app al in zit. Dit is de nieuwste BadgeVMS uit de `main`-branch. Die is nieuwer dan wat de web-flasher installeert (badgevms-v12), en alleen in deze versie zit de driver voor de BME690. Er zitten twee apps extra in:

- **FROST BME690**: deze app;
- **App Manager** (van BadgeHub): daarmee installeer en verwijder je later apps via WiFi.

Download het artifact **badgevms-frost-firmware** uit dezelfde Actions-run en pak het uit. Sluit de badge met USB aan en zoek de COM-poort op met `python -m serial.tools.list_ports`. Daarna, in de uitgepakte map:

```
python -m pip install esptool
cd parts
python -m esptool --chip esp32p4 -p COM5 -b 460800 write_flash "@flash_args"
```

Vervang `COM5` door jouw poort. Na het flashen herstart de badge vanzelf.

> **Wat er verloren gaat:** de interne opslag van de badge wordt opnieuw geschreven, net als bij de web-flasher. Apps die je zelf in de interne opslag had gezet, verdwijnen. De standaard-apps haalt de badge zelf weer op via de updater. Je WiFi-instellingen blijven bewaard, want die staan in een aparte partitie die met de losse delen niet wordt aangeraakt.

Liever zonder Python? Open dan [esptool-js](https://espressif.github.io/esptool-js/) in Chrome of Edge, klik op **Connect** en kies de badge. Zet bij *Flash Address* `0x0`, kies het bestand `badgevms-frost.bin` en klik op **Program**. Dit samengevoegde bestand wist wel je WiFi-instellingen, dus die moet je daarna opnieuw instellen.

### Werkt het niet?

- **"BME690 NIET gevonden"** of de app start niet: je badge draait een BadgeVMS-versie zonder BME690-driver. Ook badgevms-v12 van de web-flasher heeft die driver niet. Flash de firmware uit *Installeren via USB* hierboven.
- **"WiFi: geen verbinding"**: stel het netwerk in via de instellingen van de badge.
- **"Aanmelden mislukt"**: kan de badge de server bereiken? Op de seriële poort zie je de foutmelding van curl.
- **Meekijken op de seriële poort**: met bijvoorbeeld `python -m serial.tools.miniterm COM5 115200` (na `pip install pyserial`).

## Alternatief: MicroPython

> **Let op:** de MicroPython-app die op BadgeVMS draait, heeft (nog) geen `machine.I2C`, `network` of `requests`. Met de scripts hieronder kun je de sensoren dan niet uitlezen. Gebruik in dat geval de app hierboven. De scripts zijn bedoeld voor een MicroPython-versie die deze modules wel heeft.

### 1. MicroPython op de badge

Zet MicroPython op je badge. Gebruik daarvoor de [MicroPython-port voor de WHY2025 badge](https://codeberg.org/Peetz0r/micropython-why2025-badge). Kopieer daarna `main.py`, `sensors.py` en `bme690.py` naar de badge, bijvoorbeeld met `mpremote` of Thonny:

```
mpremote cp main.py sensors.py bme690.py :
```

Vul in `main.py` je WiFi-naam en -wachtwoord in en start de badge opnieuw. Op de seriële console zie je het **MAC-adres** van de badge. Dat heb je zo nodig.

### 2. Thing aanmaken met Bruno

Open in Bruno de collectie uit Stap 6 en kies de omgeving `IotWorkshop`. In de map **ODATA v2 > Sensing > WHY2025 Badge** staan vier requests. Voer ze op volgorde uit:

1. **new Sensor BME-690**: maakt de sensor aan en onthoudt het id in `bme690SensorId`.
2. **new Sensor BMI-270**: idem, in `bmi270SensorId`.
3. **new Thing WHY2025 badge**: vervang eerst `"name"` door het MAC-adres van je badge en pas eventueel de locatie aan. Deze request maakt het Thing met 7 Datastreams aan.
4. **Datastreams of WHY2025 badge**: toont de Datastream-id's.

> Heeft iemand anders de BME-690 en BMI-270 al aangemaakt? Dan hoef je dat niet nog een keer te doen. Zoek de id's op met `GET {{Endpoint}}/Sensors` en zet ze in request 3 in plaats van `{{bme690SensorId}}` en `{{bmi270SensorId}}`.

### 3. Datastream-id's invullen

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

### 4. De sensoren

**BME690**: `bme690.py` is een MicroPython-driver voor de BME690, omgezet uit de officiële [Bosch BME690 SensorAPI](https://github.com/boschsensortec/BME690_SensorAPI). Hij zoekt de sensor zelf op adres 0x76 of 0x77 en doet bij elke `read()` één meting van temperatuur (°C), luchtvochtigheid (% rH), luchtdruk (hPa) en gasweerstand (Ohm). Zolang de gas-heater nog niet stabiel is, is de gaswaarde `None` en wordt hij niet verstuurd.

Wordt de BME690 niet gevonden? Kijk dan met `sensors.scan_i2c()` welke adressen er op de bus zitten. Staat 0x76 of 0x77 er niet bij, vul dan in `sensors.py` bij `I2C_ID`, `SDA_PIN` en `SCL_PIN` de interne I2C-bus van de badge in. Die vind je in het [schema van de badge](https://github.com/badgeteam/why2025-hardware). Wil je eerst alleen WiFi en de server testen, zet dan `USE_DUMMY_ENVIRONMENT = True`.

> De gasweerstand is een ruwe waarde: hoe lager, hoe meer vluchtige stoffen (VOC's) in de lucht. Na het aanzetten heeft de sensor een tijdje nodig om stabiel te worden.

**BMI270**: de versnellingssensor stuurt nog **dummywaarden** (`USE_DUMMY_MOTION = True`), net als `Dummy.h` in Stap 7. Vul `read_motion()` zelf in. Hoe je de BMI270 uitleest, wordt uitgelegd in de WHY2025-talk [Getting Started: Reading Bosch Sensor Data on the Badge with MicroPython](https://media.ccc.de/v/why2025-280-getting-started-reading-bosch-sensor-data-on-the-badge-with-micropython).

### Problemen?

- **Fout bij versturen**: controleer of de badge met WiFi verbonden is en of `SERVICE` klopt. Werkt HTTPS niet, kijk dan of je firmware de module `ssl` heeft.
- **`400 Bad Request`**: het Datastream-id bestaat niet. Controleer het met request 4.
- **Geen `requests`-module**: `main.py` probeert automatisch `urequests`. Ontbreken ze allebei, installeer er dan een met `mpremote mip install requests`.
