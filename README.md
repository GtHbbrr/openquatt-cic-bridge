# OpenQuatt CiC Bridge (Standalone — Zonder Home Assistant of MQTT)

ESP32 + RS485 bridge waarmee een **OpenQuatt Heatpump Controller Q-edition** lokaal communiceert met de originele **Quatt CiC** en de **Quatt-app**, **zonder Home Assistant of MQTT**.

---

## 1. Welke variant past bij jouw installatie?

| Variant | Map | Geschikt voor | OpenQuatt-vereiste | Wat werkt er? |
| :--- | :--- | :--- | :--- | :--- |
| **A. Tweerichtings UDP Bridge** *(volledige CiC-compatibiliteit)* | `udp-v1-bridge/` | **Quatt V1** *(flowsensor, OT-thermostaat & aanvoer op CiC)* én **V1.5 / V2** *(OT-thermostaat op CiC)* — **Single & Duo** | OpenQuatt met **CiC-data communicatie** ([PR #1170](https://github.com) op `OpenQuatt:main`, of de Dev Build van `GtHbbrr/OpenQuatt`) | **Tweerichtingsverkeer:** stuurt warmtepompgegevens naar de CiC (Quatt-app) én haalt **V1-flow**, **kamertemperatuur/setpoint**, **warmtetoestemming** en **aanvoertemperatuur** op uit de CiC zonder HA. |
| **B. Eenrichtings HTTP Bridge** *(plug-and-play op standaard release)* | `http-bridge/` | **Quatt V1.5, V2 & Duo** waarbij thermostaat/aanvoer al direct op OpenQuatt zitten | **Officiële release (`v0.69.0+`)** zonder aanpassingen | **Eenrichtingsverkeer (`OpenQuatt → CiC`):** toont warmtepompgegevens in de Quatt-app. Eén firmware voor **Single én Duo** met instelpagina op `http://cic-bridge.local`. |

---

## 2. Hardware & Aansluiting (ESP32 + RS485)

Sluit een standaard RS485-transceiver (bijv. MAX485 / auto-direction module) aan op de ESP32:

| ESP32 pin | RS485 module | Functie |
| :--- | :--- | :--- |
| `GPIO33` | `DI` | UART TX |
| `GPIO32` | `RO` | UART RX |
| `GPIO21` | `DE` + `RE` *(doorverbonden)* | Flow control (zend/ontvangst) |
| `3V3` / `5V` & `GND` | `VCC` & `GND` | Voeding |
| — | `A` & `B` | RS485-bus van de Quatt CiC (`19200 baud, 8E1`) |

*(Andere pinnen nodig? Pas ze bovenaan onder `substitutions:` in de YAML aan.)*

---

## 3. Installatie per variant

### Variant A: Tweerichtings UDP Bridge (`udp-v1-bridge/`) — Single & Duo
1. **OpenQuatt voorbereiden:**
   * Zodra [PR #1170](https://github.com) is gemerged in `OpenQuatt:main` (of via de test-`.bin` uit `GtHbbrr/OpenQuatt` branch `feature/local-udp-telemetry` onder **Instellingen → Systeem → Updates → Handmatige update**), staat in OpenQuatt de schakelaar **CiC-data communicatie** beschikbaar.
2. **ESP32 flashen:**
   * Kies `openquatt-cic-bridge-UDP.yaml` (**Single**) of `openquatt-cic-bridge-UDP-DUO.yaml` (**Duo**).
   * Vul onder `substitutions:` bij `cic_ip:` het vaste IP-adres van jouw Quatt CiC in (bijv. `"192.168.178.109"`).
   * Compileer en flash de ESP32 via ESPHome (zorg dat `wifi_ssid` en `wifi_password` in je `secrets.yaml` staan).
3. **Inschakelen in OpenQuatt (`http://openquatt.local`):**
   * Ga naar **Instellingen → Integraties → CiC-data communicatie** en zet **CiC-data communicatie inschakelen** op **Aan**.
   * **Aanvoertemperatuur** komt binnen via **HA-invoer**, **thermostaatwaarden** via **API-invoer**, en de **V1-flow (`qc.flowRateFiltered`)** wordt direct overgenomen door **Controller-flowmeter** (`Auto / Lokaal`).

### Variant B: Eenrichtings HTTP Bridge (`http-bridge/`) — Standaard `v0.69.0+`
1. Kopieer zowel **`openquatt-cic-bridge.yaml`** als **`oq_cic_bridge.h`** naar je ESPHome-map (zie `secrets.example.yaml` voor Wi-Fi).
2. Flash de ESP32 via ESPHome.
3. Open **`http://cic-bridge.local`** in je browser (standaard inlog: `admin` / `changeme`):
   * Controleer **OpenQuatt-adres** (standaard `openquatt.local` of het IP-adres van je Q-controller).
   * Kies bij **Opstelling** voor **`Single`** of **`Duo`**.
   * Controleer onder **Status HP1** (en **Status HP2** bij Duo) of de verbinding op `OK` staat.

---

## 4. Oude versie (Home Assistant / MQTT)
De eerdere YAML-bestanden die gebruikmaken van Home Assistant en MQTT staan ter referentie in `legacy-ha-mqtt/`.
