# Security Policy

## Credential Hygiene
- All Wi-Fi credentials and API keys must live in a local `secrets.h` file that is excluded from Git via `.gitignore`.
- If a key is accidentally committed, revoke and rotate it immediately in Google AI Studio.

## Architecture Boundary
- **Browser → ESP32:** Plain HTTP over the local trusted LAN (`http://<esp32-ip>/`).
- **ESP32 → Gemini API:** Outbound HTTPS/TLS; API keys are never sent to the browser.

## Reporting Issues
If you spot a security issue or credential leak in this repository, please open a GitHub issue.