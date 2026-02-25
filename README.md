# ESP32-H2 Zigbee Water Meter v2.0 - Arduino

Compteur d'eau Zigbee **natif** pour ESP32-H2-ZERO Waveshare.

## ✨ Nouveautés v2.0

- **Vrai cluster Metering (0x0702)** → Apparaît comme compteur d'eau natif dans HA !
- **Facteur K configurable via Zigbee** → Plus besoin de port série !
- **4 décimales** sur le compteur (0.0001 m³ = 0.1 L)

## 📦 Entités dans Home Assistant (ZHA)

| Entité | Type | Description |
|--------|------|-------------|
| **Summation Delivered** | sensor | Compteur en m³ (4 décimales) |
| **Instantaneous Demand** | sensor | Débit en m³/h |
| **Light** | light | Relais coupure eau (ON/OFF) |
| **Analog Output** | number | Facteur K (pulses/litre) - configurable ! |
| **Analog Input** | sensor | Facteur K actuel (lecture) |

> Note: Le relais utilise un endpoint "Light" car en Zigbee, `Switch` = émetteur de commandes, `Light` = récepteur de commandes ON/OFF.

## 📁 Fichiers du projet

```
esp32h2_water_meter_arduino/
├── esp32h2_water_meter_arduino.ino   # Sketch principal
├── ZigbeeWaterMeter.h                # Classe custom (header)
├── ZigbeeWaterMeter.cpp              # Classe custom (implémentation)
└── README.md                         # Ce fichier
```

> **Important** : Les 3 fichiers `.ino`, `.h` et `.cpp` doivent être dans le même dossier !

## 🔌 Câblage

```
ESP32-H2-ZERO          Composant
─────────────          ─────────
GPIO4  ────────────►   Capteur débit (signal)
GPIO5  ────────────►   Relais (IN)
GPIO8  ────────────►   LED RGB (intégrée)
3.3V   ────────────►   VCC
GND    ────────────►   GND
```

## ⚙️ Configuration Arduino IDE

**OBLIGATOIRE** - sinon ça ne compilera pas !

| Paramètre | Valeur |
|-----------|--------|
| Board | `ESP32-H2 Dev Module` |
| **Zigbee Mode** | `Zigbee ED (end device)` ⚠️ |
| Partition Scheme | `Zigbee 4MB with spiffs` |
| Flash Size | `4MB` |

## 📥 Installation

1. **Installer Arduino ESP32** (version 3.0.0 minimum)
   ```
   URL: https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```

2. **Copier les 3 fichiers** dans un dossier `esp32h2_water_meter_arduino`

3. **Ouvrir le .ino** dans Arduino IDE

4. **Configurer** les paramètres ci-dessus

5. **Compiler et téléverser**

## 🏠 Appairage ZHA

1. **Paramètres → Appareils et services → ZHA**
2. Cliquer **Ajouter un appareil**
3. LED pulse bleu = prêt
4. LED flash vert = connecté !

Le device apparaîtra avec :
- Un capteur de consommation d'eau (m³)
- Un capteur de débit (m³/h)
- Un switch pour le relais
- Un nombre pour configurer K

## ⚡ Configurer K depuis Home Assistant

1. Trouver l'entité `number.xxxxx_analog_output`
2. Entrer la valeur de K (ex: 660 pour 660 pulses/litre)
3. La valeur est sauvegardée automatiquement !

## 🔧 Commandes série (debug)

Port série à 115200 baud :

```
status       → Affiche l'état complet
reset        → Remet le compteur à 0
set 123.456  → Règle le compteur à 123.456 m³
k 660        → Règle K à 660 pulses/L
relay on     → Active le relais
relay off    → Désactive le relais
factory      → Reset Zigbee
```

## 💡 Comportement LED

| LED | Signification |
|-----|---------------|
| 💙 Pulse bleu | En attente d'appairage |
| 💙 Flash bleu (5s) | Connecté |
| ❤️ Flash rouge | Impulsion détectée |
| ⚪ Clignotement blanc | Identify |
| 🟡 Jaune | Factory reset (BOOT 5s) |

## 📐 Calibration

1. Noter le compteur actuel
2. Faire passer **exactement 10 litres**
3. `K = impulsions comptées / 10`
4. Entrer K via Home Assistant ou `k 660` en série

## ❓ Dépannage

| Problème | Solution |
|----------|----------|
| Erreur `Zigbee mode not selected` | Tools → Zigbee mode → `Zigbee ED` |
| Upload échoue | Maintenir BOOT, appuyer RESET |
| Compteur pas reconnu comme eau | ZHA le reconnaît via cluster 0x0702 |
| K ne se sauvegarde pas | Vérifier version Arduino ESP32 ≥ 3.0 |

## 🔗 Comment ça marche

Le projet utilise le **cluster Zigbee Metering (0x0702)** qui est le standard pour les compteurs d'énergie/eau/gaz. Home Assistant ZHA reconnaît automatiquement ce cluster et crée les bonnes entités.

Attributs utilisés :
- `CurrentSummationDelivered` (0x0000) : compteur total
- `InstantaneousDemand` (0x0400) : débit instantané
- `UnitOfMeasure` (0x0300) : m³
- `MeteringDeviceType` (0x0306) : Water (0x02)

## 📜 Licence

MIT - Fais-en ce que tu veux !
