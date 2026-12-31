# OpenQuatt CiC Bridge (Standalone — Zonder Home Assistant of MQTT)

ESP32 + RS485 bridge waarmee een **OpenQuatt Heatpump Controller Q-edition** lokaal communiceert met de originele **Quatt CiC** en de **Quatt-app**, **zonder Home Assistant of MQTT**.

---

## Kies jouw opstelling

| Variant | Map | Geschikt voor | Vereiste OpenQuatt-versie | Kenmerken |
| :--- | :--- | :--- | :--- | :--- |
| **1. Universele HTTP Bridge** *(aanbevolen)* | `http-bridge/` | **Quatt V1.5, V2 & Duo** | **Standaard release (`v0.69.0+`)** | Eén firmware voor **Single én Duo** (instelbaar via `http://cic-bridge.local`), geen wijzigingen aan OpenQuatt nodig. |
| **2. V1 Tweerichtings UDP Bridge** | `udp-v1-bridge/` | **Quatt V1 Single & Duo** *(met flowsensor & OT-thermostaat op de CiC)* | OpenQuatt met *CiC-data communicatie* *(PR naar `OpenQuatt:main` in voorbereiding; nu al beschikbaar via `GtHbbrr/OpenQuatt`)* | Tweerichtingsverkeer: stuurt ODU-data naar de CiC én haalt **V1-flow**, **thermostaat** en **aanvoertemperatuur** op uit de CiC zonder HA. |

---

## Hardware & Aansluiting (ESP32 + MAX485 / RS485)

Sluit de RS485-transceiver aan op de ESP32 (standaard in `substitutions:`):
* **TX (`GPIO33`)** → `DI`
* **RX (`GPIO32`)** → `RO`
* **Flow control (`GPIO21`)** → `DE` + `RE` (doorverbonden)
* **RS485 A / B** → CiC RS485-poort (`19200 baud, 8E1`)

---

## Installatie & Gebruik

### Route 1: Universele HTTP Bridge (`http-bridge/`)
1. Kopieer zowel **`openquatt-cic-bridge.yaml`** als **`oq_cic_bridge.h`** naar je ESPHome-map (en zorg dat `wifi_ssid` en `wifi_password` in je `secrets.yaml` staan, zie `secrets.example.yaml`).
2. Compileer en flash de ESP32 via ESPHome.
3. Open **`http://cic-bridge.local`** in je browser (standaard inlog: `admin` / `changeme`):
   * Stel **OpenQuatt-adres** in (standaard `openquatt.local` of het IP-adres van je Q-controller).
   * Kies bij **Opstelling** voor **`Single`** of **`Duo`**.
   * Controleer **Status HP1** (en **Status HP2** bij Duo).

### Route 2: V1 Tweerichtings UDP Bridge (`udp-v1-bridge/`)
1. Kies `openquatt-cic-bridge-UDP.yaml` (**Single**) of `openquatt-cic-bridge-UDP-DUO.yaml` (**Duo**) en vul onder `substitutions:` bij `cic_ip:` het IP-adres van jouw CiC in (bijv. `"192.168.178.109"`).
2. Flash de ESP32 via ESPHome.
3. Zet in OpenQuatt onder **Instellingen → Integraties** de schakelaar **CiC-data communicatie** op **Aan**.
   * **Aanvoertemperatuur** komt binnen via **HA-invoer**.
   * **Kamertemperatuur**, **Kamer setpoint** en **Warmtetoestemming** komen binnen via **API-invoer**.
   * **V1-flow (`qc.flowRateFiltered`)** wordt direct overgenomen door **Controller-flowmeter** (`Auto / Lokaal`).

---

## Oude versie (Home Assistant / MQTT)
De eerdere YAML-bestanden voor gebruik met Home Assistant en MQTT staan ter referentie in `legacy-ha-mqtt/`.
