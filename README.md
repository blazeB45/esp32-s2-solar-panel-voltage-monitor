# ESP32-S2 solar panel voltage monitor

> **Full write-up:** [ESP32-S2 solar panel voltage monitor with a local web page](https://esp32-lab.techmediaconsulting.com/projects/esp32-s2-solar-panel-voltage-monitor/) on ESP32 Lab.

An ESP32-S2 node measures the voltage of a solar panel through a resistor divider and sends it every 5 minutes to a small PHP server on the local network. A dashboard shows the latest value of every node and a history chart. If the server cannot be reached, the node keeps the readings in flash, with their time, and sends them later. At night the node sleeps without starting WiFi.

## Repo contents

| Folder | Content |
|---|---|
| `esp32_s2_pv_voltage_monitor/` | The Arduino sketch and `secrets.example.h` |
| `server/` | PHP endpoints and the dashboard (`index.html`) |

## Node setup

1. Copy `secrets.example.h` to `secrets.h` and set your WiFi name, password and the server address. `secrets.h` is in `.gitignore`, do not commit it.
2. In the sketch set `DEVICE_ID` (a different one on every node, same format everywhere, for example `PV_01`), the timezone string `TZ_INFO`, and the night hours.
3. Arduino IDE with the ESP32 board package. No extra libraries are needed (WiFi, HTTPClient and SPIFFS come with the core). The partition scheme must include SPIFFS.
4. Calibrate: apply a known voltage (check it with a multimeter), compare with the Serial output and adjust `CALIBRATION_FACTOR`. Do it at two or three voltages.

## Wiring

| Part | ESP32-S2 |
|---|---|
| Panel + through LM2596 through TP4056 | +5 VCC |
| Panel + through R1 (20 kohm) | GPIO4 |
| GPIO4 through R2 (1 kohm) | GND |
| Panel - | GND |

The divider divides by 21, so a 40 V panel gives about 1.9 V at the pin. Check the panel's open-circuit voltage before you connect it.

## Server setup

Any web server with PHP will do. The paths in the PHP files are fixed to `/var/www/pv-monitor/`, so copy the `server/` folder there (or change the paths), and make `data/` writable by the web server user. The sketch calls `/update.php`, `/api/health.php`, and the dashboard calls `/api/current-readings.php` and `/api/history.php`.

| File | Purpose |
|---|---|
| `update.php` | Receives a reading (`device`, `voltage`, `rssi`, `ip`, optional `timestamp`), rejects voltages above 60 V, appends to `readings.log`, updates `latest_readings.json` and `history.json` |
| `api/health.php` | The node checks this before sending |
| `api/current-readings.php` | Latest reading of every node, with min, max and average |
| `api/history.php` | History for the chart (`hours`, `device`) |
| `export.php` | CSV export of the history |
| `index.html` | The dashboard (Chart.js from a CDN, so the browser needs internet access) |

## Known limits

- The history keeps the last 500 readings per node, which is about 2 to 3 days of daytime readings. The full record is in `readings.log`, which is never rotated.
- Several nodes writing at the same moment can in theory overwrite each other's update in the JSON files (read, change, write without a lock around the whole cycle).
- No authentication: the server is meant for a local network only.

## License

MIT, see the LICENSE file.

## More from ESP32 Lab

All projects: <https://esp32-lab.techmediaconsulting.com/>
