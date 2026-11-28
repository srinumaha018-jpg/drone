# ESP32 Drone Altitude Monitor (Firmware + React + Express + Render)

A complete ESP32 downward ultrasonic altitude monitoring project with:
1. **ESP32 Firmware** (`DRON.ino`, `config.h`, `web_page.h`) — Hosts a local web dashboard and optionally pushes live telemetry to the cloud backend.
2. **React + Express Full-Stack App** (`client/` + `server/`) — Live altitude dashboard in **cm** and **ft**, height gauge, and recent telemetry history.
3. **Render Deployment Unit Files** (`render.yaml`, `Dockerfile`, `package.json`) — Ready to deploy as a single Render Web Service.

---

## 1. ESP32 Wiring (HC-SR04)
| HC-SR04 Pin | ESP32 Pin | Notes |
|-------------|-----------|-------|
| `VCC` | `5V` (`VIN`) | Or `3.3V` if using a 3.3V-compatible HC-SR04+ |
| `GND` | `GND` | Common ground |
| `TRIG` | `GPIO 5` | Configurable in `config.h` |
| `ECHO` | `GPIO 18` | **Use a voltage divider (e.g., 1kΩ + 2kΩ)** if powered at 5V so ECHO doesn't exceed 3.3V |

## 2. Upload ESP32 Firmware
1. Open `DRON.ino` in **Arduino IDE** with the **ESP32** board package installed.
2. (Optional) After deploying to Render, set `BACKEND_URL` in `config.h` to `https://<your-app>.onrender.com/api/telemetry`.
3. Upload to your ESP32 and open Serial Monitor at `115200` baud to see the local IP address.

## 3. Run React + Express Locally
```bash
npm run build
npm start
```
Then open `http://localhost:5000`.

For development with hot reload:
- Terminal 1: `npm run dev:server`
- Terminal 2: `npm run dev:client`

## 4. Deploy on Render
1. Push this folder to a GitHub repository.
2. In **Render**, click **New + -> Blueprint** and select your repository (it will automatically use `render.yaml`), **or** create a **Web Service** with:
   - **Build Command:** `npm run build`
   - **Start Command:** `npm start`
   - **Health Check Path:** `/api/health`
   - (Alternatively, choose **Docker** runtime using the included `Dockerfile`.)
