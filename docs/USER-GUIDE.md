# Weather Recon v1.0 – User Guide

Your town's weather on a small e-paper screen. It updates every 5 minutes, warns you about dangerous weather out loud, and tells you the best hours to get outside.

**The board:** Waveshare ESP32-S3 1.54inch e-Paper AIoT Development Board (AI Chat, 200x200) – https://a.co/d/07h2O3es
**Optional:** a microSD card (FAT32), used for setup without a phone and for a weather log.

---

## 1. The two buttons

| Button | What it is | Press | Hold |
|---|---|---|---|
| **PWR** | the one that turns it on | next page | 3 s = power off |
| **BOOT** | the other one | silence an alarm / change a setting | 3 s = alarm test |

- Press BOOT twice quickly to update right now.
- Any page goes back to the main page after 30 seconds.

---

## 2. First setup (with a phone)

1. Turn the board on. The screen says **WEATHER SETUP** and shows 2 QR codes. A voice says "Setup mode. Scan the code on the screen."
2. Scan the **left code (1 JOIN WI-FI)** with your phone camera. Your phone joins the board's own Wi-Fi, **WeatherRecon-Setup**. It has no password.
3. Scan the **right code (2 OPEN PAGE)**. The setup page opens. Many phones open it by themselves right after step 2.
4. On the setup page:
   - **Your Wi-Fi**: tap your network or type its name. The board only works on **2.4 GHz** Wi-Fi, not 5 GHz.
   - **Wi-Fi password**: leave it blank if your Wi-Fi has none.
   - **Your town or ZIP**: for example `Springfield IL` or `62701`. Add the state when more than one town has the same name. Outside the US, just type the town name.
   - **Outside window**: see section 5. You can leave it off for now.
5. Tap **Save to board**.
6. Look at the board. It joins your Wi-Fi and asks **IS THIS RIGHT?** with the town it found.
   - **BOOT = yes**. It saves everything and restarts with your weather.
   - **PWR = next match**, for when it found the wrong Springfield.
7. If something was wrong (Wi-Fi name, password or town), the setup page comes back with a message. Fix it and save again.

Nothing you type leaves the board, except the town name, which is used to look up the town.

---

## 3. Setup WITHOUT a phone

### Option A – a laptop or tablet
Any device with Wi-Fi and a web browser works the same as a phone:
1. Open its Wi-Fi list and join **WeatherRecon-Setup**.
2. Open a browser and go to **http://192.168.4.1**
3. Fill in the page and continue from step 5 above.

### Option B – a setup.txt file on the SD card (no screen device at all)
1. On any computer, make a plain text file called **setup.txt** (Notepad is fine) with these lines:
   ```
   wifi=YourWiFiName
   password=YourWiFiPassword
   town=Springfield IL
   outside=on
   activity=walk
   ```
   - Leave `password=` empty if your Wi-Fi has none.
   - `outside` and `activity` are optional (see section 5). You can also add `coldest=`, `hottest=`, `gusts=`, `rain=` and `hours=`, each on its own line.
2. Copy setup.txt to the root of the microSD card (not inside a folder). Put the card in the board.
3. Turn the board on. It reads the file, joins your Wi-Fi and asks **IS THIS RIGHT?** Press BOOT = yes or PWR = next match.
4. Afterwards the board renames the file to **setup_used.txt** and removes your password from it, so it won't run again and your password isn't left on the card.

setup.txt works any time, not only the first time. Put a new one on the card and restart the board to change your Wi-Fi, town or outside settings.

---

## 4. The pages (press PWR to go to the next one)

1. **Main**: your town, the temperature, feels like, the next high or low, rain or snow coming, tomorrow, the outside line, wind, sunrise or sunset, and ice warnings.
2. **Forecast**: 3 or 5 days. Pick which in Settings.
3. **Alerts**: the current National Weather Service warning or watch, and how long it lasts.
4. **Next 12 Hours**: a temperature line with rain and snow bars.
5. **Wind**: wind and gusts now, and a gust chart for the next 12 hours.
6. **Air & UV**: air quality and the UV index.
7. **Sun & Moon**: moon phase, sunrise and sunset, and day length.
8. **Outside Window**: only shown when it's turned on (see section 5).
9. **Settings**

---

## 5. Outside Window – the best hours to get outside

Outside Window finds the daylight hours that are **dry**, **not too cold**, **not too hot** and **not too gusty** for what you like to do. It can also call them out loud:
"Outside window opens in one hour / thirty minutes / is open", "closes in one hour / thirty minutes / is closed", and "No outside window today".

### Pick your activity
| Activity | Coldest | Hottest | Gusts under | Rain chance under | Lasts at least |
|---|---|---|---|---|---|
| Bike ride | 55 °F | 80 °F | 25 mph | 60 % | 2 hours |
| Walk | 40 °F | 85 °F | 30 mph | 60 % | 1 hour |
| Run | 45 °F | 75 °F | 25 mph | 60 % | 1 hour |
| Any time outside | 45 °F | 85 °F | 30 mph | 60 % | 1 hour |

Picking an activity fills in its numbers. You can then change any of them.

