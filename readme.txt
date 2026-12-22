# AI-in-esp32

Self-hosted web chat UI running directly on an **ESP32**. On boot, it connects to local Wi-Fi, serves a responsive dark-mode chat interface over the LAN, and proxies prompts to the **Google Gemini API** — keeping API credentials off the browser.

![ESP32 Gemini Chat UI](assets/demo.png)

## Features
- **Auto Wi-Fi Connect:** Connects automatically on boot and prints the assigned DHCP IP address (e.g., `192.168.1.11`) to Serial.
- **Onboard Web Server:** Serves a lightweight single-page chat UI directly from the ESP32 with no external hosting needed.
- **Gemini API Proxy:** Sends prompts from the ESP32 over HTTPS so the API key is never exposed in client-side JavaScript.
- **Serial Monitor Sync:** Mirrors messages between the web UI and the Arduino Serial Monitor (`115200` baud).
- **UI Controls:** Built-in `Clear` button to reset chat history and a `Voice: ON` toggle.

## Hardware & Libraries
- **Board:** ESP32 Dev Module (Wi-Fi + TLS support)
- **IDE:** Arduino IDE (ESP32 board package)
- **Libraries:** `WiFi.h`, `WebServer.h`, `WiFiClientSecure.h`, `HTTPClient.h`, `ArduinoJson`

## Setup & Usage
1. Copy `secrets.example.h` to `secrets.h` (ignored by Git via `.gitignore`) and enter your Wi-Fi credentials and Gemini API key.
2. Open your `.ino` sketch in Arduino IDE, select your ESP32 board and COM port, and upload.
3. Open Serial Monitor at `115200` baud to grab the ESP32's local IP address.
4. Visit `http://<ESP32_IP>/` from any browser on the same Wi-Fi network.

## Security Notes
- Never commit `secrets.h`, Wi-Fi passwords, or API keys to version control.
- The browser communicates with the ESP32 over local LAN HTTP while the ESP32 handles outbound HTTPS requests to the Gemini API.

## Roadmap
- [ ] Add mDNS (`esp32chat.local`) so a static IP isn't required
- [ ] Mirror chat status and expressions to a 1.3" I2C OLED display
- [ ] Route audio output to a speaker inside a custom 3D-printed enclosure

## License
MIT — see [LICENSE](LICENSE) for details.