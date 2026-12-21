# ESP-12E IR Music Alarm (GitHub Pages + MQTT)

Live IoT dashboard hosted on **GitHub Pages** that monitors an **IR obstacle sensor** and controls **music playback** on an **ESP-12E (NodeMCU ESP8266)** from anywhere over the internet.

**Live Dashboard:** https://thirulingeshwar.github.io/esp12e-ir-music/

## How It Connects

```text
IR Sensor -> ESP-12E (TCP MQTT :1883) <-> EMQX Broker (broker.emqx.io) <-> GitHub Pages Dashboard (WSS :8084)
```

Because GitHub Pages serves over HTTPS, the dashboard connects using encrypted WebSockets (`wss://broker.emqx.io:8084/mqtt`), avoiding browser mixed-content blocks.

## Wiring

| Component | Pin | ESP-12E Pin |
| :--- | :--- | :--- |
| IR Sensor | `OUT` | `D2` (`GPIO4`) |
| IR Sensor | `GND` | `G` (`GND`) |
| IR Sensor | `VCC` | `3V` (3.3V) |
| Passive Buzzer | `(+)` | `D1` (`GPIO5`) |
| Passive Buzzer | `(-)` | `G` (`GND`) |

> **Important:** Use a **passive buzzer** (or small speaker module) to play musical notes. An active buzzer only produces a single fixed tone.

## ESP-12E Setup (Arduino IDE)

1. Open `esp12e_ir_music/esp12e_ir_music.ino` in Arduino IDE.
2. Select Board: **NodeMCU 1.0 (ESP-12E Module)**.
3. Install Library: **PubSubClient** by Nick O'Leary (via Library Manager).
4. Set your 2.4 GHz Wi-Fi credentials in the sketch:
   ```cpp
   const char* WIFI_SSID = "YOUR_WIFI_NAME";
   const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";
   ```
5. Upload the sketch and open **Serial Monitor** at `115200` baud.
6. Confirm you hear the **3-note startup chime** and see `connected!` for MQTT.
7. Open the GitHub Pages dashboard — it should show **Broker: Connected** and **Device: Online**.

## MQTT Topics

Default `TOPIC_ID`: `ir-music-94a7c2e1`

- Status (retained JSON): `esp12e/ir-music-94a7c2e1/status`
- Presence (LWT retained): `esp12e/ir-music-94a7c2e1/online` (`online` / `offline`)
- Commands: `esp12e/ir-music-94a7c2e1/cmd` (`auto`, `on`, `off`, `reset`)

> **Privacy note:** `broker.emqx.io` is a free public broker with no authentication. Change `TOPIC_ID` in `esp12e_ir_music.ino` to your own random string and enter the same ID under **Device Topic Settings** on the dashboard. For production security, switch to a private MQTT broker (e.g., HiveMQ Cloud).

## Quick Troubleshooting

- **No startup chime on boot:** Check buzzer polarity (`+` to `D1`, `-` to `G`) and confirm board is `NodeMCU 1.0 (ESP-12E Module)`.
- **Flat beep instead of melody:** Swap the active buzzer for a **passive buzzer**.
- **Sensor triggers backwards:** Watch `Raw Pin (D2)` in the dashboard or Serial Monitor. If it shows `HIGH` when detecting an object, change `IR_DETECT_LEVEL` from `LOW` to `HIGH`.
- **Device stuck offline:** Verify the Wi-Fi is 2.4 GHz (ESP-12E does not support 5 GHz) and that `TOPIC_ID` matches the dashboard setting.