### How to turn it on or change the limits
1. Press **PWR** until you reach **Settings**.
2. Keep pressing PWR until **Wi-Fi / town setup** is highlighted, then press **BOOT**.
3. The board shows the QR codes again. Join **WeatherRecon-Setup** and open the page (section 2 or 3).
4. Your saved Wi-Fi and town are already filled in. Leave the password blank to keep the saved one.
5. Under **Outside window**:
   - tick **Show the outside window**
   - pick **Bike ride, Walk, Run or Any time outside**
   - change **Coldest, Hottest, Gusts under, Rain chance under** and **Window has to last at least** if you want
6. Tap **Save to board**, then press **BOOT = yes** on the board.

No phone? Put a setup.txt on the SD card with `outside=on`, `activity=walk` and any of `coldest=40`, `hottest=85`, `gusts=30`, `rain=60`, `hours=1` (section 3, Option B).

### Quieter
- **Settings > Outside calls**: BOOT turns the spoken calls on or off. The page still shows the window.
- On the Outside Window page itself, BOOT also turns the calls on or off.
- No calls between 10 PM and 7 AM.

---

## 6. Settings page

| Line | BOOT does |
|---|---|
| Alert sounds | warning sounds on or off (tornado-level warnings always sound) |
| Outside calls | spoken outside-window calls on or off |
| Fort Drum | only for people near Fort Drum, NY: shows the post's road status. Leave it off anywhere else. |
| Volume | LOW, MED or HIGH (plays a test voice) |
| Forecast | 3-DAY or 5-DAY |
| Wi-Fi / town setup | opens the setup page again (new Wi-Fi, new town, outside limits). Hold BOOT 5 s on the QR screen to cancel. |
| Reset to default | press BOOT once and it shows **SURE?**, press BOOT again to reset. Forgets the Wi-Fi, town and all settings, then starts the first setup again. Use this when you move the board to a new house or give it away. |

Settings are saved on the board and stay through power-offs.

---

## 7. Warnings (US only – weather.gov)

The board sounds an Apache-helicopter-style warning tone, then a voice callout.
- **Loudest, any time of day or night:** Tornado Emergency, Tornado, Tsunami, Evacuate Now, Shelter in Place, Extreme Wind, Flash Flood Emergency.
- **Major, held until 7 AM if they come in at night:** Hurricane, Tropical Storm, Storm Surge, Coastal Flood, Flash Flood, Flood, Severe Thunderstorm, Blizzard, Snow Squall, Ice Storm, Winter Storm, Lake Effect Snow, Dust Storm, Fire, Avalanche, Civil Emergency.
- **Voice only, daytime only:** Extreme Cold, Wind Chill, High Wind (gusts 50+), Extreme Heat, Red Flag.
- **Watches:** one soft tone.
- **Press BOOT** to silence an alarm.
- **Hold BOOT 3 s** for the alarm test: every tone and every voice.

Outside the US the weather works, but there are no NWS warnings. The Alerts page says so.

---

## 8. SD card weather log (optional)
With a card in, every update adds a line to `/weather/YYYY-MM.csv`, and each day adds one line to `/weather/daily.csv` (high, low, top gust, rain, snow, alerts). No card or a bad card never stops the weather. Settings shows "SD: OK / none / ERROR".

## 9. Power
- Hold PWR 3 s to power off. Press PWR to turn it back on (hold about 2 s on battery).
- Battery voltage and a charging bolt show on the screens.
- Below 3.3 V and not charging, it shows BATTERY LOW and powers itself off.

## 10. Trouble
| Problem | Fix |
|---|---|
| Phone won't open the page | Make sure the phone is on **WeatherRecon-Setup**, then type http://192.168.4.1 in the browser. Turn mobile data off if it keeps jumping away. |
| "Wi-Fi not found" | Check the name and password. 2.4 GHz only. |
| "Town not found" | Use the ZIP code, or add the state (`Springfield IL`). |
| Wrong town | On IS THIS RIGHT?, press PWR for the next match. |
| Wrong time | It comes from your town's time zone. Run Wi-Fi / town setup again. |
| Want to start over | Settings > Reset to default (BOOT twice). |

---

## 11. Putting the program on the board (Arduino IDE)
1. Arduino IDE, Boards Manager: **esp32 by Espressif, 3.x**.
2. Libraries: **GxEPD2** (it brings Adafruit GFX + BusIO) and **ArduinoJson** (v7).
3. Open `WeatherRecon/WeatherRecon.ino`. Keep WeatherFonts.h, VoiceClips.h and QRCodes.h in the same folder.
4. Tools menu:
   - Board: **ESP32S3 Dev Module**
   - USB CDC On Boot: **Enabled**
   - Flash Size: **8MB**
   - Partition Scheme: **8M with spiffs (3MB APP/1.5MB SPIFFS)** (needed for the voices)
   - PSRAM: **QSPI PSRAM**
   - Port: your board's COM port
5. Upload. If it won't connect, hold BOOT while plugging the USB in, then upload.

Made by Squirrel Hunter XP (YouTube). Code: PolyForm Noncommercial 1.0.0. Voices and art: CC BY-NC-SA 4.0. Weather: Open-Meteo. Alerts: National Weather Service. ZIP lookup: zippopotam.us. Aurora: NOAA SWPC.
