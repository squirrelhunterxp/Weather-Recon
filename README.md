# Weather Recon v1.0

Your town's weather on a small e-paper screen, with spoken weather warnings and an "outside window" that tells you the best hours to get out.

Made for the **Waveshare ESP32-S3 1.54inch e-Paper AIoT Development Board (200x200)**. Search Amazon for "Waveshare ESP32-S3 1.54inch e-Paper AIoT".

<p>
<img src="images/photos/photo-1-main.jpg" width="400"> <img src="images/photos/photo-5-walk-check.jpg" width="400">
</p>

## What it does
- **Your town, anywhere.** You set it up from your phone with a QR code. No coding and no API keys.
- **Updates every 5 minutes:** temperature, feels like, high and low, rain or snow coming, tomorrow, wind and gusts, sunrise and sunset, and ice warnings.
- **9 pages:** Main, 3- or 5-day Forecast, Alerts, Next 12 Hours, Wind, Air & UV, Sun & Moon, Outside Window, Settings.
- **Weather warnings (US):** National Weather Service warnings with Apache-style warning tones and voice callouts. Covers Tornado Emergency, Tornado, Tsunami, Evacuate, Shelter in Place, Hurricane, Tropical Storm, Storm Surge, Flash Flood, Blizzard, Snow Squall, Ice Storm, Winter Storm, Fire, Dust Storm, Avalanche, Extreme Heat and Cold, and more.
- **Outside Window:** the dry daylight hours that fit your limits for a **bike ride, walk, run or any time outside**, called out loud ("Outside window opens in thirty minutes").
- **No phone?** Use a laptop or tablet, or put a `setup.txt` file on the SD card.
- **SD card weather log** (optional), plus **Reset to default** for moving it to a new house.

## On the real board
| | | | |
|---|---|---|---|
| <img src="images/photos/photo-1-main.jpg" width="200"><br>Main | <img src="images/photos/photo-2-forecast.jpg" width="200"><br>5-day Forecast | <img src="images/photos/photo-3-wind.jpg" width="200"><br>Wind | <img src="images/photos/photo-4-sun-moon.jpg" width="200"><br>Sun & Moon |
| <img src="images/photos/photo-5-walk-check.jpg" width="200"><br>Outside Window (Walk) | <img src="images/photos/photo-6-setup-qr.jpg" width="200"><br>Setup QR codes | <img src="images/photos/photo-7-is-this-right.jpg" width="200"><br>Is this right? | <img src="images/photos/photo-8-start-screen.jpg" width="200"><br>Start screen |

## Every page (simulator)
| | | | |
|---|---|---|---|
| <img src="images/01-main.png" width="180"><br>Main | <img src="images/02-forecast.png" width="180"><br>Forecast | <img src="images/03-alerts.png" width="180"><br>Alerts | <img src="images/04-next-12-hours.png" width="180"><br>Next 12 Hours |
| <img src="images/05-wind.png" width="180"><br>Wind | <img src="images/06-air-uv.png" width="180"><br>Air & UV | <img src="images/07-sun-moon.png" width="180"><br>Sun & Moon | <img src="images/08-outside-window.png" width="180"><br>Outside Window |
| <img src="images/09-settings.png" width="180"><br>Settings | <img src="images/10-setup-qr.png" width="180"><br>Setup QR codes | <img src="images/11-is-this-right.png" width="180"><br>Is this right? | <img src="images/14-long-town-name.png" width="180"><br>Long town names fit |

*(Pictures are from the screen simulator. The weather shown is sample data.)*

## Get started
1. Put the program on the board with the Arduino IDE (below).
2. Turn it on and scan the 2 QR codes with your phone.
3. Type your Wi-Fi, your town or ZIP, and your outside limits. Press **BOOT** on the board when it shows your town.

The full **[User Guide](docs/USER-GUIDE.md)** covers setup with and without a phone, every page, changing the outside settings, warnings, and fixes.

## Put it on the board (Arduino IDE)
1. Boards Manager: **esp32 by Espressif, 3.x**
2. Libraries: **GxEPD2** (it brings Adafruit GFX + BusIO) and **ArduinoJson** (v7)
3. Open `WeatherRecon/WeatherRecon.ino`. Keep the 3 `.h` files in the same folder.
4. Tools menu:
   - Board: **ESP32S3 Dev Module**
   - USB CDC On Boot: **Enabled**
   - Flash Size: **8MB**
   - Partition Scheme: **8M with spiffs (3MB APP/1.5MB SPIFFS)**
   - PSRAM: **QSPI PSRAM**
5. Upload. If it won't connect, hold **BOOT** while plugging in the USB.

## Buttons
- **PWR:** press = next page, hold 3 s = power off
- **BOOT:** press = silence an alarm or change a setting, press twice = update now, hold 3 s = alarm test

## Reset to default (from the board)
Moving it to a new house or giving it away? On the board itself: press **PWR** to the **Settings** page, keep pressing PWR down to **Reset to default**, press **BOOT** (it shows **SURE?**), then press **BOOT** again. It forgets the Wi-Fi, town and settings and goes back to the setup QR codes.

<img src="images/15-reset-to-default.png" width="840">

## Privacy
No accounts and no tracking. Your Wi-Fi password stays on the board. Your town's location goes to the weather services so they can send your weather.

## Bugs and ideas
Open an [Issue](../../issues).

## License
Copyright (c) 2026 Squirrel Hunter XP. Free to use and change. Nobody else may sell it.
- Code: [PolyForm Noncommercial 1.0.0](LICENSE)
- Voices: [CC BY-NC-SA 4.0](LICENSE-ART)
- The libraries keep their own terms. See [THIRD-PARTY.md](THIRD-PARTY.md).

Weather by [Open-Meteo](https://open-meteo.com) (CC BY 4.0). US alerts from the National Weather Service. ZIP lookup by zippopotam.us. Aurora forecast from NOAA SWPC. Not affiliated with or endorsed by Waveshare, the National Weather Service or the US military.
