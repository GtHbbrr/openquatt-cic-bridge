# OpenQuatt CiC Bridge (ESP32 + RS485)

Vanaf **OpenQuatt v0.67.0** is de ingebouwde CiC-koppeling via poort **M2** op de Heatpump Controller Q verwijderd. Met deze ESPHome-configuratie kun je **iedere ESP32 in combinatie met een RS485-module** (zoals een ESP32 + MAX485/SP3485, een Waveshare RS485-bordje, of een oudere Electropaultje Heatpump Listener) inzetten als zelfstandige **CiC-bridge**, zodat je originele Quatt CiC en de Quatt-app blijven werken terwijl je op de nieuwste OpenQuatt-firmware (`v0.67` / `v0.68+`) draait.

## Hoe het werkt
1. **OpenQuatt Controller (v0.67+):** Stuurt de Quatt ODU aan via M1 en stuurt alle ODU-sensoren naar Home Assistant.
2. **ESP32 + RS485 (ESPHome):** Leest de `openquatt_hp1_...` sensoren uit Home Assistant en biedt deze via RS485 aan als Modbus-slave (`address: 1`, `19200 baud`, `8E1`) voor de OEM Quatt CiC.

## Hardware & Bedrading
- **UART-instellingen (`19200 baud`, `8E1`):**
  - De meegeleverde YAML (`openquatt-cic-bridge.yaml`) is direct klaar voor een **Electropaultje Heatpump Listener v3.0** (`rx_pin: GPIO32` met pull-up, `tx_pin: GPIO33`, `flow_control_pin: GPIO21` onder `uart:`).
  - Gebruik je een ander ESP32-bordje? Pas dan onder `esp32:` en `uart:` het `board:`-type en jouw `tx_pin` / `rx_pin` aan.
  - Gebruik je een RS485-module met **automatische richtingsschakeling** (auto-direction, zonder DE/RE-pin), verwijder dan de regel `flow_control_pin: GPIO21`.
- **Aansluiting CiC:** Sluit de 2-aderige RS485-kabel van de USB-naar-RS485-adapter op de CiC aan op de **A**- en **B**-klemmen van je RS485-module.
  > **Let op (polariteit):** A en B zitten op sommige RS485-modules omgekeerd ten opzichte van poort M2 op de OpenQuatt Q-controller. Ontvangt de CiC geen data? Wissel dan A en B om.

## Installatie in Home Assistant (ESPHome Builder)
1. Maak een nieuw apparaat aan in **ESPHome Builder** en plak de inhoud van `openquatt-cic-bridge.yaml`.
2. Controleer bovenaan of `ha_entity_prefix` overeenkomt met jouw OpenQuatt-entiteiten in Home Assistant (standaard `openquatt`).
3. Installeer de firmware op de ESP32.
4. Ga in Home Assistant naar **Instellingen -> Apparaten & diensten -> ESPHome** en configureer de nieuwe bridge zodat deze toegang heeft tot de Home Assistant-entiteiten.

## Belangrijke aandachtspunten
- **Single vs. Duo:** De meegeleverde YAML is geconfigureerd voor een **Single Quatt** (`hp1`). Voor een **Duo**-opstelling kan het `hp2`-blok (`address: 2`) uit de oorspronkelijke OpenQuatt `cic-bridge` configuratie (commit `383953f`) worden toegevoegd.
- **Waterflow op een Quatt V1 (pulsdraad van de flowmeter):** Bij een Quatt V1 is de fysieke flowmeter onder de cv-ketel standaard aangesloten op de OEM CiC. De CiC blijft voor zijn flowweergave (ook in de Quatt-app) altijd naar die eigen pulsingang kijken en haalt de flow **niet** uit de Modbus-verbinding met de buitenunit. Laat de pulsdraad van de flowmeter dus op de CiC aangesloten als je daar flow wilt blijven zien (en gebruik in OpenQuatt een opgeslagen flow-ijklijn of proxy-flow).
