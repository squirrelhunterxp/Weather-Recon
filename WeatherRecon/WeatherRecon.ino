// ============================================================================
//  WEATHER RECON  v1.0  (public)  -  E-PAPER WEATHER            by Squirrel Hunter XP
//  For the Waveshare ESP32-S3 1.54inch e-Paper AIoT Development Board
//  (ESP32-S3-ePaper-1.54 V2, black & white, 200 x 200)   https://a.co/d/07h2O3es
//
//  Your weather, for your town, on a little e-paper screen. Every 5 minutes it
//  joins your Wi-Fi, grabs the weather and redraws (on :00 :05 :10 ...).
//
//  FIRST START: the screen shows 2 QR codes. Scan them with a phone (or join the
//  Wi-Fi "WeatherRecon-Setup" with any tablet or laptop and open 192.168.4.1),
//  type your Wi-Fi, your town or ZIP and the outside-window limits, then press
//  BOOT on the board when it shows your town. No phone or laptop: put a
//  setup.txt on the SD card. All of it is in USER-GUIDE.md.
//  Nothing personal is in this file - everything you type is saved on the board.
//
//  PAGES (PWR = next page)
//    Main > Forecast (3 or 5 days) > Alerts > Next 12 Hours > Wind > Air & UV >
//    Sun & Moon > Outside Window (if turned on) > Settings
//
//  OUTSIDE WINDOW: pick Bike ride, Walk, Run or Any time outside. It finds the
//    daylight hours that are dry and inside your temperature and gust limits,
//    and can call them out: "opens in one hour / thirty minutes / is open",
//    "closes in one hour / thirty minutes / is closed", "no outside window today".
//
//  ALERTS (US only - weather.gov): tornado, tornado emergency, tsunami, evacuate,
//    shelter in place, hurricane, tropical storm, storm surge, coastal flood,
//    extreme wind, flash flood (+ emergency), severe thunderstorm, blizzard, snow
//    squall, ice storm, winter storm, lake effect, extreme cold, wind chill, high
//    wind (gusts 50+), extreme heat, flood, dust storm, fire, avalanche, civil
//    emergency, red flag, and the matching watches. Apache-style warning tones +
//    voice callouts. Tornado-level alerts are loudest and the only ones at night.
//    Outside the US the weather works; NWS alerts don't exist there.
//
//  BUTTONS  (PWR = the one that turns it on, BOOT = the other one)
//    PWR  press ........ next page
//    PWR  hold 3 s ..... power off. Press PWR (hold ~2 s on battery) to turn on.
//    BOOT press ........ silence an alarm / on Outside: calls on-off /
//                        on Settings: change the highlighted line
//    BOOT 2 quick ...... update now
//    BOOT hold 3 s ..... alarm test (every tone + every voice)
//    (Don't hold BOOT while pressing reset/plugging in - that's upload mode.)
//
//  SETTINGS  Alert sounds, Outside calls, Fort Drum (off - only for people near
//    Fort Drum, NY), Volume, Forecast 3/5-day, Wi-Fi / town setup (opens the setup
//    page again - change town or outside limits there), Reset to default (BOOT
//    twice: forgets Wi-Fi, town and settings, then starts setup).
//
//  DATA (no API keys needed): Open-Meteo (weather, air quality, town lookup),
//    weather.gov (alerts), zippopotam.us (US ZIP lookup), NOAA SWPC (aurora Kp).
//
//  ARDUINO IDE SETUP
//    Board package:   "esp32" by Espressif, 3.x       Board: ESP32S3 Dev Module
//    USB CDC On Boot: Enabled     Flash Size: 8MB     PSRAM: QSPI PSRAM
//    Partition Scheme: "8M with spiffs (3MB APP/1.5MB SPIFFS)"  <- needed for the voices
//    Libraries:       GxEPD2 (brings Adafruit GFX + BusIO), ArduinoJson (v7)
//    Files:           WeatherRecon.ino + WeatherFonts.h + VoiceClips.h + QRCodes.h
//
//  License: code PolyForm Noncommercial 1.0.0; voices + art CC BY-NC-SA 4.0.
// ============================================================================


#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <ESP_I2S.h>
#include <GxEPD2_BW.h>
#include <FS.h>
#include <SD_MMC.h>
#include <time.h>
#include <math.h>
#include "esp_sleep.h"
#include "esp_sntp.h"
#include "driver/gpio.h"
#include "soc/soc_caps.h"
#include "driver/rtc_io.h"
#include "WeatherFonts.h"
#include "VoiceClips.h"
#include "QRCodes.h"

// ------------------------------------------------------------ settings ----
// Your Wi-Fi, town, time zone and outside-window limits are NOT set here: the
// setup page saves them on the board (see USER-GUIDE.md).
#define SETUP_AP_NAME       "WeatherRecon-Setup"   // the setup screen's QR code has this name in it
#define APP_VERSION         "v1.0"
#define PLUGGED_IN          1     // 1 = always on USB: stays awake (battery voltage still shown)
                                  // 0 = battery: deep-sleeps between updates, shows bat %
#define UPDATE_MINUTES      5     // update interval (lines up on :00 :05 :10 ...)
#define FULL_REFRESH_EVERY  12    // one black-flash refresh every 12 updates (~1 hour)
#define USE_PARTIAL         1     // 0 = flash-refresh every time (if you ever see smudges)
#define SCREEN_ROTATION     1     // 1 = sideways, buttons on top. Upside down? use 3
#define PRECIP_HOURS        6     // how far ahead the rain/snow bar looks
#define SHOW_HOLIDAY_TODAY  1     // 1 = also show "TODAY: ..." on the holiday itself
#define CHECK_FORT_DRUM     1     // 0 = never check Fort Drum (it is also off until turned on in Settings)
#define ENABLE_SOUND        1     // 0 = no chime, beeps or alarms at all
#define QUIET_START_HOUR    22    // quiet hours: 10 PM ...
#define QUIET_END_HOUR      7     // ... to 7 AM
#define SPEAKER_VOL         0xBF  // codec volume (0x00..0xBF, 0xBF = full)
#define AMP_URGENT          32000 // loudness of each kind of alarm (max 32767)
#define AMP_MAJOR           27000
#define AMP_MILD            9000  // cold / wind voice: quiet
#define AMP_CHIME           12000
#define AMP_CAUTION         8000  // watches
#define PAGE_TIMEOUT_S      30    // other pages go back to the main page after this
#define LOW_BATT_MV         3300  // on battery, under this = "BATTERY LOW" screen + power off
#define USE_SD_CARD         1     // 0 = never touch the SD card
#define AIR_EVERY_MIN       60    // air quality check (it changes slowly)
#define NO_BIKE_HOUR        9     // "No bike window today" at this hour

// ---------------------------------------------------------------- pins ----
// Waveshare ESP32-S3-ePaper-1.54 V2 (black & white)
static constexpr int EPD_PWR = 6;     // panel power, LOW = on
static constexpr int EPD_BUSY = 8, EPD_RST = 9, EPD_DC = 10, EPD_CS = 11;
static constexpr int EPD_SCK = 12, EPD_MOSI = 13;
static constexpr int BTN_BOOT = 0;    // active low
static constexpr int BTN_PWR = 18;    // PWR button (BAT_KEY), active low
static constexpr int BAT_EN = 17;     // HIGH = stay on when running from battery
static constexpr int BAT_ADC = 4;     // battery voltage / 2
static constexpr int I2C_SDA = 47, I2C_SCL = 48;
static constexpr int I2S_MCLK = 14, I2S_BCLK = 15, I2S_WS = 38, I2S_DOUT = 45, I2S_DIN = 16;
static constexpr int SD_CLK = 39, SD_CMD = 41, SD_D0 = 40;   // TF card slot (1-bit SD bus)
static constexpr int AUDIO_PWR = 42;  // LOW = codec powered
static constexpr int PA_EN = 46;      // HIGH = speaker amp on
static constexpr uint8_t ES8311_ADDR = 0x18;

// ------------------------------------------------------------- constants ---
static constexpr int W = 200, H = 200;
static constexpr uint16_t INK = GxEPD_BLACK, PAPER = GxEPD_WHITE;
static constexpr int MAX_MIN = 32;    // 15-minute slots kept (8 hours)
static constexpr int MAX_HR = 168;    // hourly values kept (yesterday + 6 days)
static constexpr int MAX_DAY = 7;     // daily values: yesterday, today + 5 days
static constexpr uint32_t WX_MAGIC = 0xB1A7E103;

// Weather, alerts and air quality URLs are built from the saved town (buildUrls)
static const char* DRUM_URL =
  "https://home.army.mil/drum/about/post-status-weather-alert-messaging";
static const char* KP_URL =
  "https://services.swpc.noaa.gov/products/noaa-planetary-k-index-forecast.json";

// ----------------------------------------------------------------- types ---
// All types live up here, before the first function, because the Arduino IDE
// auto-generates function prototypes just above the first function.
enum Icon : uint8_t { IC_SUN, IC_MOON, IC_PARTLY_DAY, IC_PARTLY_NIGHT, IC_CLOUD,
                      IC_FOG, IC_RAIN, IC_SNOW, IC_MIX, IC_THUNDER };
enum PType : uint8_t { P_NONE, P_RAIN, P_SNOW, P_MIX };
enum RowKind : uint8_t { R_PRECIP, R_TMRW, R_HEAT, R_RIDE, R_HUMWIND, R_SUN, R_ICE,
                         R_ALERT, R_SKY, R_POST };
enum Fail : uint8_t { F_WIFI = 1, F_WX = 2, F_NWS = 4, F_FD = 8 };
enum AlertKind : uint8_t { ALK_NONE = 0, ALK_WATCH, ALK_WARN };
enum PostStyle : uint8_t { PS_NONE = 0, PS_THIN, PS_THICK, PS_BLACK };
enum AlarmLevel : uint8_t { AL_MILD = 0, AL_MAJOR, AL_URGENT };

// Everything we know. Lives in RTC memory so it also survives deep sleep
// (battery mode) - if the Wi-Fi drops out we still draw the last good data.
struct Wx {
  uint32_t magic;
  bool     valid;
  time_t   fetched;                    // when Open-Meteo last answered
  time_t   lastWifiOk;                 // last time the Wi-Fi connected
  float    temp, wind, gust;
  uint8_t  hum, code, isDay;
  uint16_t windDir;
  uint8_t  nMin;  time_t minT0;  float minP[MAX_MIN], minS[MAX_MIN];      // 15-min rain+snow
  uint8_t  nHr;   time_t hrT0;                                             // hourly
  float    hrT[MAX_HR], hrP[MAX_HR], hrS[MAX_HR];
  uint8_t  hrPop[MAX_HR], hrGust[MAX_HR], hrCloud[MAX_HR], hrUV[MAX_HR];   // UV x10
  uint8_t  hrWind[MAX_HR];                                                 // steady wind mph (v4.7.1)
  uint8_t  nDay;  time_t dayT[MAX_DAY];                                    // daily
  uint8_t  dCode[MAX_DAY], dPop[MAX_DAY];
  float    dMax[MAX_DAY], dMin[MAX_DAY], dSnow[MAX_DAY], dWind[MAX_DAY];
  float    dRain[MAX_DAY], dGust[MAX_DAY], dUV[MAX_DAY];                    // v4.7 (rain = all water, mm)
  time_t   sunrise[MAX_DAY], sunset[MAX_DAY];
  char     alert[44];                  // "" = no alert worth showing
  uint8_t  alertKind;                  // AlertKind
  bool     alertNight;                 // allowed to alarm during quiet hours
  uint32_t alertHash;                  // which alert (so it's only announced once)
  time_t   alertEnds;                  // when the shown alert ends (0 = not given)
  uint8_t  alertGust;                  // gusts the NWS text mentions (0 = none)
  char     post1[48], post2[48];       // Fort Drum lines ("" = normal)
  uint8_t  postStyle;                  // PostStyle
  uint8_t  kpTonight;                  // max NOAA Kp forecast for tonight
  time_t   kpFetched;
  int16_t  aqiNow, aqiMax;             // US AQI now / worst today (-1 = unknown)
  time_t   aqiMaxAt, aqiFetched;
};

struct Slot { PType type; uint8_t level; };          // one 15-minute forecast block
struct Lines { char a[56]; char b[56]; };             // two-line text (b may be "")
struct Row { RowKind kind; uint8_t h; };

// v4.5 pages / ride windows (up here so the Arduino IDE's auto-prototypes can see them)
enum RideWhy : uint8_t { RW_OK, RW_RAIN, RW_SNOW, RW_WIND, RW_COLD, RW_HOT, RW_DARK, RW_NODATA };
struct RideDay {
  time_t  dayStart;                    // local midnight
  time_t  start, end;                  // the window (0 = none)
  uint8_t why;                         // RW_OK if there is a window, else the main reason
  float   tMax;                        // warmest daylight temperature (in the window if there is one)
  int     gustMax;                     // strongest daylight gust (in the window if there is one)
};
struct BikeAnn { time_t start, end; uint8_t done; };   // done bits: see below
enum Page : uint8_t { PG_MAIN, PG_FCST, PG_ALERTS, PG_HOURS, PG_WIND, PG_AIR, PG_SKY, PG_BIKE, PG_SETTINGS };
// SD card day summary (kept while the board runs)
struct DayLog { long key; float hi, lo; int gust; char alerts[60]; };
// Everything the setup page saves (NVS "wrcfg")
enum Activity : uint8_t { ACT_BIKE, ACT_WALK, ACT_RUN, ACT_ANY };
struct Cfg {
  bool ok;                             // setup finished
  char ssid[33], pass[65];
  char town[48], state[32], cc[4];
  float lat, lon;
  char tz[48];                         // POSIX time zone (EST5EDT,...)
  char tzName[40];                     // its name (America/New_York)
  bool outside;                        // Outside Window page + calls on
  uint8_t act;                         // Activity
  int8_t tMin, tMax;                   // F: the window needs tMin <= temp < tMax
  uint8_t gustMax, popMax, minHours;   // gusts under, rain chance under, at least this long
};
enum SetupStage : uint8_t { SS_FORM, SS_CONNECT, SS_CONFIRM };
struct Place { char name[48]; char state[32]; char country[24]; char cc[4]; float lat, lon; };
struct AlertInfo { uint8_t kind; bool night; int rank; };
struct DrumResult { char line1[48]; char line2[48]; uint8_t style; };
struct Eclipse { int16_t y; int8_t m, d, hh, mm; bool lunar; const char* name; };

// Scans the Fort Drum page as it downloads: strips the HTML and keeps only the
// text of the "Installation Status" section (weather outlook + road conditions)
// up to the paragraph that explains the reporting orders.
struct DrumScan {
  bool inTag = false, inEnt = false, inSec = false, found = false, done = false;
  char ent[10] = {0};
  int  entLen = 0;
  char roll[24] = "                       ";   // last few visible characters (starts as spaces)
  char text[1500] = {0};
  int  len = 0;
  char lastOut = ' ';
};

// ------------------------------------------------------------ globals ------
Cfg cfg;                               // loaded in setup()
char urlWeather[700], urlAlerts[120], urlAir[300];
static const int8_t ACT_TMIN[4] = { 55, 40, 45, 45 }, ACT_TMAX[4] = { 80, 85, 75, 85 };
static const uint8_t ACT_GUST[4] = { 25, 30, 25, 30 };
static const char* const ACT_WORD[4] = { "RIDE", "WALK", "RUN", "GO" };
static const char* const ACT_NAME[4] = { "Bike ride", "Walk", "Run", "Any time outside" };
GxEPD2_BW<GxEPD2_154_D67, GxEPD2_154_D67::HEIGHT> display(
    GxEPD2_154_D67(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

#if PLUGGED_IN
Wx wx;                                 // always awake: normal memory is fine (and roomier)
#else
RTC_DATA_ATTR Wx wx;                   // battery mode: survives deep sleep
#endif
RTC_DATA_ATTR uint8_t wakesSinceFull = 255;
RTC_DATA_ATTR uint8_t apBssid[6];
RTC_DATA_ATTR int32_t apChannel = 0;
RTC_DATA_ATTR uint32_t alarmHash = 0;  // warning currently being announced
RTC_DATA_ATTR uint8_t alarmPlays = 0;
RTC_DATA_ATTR time_t alarmLast = 0;

static const FontX* const FIT_FONTS[] = { &F_B13, &F_B12, &F_B11, &F_B10, &F_B9 };
static const char* const COMPASS[16] = { "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                         "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW" };

// SD card state (set by the hardware code)
uint8_t sdState = 0;                   // 0 = not tried / no card, 1 = OK, 2 = error
const char* sdStatusText() { return sdState == 1 ? "SD: OK" : (sdState == 2 ? "SD: ERROR" : "SD: none"); }

// Kp needed to see northern lights from the saved town (rough, by latitude)
int auroraKp() {
  float a = fabsf(cfg.lat);
  if (a >= 55) return 4;
  if (a >= 50) return 5;
  if (a >= 44) return 6;
  if (a >= 40) return 7;
  if (a >= 36) return 8;
  return 10;                           // too far south: never
}

// ------------------------------------------------------------- text --------
int textW(const char* s, const FontX& f) {
  const GFXfont* g = f.gfx;
  int w = 0;
  for (; *s; s++) {
    uint8_t c = (uint8_t)*s;
    if (c < g->first || c > g->last) continue;
    w += pgm_read_byte(&g->glyph[c - g->first].xAdvance);
  }
  return w;
}

// x, yTop = top-left of the text line (like the mockups); baseline is worked out
void textAt(int x, int yTop, const char* s, const FontX& f, uint16_t color = INK) {
  display.setFont(f.gfx);
  display.setTextColor(color);
  display.setCursor(x, yTop + f.ascent);
  display.print(s);
}

void textC(int yTop, const char* s, const FontX& f, uint16_t color = INK) {
  textAt((W - textW(s, f)) / 2, yTop, s, f, color);
}

void textR(int xRight, int yTop, const char* s, const FontX& f, uint16_t color = INK) {
  textAt(xRight - textW(s, f), yTop, s, f, color);
}

// Biggest bold font (starting at startPx) where every line fits in maxW
const FontX& fitFont(const char* const* lines, int n, int startPx, int maxW) {
  const int nf = sizeof(FIT_FONTS) / sizeof(FIT_FONTS[0]);
  for (int i = 0; i < nf; i++) {
    const FontX& f = *FIT_FONTS[i];
    if (f.px > startPx) continue;
    bool ok = true;
    for (int k = 0; k < n; k++) if (textW(lines[k], f) > maxW) ok = false;
    if (ok) return f;
  }
  return *FIT_FONTS[nf - 1];
}

bool fits(const char* s, int maxW) { return textW(s, F_B10) <= maxW; }

// Draws text centered (both ways) inside a box using the real ink height
void textInBox(int y, int h, const char* s, const FontX& f, uint16_t color) {
  int16_t x1, y1; uint16_t bw, bh;
  display.setFont(f.gfx);
  display.getTextBounds(s, 0, 0, &x1, &y1, &bw, &bh);
  display.setTextColor(color);
  display.setCursor((W - textW(s, f)) / 2, y + (h - (int)bh) / 2 - y1);
  display.print(s);
}

bool startsWithCI(const char* s, const char* p) {
  for (; *p; s++, p++) if (toupper((uint8_t)*s) != toupper((uint8_t)*p)) return false;
  return true;
}

const char* findCI(const char* hay, const char* needle) {
  for (; *hay; hay++) if (startsWithCI(hay, needle)) return hay;
  return nullptr;
}

void upcase(char* s) { for (; *s; s++) *s = toupper((uint8_t)*s); }

uint32_t fnv1a(const char* s, uint32_t h = 2166136261u) {
  for (; *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; }
  return h;
}

int localHour(time_t t) { struct tm m; localtime_r(&t, &m); return m.tm_hour; }

bool isQuiet(time_t t) {
  int h = localHour(t);
  return QUIET_START_HOUR > QUIET_END_HOUR ? (h >= QUIET_START_HOUR || h < QUIET_END_HOUR)
                                           : (h >= QUIET_START_HOUR && h < QUIET_END_HOUR);
}

// local time for a calendar date (DST handled by the C library)
time_t localTimeOf(int y, int mo, int d, int h, int mi) {
  struct tm t = {};
  t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d;
  t.tm_hour = h; t.tm_min = mi; t.tm_isdst = -1;
  return mktime(&t);
}

// UTC date/time -> unix time (no time zone involved)
time_t utcTime(int y, int mo, int d, int h, int mi, int s) {
  y -= mo <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  int yoe = y - era * 400;
  int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = (long)era * 146097 + doe - 719468;
  return (time_t)days * 86400 + h * 3600 + mi * 60 + s;
}

// "2026-12-02 21:00:00" (UTC) -> unix time
time_t parseUtc(const char* s) {
  int y, mo, d, h = 0, mi = 0, sec = 0;
  if (sscanf(s, "%d-%d-%d%*c%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) < 3) return 0;
  return utcTime(y, mo, d, h, mi, sec);
}

// ------------------------------------------------------------- weather -----
const char* condText(uint8_t code, bool day) {
  switch (code) {
    case 0:  return day ? "Sunny" : "Clear";
    case 1:  return day ? "Mostly Sunny" : "Mostly Clear";
    case 2:  return "Partly Cloudy";
    case 3:  return "Overcast";
    case 45: return "Fog";
    case 48: return "Freezing Fog";
    case 51: return "Light Drizzle";
    case 53: return "Drizzle";
    case 55: return "Heavy Drizzle";
    case 56: case 57: return "Freezing Drizzle";
    case 61: return "Light Rain";
    case 63: return "Rain";
    case 65: return "Heavy Rain";
    case 66: case 67: return "Freezing Rain";
    case 71: return "Light Snow";
    case 73: return "Snow";
    case 75: return "Heavy Snow";
    case 77: return "Snow Grains";
    case 80: return "Light Showers";
    case 81: return "Rain Showers";
    case 82: return "Heavy Showers";
    case 85: return "Snow Showers";
    case 86: return "Heavy Snow Showers";
    case 95: return "Thunderstorm";
    case 96: case 99: return "T-Storm & Hail";
  }
  return "--";
}

bool isSnowCode(uint8_t c) { return (c >= 71 && c <= 77) || c == 85 || c == 86; }

Icon iconFor(uint8_t code, bool day) {
  switch (code) {
    case 0: return day ? IC_SUN : IC_MOON;
    case 1: case 2: return day ? IC_PARTLY_DAY : IC_PARTLY_NIGHT;
    case 3: return IC_CLOUD;
    case 45: case 48: return IC_FOG;
    case 56: case 57: case 66: case 67: return IC_MIX;
    case 95: case 96: case 99: return IC_THUNDER;
  }
  if (isSnowCode(code)) return IC_SNOW;
  if (code >= 51 && code <= 82) return IC_RAIN;
  return IC_CLOUD;
}

// One 15-minute block: what's falling and how hard.
// Open-Meteo gives precipitation in mm (water, snow included) and snowfall in cm
// (7 cm snow = 10 mm water).
Slot classify(float precipMM, float snowCM) {
  float snowWater = snowCM * 10.f / 7.f;
  float total = precipMM > snowWater ? precipMM : snowWater;
  Slot s = { P_NONE, 0 };
  if (total < 0.05f) return s;                       // drizzle & flurries still count
  float snowFrac = snowWater / total;
  s.type = snowFrac >= 0.67f ? P_SNOW : (snowFrac <= 0.33f ? P_RAIN : P_MIX);
  s.level = total < 0.5f ? 1 : (total < 1.9f ? 2 : 3);   // per 15 min: light / moderate / heavy
  return s;
}

const char* slotName(Slot s) {          // used for "... IN 30 MIN" / "THEN ..."
  switch (s.type) {
    case P_RAIN: return s.level == 1 ? "DRIZZLE" : (s.level == 2 ? "RAIN" : "HEAVY RAIN");
    case P_SNOW: return s.level == 1 ? "LIGHT SNOW" : (s.level == 2 ? "SNOW" : "HEAVY SNOW");
    case P_MIX:  return "MIX";
    default:     return "";
  }
}

const char* typeWord(PType t) {
  return t == P_SNOW ? "SNOW" : (t == P_MIX ? "MIX" : "RAIN");
}

// "IN 15 MIN", "IN 1 HR", "IN 1.5 HRS"
void inTime(long minutes, char* out, size_t n) {
  if (minutes < 60) {
    long m = ((minutes + 4) / 5) * 5;
    if (m < 5) m = 5;
    snprintf(out, n, "IN %ld MIN", m);
  } else {
    long halves = (minutes + 15) / 30;
    if (halves % 2 == 0) snprintf(out, n, "IN %ld HR%s", halves / 2, halves == 2 ? "" : "S");
    else                 snprintf(out, n, "IN %ld.5 HRS", halves / 2);
  }
}

// "~2 IN", "~1 FT", "~1.5 FT" (drawn with '^' = tilde in the fonts); "" under an inch
void snowAmount(float cm, char* out, size_t n) {
  out[0] = 0;
  float in = cm / 2.54f;
  if (in < 1.f) return;
  if (in < 11.5f) { snprintf(out, n, "^%d IN", (int)lroundf(in)); return; }
  int halves = (int)lroundf(in / 6.f);                // half-feet
  if (halves % 2 == 0) snprintf(out, n, "^%d FT", halves / 2);
  else                 snprintf(out, n, "^%d.5 FT", halves / 2);
}

int hourIndex(const Wx& w, time_t t) {  // hourly slot covering time t, -1 if none
  if (w.nHr == 0 || t < w.hrT0) return -1;
  int i = (int)((t - w.hrT0) / 3600);
  return i < w.nHr ? i : -1;
}

// Snow expected from time `from` until the snow stops (2 dry hours), max 24 h
float snowTotalCM(const Wx& w, time_t from) {
  int i = hourIndex(w, from);
  if (i < 0) return 0;
  float sum = 0;
  for (int k = 0; k < 24 && i + k < w.nHr; k++) {
    int j = i + k;
    bool dry = w.hrP[j] < 0.1f && w.hrS[j] <= 0.f;
    bool dryNext = (j + 1 >= w.nHr) || (w.hrP[j + 1] < 0.1f && w.hrS[j + 1] <= 0.f);
    if (k > 0 && dry && dryNext) break;
    sum += w.hrS[j];
  }
  return sum;
}

static inline bool sameSlot(Slot a, Slot b) { return a.type == b.type && a.level == b.level; }

void appendAmount(char* line, size_t n, const char* amt) {
  if (!amt[0]) return;
  size_t l = strlen(line);
  snprintf(line + l, n - l, " ` %s", amt);           // '`' draws a middle dot
}

// Builds the rain/snow bar text from the 15-minute forecast.
// Returns false when it's dry now and for the next PRECIP_HOURS (or no data):
// then the tomorrow line is shown instead.
bool precipLines(const Wx& w, time_t now, bool squall, Lines& L) {
  L.a[0] = L.b[0] = 0;
  int start = -1;                       // slot i covers (end-15min, end], end = minT0 + i*900
  for (int i = 0; i < w.nMin; i++)
    if (w.minT0 + (time_t)i * 900 > now) { start = i; break; }
  if (start < 0) return false;

  Slot s[PRECIP_HOURS * 4] = {};
  time_t begins[PRECIP_HOURS * 4] = {};
  int n = 0;
  for (int i = start; i < w.nMin && n < PRECIP_HOURS * 4; i++, n++) {
    s[n] = classify(w.minP[i], w.minS[i]);
    begins[n] = w.minT0 + (time_t)i * 900 - 900;
  }
  if (n == 0) return false;
  auto minsUntil = [&](int k) -> long {
    long m = (long)((begins[k] - now) / 60);
    return m < 0 ? 0 : m;
  };
  auto dryFrom = [&](int k) -> bool {   // dry for at least 30 min (or to the end of the data)
    return s[k].level == 0 && (k == n - 1 || s[k + 1].level == 0);
  };
  auto holds = [&](int k) -> bool {     // a change that lasts at least 30 min
    return k == n - 1 || sameSlot(s[k], s[k + 1]);
  };
  char t[20], amt[16];

  if (s[0].level == 0) {
    // ---- dry right now: when does it start?
    int first = -1;
    for (int k = 1; k < n; k++) if (s[k].level > 0) { first = k; break; }
    if (first < 0) return false;
    inTime(minsUntil(first), t, sizeof(t));
    snprintf(L.a, sizeof(L.a), "%s %s", slotName(s[first]), t);
    // ...and does it turn into something heavier / different before it stops?
    for (int k = first + 1; k < n; k++) {
      if (dryFrom(k)) break;
      if (s[k].level == 0) continue;
      bool heavier = s[k].type == s[first].type && s[k].level > s[first].level;
      bool other = s[k].type != s[first].type;
      if ((heavier || other) && holds(k) && strcmp(slotName(s[k]), slotName(s[first])) != 0) {
        snprintf(L.b, sizeof(L.b), "THEN %s", slotName(s[k]));
        break;
      }
    }
    amt[0] = 0;
    if (s[first].type != P_RAIN) snowAmount(snowTotalCM(w, begins[first]), amt, sizeof(amt));
    appendAmount(L.b[0] ? L.b : L.a, sizeof(L.a), amt);
    return true;
  }

  // ---- it's coming down right now
  Slot cur = s[0];
  const char* base = (cur.type == P_RAIN && cur.level == 1) ? "DRIZZLE" : typeWord(cur.type);
  int stopAt = -1, changeAt = -1;
  for (int k = 1; k < n; k++) {
    if (dryFrom(k)) { stopAt = k; break; }
    if (changeAt < 0 && s[k].level > 0 && !sameSlot(s[k], cur) && holds(k)) changeAt = k;
  }
  amt[0] = 0;
  if (cur.type != P_RAIN) snowAmount(snowTotalCM(w, now), amt, sizeof(amt));

  if (squall && cur.type != P_RAIN) {   // a snow squall is hitting right now
    if (stopAt > 0) {
      inTime(minsUntil(stopAt), t, sizeof(t));
      snprintf(L.a, sizeof(L.a), "SQUALL ` ENDS %s", t);
    } else {
      snprintf(L.a, sizeof(L.a), "SQUALL NOW");
    }
    appendAmount(L.a, sizeof(L.a), amt);
    return true;
  }
  if (changeAt > 0 && (stopAt < 0 || changeAt < stopAt)) {
    Slot nx = s[changeAt];
    inTime(minsUntil(changeAt), t, sizeof(t));
    if (nx.type != cur.type) {
      snprintf(L.a, sizeof(L.a), "%s TO %s %s", base, typeWord(nx.type), t);
      if (cur.type == P_RAIN) snowAmount(snowTotalCM(w, begins[changeAt]), amt, sizeof(amt));
    }
    else if (nx.level > cur.level)
      snprintf(L.a, sizeof(L.a), "%s HEAVIER %s", nx.type == P_RAIN ? "RAIN" : base, t);
    else
      snprintf(L.a, sizeof(L.a), "%s LIGHTENS %s", base, t);
    if (stopAt > 0) {
      inTime(minsUntil(stopAt), t, sizeof(t));
      snprintf(L.b, sizeof(L.b), "STOPS %s", t);
    }
  } else if (stopAt > 0) {
    inTime(minsUntil(stopAt), t, sizeof(t));
    snprintf(L.a, sizeof(L.a), "%s STOPS %s", base, t);
  } else {
    snprintf(L.a, sizeof(L.a), "%s CONTINUES %d+ HRS", base, (n + 3) / 4);
  }
  appendAmount(L.b[0] ? L.b : L.a, sizeof(L.a), amt);
  return true;
}

// Next High or Low: look at the next 24 hourly temps. If right now is the
// warmest, the next thing coming is the Low (and vice versa); otherwise
// whichever extreme comes first.
bool nextHighLow(const Wx& w, time_t now, bool& isHigh, int& value) {
  int cur = hourIndex(w, now);
  if (cur < 0) return false;
  int end = cur + 24;
  if (end > w.nHr) end = w.nHr;
  if (end - cur < 4) return false;
  int iMax = cur, iMin = cur;
  for (int i = cur + 1; i < end; i++) {
    // on a flat stretch, the extreme "happens" at the end of the stretch
    if (w.hrT[i] > w.hrT[iMax] || (w.hrT[i] == w.hrT[iMax] && i == iMax + 1)) iMax = i;
    if (w.hrT[i] < w.hrT[iMin] || (w.hrT[i] == w.hrT[iMin] && i == iMin + 1)) iMin = i;
  }
  if (iMax == cur)      isHigh = false;
  else if (iMin == cur) isHigh = true;
  else                  isHigh = iMax <= iMin;
  value = (int)lroundf(isHigh ? w.hrT[iMax] : w.hrT[iMin]);
  return true;
}

// Next sunrise or sunset
bool nextSun(const Wx& w, time_t now, bool& rise, time_t& when) {
  time_t best = 0;
  for (int d = 0; d < w.nDay; d++) {
    if (w.sunrise[d] > now && (!best || w.sunrise[d] < best)) { best = w.sunrise[d]; rise = true; }
    if (w.sunset[d] > now && (!best || w.sunset[d] < best)) { best = w.sunset[d]; rise = false; }
  }
  when = best;
  return best != 0;
}

// Feels like: NWS wind chill when cold and windy, heat index when hot
float feelsLike(float tF, float windMph, float rh) {
  if (tF <= 50.f && windMph >= 3.f) {
    float v = powf(windMph, 0.16f);
    return 35.74f + 0.6215f * tF - 35.75f * v + 0.4275f * tF * v;
  }
  if (tF >= 80.f) {
    float simple = 0.5f * (tF + 61.f + (tF - 68.f) * 1.2f + rh * 0.094f);
    if ((simple + tF) / 2.f < 80.f) return simple;
    float T = tF, R = rh;
    return -42.379f + 2.04901523f * T + 10.14333127f * R - 0.22475541f * T * R
           - 0.00683783f * T * T - 0.05481717f * R * R + 0.00122874f * T * T * R
           + 0.00085282f * T * R * R - 0.00000199f * T * T * R * R;
  }
  return tF;
}

// Army heat category from an ESTIMATED WBGT (Bureau of Meteorology formula, which
// assumes sun and light wind). Categories per TB MED 507. 0 = below category 1.
int heatCategory(float tF, float rh, bool day) {
  if (!day || tF < 78.f) return 0;
  float tc = (tF - 32.f) * 5.f / 9.f;
  float e = rh / 100.f * 6.105f * expf(17.27f * tc / (237.7f + tc));
  float wbgtF = (0.567f * tc + 0.393f * e + 3.94f) * 9.f / 5.f + 32.f;
  if (wbgtF >= 90.f) return 5;
  if (wbgtF >= 88.f) return 4;
  if (wbgtF >= 85.f) return 3;
  if (wbgtF >= 82.f) return 2;
  if (wbgtF >= 78.f) return 1;
  return 0;
}

// ------------------------------------------------------------- moon --------
// Low-precision lunar theory (Meeus ch. 47/48)
void moonArgs(time_t t, double& D, double& M, double& Mp) {
  double T = ((double)t / 86400.0 + 2440587.5 - 2451545.0) / 36525.0;
  D  = (297.8501921 + 445267.1114034 * T) * M_PI / 180.0;
  M  = (357.5291092 + 35999.0502909 * T) * M_PI / 180.0;
  Mp = (134.9633964 + 477198.8675055 * T) * M_PI / 180.0;
}

// Moon phase angle in degrees, wrapped to -180..180 (0 = full, +-180 = new)
double moonPhaseAngle(time_t t) {
  double D, M, Mp;
  moonArgs(t, D, M, Mp);
  double i = 180.0 - D * 180.0 / M_PI - 6.289 * sin(Mp) + 2.100 * sin(M) - 1.274 * sin(2 * D - Mp)
             - 0.658 * sin(2 * D) - 0.214 * sin(2 * Mp) - 0.110 * sin(D);
  i = fmod(i, 360.0);
  if (i > 180.0) i -= 360.0;
  if (i <= -180.0) i += 360.0;
  return i;
}

// 0 = new moon, 0.5 = full moon, 0.25 first quarter, 0.75 last quarter
float moonPhase(time_t t) {
  double p = fmod(180.0 - moonPhaseAngle(t), 360.0);
  if (p < 0) p += 360.0;
  return (float)(p / 360.0);
}

double moonDistanceKm(time_t t) {
  double D, M, Mp;
  moonArgs(t, D, M, Mp);
  return 385000.56 - 20905.355 * cos(Mp) - 3699.111 * cos(2 * D - Mp) - 2955.968 * cos(2 * D)
         - 569.925 * cos(2 * Mp) + 48.888 * cos(M);
}

// Time of the full moon nearest to t (searches +-18 days), to about a minute
time_t nearestFullMoon(time_t t) {
  time_t best = t; double bestA = 999;
  for (int h = -18 * 24; h <= 18 * 24; h += 6) {
    time_t c = t + (time_t)h * 3600;
    double a = fabs(moonPhaseAngle(c));
    if (a < bestA) { bestA = a; best = c; }
  }
  for (int step = 3 * 3600; step >= 60; step /= 2) {
    double here = fabs(moonPhaseAngle(best));
    double before = fabs(moonPhaseAngle(best - step)), after = fabs(moonPhaseAngle(best + step));
    if (before < here && before <= after) best -= step;
    else if (after < here) best += step;
  }
  return best;
}

// ------------------------------------------------------------- holidays ----
int dayOfWeek(int y, int m, int d) {    // 0 = Sunday
  static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

int nthWeekday(int y, int m, int wday, int nth) {   // e.g. 3rd Monday
  int first = dayOfWeek(y, m, 1);
  return 1 + (wday - first + 7) % 7 + (nth - 1) * 7;
}

int lastWeekday(int y, int m, int wday) {
  static const int dim[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  int days = dim[m - 1] + ((m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) ? 1 : 0);
  int last = dayOfWeek(y, m, days);
  return days - (last - wday + 7) % 7;
}

// The 11 official U.S. federal holidays (5 U.S.C. 6103), on their actual dates
const char* federalHoliday(int y, int m, int d, bool shortName) {
  if (m == 1 && d == 1) return "NEW YEAR'S DAY";
  if (m == 1 && d == nthWeekday(y, 1, 1, 3)) return "MLK JR. DAY";
  if (m == 2 && d == nthWeekday(y, 2, 1, 3)) return shortName ? "WASHINGTON'S BDAY" : "WASHINGTON'S BIRTHDAY";
  if (m == 5 && d == lastWeekday(y, 5, 1)) return "MEMORIAL DAY";
  if (m == 6 && d == 19) return "JUNETEENTH";
  if (m == 7 && d == 4) return "INDEPENDENCE DAY";
  if (m == 9 && d == nthWeekday(y, 9, 1, 1)) return "LABOR DAY";
  if (m == 10 && d == nthWeekday(y, 10, 1, 2)) return "COLUMBUS DAY";
  if (m == 11 && d == 11) return "VETERANS DAY";
  if (m == 11 && d == nthWeekday(y, 11, 4, 4)) return "THANKSGIVING";
  if (m == 12 && d == 25) return "CHRISTMAS DAY";
  return nullptr;
}

void tomorrowOf(time_t now, struct tm& out) {   // tomorrow at noon, done on the calendar (DST-safe)
  struct tm t;
  localtime_r(&now, &t);
  t.tm_mday += 1; t.tm_hour = 12; t.tm_min = 0; t.tm_sec = 0; t.tm_isdst = -1;
  time_t x = mktime(&t);
  localtime_r(&x, &out);
}

// Fills out[] with e.g. "TOMORROW: CHRISTMAS DAY". Returns false if no holiday.
bool holidayLine(time_t now, char* out, size_t n) {
  struct tm t, tm2;
  localtime_r(&now, &t);
  tomorrowOf(now, tm2);
  const int maxW = W - 34;             // room left between the two stars
  const char* h = federalHoliday(tm2.tm_year + 1900, tm2.tm_mon + 1, tm2.tm_mday, false);
  if (h) {
    snprintf(out, n, "TOMORROW: %s", h);
    if (!fits(out, maxW))
      snprintf(out, n, "TMRW: %s", federalHoliday(tm2.tm_year + 1900, tm2.tm_mon + 1, tm2.tm_mday, true));
    return true;
  }
#if SHOW_HOLIDAY_TODAY
  h = federalHoliday(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, false);
  if (h) {
    snprintf(out, n, "TODAY: %s", h);
    if (!fits(out, maxW))
      snprintf(out, n, "TODAY: %s", federalHoliday(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, true));
    return true;
  }
#endif
  return false;
}

// ------------------------------------------------------------- sky ---------
// Equinox / solstice (Meeus ch. 27, mean terms; good to within a few hours)
time_t seasonStart(int year, int which) {      // 0 = spring, 1 = summer, 2 = fall, 3 = winter
  double Y = (year - 2000) / 1000.0, jde;
  switch (which) {
    case 0:  jde = 2451623.80984 + 365242.37404 * Y + 0.05169 * Y * Y - 0.00411 * Y * Y * Y - 0.00057 * Y * Y * Y * Y; break;
    case 1:  jde = 2451716.56767 + 365241.62603 * Y + 0.00325 * Y * Y + 0.00888 * Y * Y * Y - 0.00030 * Y * Y * Y * Y; break;
    case 2:  jde = 2451810.21715 + 365242.01767 * Y - 0.11575 * Y * Y + 0.00337 * Y * Y * Y + 0.00078 * Y * Y * Y * Y; break;
    default: jde = 2451900.05952 + 365242.74049 * Y - 0.06223 * Y * Y - 0.00823 * Y * Y * Y + 0.00032 * Y * Y * Y * Y; break;
  }
  return (time_t)((jde - 2440587.5) * 86400.0);
}

bool sameLocalDay(time_t a, time_t b) {
  struct tm x, y;
  localtime_r(&a, &x); localtime_r(&b, &y);
  return x.tm_year == y.tm_year && x.tm_yday == y.tm_yday;
}

// Is tonight cloudy? (average cloud cover 21:00-02:00)
bool cloudyTonight(const Wx& w, time_t now) {
  struct tm t; localtime_r(&now, &t);
  time_t start = localTimeOf(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour < 4 ? 0 : 21, 0);
  if (t.tm_hour < 4) start -= 3 * 3600;
  int sum = 0, cnt = 0;
  for (int k = 0; k < 5; k++) {
    int i = hourIndex(w, start + (time_t)k * 3600);
    if (i >= 0) { sum += w.hrCloud[i]; cnt++; }
  }
  return cnt > 0 && sum / cnt >= 80;
}

// Builds the sky-event line. Returns false if nothing is happening.
// nightSky = it's something you look at in the night sky (gets "· CLOUDY" if hidden)
bool skyLine(const Wx& w, time_t now, char* out, size_t n) {
  struct tm t, tm2;
  localtime_r(&now, &t);
  tomorrowOf(now, tm2);
  const int maxW = W - 34;
  char buf[64];
  bool nightSky = false;
  buf[0] = 0;

  // 2. northern lights
  if (!buf[0] && w.kpTonight >= auroraKp() && w.kpFetched > now - 6 * 3600) {
    snprintf(buf, sizeof(buf), "AURORA POSSIBLE TONIGHT ` KP %d", w.kpTonight);
    if (!fits(buf, maxW)) snprintf(buf, sizeof(buf), "AURORA POSSIBLE TONIGHT");
    nightSky = true;
  }
  // 3. full moon tonight (full moon between today noon and tomorrow noon)
  if (!buf[0]) {
    time_t noon = localTimeOf(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, 12, 0);
    if (t.tm_hour < 6) noon -= 86400;              // after midnight: still "tonight"
    time_t fm = nearestFullMoon(noon + 12 * 3600);
    if (fm >= noon && fm < noon + 86400) {
      static const char* const NAMES[12] = { "WOLF", "SNOW", "WORM", "PINK", "FLOWER", "STRAWBERRY",
                                             "BUCK", "STURGEON", "HARVEST", "HUNTER'S", "BEAVER", "COLD" };
      struct tm f; localtime_r(&fm, &f);
      bool super = moonDistanceKm(fm) < 362000.0;
      if (super) snprintf(buf, sizeof(buf), "SUPERMOON: %s MOON", NAMES[f.tm_mon]);
      else       snprintf(buf, sizeof(buf), "FULL %s MOON TONIGHT", NAMES[f.tm_mon]);
      nightSky = true;
    }
  }
  // 4. meteor shower peaks (evening of)
  if (!buf[0]) {
    static const struct { int8_t m, d; const char* name; } SHOWERS[] = {
      {1, 3, "QUADRANTID"}, {4, 22, "LYRID"}, {5, 5, "ETA AQUARIID"}, {8, 12, "PERSEID"},
      {10, 21, "ORIONID"}, {11, 17, "LEONID"}, {12, 13, "GEMINID"} };
    for (auto& s : SHOWERS) {
      if (s.m == t.tm_mon + 1 && s.d == t.tm_mday) {
        snprintf(buf, sizeof(buf), "%s METEORS TONIGHT", s.name);
        nightSky = true;
        break;
      }
    }
  }
  // 5. clock change tonight
  if (!buf[0]) {
    struct tm noon = t; noon.tm_hour = 12; noon.tm_min = 0; noon.tm_isdst = -1;
    time_t tn = mktime(&noon);
    struct tm a; localtime_r(&tn, &a);
    if (a.tm_isdst != tm2.tm_isdst)
      snprintf(buf, sizeof(buf), tm2.tm_isdst ? "SPRING FORWARD TONIGHT" : "CLOCKS FALL BACK TONIGHT");
  }
  // 6. first day of a season
  if (!buf[0]) {
    static const char* const SEASONS[4] = { "SPRING", "SUMMER", "FALL", "WINTER" };
    for (int k = 0; k < 4; k++) {
      if (sameLocalDay(seasonStart(t.tm_year + 1900, k), now)) {
        snprintf(buf, sizeof(buf), "FIRST DAY OF %s", SEASONS[k]);
        break;
      }
    }
  }
  if (!buf[0]) return false;
  if (nightSky && cloudyTonight(w, now)) {
    char tmp[64];
    snprintf(tmp, sizeof(tmp), "%s ` CLOUDY", buf);
    if (fits(tmp, maxW)) strcpy(buf, tmp);
  }
  snprintf(out, n, "%s", buf);
  return true;
}

// ------------------------------------------------------------- tomorrow ----
int todayIndex(const Wx& w, time_t now) {
  int idx = -1;
  for (int d = 0; d < w.nDay; d++) if (w.dayT[d] <= now) idx = d;
  return idx;
}

const char* skyWord(uint8_t code) {
  if (code <= 1) return "SUNNY";
  if (code == 2) return "PARTLY SUNNY";
  if (code == 3) return "CLOUDY";
  if (code == 45 || code == 48) return "FOGGY";
  if (code >= 95) return "STORMS";
  if (isSnowCode(code)) return "SNOWY";
  return "RAINY";
}

// "TMRW: SAME BUT WINDIER", "TMRW: DRY, CLOUDY", "TMRW: COLDER ` HIGH 28~", "TMRW: SNOW ~1 FT"
bool tomorrowLine(const Wx& w, time_t now, bool wetNow, char* out, size_t n) {
  int td = todayIndex(w, now);
  if (td < 0 || td + 1 >= w.nDay) return false;
  int tm = td + 1;
  const char* tw = "";
  float dT = w.dMax[tm] - w.dMax[td];
  if (dT >= 15) tw = "MUCH WARMER"; else if (dT >= 5) tw = "WARMER";
  else if (dT <= -15) tw = "MUCH COLDER"; else if (dT <= -5) tw = "COLDER";
  const char* ww = "";
  float dW = w.dWind[tm] - w.dWind[td];
  if (dW >= 8) ww = "WINDIER"; else if (dW <= -8) ww = "CALMER";
  char pw[24] = "";
  bool dry = false;
  if (w.dPop[tm] >= 50) {
    if (w.dSnow[tm] >= 0.5f) {
      char amt[16]; snowAmount(w.dSnow[tm], amt, sizeof(amt));
      if (amt[0]) snprintf(pw, sizeof(pw), "SNOW %s", amt); else snprintf(pw, sizeof(pw), "SNOW LIKELY");
    } else {
      snprintf(pw, sizeof(pw), "RAIN LIKELY");
    }
  } else if ((wetNow || w.dPop[td] >= 50) && w.dPop[tm] < 30) {
    snprintf(pw, sizeof(pw), "DRY");
    dry = true;
  }
  const char* sky = skyWord(w.dCode[tm]);
  char high[16];
  snprintf(high, sizeof(high), "HIGH %d~", (int)lroundf(w.dMax[tm]));   // '~' = degree

  char c[3][64];
  if (!tw[0] && !pw[0] && !ww[0]) {
    snprintf(c[0], 64, "TMRW: SAME AS TODAY ` %s", sky);
    snprintf(c[1], 64, "TMRW: SAME AS TODAY");
    snprintf(c[2], 64, "TMRW: SAME");
  } else if (!tw[0] && !pw[0]) {
    snprintf(c[0], 64, "TMRW: SAME BUT %s", ww);
    snprintf(c[1], 64, "TMRW: %s", ww);
    snprintf(c[2], 64, "TMRW: %s", ww);
  } else {
    char parts[48] = "";
    auto add = [&](const char* p) {
      if (!p[0]) return;
      if (parts[0]) strncat(parts, ", ", sizeof(parts) - strlen(parts) - 1);
      strncat(parts, p, sizeof(parts) - strlen(parts) - 1);
    };
    add(tw);
    if (pw[0]) add(pw);
    if (dry || (!pw[0] && tw[0])) add(sky);
    add(ww);
    snprintf(c[0], 64, "TMRW: %s ` %s", parts, high);
    snprintf(c[1], 64, "TMRW: %s", parts);
    if (tw[0] && pw[0]) snprintf(c[2], 64, "TMRW: %s, %s", tw, pw);
    else if (tw[0])     snprintf(c[2], 64, "TMRW: %s ` %s", tw, high);
    else                snprintf(c[2], 64, "TMRW: %s", pw[0] ? pw : sky);
  }
  for (int k = 0; k < 3; k++) {
    if (fits(c[k], W - 6) || k == 2) { snprintf(out, n, "%s", c[k]); return true; }
  }
  return false;
}

// ------------------------------------------------------------- ride check --
// Returns 0 = no line, 1 = plain line, 2 = starred line (GOOD RIDE DAY)
int rideLine(const Wx& w, time_t now, char* out, size_t n) {
  struct tm t; localtime_r(&now, &t);
  if (t.tm_hour < 6 || t.tm_hour >= 18) return 0;        // only during the day
  int cur = hourIndex(w, now);
  if (cur < 0) return 0;
  int end = cur + (18 - t.tm_hour);                       // up to 18:00
  if (end > w.nHr) end = w.nHr;
  // rain or snow within 3 hours?
  bool snowSoon = false, wetSoon = false;
  for (int i = 0; i < w.nMin; i++) {
    time_t e = w.minT0 + (time_t)i * 900;
    if (e <= now || e > now + 3 * 3600) continue;
    Slot s = classify(w.minP[i], w.minS[i]);
    if (s.level) { wetSoon = true; if (s.type != P_RAIN) snowSoon = true; }
  }
  for (int i = cur; i < cur + 3 && i < w.nHr; i++) {
    if (w.hrP[i] >= 0.2f || w.hrPop[i] >= cfg.popMax) { wetSoon = true; if (w.hrS[i] > 0) snowSoon = true; }
  }
  const char* A = ACT_WORD[cfg.act];
  if (wetSoon) { snprintf(out, n, snowSoon ? "NO %s ` SNOW SOON" : "NO %s ` RAIN SOON", A); return 1; }
  float maxT = w.temp, minT = w.temp;
  int maxG = 0, firstGusty = -1, firstCalmAfter = -1;
  for (int i = cur; i < end; i++) {
    if (w.hrT[i] > maxT) maxT = w.hrT[i];
    if (w.hrT[i] < minT) minT = w.hrT[i];
    if (w.hrGust[i] > maxG) maxG = w.hrGust[i];
    bool gusty = w.hrGust[i] >= cfg.gustMax;
    if (gusty && firstGusty < 0) firstGusty = i;
    if (!gusty && firstGusty == cur && firstCalmAfter < 0) firstCalmAfter = i;
  }
  if (maxT < cfg.tMin) { snprintf(out, n, cfg.act == ACT_ANY ? "TOO COLD OUTSIDE" : "TOO COLD TO %s", A); return 1; }
  if (w.temp >= cfg.tMax) { snprintf(out, n, cfg.act == ACT_ANY ? "TOO HOT OUTSIDE" : "TOO HOT TO %s", A); return 1; }
  if (firstGusty >= 0) {
    if (firstGusty == cur && firstCalmAfter < 0) {
      if (cfg.act == ACT_ANY) snprintf(out, n, "TOO GUSTY ` %d MPH", maxG);
      else                    snprintf(out, n, "TOO GUSTY TO %s ` %d MPH", A, maxG);
      return 1;
    }
    if (firstGusty == cur) {
      snprintf(out, n, "GUSTY ` %s AFTER %02d:00", A, localHour(w.hrT0 + (time_t)firstCalmAfter * 3600));
      return 1;
    }
    snprintf(out, n, "%s BEFORE %02d:00", A, localHour(w.hrT0 + (time_t)firstGusty * 3600));
    return 1;
  }
  if (maxT >= cfg.tMin + 5 && maxT <= cfg.tMax - 5) { snprintf(out, n, cfg.act == ACT_ANY ? "GOOD DAY OUTSIDE" : "GOOD %s DAY", A); return 2; }
  snprintf(out, n, cfg.act == ACT_ANY ? "OK DAY OUTSIDE" : "OK %s DAY", A);
  return 1;
}

// Rain or snow recently (or coming) and it's at/below freezing
bool iceRisk(const Wx& w, time_t now) {
  if (w.code == 56 || w.code == 57 || w.code == 66 || w.code == 67) return true;
  int cur = hourIndex(w, now);
  if (cur < 0) return false;
  float minT = w.temp, wet = 0;
  for (int i = cur; i < cur + 3 && i < w.nHr; i++) if (w.hrT[i] < minT) minT = w.hrT[i];
  for (int i = cur - 6; i <= cur + 3; i++) if (i >= 0 && i < w.nHr) wet += w.hrP[i];
  return (w.temp <= 34.f || minT <= 32.f) && wet >= 0.2f;
}

// ------------------------------------------------------- pages & settings ---
uint8_t page = PG_MAIN;
uint8_t setRow = 0;                    // highlighted line on the settings page
bool resetArmed = false;               // "Reset to default" needs BOOT twice
static constexpr uint8_t SET_ROWS = 7;
bool    sAlertSound = true;            // warnings sound (Tornado always does)
bool    sBikeAnn = true;               // bike window announcements
bool    sFortDrum = false;             // Fort Drum bar on Main + status voice
bool    sForecast5 = true;             // forecast page: 5-day (true) or 3-day
uint8_t sVolume = 2;                   // 0 low, 1 med, 2 high
static const char* const VOL_NAMES[] = { "LOW", "MED", "HIGH" };

// --------------------------------------------------------- ride windows ----
static const char* const RIDE_WORD[] = { "OK", "RAIN", "SNOW", "WIND", "COLD", "HOT", "DARK", "?" };

time_t localMidnight(time_t t, int addDays) {
  struct tm m; localtime_r(&t, &m);
  m.tm_hour = 0; m.tm_min = 0; m.tm_sec = 0; m.tm_mday += addDays; m.tm_isdst = -1;
  return mktime(&m);
}

// daylight for the hour starting at t (middle of the hour between sunrise and sunset)
bool hourInDaylight(const Wx& w, time_t t) {
  time_t mid = t + 1800;
  for (int d = 0; d < w.nDay; d++) {
    if (w.sunrise[d] && w.sunset[d] && mid >= w.dayT[d] && mid < w.dayT[d] + 86400)
      return mid >= w.sunrise[d] && mid <= w.sunset[d];
  }
  int h = localHour(t);
  return h >= 7 && h < 17;             // no sun times for that day: rough guess
}

uint8_t rideHourWhy(const Wx& w, int i) {
  time_t t = w.hrT0 + (time_t)i * 3600;
  if (!hourInDaylight(w, t)) return RW_DARK;
  if (w.hrP[i] >= 0.2f || w.hrPop[i] >= cfg.popMax) return w.hrS[i] > 0 ? RW_SNOW : RW_RAIN;
  if (w.hrGust[i] >= cfg.gustMax) return RW_WIND;
  if (w.hrT[i] < cfg.tMin) return RW_COLD;
  if (w.hrT[i] >= cfg.tMax) return RW_HOT;
  return RW_OK;
}

// The ride window for one day. Today (from = now): the first window that hasn't
// ended yet. Other days (from = 0): the longest window of the day.
RideDay rideDay(const Wx& w, time_t dayStart, time_t from) {
  RideDay r = { dayStart, 0, 0, RW_NODATA, -99.f, 0 };
  int i0 = hourIndex(w, dayStart), i1 = hourIndex(w, dayStart + 23 * 3600);
  if (i0 < 0 || i1 < 0) return r;
  uint16_t cnt[8] = {0};
  int runStart = -1, bestS = -1, bestE = -1;
  float dayMax = -99.f; int dayGust = 0;
  for (int i = i0; i <= i1 + 1; i++) {
    uint8_t why = (i <= i1) ? rideHourWhy(w, i) : RW_DARK;
    if (i <= i1) {
      cnt[why]++;
      if (why != RW_DARK) {
        if (w.hrT[i] > dayMax) dayMax = w.hrT[i];
        if (w.hrGust[i] > dayGust) dayGust = w.hrGust[i];
      }
    }
    if (why == RW_OK) { if (runStart < 0) runStart = i; continue; }
    if (runStart >= 0) {
      int len = i - runStart;
      time_t endT = w.hrT0 + (time_t)i * 3600;
      bool usable = len >= cfg.minHours && endT > from;
      if (usable) {
        if (from) { if (bestS < 0) { bestS = runStart; bestE = i; } }
        else if (bestS < 0 || len > bestE - bestS) { bestS = runStart; bestE = i; }
      }
      runStart = -1;
    }
  }
  r.tMax = dayMax; r.gustMax = dayGust;
  if (bestS >= 0) {
    r.start = w.hrT0 + (time_t)bestS * 3600;
    r.end   = w.hrT0 + (time_t)bestE * 3600;
    r.why = RW_OK;
    r.tMax = -99.f; r.gustMax = 0;
    for (int i = bestS; i < bestE; i++) {
      if (w.hrT[i] > r.tMax) r.tMax = w.hrT[i];
      if (w.hrGust[i] > r.gustMax) r.gustMax = w.hrGust[i];
    }
    return r;
  }
  // no window: say why (weather beats cold/hot; dark only if it's all that's left)
  static const uint8_t ORDER[] = { RW_SNOW, RW_RAIN, RW_WIND, RW_COLD, RW_HOT };
  uint8_t best = RW_DARK; uint16_t bestN = 0;
  for (uint8_t k : ORDER) if (cnt[k] > bestN) { bestN = cnt[k]; best = k; }
  r.why = best;
  return r;
}

bool rideOpenNow(const RideDay& r, time_t now) { return r.why == RW_OK && r.start <= now && now < r.end; }

const char* dayName(time_t t) {
  static const char* const N[] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
  struct tm m; localtime_r(&t, &m);
  return N[m.tm_wday];
}

// One short push line for the bottom of the bike page
void bikePushLine(const Wx& w, time_t now, char* out, size_t n) {
  RideDay d[5];
  time_t today = localMidnight(now, 0);
  d[0] = rideDay(w, today, now);
  for (int k = 1; k < 5; k++) d[k] = rideDay(w, localMidnight(now, k), 0);
  int good = 0;
  for (int k = 1; k < 5; k++) if (d[k].why == RW_OK) good++;
  if (d[0].why == RW_OK) {
    bool tmrwBad = d[1].why != RW_OK && d[1].why != RW_NODATA;
    if (tmrwBad && d[1].why != RW_DARK) { snprintf(out, n, "GO TODAY ` %s TMRW", RIDE_WORD[d[1].why]); return; }
    if (localHour(d[0].end) < 16) { snprintf(out, n, "GO BEFORE %02d:00", localHour(d[0].end)); return; }
    if (good >= 3) { snprintf(out, n, "GOOD STRETCH AHEAD"); return; }
    snprintf(out, n, "GOOD WINDOW TODAY");
    return;
  }
  for (int k = 1; k < 5; k++) {
    if (d[k].why != RW_OK) continue;
    if (k == 1) snprintf(out, n, "NEXT WINDOW TMRW %02d:00", localHour(d[1].start));
    else        snprintf(out, n, "NO WINDOW TILL %s", dayName(d[k].dayStart));
    return;
  }
  int cold = 0;
  for (int k = 0; k < 5; k++) if (d[k].why == RW_COLD) cold++;
  snprintf(out, n, cold >= 3 ? "TOO COLD ALL WEEK" : "NO WINDOW DAYS AHEAD");
}

// ---- bike window announcements (the hardware code plays what this returns)
enum : uint8_t { BA_OPEN60 = 1, BA_OPEN30 = 2, BA_OPEN = 4, BA_CLOSE60 = 8, BA_CLOSE30 = 16, BA_CLOSED = 32 };
static constexpr uint8_t BA_NONE = 0xFF;

// Returns which voice is due now (V_BIKE_...), or BA_NONE. No opening calls on days
// that are good from the morning on (summer); closing calls always.
uint8_t bikeAnnounceDue(const Wx& w, const RideDay& r, time_t now, BikeAnn& st) {
  // the window we were in just ended (within 15 min): "Bike window is closed"
  if (st.end && now >= st.end && now - st.end < 900 && (st.done & BA_CLOSE30) && !(st.done & BA_CLOSED)
      && (r.why != RW_OK || r.start > now)) {
    st.done |= BA_CLOSED; return V_BIKE_CLOSED;
  }
  if (r.why != RW_OK) return BA_NONE;
  if (st.start == 0 || llabs((long long)(r.start - st.start)) > 1800) { st.done &= ~(BA_OPEN60 | BA_OPEN30 | BA_OPEN); st.start = r.start; }
  if (st.end == 0 || llabs((long long)(r.end - st.end)) > 1800) { st.done &= ~(BA_CLOSE60 | BA_CLOSE30 | BA_CLOSED); st.end = r.end; }
  st.start = r.start; st.end = r.end;
  // morning window? (starts within an hour of sunrise, or before 09:00)
  bool morning = localHour(r.start) < 9;
  for (int d = 0; d < w.nDay; d++)
    if (w.sunrise[d] && r.start >= w.dayT[d] && r.start < w.dayT[d] + 86400 && r.start <= w.sunrise[d] + 3600) morning = true;
  if (morning) st.done |= BA_OPEN60 | BA_OPEN30 | BA_OPEN;
  long toEnd = (long)(r.end - now), toStart = (long)(r.start - now);
  if (toEnd > 0 && toEnd <= 1800 && !(st.done & BA_CLOSE30)) { st.done |= BA_CLOSE30 | BA_CLOSE60; return V_BIKE_CLOSE30; }
  if (toEnd > 1800 && toEnd <= 3600 && !(st.done & BA_CLOSE60)) { st.done |= BA_CLOSE60; return V_BIKE_CLOSE60; }
  if (toStart <= 0 && toStart > -900 && toEnd > 0 && !(st.done & BA_OPEN)) { st.done |= BA_OPEN | BA_OPEN30 | BA_OPEN60; return V_BIKE_OPEN; }
  if (toStart > 0 && toStart <= 1800 && !(st.done & BA_OPEN30)) { st.done |= BA_OPEN30 | BA_OPEN60; return V_BIKE_OPEN30; }
  if (toStart > 1800 && toStart <= 3600 && !(st.done & BA_OPEN60)) { st.done |= BA_OPEN60; return V_BIKE_OPEN60; }
  return BA_NONE;
}

// ------------------------------------------------------------- alerts ------
// Biggest gust the NWS text itself mentions: "gusts up to 55 mph",
// "gusts of 50 to 60 mph" ... (the forecast model often runs lower than NWS).
int nwsGustMph(const char* text) {
  int best = 0;
  const char* p = text;
  while ((p = findCI(p, "gust"))) {
    const char* mph = findCI(p, "mph");
    if (mph && mph - p <= 40) {
      for (const char* q = p; q < mph; q++) {
        if (*q >= '0' && *q <= '9' && !(q > p && q[-1] >= '0' && q[-1] <= '9')) {
          int v = atoi(q);
          if (v > best && v < 200) best = v;
        }
      }
    }
    p += 4;
  }
  return best;
}

// Which NWS alerts matter. Everything not listed (lakeshore flooding, marine,
// beach, river, special weather statements, advisories...) is ignored.
AlertInfo classifyAlert(const char* ev, bool emergency, int gustMax) {
  static const struct { const char* name; uint8_t kind; bool night; int rank; } LIST[] = {
    { "Tsunami Warning",             ALK_WARN,  true,  103 },
    { "Evacuation Immediate",        ALK_WARN,  true,  102 },
    { "Tornado Emergency",           ALK_WARN,  true,  101 },   // Tornado Warning with TORNADO EMERGENCY in it
    { "Tornado Warning",             ALK_WARN,  true,  100 },
    { "Shelter In Place Warning",    ALK_WARN,  true,   97 },
    { "Hurricane Warning",           ALK_WARN,  true,   96 },
    { "Typhoon Warning",             ALK_WARN,  true,   96 },
    { "Storm Surge Warning",         ALK_WARN,  true,   95 },
    { "Civil Emergency Message",     ALK_WARN,  true,   94 },
    { "Fire Warning",                ALK_WARN,  true,   93 },
    { "Tropical Storm Warning",      ALK_WARN,  false,  89 },
    { "Avalanche Warning",           ALK_WARN,  false,  84 },
    { "Dust Storm Warning",          ALK_WARN,  false,  83 },
    { "Coastal Flood Warning",       ALK_WARN,  false,  81 },
    { "Red Flag Warning",            ALK_WARN,  false,  60 },
    { "Hurricane Watch",             ALK_WATCH, false,  52 },
    { "Tropical Storm Watch",        ALK_WATCH, false,  48 },
    { "Storm Surge Watch",           ALK_WATCH, false,  47 },
    { "Extreme Wind Warning",        ALK_WARN,  true,   99 },
    { "Flash Flood Warning",         ALK_WARN,  false,  90 },   // night only if EMERGENCY
    { "Blizzard Warning",            ALK_WARN,  false,  88 },
    { "Ice Storm Warning",           ALK_WARN,  false,  87 },
    { "Snow Squall Warning",         ALK_WARN,  false,  86 },
    { "Severe Thunderstorm Warning", ALK_WARN,  false,  85 },
    { "Winter Storm Warning",        ALK_WARN,  false,  80 },
    { "Lake Effect Snow Warning",    ALK_WARN,  false,  80 },
    { "Extreme Cold Warning",        ALK_WARN,  false,  75 },
    { "Wind Chill Warning",          ALK_WARN,  false,  75 },
    { "Flood Warning",               ALK_WARN,  false,  82 },   // river flooding (spring melt)
    { "Extreme Heat Warning",        ALK_WARN,  false,  78 },
    { "Excessive Heat Warning",      ALK_WARN,  false,  78 },   // old NWS name
    { "High Wind Warning",           ALK_WARN,  false,  70 },   // only if gusts 50+
    { "Tornado Watch",               ALK_WATCH, false,  50 },
    { "Severe Thunderstorm Watch",   ALK_WATCH, false,  45 },
    { "Blizzard Watch",              ALK_WATCH, false,  44 },
    { "Winter Storm Watch",          ALK_WATCH, false,  43 },
    { "Lake Effect Snow Watch",      ALK_WATCH, false,  42 },
    { "Flash Flood Watch",           ALK_WATCH, false,  41 },
    { "Extreme Cold Watch",          ALK_WATCH, false,  40 },
    { "Wind Chill Watch",            ALK_WATCH, false,  40 },
    { "High Wind Watch",             ALK_WATCH, false,  39 },   // only if gusts 50+
    { "Flood Watch",                 ALK_WATCH, false,  38 },
    { "Extreme Heat Watch",          ALK_WATCH, false,  37 },
    { "Excessive Heat Watch",        ALK_WATCH, false,  37 },
  };
  AlertInfo r = { ALK_NONE, false, 0 };
  for (auto& e : LIST) {
    if (strcmp(ev, e.name) != 0) continue;
    if (!strncmp(e.name, "High Wind", 9) && gustMax < 50) return r;   // warning or watch
    r.kind = e.kind; r.night = e.night; r.rank = e.rank;
    if (!strcmp(e.name, "Flash Flood Warning") && emergency) { r.night = true; r.rank = 98; }
    return r;
  }
  return r;
}

// Which sound + voice goes with the alert on screen (uppercase NWS event name)
void alertSound(const char* alertUpper, bool nightAllowed, uint8_t& level, uint8_t& voice) {
  static const struct { const char* key; uint8_t level; uint8_t voice; } MAP[] = {
    { "TORNADO EMERGENCY",           AL_URGENT, V_TORNADO_EMERG },
    { "TSUNAMI WARNING",             AL_URGENT, V_TSUNAMI },
    { "EVACUATION IMMEDIATE",        AL_URGENT, V_EVACUATE },
    { "SHELTER IN PLACE WARNING",    AL_URGENT, V_SHELTER },
    { "HURRICANE WARNING",           AL_MAJOR,  V_HURRICANE },
    { "TYPHOON WARNING",             AL_MAJOR,  V_HURRICANE },
    { "TROPICAL STORM WARNING",      AL_MAJOR,  V_TROPICAL },
    { "STORM SURGE WARNING",         AL_MAJOR,  V_SURGE },
    { "COASTAL FLOOD WARNING",       AL_MAJOR,  V_COASTAL },
    { "DUST STORM WARNING",          AL_MAJOR,  V_DUST },
    { "FIRE WARNING",                AL_MAJOR,  V_FIRE },
    { "AVALANCHE WARNING",           AL_MAJOR,  V_AVALANCHE },
    { "CIVIL EMERGENCY MESSAGE",     AL_MAJOR,  V_CIVIL },
    { "RED FLAG WARNING",            AL_MILD,   V_RED_FLAG },
    { "TORNADO WARNING",             AL_URGENT, V_TORNADO },
    { "EXTREME WIND WARNING",        AL_URGENT, V_EXTREME_WIND },
    { "FLASH FLOOD WARNING",         AL_MAJOR,  V_FLASH_FLOOD },
    { "BLIZZARD WARNING",            AL_MAJOR,  V_BLIZZARD },
    { "SNOW SQUALL WARNING",         AL_MAJOR,  V_SNOW_SQUALL },
    { "SEVERE THUNDERSTORM WARNING", AL_MAJOR,  V_SEVERE_STORM },
    { "ICE STORM WARNING",           AL_MAJOR,  V_ICE_STORM },
    { "WINTER STORM WARNING",        AL_MAJOR,  V_WINTER_STORM },
    { "LAKE EFFECT SNOW WARNING",    AL_MAJOR,  V_LAKE_EFFECT },
    { "EXTREME COLD WARNING",        AL_MILD,   V_EXTREME_COLD },
    { "WIND CHILL WARNING",          AL_MILD,   V_WIND_CHILL },
    { "HIGH WIND WARNING",           AL_MILD,   V_HIGH_WIND },
    { "EXTREME HEAT WARNING",        AL_MILD,   V_EXTREME_HEAT },
    { "EXCESSIVE HEAT WARNING",      AL_MILD,   V_EXTREME_HEAT },
    { "FLOOD WARNING",               AL_MAJOR,  V_FLOOD },
  };
  level = AL_MAJOR; voice = V_WINTER_STORM;
  for (auto& m : MAP) {
    if (strncmp(alertUpper, m.key, strlen(m.key)) == 0) {
      level = m.level; voice = m.voice;
      if (voice == V_FLASH_FLOOD && nightAllowed) { level = AL_URGENT; voice = V_FF_EMERGENCY; }   // flash flood EMERGENCY
      return;
    }
  }
}

// ------------------------------------------------------------- fort drum ---
void drumOut(DrumScan& d, char c) {
  if (isspace((uint8_t)c)) c = ' ';
  if (c == ' ' && d.lastOut == ' ') return;
  d.lastOut = c;
  memmove(d.roll, d.roll + 1, sizeof(d.roll) - 2);
  d.roll[sizeof(d.roll) - 2] = c;
  d.roll[sizeof(d.roll) - 1] = 0;
  if (d.inSec && d.len < (int)sizeof(d.text) - 1) {
    d.text[d.len++] = c;
    d.text[d.len] = 0;
  }
  static const char* START = "Installation Status";
  size_t rl = strlen(d.roll), sl = strlen(START);
  if (rl >= sl && strcmp(d.roll + rl - sl, START) == 0) {
    d.inSec = true; d.found = true; d.len = 0; d.text[0] = 0;   // (re)start the section
  }
  // the explanation of the three orders always follows the real status - stop there
  if (d.inSec && d.len > 9 && strcmp(d.text + d.len - 9, "may issue") == 0) {
    d.len -= 9; d.text[d.len] = 0;
    d.inSec = false; d.done = true;
  }
}

void drumFeed(DrumScan& d, char c) {
  if (d.done) return;
  if (d.inTag) { if (c == '>') { d.inTag = false; drumOut(d, ' '); } return; }
  if (c == '<') { d.inTag = true; return; }
  if (d.inEnt) {
    if (c == ';' || d.entLen >= (int)sizeof(d.ent) - 1) {
      d.ent[d.entLen] = 0;
      d.inEnt = false;
      drumOut(d, strcmp(d.ent, "amp") == 0 ? '&' : ' ');
    } else {
      d.ent[d.entLen++] = c;
    }
    return;
  }
  if (c == '&') { d.inEnt = true; d.entLen = 0; return; }
  drumOut(d, c);
}

// Copies the first word after "label" (e.g. "Cantonment:" -> "GREEN")
void wordAfter(const char* text, const char* label, char* out, size_t n) {
  out[0] = 0;
  const char* p = findCI(text, label);
  if (!p) return;
  p += strlen(label);
  while (*p == ' ') p++;
  size_t k = 0;
  while (isalpha((uint8_t)*p) && k < n - 1) out[k++] = toupper((uint8_t)*p++);
  out[k] = 0;
}

// Looks just after an order for a time like "10:00 AM", "1000" or "10 a.m."
void timeAfter(const char* p, char* out, size_t n) {
  out[0] = 0;
  for (int i = 0; i < 60 && p[i]; i++) {
    if (!isdigit((uint8_t)p[i])) continue;
    char tok[12]; int k = 0, j = i;
    bool colon = false;
    while ((isdigit((uint8_t)p[j]) || p[j] == ':') && k < 6) { colon |= (p[j] == ':'); tok[k++] = p[j++]; }
    tok[k] = 0;
    const char* q = p + j;
    while (*q == ' ') q++;
    const char* ampm = nullptr;
    if (startsWithCI(q, "am") || startsWithCI(q, "a.m")) ampm = "AM";
    else if (startsWithCI(q, "pm") || startsWithCI(q, "p.m")) ampm = "PM";
    bool digits4 = (k == 4 && !colon);
    if (colon || digits4 || ampm) {
      snprintf(out, n, "%s%s", tok, ampm ? ampm : "");
      return;
    }
    i = j;                             // e.g. a date like "03 December" - skip it
  }
}

int roadRank(const char* c) {          // 0 green/unknown, 1 amber, 2 red, 3 black or worse
  if (!c[0] || !strcmp(c, "GREEN")) return 0;
  if (!strcmp(c, "AMBER")) return 1;
  if (!strcmp(c, "RED")) return 2;
  return 3;
}

// Turns the scanned status text into the Fort Drum box (style PS_NONE = all normal)
DrumResult drumResult(const char* text) {
  DrumResult r;
  r.line1[0] = r.line2[0] = 0;
  r.style = PS_NONE;
  char cant[12], range[12], tm[12];
  wordAfter(text, "Cantonment:", cant, sizeof(cant));
  wordAfter(text, "Range:", range, sizeof(range));
  int worst = roadRank(cant) > roadRank(range) ? roadRank(cant) : roadRank(range);
  const char* p;
  char order[40] = "";
  int orderStyle = PS_NONE;
  if ((p = findCI(text, "do not report"))) {
    snprintf(order, sizeof(order), "FT DRUM: DO NOT REPORT");
    orderStyle = PS_BLACK;
  } else if ((p = findCI(text, "delayed report"))) {
    timeAfter(p, tm, sizeof(tm));
    if (tm[0]) snprintf(order, sizeof(order), "FT DRUM: DELAYED RPT %s", tm);
    else       snprintf(order, sizeof(order), "FT DRUM: DELAYED REPORTING");
    orderStyle = PS_THICK;
  } else if ((p = findCI(text, "early release"))) {
    timeAfter(p, tm, sizeof(tm));
    if (tm[0]) snprintf(order, sizeof(order), "FT DRUM: EARLY RELEASE %s", tm);
    else       snprintf(order, sizeof(order), "FT DRUM: EARLY RELEASE");
    orderStyle = PS_THICK;
  }
  int roadStyle = worst == 0 ? PS_NONE : (worst == 1 ? PS_THIN : (worst == 2 ? PS_THICK : PS_BLACK));
  if (order[0]) {
    snprintf(r.line1, sizeof(r.line1), "%s", order);
    if (worst > 0 && cant[0] && range[0])
      snprintf(r.line2, sizeof(r.line2), "ROADS: CANT %s ` RANGE %s", cant, range);
    else if (worst > 0)
      snprintf(r.line2, sizeof(r.line2), "ROADS: %s", cant[0] ? cant : range);
    r.style = orderStyle > roadStyle ? orderStyle : roadStyle;
  } else if (worst > 0) {
    if (roadRank(cant) > 0 && roadRank(range) > 0)
      snprintf(r.line1, sizeof(r.line1), "FT DRUM ROADS: CANT %s ` RANGE %s", cant, range);
    else if (roadRank(cant) > 0)
      snprintf(r.line1, sizeof(r.line1), "FT DRUM CANTONMENT ROADS: %s", cant);
    else
      snprintf(r.line1, sizeof(r.line1), "FT DRUM RANGE ROADS: %s", range);
    r.style = roadStyle;
  }
  return r;
}

// ---------------------------------------------------------------- icons ----
void thickLine(int x0, int y0, int x1, int y1, int w, uint16_t c = INK) {
  for (int o = -(w / 2); o < w - w / 2; o++) {
    if (abs(x1 - x0) >= abs(y1 - y0)) display.drawLine(x0, y0 + o, x1, y1 + o, c);
    else                              display.drawLine(x0 + o, y0, x1 + o, y1, c);
  }
}

void cloud(int x, int y) {
  static const int cx[3] = { 13, 23, 35 }, cy[3] = { 23, 16, 20 }, r[3] = { 9, 12, 10 };
  for (int i = 0; i < 3; i++) display.fillCircle(x + cx[i], y + cy[i], r[i], INK);
  display.fillRect(x + 12, y + 20, 25, 14, INK);
  for (int i = 0; i < 3; i++) display.fillCircle(x + cx[i], y + cy[i], r[i] - 2, PAPER);
  display.fillRect(x + 13, y + 20, 23, 12, PAPER);
}

void sunIcon(int cx, int cy, int r) {
  display.fillCircle(cx, cy, r, INK);
  for (int i = 0; i < 8; i++) {
    float a = i * PI / 4;
    thickLine(cx + cosf(a) * (r + 4), cy + sinf(a) * (r + 4),
              cx + cosf(a) * (r + 9), cy + sinf(a) * (r + 9), 3);
  }
}

void flake(int cx, int cy, int r = 4) {
  for (int i = 0; i < 3; i++) {
    float a = i * PI / 3;
    display.drawLine(cx - cosf(a) * r, cy - sinf(a) * r, cx + cosf(a) * r, cy + sinf(a) * r, INK);
  }
}

void sparkle(int x, int y) {
  display.drawFastHLine(x - 1, y, 3, INK);
  display.drawFastVLine(x, y - 1, 3, INK);
}

void crescent(int cx, int cy, int r) {
  display.fillCircle(cx, cy, r, INK);
  display.fillCircle(cx + r / 2, cy - r * 3 / 8, r * 7 / 8, PAPER);
}

void drawIcon(Icon ic, int x, int y) {
  switch (ic) {
    case IC_SUN:
      sunIcon(x + 24, y + 22, 10);
      break;
    case IC_MOON:
      crescent(x + 24, y + 22, 16);
      sparkle(x + 38, y + 34); sparkle(x + 6, y + 40); sparkle(x + 44, y + 8);
      break;
    case IC_PARTLY_DAY:
      sunIcon(x + 16, y + 14, 8);
      cloud(x + 3, y + 12);
      break;
    case IC_PARTLY_NIGHT:
      crescent(x + 14, y + 13, 11);
      sparkle(x + 40, y + 6);
      cloud(x + 3, y + 12);
      break;
    case IC_CLOUD:
      cloud(x, y + 6);
      break;
    case IC_FOG:
      for (int i = 0; i < 5; i++) thickLine(x + 4 + (i % 2) * 6, y + 10 + i * 7, x + 40 + (i % 2) * 6, y + 10 + i * 7, 2);
      break;
    case IC_RAIN:
      cloud(x, y);
      for (int fx = 12; fx <= 42; fx += 10) thickLine(x + fx, y + 36, x + fx - 4, y + 46, 2);
      break;
    case IC_SNOW:
      cloud(x, y);
      flake(x + 12, y + 40); flake(x + 24, y + 45); flake(x + 36, y + 40);
      break;
    case IC_MIX:
      cloud(x, y);
      thickLine(x + 12, y + 36, x + 8, y + 46, 2);
      flake(x + 24, y + 42);
      thickLine(x + 36, y + 36, x + 32, y + 46, 2);
      break;
    case IC_THUNDER:
      cloud(x, y);
      display.fillTriangle(x + 24, y + 33, x + 16, y + 43, x + 23, y + 43, INK);
      display.fillTriangle(x + 23, y + 41, x + 28, y + 41, x + 18, y + 52, INK);
      break;
  }
}

// Moon phase, drawn pixel by pixel (lit side on the right while waxing)
void moonIcon(int cx, int cy, int r, float phase) {
  display.drawCircle(cx, cy, r, INK);
  float k = cosf(phase * 2 * PI);       // 1 = new, -1 = full
  for (int yy = -r; yy <= r; yy++) {
    float half = sqrtf(fmaxf(0.f, (float)(r * r - yy * yy)));
    float term = k * half;
    for (int xx = -(int)half; xx <= (int)half; xx++) {
      bool lit = phase < 0.5f ? (xx > term) : (xx < -term);
      if (!lit) display.drawPixel(cx + xx, cy + yy, INK);
    }
  }
}

void sunArrow(int x, int y, bool up) {  // half sun on the horizon + arrow
  display.fillCircle(x + 7, y + 9, 7, INK);
  display.fillRect(x, y + 10, 15, 8, PAPER);
  display.drawFastHLine(x - 2, y + 9, 19, INK);
  int ax = x + 20;
  if (up) display.fillTriangle(ax, y + 10, ax + 8, y + 10, ax + 4, y + 2, INK);
  else    display.fillTriangle(ax, y + 2, ax + 8, y + 2, ax + 4, y + 10, INK);
}

void star(int cx, int cy, int r = 5) {
  float px[10], py[10];
  for (int i = 0; i < 10; i++) {
    float a = -PI / 2 + i * PI / 5;
    float rr = (i % 2 == 0) ? r : r * 0.45f;
    px[i] = cx + cosf(a) * rr; py[i] = cy + sinf(a) * rr;
  }
  for (int i = 0; i < 10; i++) {
    int j = (i + 1) % 10;
    display.fillTriangle(cx, cy, lroundf(px[i]), lroundf(py[i]), lroundf(px[j]), lroundf(py[j]), INK);
  }
}

// ---------------------------------------------------------------- screen ---
void invBar(int y, int h, const char* const* lines, int n, int startPx) {
  const FontX& f = fitFont(lines, n, startPx, W - 6);
  display.fillRect(0, y, W, h, INK);
  int lh = h / n;
  for (int i = 0; i < n; i++) textInBox(y + i * lh, lh, lines[i], f, PAPER);
}

void plainLine(int y, int h, const char* s, bool stars) {
  const char* one[1] = { s };
  const FontX& f = fitFont(one, 1, 12, stars ? W - 34 : W - 6);
  int tw = textW(s, f);
  int x = (W - tw) / 2;
  int16_t x1, y1; uint16_t bw, bh;
  display.setFont(f.gfx);
  display.getTextBounds(s, 0, 0, &x1, &y1, &bw, &bh);
  display.setTextColor(INK);
  display.setCursor(x, y + (h - (int)bh) / 2 - y1);
  display.print(s);
  if (stars) { star(x - 9, y + h / 2); star(x + tw + 9, y + h / 2); }
}

void postBox(int y, int h, const Wx& w) {
  const char* lines[2] = { w.post1, w.post2 };
  int n = w.post2[0] ? 2 : 1;
  invBar(y, h, lines, n, n == 2 ? 12 : 11);        // v4.7: always a black bar (his pick)
}

// Battery % from volts (single Li-ion cell, resting voltage)
int battPct(int mv) {
  static const int16_t MV[] = { 4200, 4100, 4000, 3920, 3870, 3820, 3790, 3750, 3710, 3650, 3500, 3300 };
  static const int8_t  PC[] = {  100,   90,   80,   70,   60,   50,   40,   30,   20,   10,    5,    0 };
  if (mv >= MV[0]) return 100;
  for (int i = 1; i < 12; i++)
    if (mv >= MV[i]) return PC[i] + (PC[i - 1] - PC[i]) * (mv - MV[i]) / (MV[i - 1] - MV[i]);
  return 0;
}

// 22 x 10 battery with 4 bars, top-left at (x, y)
void battGauge(int x, int y, int pct) {
  display.drawRect(x, y, 20, 10, INK);
  display.drawRect(x + 1, y + 1, 18, 8, INK);
  display.fillRect(x + 20, y + 3, 2, 4, INK);
  int bars = (pct + 24) / 25;
  if (pct > 0 && bars == 0) bars = 1;
  for (int i = 0; i < bars && i < 4; i++) display.fillRect(x + 3 + i * 4, y + 3, 3, 4, INK);
}

// Battery state for the footer, set once per update by the hardware code.
// bat (in the draw functions) = battery millivolts, or -1 = no battery -> "USB".
bool batCharging = false;

// Extra-thick lightning bolt, 13 x 15 px, top-left at (x, y)
void drawBolt(int x, int y) {
  static const int8_t P[][2] = { {7,0}, {0,8}, {5,8}, {3,15}, {13,5}, {8,5}, {12,0} };
  const int N = 7;
  for (int py = 0; py < 15; py++)
    for (int px = 0; px < 13; px++) {
      bool in = false;                       // point-in-polygon (pixel centres)
      float fx = px + 0.5f, fy = py + 0.5f;
      for (int i = 0, j = N - 1; i < N; j = i++) {
        float xi = P[i][0], yi = P[i][1], xj = P[j][0], yj = P[j][1];
        if (((yi > fy) != (yj > fy)) && (fx < (xj - xi) * (fy - yi) / (yj - yi) + xi)) in = !in;
      }
      if (in) { display.drawPixel(x + px, y + py, INK); display.drawPixel(x + px + 1, y + py, INK); }
    }
}

void footer(time_t now, uint8_t fails, int bat) {
  display.drawFastHLine(0, 184, W, INK);
  char buf[32];
  if (wx.fetched > 0) {
    struct tm t; localtime_r(&wx.fetched, &t);
    snprintf(buf, sizeof(buf), "Updated %02d:%02d", t.tm_hour, t.tm_min);
  } else {
    snprintf(buf, sizeof(buf), "Updated --:--");
  }
  textAt(3, 187, buf, F_R11);
  int rightW;
  if (bat >= 0 && page != PG_SETTINGS) {               // battery gauge
    battGauge(W - 25, 188, battPct(bat));
    rightW = 23;
  } else {
    if (bat < 0) snprintf(buf, sizeof(buf), "USB");
    else         snprintf(buf, sizeof(buf), "%d.%02dV", bat / 1000, (bat % 1000) / 10);
    rightW = textW(buf, F_R11);
    textR(W - 3, 187, buf, F_R11);
  }
  if (bat >= 0 && batCharging) {
    drawBolt(W - 3 - rightW - 17, 185);
    rightW += 18;
  }
  // what didn't answer this time
  buf[0] = 0;
  if (fails & F_WIFI) {
    if (wx.lastWifiOk > 0 && now > wx.lastWifiOk) {
      long m = (long)((now - wx.lastWifiOk) / 60);
      if (m < 60) snprintf(buf, sizeof(buf), "NO WIFI %ldm", m);
      else        snprintf(buf, sizeof(buf), "NO WIFI %ldh%02ldm", m / 60, m % 60);
    } else {
      snprintf(buf, sizeof(buf), "NO WIFI");
    }
  } else if (fails & F_WX) {
    snprintf(buf, sizeof(buf), "NO DATA");
  } else {
    if (fails & F_NWS) strcat(buf, "NWS?");
    if (fails & F_FD)  strcat(buf, buf[0] ? " FD?" : "FD?");
    if (!buf[0] && bat >= 0 && bat <= 3450 && !batCharging) snprintf(buf, sizeof(buf), "CHARGE ME");
  }
  if (buf[0]) {
    int leftEnd = 3 + textW("Updated 00:00", F_R11);
    int x = leftEnd + ((W - 3 - rightW) - leftEnd - textW(buf, F_R11)) / 2;
    textAt(x, 187, buf, F_R11);
  }
}

void drawNoData(time_t now, uint8_t fails, int bat) {
  textC(50, "NO WEATHER YET", F_B15);
  textC(78, (fails & F_WIFI) ? "Can't join Wi-Fi:" : "Weather server", F_B13);
  textC(96, (fails & F_WIFI) ? cfg.ssid : "didn't answer", F_B13);
  char buf[32];
  time_t next = now + UPDATE_MINUTES * 60;
  struct tm t; localtime_r(&next, &t);
  snprintf(buf, sizeof(buf), "Trying again at %02d:%02d", t.tm_hour, t.tm_min);
  if (now > 1700000000) textC(126, buf, F_B11);
  footer(now, fails, bat);
}

int rowHeight(RowKind k, int precipLines, int postLines) {
  switch (k) {
    case R_PRECIP:  return precipLines == 2 ? 30 : 18;
    case R_HEAT:    return 16;
    case R_HUMWIND: return 15;
    case R_SUN:     return 17;
    case R_ALERT:   return 14;
    case R_POST:    return postLines == 2 ? 30 : 16;
    default:        return 14;   // TMRW, RIDE, ICE, SKY (plain text lines)
  }
}

void drawWeather(time_t now, uint8_t fails, int bat) {
  display.fillScreen(PAPER);
  townBar();
  display.fillRect(0, 26, W, 2, INK);
  if (!wx.valid) { drawNoData(now, fails, bat); return; }

  // ---- main block: icon, big temperature, feels like, next high/low, conditions
  drawIcon(iconFor(wx.code, wx.isDay), 4, 31);
  char buf[64];
  int temp = (int)lroundf(wx.temp);
  snprintf(buf, sizeof(buf), "%d/", temp);           // '/' is the degree sign in the big font
  const FontX& tf = (abs(temp) >= 100 || temp <= -10) ? F_D36 : F_D46;
  int base = 27 + F_D46.ascent;                       // same baseline for both sizes
  display.setFont(tf.gfx);
  display.setTextColor(INK);
  display.setCursor(60, base);
  display.print(buf);

  int tempRight = 60 + textW(buf, tf) + 3;            // don't let "Feels" touch the big number
  snprintf(buf, sizeof(buf), "Feels %d~", (int)lroundf(feelsLike(wx.temp, wx.wind, wx.hum)));
  const FontX* ff = &F_B13;
  if (W - 3 - textW(buf, *ff) < tempRight) ff = &F_B12;
  if (W - 3 - textW(buf, *ff) < tempRight) ff = &F_B11;
  if (W - 3 - textW(buf, *ff) < tempRight) ff = &F_B10;
  textR(W - 3, 40, buf, *ff);
  bool isHigh; int hlVal;
  if (nextHighLow(wx, now, isHigh, hlVal)) {
    snprintf(buf, sizeof(buf), "%s %d~", isHigh ? "High" : "Low", hlVal);  // '~' = degree
    textR(W - 3, 58, buf, F_B13);
  }
  const char* cond = condText(wx.code, wx.isDay);
  if (isSnowCode(wx.code) && wx.gust >= 35.f) cond = "Blowing Snow";
  textC(75, cond, F_B15);

  // ---- work out which lines have something to say
  bool squall = strstr(wx.alert, "SNOW SQUALL") != nullptr;
  Lines pl;
  bool havePrecip = precipLines(wx, now, squall, pl);
  char tmrw[64];
  bool haveTmrw = !havePrecip && tomorrowLine(wx, now, false, tmrw, sizeof(tmrw));
  int heat = heatCategory(wx.temp, wx.hum, wx.isDay);
  char ride[48];
  int rideKind = rideLine(wx, now, ride, sizeof(ride));
  bool haveIce = iceRisk(wx, now);
  bool haveAlert = wx.alert[0] != 0;
  char sky[64];
  bool haveSky = holidayLine(now, sky, sizeof(sky)) || skyLine(wx, now, sky, sizeof(sky));
  bool havePost = sFortDrum && wx.postStyle != PS_NONE && wx.post1[0];
  int postLines = (havePost && wx.post2[0]) ? 2 : 1;

  const char* plines[2] = { pl.a, pl.b };
  int np = pl.b[0] ? 2 : 1;
  char joined[120];

  // rows in screen order
  Row rows[10]; int nr = 0;
  auto addRow = [&](RowKind k) { rows[nr].kind = k; rows[nr].h = rowHeight(k, np, postLines); nr++; };
  if (havePrecip) addRow(R_PRECIP); else if (haveTmrw) addRow(R_TMRW);
  if (heat > 0) addRow(R_HEAT);
  if (rideKind && cfg.outside) addRow(R_RIDE);
  addRow(R_HUMWIND);
  if (!(havePost && postLines == 2)) addRow(R_SUN);   // two-line Fort Drum box needs the room
  if (haveIce) addRow(R_ICE);
  if (haveAlert) addRow(R_ALERT);
  if (haveSky) addRow(R_SKY);
  if (havePost) addRow(R_POST);

  // too much? drop the least important first
  const int top = 93, bottom = 183;
  auto used = [&]() { int u = 0; for (int i = 0; i < nr; i++) u += rows[i].h; return u + 2 * nr; };
  auto drop = [&](RowKind k) {
    int j = 0;
    for (int i = 0; i < nr; i++) if (rows[i].kind != k) rows[j++] = rows[i];
    nr = j;
  };
  static const RowKind DROP_ORDER[] = { R_SKY, R_RIDE, R_SUN, R_PRECIP /*join*/, R_TMRW, R_ICE, R_HEAT };
  for (RowKind k : DROP_ORDER) {
    if (used() <= bottom - top) break;
    if (k == R_PRECIP) {                              // squeeze a two-line bar onto one line
      if (np == 2) {
        snprintf(joined, sizeof(joined), "%s, %s", pl.a, pl.b);
        plines[0] = joined; np = 1;
        for (int i = 0; i < nr; i++) if (rows[i].kind == R_PRECIP) rows[i].h = rowHeight(R_PRECIP, 1, postLines);
      }
      continue;
    }
    drop(k);
  }
  int usedH = 0;
  for (int i = 0; i < nr; i++) usedH += rows[i].h;
  int gap = nr ? (bottom - top - usedH) / nr : 0;
  if (gap < 2) gap = 2;
  if (gap > 8) gap = 8;

  int y = top;
  for (int i = 0; i < nr; i++) {
    int h = rows[i].h;
    switch (rows[i].kind) {
      case R_PRECIP:
        invBar(y, h, plines, np, np == 1 ? 13 : 12);
        break;
      case R_TMRW:
        plainLine(y, h, tmrw, false);
        break;
      case R_HEAT: {
        snprintf(buf, sizeof(buf), "HEAT CAT %d (est)", heat);
        const char* one[1] = { buf };
        invBar(y, h, one, 1, 13);
        break;
      }
      case R_RIDE:
        plainLine(y, h, ride, rideKind == 2);
        break;
      case R_HUMWIND: {
        char hum[16], wind[40];
        snprintf(hum, sizeof(hum), "Hum %d%%", wx.hum);
        int ws = (int)lroundf(wx.wind), gs = (int)lroundf(wx.gust);
        const char* dir = COMPASS[((wx.windDir * 16 + 180) / 360) % 16];
        if (ws < 1 && gs < 15)            snprintf(wind, sizeof(wind), "Wind Calm");
        else if (gs >= 15 && gs >= ws + 8) snprintf(wind, sizeof(wind), "Wind %s %d Gust %d", dir, ws, gs);
        else                              snprintf(wind, sizeof(wind), "Wind %s %d", dir, ws);
        const FontX* f = &F_B13;
        if (textW(hum, *f) + textW(wind, *f) + 10 > W - 6) f = &F_B12;
        if (textW(hum, *f) + textW(wind, *f) + 10 > W - 6) f = &F_B11;
        textAt(3, y, hum, *f);
        textR(W - 3, y, wind, *f);
        break;
      }
      case R_SUN: {
        bool rise; time_t when;
        if (nextSun(wx, now, rise, when)) {
          struct tm t; localtime_r(&when, &t);
          sunArrow(4, y, rise);
          snprintf(buf, sizeof(buf), "%s %02d:%02d", rise ? "Sunrise" : "Sunset", t.tm_hour, t.tm_min);
          textAt(34, y, buf, F_B13);
        }
        moonIcon(W - 12, y + 7, 8, moonPhase(now));
        break;
      }
      case R_ICE:
        plainLine(y, h, "WATCH FOR ICE", false);
        break;
      case R_ALERT: {
        snprintf(buf, sizeof(buf), "! %s !", wx.alert);
        const char* one[1] = { buf };
        invBar(y, h, one, 1, 11);
        break;
      }
      case R_SKY:
        plainLine(y, h, sky, true);
        break;
      case R_POST:
        postBox(y, h, wx);
        break;
    }
    y += h + gap;
  }

  footer(now, fails, bat);
}

// ------------------------------------------------------------ other pages --
void pageTitle(const char* t) {
  display.fillScreen(PAPER);
  textC(0, t, F_B24);
  display.fillRect(0, 26, W, 2, INK);
}

void checkMark(int x, int y, int sz, uint16_t c) {        // thick tick inside an sz box
  thickLine(x + sz / 5, y + sz / 2, x + sz * 2 / 5, y + sz * 4 / 5, 3, c);
  thickLine(x + sz * 2 / 5, y + sz * 4 / 5, x + sz * 4 / 5, y + sz / 5, 3, c);
}

void bellIcon(int x, int y, bool on, uint16_t c = INK) {   // 14 x 15 px
  display.fillCircle(x + 7, y + 6, 5, c);
  display.fillRect(x + 2, y + 6, 11, 5, c);
  display.fillRect(x, y + 10, 15, 2, c);
  display.fillCircle(x + 7, y + 13, 2, c);
  if (!on) {
    uint16_t bg = (c == INK) ? PAPER : INK;
    thickLine(x - 1, y + 15, x + 15, y - 1, 3, bg);
    thickLine(x - 1, y + 14, x + 14, y - 1, 1, c);
  }
}

void drawAlertsPage(time_t now, uint8_t fails, int bat) {
  pageTitle("ALERTS");
  char buf[48];
  int y = 34;
  if (wx.alert[0]) {
    const char* one[1] = { wx.alert };
    invBar(y, 24, one, 1, 13);
    y += 30;
    textC(y, wx.alertKind == ALK_WATCH ? "Watch: be ready" : "Warning: act now", F_B13);
    y += 20;
    if (wx.alertEnds > 0) {
      struct tm t; localtime_r(&wx.alertEnds, &t);
      snprintf(buf, sizeof(buf), "Until %s %02d:%02d", dayName(wx.alertEnds), t.tm_hour, t.tm_min);
      textC(y, buf, F_B13);
      y += 20;
    }
    if (wx.alertGust > 0) {
      snprintf(buf, sizeof(buf), "Gusts to %d mph", wx.alertGust);
      textC(y, buf, F_B13);
    }
  } else if (!urlAlerts[0]) {
    textC(48, "NO ALERTS", F_B24);
    textC(84, "Warnings come from", F_B12);
    textC(102, "weather.gov (US only)", F_B12);
  } else {
    textC(48, "NO ALERTS", F_B24);
    display.drawRect(86, 80, 28, 28, INK);
    display.drawRect(87, 81, 26, 26, INK);
    checkMark(88, 82, 24, INK);
  }
  display.drawFastHLine(0, 128, W, INK);
  if (!sFortDrum) {                    // public: Fort Drum box only for people who turn it on
    char hdr[48];
    textC(134, hdr, townHeader(cfg.town, hdr, sizeof hdr, W - 8).px >= 24 ? F_B15 : F_B13);
    char ll[32]; snprintf(ll, sizeof ll, "%.2f, %.2f", cfg.lat, cfg.lon);
    textC(156, cfg.state[0] ? cfg.state : ll, F_R11);
    footer(now, fails, bat);
    return;
  }
  textC(132, "FORT DRUM", F_B13);
  if (wx.post1[0]) {
    const char* lines[2] = { wx.post1, wx.post2 };
    int n = wx.post2[0] ? 2 : 1;
    const FontX& f = fitFont(lines, n, 12, W - 6);
    for (int i = 0; i < n; i++) textInBox(150 + i * 16, 16, lines[i], f, INK);
  } else {
    textC(154, (fails & F_FD) ? "Couldn't check" : "Normal", F_B12);
  }
  footer(now, fails, bat);
}

void drawBikePage(time_t now, uint8_t fails, int bat) {
  display.fillScreen(PAPER);
  textAt(3, 3, cfg.act == ACT_BIKE ? "RIDE CHECK" : (cfg.act == ACT_WALK ? "WALK CHECK" : (cfg.act == ACT_RUN ? "RUN CHECK" : "OUTSIDE CHECK")), F_B15);
  textR(W - 22, 5, sBikeAnn ? "ON" : "OFF", F_B11);
  bellIcon(W - 18, 4, sBikeAnn);
  display.fillRect(0, 24, W, 2, INK);
  if (!wx.valid) { textC(80, "NO WEATHER YET", F_B13); footer(now, fails, bat); return; }
  char buf[48];
  RideDay d[5];
  d[0] = rideDay(wx, localMidnight(now, 0), now);
  for (int k = 1; k < 5; k++) d[k] = rideDay(wx, localMidnight(now, k), 0);
  // today + tomorrow, two lines each
  for (int k = 0; k < 2; k++) {
    int y = 29 + k * 36;
    textAt(3, y, k == 0 ? "TODAY" : "TMRW", F_B13);
    const RideDay& r = d[k];
    if (r.why == RW_OK) {
      if (k == 0 && rideOpenNow(r, now)) snprintf(buf, sizeof(buf), "OPEN till %02d:00", localHour(r.end));
      else snprintf(buf, sizeof(buf), "%02d:00-%02d:00", localHour(r.start), localHour(r.end));
    } else if (r.why == RW_NODATA) {
      snprintf(buf, sizeof(buf), "no data");
    } else {
      snprintf(buf, sizeof(buf), "no go ` %s", RIDE_WORD[r.why]);
    }
    textR(W - 3, y, buf, F_B13);
    if (r.why != RW_NODATA && r.tMax > -90.f) {
      snprintf(buf, sizeof(buf), "%d~ ` gust %d", (int)lroundf(r.tMax), r.gustMax);
      textR(W - 3, y + 17, buf, F_R11);
    }
  }
  display.drawFastHLine(0, 101, W, INK);
  // 5-day strip: filled = good ride day, open = no ride
  for (int k = 0; k < 5; k++) {
    int cx = 20 + k * 40;
    const char* nm = k == 0 ? "TDY" : dayName(d[k].dayStart);
    textAt(cx - textW(nm, F_B11) / 2, 105, nm, F_B11);
    if (d[k].why == RW_NODATA)     textAt(cx - textW("?", F_B13) / 2, 121, "?", F_B13);
    else if (d[k].why == RW_OK)    display.fillCircle(cx, 129, 8, INK);
    else { display.drawCircle(cx, 129, 8, INK); display.drawCircle(cx, 129, 7, INK); }
  }
  bikePushLine(wx, now, buf, sizeof(buf));
  const char* one[1] = { buf };
  invBar(146, 22, one, 1, 13);
  footer(now, fails, bat);
}

// =========================================================== v4.7 pages ====
// Black title bar for the new pages (more room than the big title)
void hdr(const char* t) {
  display.fillScreen(PAPER);
  display.fillRect(0, 0, W, 19, INK);
  const char* one[1] = { t };
  textInBox(0, 19, t, fitFont(one, 1, 15, W - 6), PAPER);
}

// Like textInBox, but centered inside a column (x .. x+w)
void textInBoxX(int x, int w, int y, int h, const char* s, const FontX& f, uint16_t color) {
  int16_t x1, y1; uint16_t bw, bh;
  display.setFont(f.gfx);
  display.getTextBounds(s, 0, 0, &x1, &y1, &bw, &bh);
  display.setTextColor(color);
  display.setCursor(x + (w - textW(s, f)) / 2, y + (h - (int)bh) / 2 - y1);
  display.print(s);
}

void textCX(int x, int w, int yTop, const char* s, const FontX& f, uint16_t color = INK) {
  textAt(x + (w - textW(s, f)) / 2, yTop, s, f, color);
}

// Biggest font from the list that fits maxW
const FontX& fitIn(const char* s, int maxW, const FontX* const* list, int n) {
  for (int i = 0; i < n; i++) if (textW(s, *list[i]) <= maxW) return *list[i];
  return *list[n - 1];
}

// The weather icons at any size (k = 1 is the 48 px main icon)
void cloudK(int x, int y, float k) {
  static const int cx[3] = { 13, 23, 35 }, cy[3] = { 23, 16, 20 }, r[3] = { 9, 12, 10 };
  auto P = [&](int v) { return (int)lroundf(v * k); };
  int t = k >= 0.8f ? 2 : 2;
  for (int i = 0; i < 3; i++) display.fillCircle(x + P(cx[i]), y + P(cy[i]), P(r[i]), INK);
  display.fillRect(x + P(12), y + P(20), P(25), P(14), INK);
  for (int i = 0; i < 3; i++) display.fillCircle(x + P(cx[i]), y + P(cy[i]), P(r[i]) - t, PAPER);
  display.fillRect(x + P(12) + 1, y + P(20), P(25) - 2, P(14) - t, PAPER);
}

void sunK(int cx, int cy, int r, float k) {
  display.fillCircle(cx, cy, r, INK);
  int lw = k >= 0.8f ? 3 : 2;
  for (int i = 0; i < 8; i++) {
    float a = i * PI / 4;
    thickLine(cx + cosf(a) * (r + 4 * k), cy + sinf(a) * (r + 4 * k),
              cx + cosf(a) * (r + 9 * k), cy + sinf(a) * (r + 9 * k), lw);
  }
}

void drawIconK(Icon ic, int x, int y, float k) {
  if (k >= 0.99f) { drawIcon(ic, x, y); return; }
  auto P = [&](float v) { return (int)lroundf(v * k); };
  switch (ic) {
    case IC_SUN:   sunK(x + P(24), y + P(22), P(10) + 1, k); break;
    case IC_MOON:  crescent(x + P(24), y + P(22), P(16)); sparkle(x + P(40), y + P(34)); sparkle(x + P(44), y + P(8)); break;
    case IC_PARTLY_DAY:   sunK(x + P(16), y + P(14), P(8), k); cloudK(x + P(3), y + P(12), k); break;
    case IC_PARTLY_NIGHT: crescent(x + P(14), y + P(13), P(11)); cloudK(x + P(3), y + P(12), k); break;
    case IC_CLOUD: cloudK(x, y + P(6), k); break;
    case IC_FOG:
      for (int i = 0; i < 4; i++) thickLine(x + P(4 + (i % 2) * 6), y + P(10 + i * 9), x + P(40 + (i % 2) * 6), y + P(10 + i * 9), 2);
      break;
    case IC_RAIN:
      cloudK(x, y, k);
      for (int fx = 12; fx <= 42; fx += 10) thickLine(x + P(fx), y + P(36), x + P(fx - 4), y + P(46), 2);
      break;
    case IC_SNOW:
      cloudK(x, y, k);
      flake(x + P(12), y + P(41), 3); flake(x + P(26), y + P(44), 3); flake(x + P(40), y + P(41), 3);
      break;
    case IC_MIX:
      cloudK(x, y, k);
      thickLine(x + P(12), y + P(36), x + P(8), y + P(46), 2);
      flake(x + P(25), y + P(42), 3);
      thickLine(x + P(38), y + P(36), x + P(34), y + P(46), 2);
      break;
    case IC_THUNDER:
      cloudK(x, y, k);
      display.fillTriangle(x + P(24), y + P(33), x + P(16), y + P(43), x + P(23), y + P(43), INK);
      display.fillTriangle(x + P(23), y + P(41), x + P(28), y + P(41), x + P(18), y + P(52), INK);
      break;
  }
}

void dropIcon(int x, int y) {          // 7 x 10 rain drop
  display.fillTriangle(x + 3, y, x, y + 6, x + 6, y + 6, INK);
  display.fillCircle(x + 3, y + 6, 3, INK);
}

void windIcon(int x, int y) {          // 10 x 9 wind lines
  display.drawFastHLine(x, y + 1, 8, INK); display.drawFastHLine(x, y + 2, 8, INK);
  display.drawFastHLine(x + 2, y + 5, 8, INK); display.drawFastHLine(x + 2, y + 6, 8, INK);
}

static const char* const MON3[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

// Short word for a day: "Sunny", "Pt Sunny", "Cloudy", "Fog", "Storms", "Snow", "Mix", "Rain"
const char* dayWord(uint8_t code) {
  if (code <= 1) return "Sunny";
  if (code == 2) return "Pt Sunny";
  if (code == 3) return "Cloudy";
  if (code == 45 || code == 48) return "Fog";
  if (code >= 95) return "Storms";
  if (isSnowCode(code)) return "Snow";
  if (code == 56 || code == 57 || code == 66 || code == 67) return "Mix";
  return "Rain";
}

// What matters most that day: snow amount, gusts, or rain/snow chance ("" = nothing)
void dayNote(const Wx& w, int d, char* out, size_t n) {
  out[0] = 0;
  float in = w.dSnow[d] / 2.54f;
  if (in >= 0.5f) { snprintf(out, n, "Snow %d in", in < 1.f ? 1 : (int)lroundf(in)); return; }
  if (w.dGust[d] >= cfg.gustMax) { snprintf(out, n, "Gusts %d", (int)lroundf(w.dGust[d])); return; }
  if (w.dPop[d] >= 30) snprintf(out, n, "%s %d%%", isSnowCode(w.dCode[d]) ? "Snow" : "Rain", w.dPop[d]);
}

// Black tag word for the 3-day columns
void dayTag(const Wx& w, int d, char* out, size_t n) {
  float in = w.dSnow[d] / 2.54f;
  if (in >= 0.5f) { snprintf(out, n, "%d IN", in < 1.f ? 1 : (int)lroundf(in)); return; }
  snprintf(out, n, "%s", dayWord(w.dCode[d]));
  upcase(out);
}

const char* fcstDayName(const Wx& w, int d, int t0) { return d == t0 ? "TDY" : dayName(w.dayT[d] + 43200); }

void drawFiveDay(int t0) {
  static const FontX* const WORDF[] = { &F_B12, &F_B11, &F_B10, &F_B9 };
  for (int k = 0; k < 5; k++) {
    int d = t0 + k, y = 21 + k * 32;
    if (k < 4) display.drawFastHLine(0, y + 31, W, INK);
    if (d >= wx.nDay) { textAt(3, y + 9, "--", F_B13); continue; }
    textAt(3, y + 9, fcstDayName(wx, d, t0), F_B13);
    drawIconK(iconFor(wx.dCode[d], true), 37, y + 2, 0.58f);
    char hi[12], lo[12], note[24];
    snprintf(hi, sizeof hi, "%d~", (int)lroundf(wx.dMax[d]));
    snprintf(lo, sizeof lo, "/%d~", (int)lroundf(wx.dMin[d]));
    int loW = textW(lo, F_B13);
    textR(W - 3, y + 11, lo, F_B13);
    textR(W - 3 - loW, y + 7, hi, F_B15);
    int wordR = W - 3 - loW - textW(hi, F_B15) - 4;
    int wordW = wordR - 70;
    dayNote(wx, d, note, sizeof note);
    const char* word = dayWord(wx.dCode[d]);
    if (note[0]) {
      textAt(70, y + 3, word, fitIn(word, wordW, WORDF, 4));
      textAt(70, y + 17, note, fitIn(note, wordW, WORDF + 1, 3));
    } else {
      textAt(70, y + 9, word, fitIn(word, wordW, WORDF, 4));
    }
  }
}

void drawThreeDay(int t0) {
  display.fillRect(65, 20, 2, 164, INK);
  display.fillRect(132, 20, 2, 164, INK);
  for (int c = 0; c < 3; c++) {
    int d = t0 + c, x = c * 67, w = 65;
    if (d >= wx.nDay) { textCX(x, w, 80, "--", F_B15); continue; }
    char buf[16];
    textCX(x, w, 22, fcstDayName(wx, d, t0), F_B13);
    drawIconK(iconFor(wx.dCode[d], true), x + w / 2 - 24, 37, 1.0f);
    snprintf(buf, sizeof buf, "%d/", (int)lroundf(wx.dMax[d]));
    if (textW(buf, F_D36) <= w - 2) textCX(x, w, 90, buf, F_D36);
    else { snprintf(buf, sizeof buf, "%d~", (int)lroundf(wx.dMax[d])); textCX(x, w, 96, buf, F_B24); }
    snprintf(buf, sizeof buf, "%d~", (int)lroundf(wx.dMin[d]));
    textCX(x, w, 121, buf, F_B15);
    // rain chance + gusts, each with a little icon
    snprintf(buf, sizeof buf, "%d%%", wx.dPop[d]);
    int bw = textW(buf, F_B12) + 10, bx = x + (w - bw) / 2;
    dropIcon(bx, 140); textAt(bx + 10, 139, buf, F_B12);
    snprintf(buf, sizeof buf, "G%d", (int)lroundf(wx.dGust[d]));
    bw = textW(buf, F_B12) + 13; bx = x + (w - bw) / 2;
    windIcon(bx, 156); textAt(bx + 13, 153, buf, F_B12);
    dayTag(wx, d, buf, sizeof buf);
    display.fillRect(x + 2, 168, w - 4, 14, INK);
    static const FontX* const TAGF[] = { &F_B11, &F_B10, &F_B9 };
    textInBoxX(x + 2, w - 4, 168, 14, buf, fitIn(buf, w - 6, TAGF, 3), PAPER);
  }
}

void drawForecastPage(time_t now, uint8_t fails, int bat) {
  hdr(sForecast5 ? "5-DAY FORECAST" : "3-DAY FORECAST");
  if (!wx.valid || wx.nDay == 0) { textC(80, "NO WEATHER YET", F_B13); footer(now, fails, bat); return; }
  int t0 = todayIndex(wx, now);
  if (t0 < 0) t0 = 0;
  if (sForecast5) drawFiveDay(t0); else drawThreeDay(t0);
  footer(now, fails, bat);
}

// ---- next 12 hours: temperature line + rain/snow bars
bool wetHour(const Wx& w, int i) { return w.hrP[i] >= 0.1f || w.hrS[i] > 0.05f; }

void hoursLine(const Wx& w, int i0, char* out, size_t n) {
  int first = -1, last = -1;
  float snow = 0, water = 0;
  for (int k = 0; k < 12 && i0 + k < w.nHr; k++) {
    if (!wetHour(w, i0 + k)) { if (first >= 0 && k - last > 1) break; continue; }
    if (first < 0) first = k;
    last = k; snow += w.hrS[i0 + k]; water += w.hrP[i0 + k];
  }
  if (first < 0) { snprintf(out, n, "DRY NEXT 12 HRS"); return; }
  const char* kind = snow * 7.f >= water * 0.6f ? "SNOW" : "RAIN";   // 7 cm snow ~ 10 mm water
  if (snow * 7.f >= water * 0.25f && snow * 7.f < water * 0.6f) kind = "MIX";
  time_t a = w.hrT0 + (time_t)(i0 + first) * 3600, b = w.hrT0 + (time_t)(i0 + last + 1) * 3600;
  bool toEnd = (i0 + last + 1 >= i0 + 12);
  char amt[16] = "";
  if (!strcmp(kind, "SNOW")) { float in = snow / 2.54f; if (in >= 0.5f) snprintf(amt, sizeof amt, " ` %d IN", in < 1 ? 1 : (int)lroundf(in)); }
  else { float in = water / 25.4f; if (in >= 0.05f) snprintf(amt, sizeof amt, " ` %.1f IN", in); }
  if (first == 0 && toEnd)  snprintf(out, n, "%s ALL 12 HRS%s", kind, amt);
  else if (first == 0)      snprintf(out, n, "%s TILL %02d:00%s", kind, localHour(b), amt);
  else if (toEnd)           snprintf(out, n, "%s FROM %02d:00%s", kind, localHour(a), amt);
  else                      snprintf(out, n, "%s %02d:00-%02d:00%s", kind, localHour(a), localHour(b), amt);
}

void drawHoursPage(time_t now, uint8_t fails, int bat) {
  hdr("NEXT 12 HOURS");
  int i0 = hourIndex(wx, now);
  if (!wx.valid || i0 < 0 || i0 + 12 >= wx.nHr) { textC(80, "NO WEATHER YET", F_B13); footer(now, fails, bat); return; }
  const int gx0 = 24, gx1 = 192, top = 36, bot = 96;
  float T[13], tmin = 999, tmax = -999;
  for (int k = 0; k <= 12; k++) {
    T[k] = k == 0 ? wx.temp : wx.hrT[i0 + k];
    if (T[k] < tmin) tmin = T[k];
    if (T[k] > tmax) tmax = T[k];
  }
  float span = tmax - tmin;
  if (span < 6) { tmin -= (6 - span) / 2; tmax = tmin + 6; span = 6; }
  auto X = [&](int k) { return gx0 + (gx1 - gx0) * k / 12; };
  auto Y = [&](float t) { return bot - (int)lroundf((t - tmin) / span * (bot - top)); };
  for (int k = 0; k < 12; k++) thickLine(X(k), Y(T[k]), X(k + 1), Y(T[k + 1]), 3);
  for (int k = 0; k <= 12; k += 3) display.fillCircle(X(k), Y(T[k]), 3, INK);
  // label the warmest and coldest points (and now)
  int kHi = 0, kLo = 0;
  for (int k = 1; k <= 12; k++) { if (T[k] > T[kHi]) kHi = k; if (T[k] < T[kLo]) kLo = k; }
  char buf[48];
  auto label = [&](int k, bool above) {
    snprintf(buf, sizeof buf, "%d~", (int)lroundf(T[k]));
    int tw = textW(buf, F_B12), x = X(k) - tw / 2;
    if (x < 1) x = 1;
    if (x + tw > W - 1) x = W - 1 - tw;
    int y = above ? Y(T[k]) - 16 : Y(T[k]) + 5;
    if (y < 21) y = 21;
    if (y > 98) y = 98;
    display.fillRect(x - 1, y, tw + 2, 13, PAPER);
    textAt(x, y, buf, F_B12);
  };
  label(0, T[0] >= (tmin + tmax) / 2);
  if (kHi != 0) label(kHi, true);
  if (kLo != 0 && kLo != kHi) label(kLo, false);
  // rain / snow bars (one per hour, between the points)
  const int base = 150, maxH = 36;
  float mx = 2.0f;                                     // 2 mm water in an hour = full bar
  for (int k = 0; k < 12; k++) if (wx.hrP[i0 + k] > mx) mx = wx.hrP[i0 + k];
  bool any = false;
  for (int k = 0; k < 12; k++) {
    int i = i0 + k;
    if (!wetHour(wx, i)) continue;
    any = true;
    int h = (int)lroundf(fmaxf(wx.hrP[i], 0.1f) / mx * maxH);
    if (h < 4) h = 4;
    int x = (X(k) + X(k + 1)) / 2 - 5;
    if (wx.hrS[i] > 0.05f) {                           // snow = open bar with flakes
      display.drawRect(x, base - h, 11, h, INK);
      display.drawRect(x + 1, base - h + 1, 9, h - 1, INK);
      for (int yy = base - h + 4; yy < base - 2; yy += 6) display.drawPixel(x + 5, yy, INK);
    } else {
      display.fillRect(x, base - h, 11, h, INK);
    }
  }
  if (!any) textC(120, "no rain or snow", F_R11);
  display.drawFastHLine(gx0 - 6, base, gx1 - gx0 + 12, INK);
  display.drawFastHLine(gx0 - 6, base + 1, gx1 - gx0 + 12, INK);
  for (int k = 0; k <= 12; k += 3) {
    if (k == 0) snprintf(buf, sizeof buf, "NOW");
    else        snprintf(buf, sizeof buf, "%02d", localHour(wx.hrT0 + (time_t)(i0 + k) * 3600));
    int tw = textW(buf, F_B11), x = X(k) - tw / 2;
    if (x < 1) x = 1;
    if (x + tw > W - 1) x = W - 1 - tw;
    textAt(x, 153, buf, F_B11);
  }
  hoursLine(wx, i0, buf, sizeof buf);
  const char* one[1] = { buf };
  invBar(166, 17, one, 1, 13);
  footer(now, fails, bat);
}

// ---- Wind: now in big numbers + gust bars for 12 hours with the steady wind line
void drawWindPage(time_t now, uint8_t fails, int bat) {
  hdr("WIND");
  char buf[40];
  int ws = (int)lroundf(wx.wind), gs = (int)lroundf(wx.gust);
  if (!wx.valid) { textC(80, "NO WEATHER YET", F_B13); footer(now, fails, bat); return; }
  const char* dir = COMPASS[((wx.windDir * 16 + 180) / 360) % 16];
  if (ws < 1 && gs < 15) snprintf(buf, sizeof buf, "CALM");
  else                   snprintf(buf, sizeof buf, "%s %d", dir, ws);
  static const FontX* const BIGF[] = { &F_B24, &F_B15 };
  textAt(6, 24, buf, fitIn(buf, 92, BIGF, 2));
  snprintf(buf, sizeof buf, "G%d", gs);
  textAt(104, 24, buf, F_B24);
  textAt(6, 52, "mph now", F_R11);
  textAt(104, 52, "gusts now", F_R11);
  display.fillRect(0, 66, W, 2, INK);
  int i0 = hourIndex(wx, now);
  if (i0 < 0 || i0 + 12 >= wx.nHr) { textC(110, "NO FORECAST YET", F_B13); footer(now, fails, bat); return; }
  // chart: bars = gusts per hour, line = steady wind, dashed = ride limit
  const int x0 = 18, step = 14, base = 150, top = 86;
  int mx = cfg.gustMax + 5;
  for (int k = 0; k < 12; k++) {
    if (wx.hrGust[i0 + k] > mx) mx = wx.hrGust[i0 + k];
    if (wx.hrWind[i0 + k] > mx) mx = wx.hrWind[i0 + k];
  }
  auto Y = [&](int v) { return base - (base - top) * v / mx; };
  int kTop = 0;
  for (int k = 0; k < 12; k++) {
    int g = wx.hrGust[i0 + k], x = x0 + k * step;
    if (g > wx.hrGust[i0 + kTop]) kTop = k;
    int y = Y(g);
    if (base - y < 2) y = base - 2;
    display.fillRect(x, y, step - 4, base - y, INK);
  }
  for (int x = x0 - 4; x < x0 + 12 * step; x += 8) display.drawFastHLine(x, Y(cfg.gustMax), 5, INK);
  snprintf(buf, sizeof buf, "%d", cfg.gustMax);
  textR(W - 2, Y(cfg.gustMax) - 13, buf, F_R11);      // limit number above the line, inside the screen
  // steady wind line: white edge, then black
  for (int pass = 0; pass < 2; pass++)
    for (int k = 0; k < 11; k++) {
      int xa = x0 + k * step + (step - 4) / 2, xb = xa + step;
      thickLine(xa, Y(wx.hrWind[i0 + k]), xb, Y(wx.hrWind[i0 + k + 1]), pass == 0 ? 5 : 2, pass == 0 ? PAPER : INK);
    }
  snprintf(buf, sizeof buf, "G%d", wx.hrGust[i0 + kTop]);
  int lx = x0 + kTop * step + (step - 4) / 2 - textW(buf, F_B11) / 2;
  if (lx < 1) lx = 1;
  if (lx + textW(buf, F_B11) > W - 1) lx = W - 1 - textW(buf, F_B11);
  int ly = Y(wx.hrGust[i0 + kTop]) - 13;
  if (ly < 70) ly = 70;
  display.fillRect(lx - 1, ly, textW(buf, F_B11) + 2, 12, PAPER);
  textAt(lx, ly, buf, F_B11);
  display.fillRect(x0 - 4, base, 12 * step + 4, 2, INK);
  for (int k = 0; k <= 12; k += 3) {
    if (k == 0) snprintf(buf, sizeof buf, "NOW");
    else        snprintf(buf, sizeof buf, "%02d", localHour(wx.hrT0 + (time_t)(i0 + k) * 3600));
    int x = x0 + k * step - textW(buf, F_B11) / 2 + (k == 0 ? 8 : 0);
    if (x < 1) x = 1;
    if (x + textW(buf, F_B11) > W - 1) x = W - 1 - textW(buf, F_B11);
    textAt(x, 153, buf, F_B11);
  }
  // when gusts reach the ride limit
  int a = -1, b = -1;
  for (int k = 0; k < 12; k++) if (wx.hrGust[i0 + k] >= cfg.gustMax) { if (a < 0) a = k; b = k; }
  if (a < 0) snprintf(buf, sizeof buf, "GUSTS UNDER %d ALL 12 HRS", cfg.gustMax);
  else if (a == 0 && b == 11) snprintf(buf, sizeof buf, "GUSTS %d+ ALL 12 HRS", cfg.gustMax);
  else snprintf(buf, sizeof buf, "GUSTS %d+ %02d:00-%02d:00", cfg.gustMax,
                localHour(wx.hrT0 + (time_t)(i0 + a) * 3600), localHour(wx.hrT0 + (time_t)(i0 + b + 1) * 3600));
  const char* one[1] = { buf };
  invBar(166, 17, one, 1, 13);
  footer(now, fails, bat);
}

// ---- Air & UV
const char* aqiWord(int a) {
  if (a < 0)    return "NO DATA";
  if (a <= 50)  return "GOOD";
  if (a <= 100) return "MODERATE";
  if (a <= 150) return "SENSITIVE";
  if (a <= 200) return "UNHEALTHY";
  if (a <= 300) return "V UNHEALTHY";
  return "HAZARDOUS";
}

const char* uvWord(float uv) {
  if (uv < 2.5f)  return "LOW";
  if (uv < 5.5f)  return "MODERATE";
  if (uv < 7.5f)  return "HIGH";
  if (uv < 10.5f) return "VERY HIGH";
  return "EXTREME";
}

void drawAirPage(time_t now, uint8_t fails, int bat) {
  hdr("AIR & UV");
  display.fillRect(99, 20, 2, 93, INK);
  display.fillRect(0, 113, W, 2, INK);
  int t0 = todayIndex(wx, now);
  float uvMax = (wx.valid && t0 >= 0) ? wx.dUV[t0] : -1;
  char buf[48];
  static const FontX* const TAGF[] = { &F_B11, &F_B10, &F_B9 };
  for (int c = 0; c < 2; c++) {
    int x = c * 101, w = 99;
    textCX(x, w, 23, c == 0 ? "AIR" : "UV", F_B13);
    const char* word;
    if (c == 0) { if (wx.aqiNow >= 0) snprintf(buf, sizeof buf, "%d", wx.aqiNow); else strcpy(buf, "--"); word = aqiWord(wx.aqiNow); }
    else        { if (uvMax >= 0) snprintf(buf, sizeof buf, "%d", (int)lroundf(uvMax)); else strcpy(buf, "--"); word = uvMax >= 0 ? uvWord(uvMax) : "NO DATA"; }
    if (strcmp(buf, "--") == 0) textCX(x, w, 48, buf, F_B24);
    else textCX(x, w, 39, buf, textW(buf, F_D46) <= w - 4 ? F_D46 : F_D36);
    int tw = textW(word, F_B11) + 8;
    if (tw > w - 4) tw = w - 4;
    display.fillRect(x + (w - tw) / 2, 82, tw, 14, INK);
    textInBoxX(x + (w - tw) / 2, tw, 82, 14, word, fitIn(word, tw - 2, TAGF, 3), PAPER);
    textCX(x, w, 99, c == 0 ? "US AQI now" : "max today", F_R11);
  }
  // UV hours today (3 and up)
  int y = 121;
  if (wx.valid && t0 >= 0) {
    int a = -1, b = -1;
    for (int i = 0; i < wx.nHr; i++) {
      time_t t = wx.hrT0 + (time_t)i * 3600;
      if (!sameLocalDay(t, now) || wx.hrUV[i] < 30) continue;
      if (a < 0) a = i;
      b = i;
    }
    if (a >= 0) snprintf(buf, sizeof buf, "UV 3+ from %02d:00-%02d:00", localHour(wx.hrT0 + (time_t)a * 3600), localHour(wx.hrT0 + (time_t)(b + 1) * 3600));
    else        snprintf(buf, sizeof buf, "UV low all day");
    textC(y, buf, textW(buf, F_B12) <= W - 4 ? F_B12 : F_B11);
  }
  y += 20;
  if (wx.aqiMax >= 0 && wx.aqiMaxAt > 0) {
    snprintf(buf, sizeof buf, "Air worst %d at %02d:00", wx.aqiMax, localHour(wx.aqiMaxAt));
    textC(y, buf, textW(buf, F_B12) <= W - 4 ? F_B12 : F_B11);
  }
  y += 17;
  const char* tip;
  if (wx.aqiNow > 150)      tip = "Bad air - stay in";
  else if (wx.aqiNow > 100) tip = "Go easy outside";
  else if (uvMax >= 8)      tip = "Sunscreen, hat, shade";
  else if (uvMax >= 6)      tip = "Wear sunscreen";
  else if (uvMax >= 3)      tip = "Sunscreen if out long";
  else                      tip = "No sunscreen needed";
  const char* one[1] = { tip };
  invBar(162, 19, one, 1, 13);
  footer(now, fails, bat);
}

// ---- Sun & Moon
const char* moonName(float p) {
  if (p < 0.03f || p > 0.97f) return "New Moon";
  if (p < 0.22f) return "Waxing Crescent";
  if (p < 0.28f) return "First Quarter";
  if (p < 0.47f) return "Waxing Gibbous";
  if (p < 0.53f) return "Full Moon";
  if (p < 0.72f) return "Waning Gibbous";
  if (p < 0.78f) return "Last Quarter";
  return "Waning Crescent";
}

void drawSkyPage(time_t now, uint8_t fails, int bat) {
  hdr("SUN & MOON");
  char buf[48];
  float p = moonPhase(now);
  int lit = (int)lroundf((1.f - cosf(p * 2 * PI)) * 50.f);
  moonIcon(36, 58, 31, p);
  display.drawCircle(36, 58, 32, INK);
  snprintf(buf, sizeof buf, "%d%% LIT", lit);
  textAt(76, 25, buf, F_B15);
  const char* nm = moonName(p);
  textAt(76, 45, nm, textW(nm, F_B13) <= W - 78 ? F_B13 : F_B11);
  time_t nf = nearestFullMoon(now);
  if (nf < now - 43200) nf = nearestFullMoon(now + 15 * 86400);
  if (sameLocalDay(nf, now)) snprintf(buf, sizeof buf, "FULL TONIGHT");
  else { struct tm m; localtime_r(&nf, &m); snprintf(buf, sizeof buf, "Full: %s %d", MON3[m.tm_mon], m.tm_mday); }
  textAt(76, 65, buf, F_B13);
  display.fillRect(0, 95, W, 2, INK);
  int t0 = todayIndex(wx, now);
  if (!wx.valid || t0 < 0 || !wx.sunrise[t0]) { textC(120, "NO SUN TIMES YET", F_B13); footer(now, fails, bat); return; }
  struct tm a, b;
  localtime_r(&wx.sunrise[t0], &a); localtime_r(&wx.sunset[t0], &b);
  sunArrow(6, 102, true);
  textAt(34, 101, "Sunrise", F_B13);
  snprintf(buf, sizeof buf, "%02d:%02d", a.tm_hour, a.tm_min); textR(W - 4, 101, buf, F_B13);
  sunArrow(6, 121, false);
  textAt(34, 120, "Sunset", F_B13);
  snprintf(buf, sizeof buf, "%02d:%02d", b.tm_hour, b.tm_min); textR(W - 4, 120, buf, F_B13);
  long len = (long)(wx.sunset[t0] - wx.sunrise[t0]);
  textAt(34, 139, "Daylight", F_B13);
  snprintf(buf, sizeof buf, "%ldh %02ldm", len / 3600, (len % 3600) / 60); textR(W - 4, 139, buf, F_B13);
  if (t0 > 0 && wx.sunrise[t0 - 1]) {
    long diff = len - (long)(wx.sunset[t0 - 1] - wx.sunrise[t0 - 1]);
    if (labs(diff) < 60) snprintf(buf, sizeof buf, "%+ld SEC vs YESTERDAY", diff);
    else                 snprintf(buf, sizeof buf, "%+ld MIN vs YESTERDAY", diff / 60);
    const char* one[1] = { buf };
    invBar(161, 20, one, 1, 13);
  }
  footer(now, fails, bat);
}

void drawSettingsPage(time_t now, uint8_t fails, int bat) {
  pageTitle("SETTINGS");
  static const char* const LABEL[SET_ROWS] = { "Alert sounds", "Outside calls", "Fort Drum", "Volume", "Forecast",
                                                "Wi-Fi / town setup", "Reset to default" };
  bool val[3] = { sAlertSound, sBikeAnn && cfg.outside, sFortDrum };
  for (int i = 0; i < SET_ROWS; i++) {
    int y = 29 + i * 19;
    bool hi = (i == setRow);
    uint16_t fg = hi ? PAPER : INK;
    if (hi) display.fillRect(0, y, W, 18, INK);
    if (i < 3) {
      display.drawRect(6, y + 2, 14, 14, fg);
      if (val[i]) checkMark(7, y + 3, 12, fg);
      textAt(26, y + 3, LABEL[i], F_B13, fg);
      if (i == 1 && !cfg.outside) textR(W - 8, y + 3, "OFF IN SETUP", F_R11, fg);
    } else if (i < 5) {
      textAt(8, y + 3, LABEL[i], F_B13, fg);
      textR(W - 8, y + 3, i == 3 ? VOL_NAMES[sVolume] : (sForecast5 ? "5-DAY" : "3-DAY"), F_B13, fg);
    } else {
      textAt(8, y + 3, LABEL[i], F_B13, fg);
      if (i == 6 && resetArmed && hi) textR(W - 8, y + 3, "SURE?", F_B13, fg);
      else textR(W - 8, y + 3, ">", F_B13, fg);
    }
  }
  textAt(3, 165, sdStatusText(), F_R11);
  textR(W - 3, 165, "PWR next  BOOT change", F_R11);
  footer(now, fails, bat);
}

void drawPage(time_t now, uint8_t fails, int bat) {
  switch (page) {
    case PG_FCST:     drawForecastPage(now, fails, bat); break;
    case PG_ALERTS:   drawAlertsPage(now, fails, bat); break;
    case PG_HOURS:    drawHoursPage(now, fails, bat); break;
    case PG_WIND:     drawWindPage(now, fails, bat); break;
    case PG_AIR:      drawAirPage(now, fails, bat); break;
    case PG_SKY:      drawSkyPage(now, fails, bat); break;
    case PG_BIKE:     drawBikePage(now, fails, bat); break;
    case PG_SETTINGS: drawSettingsPage(now, fails, bat); break;
    default:          drawWeather(now, fails, bat); break;
  }
}

// Shown before the board turns itself off (e-paper keeps it with no power)
void drawOffScreen(bool lowBatt) {
  display.fillScreen(PAPER);
  display.fillRect(0, 0, W, 4, INK);
  const char* t = lowBatt ? "BATTERY LOW" : "POWERED OFF";
  textC(36, t, textW(t, F_B24) <= W - 8 ? F_B24 : F_B15);
  if (lowBatt) textC(76, "Charge me, then", F_B15);
  textC(lowBatt ? 98 : 84, "Press PWR to", F_B15);
  textC(lowBatt ? 120 : 106, "turn on", F_B15);
  textC(178, "Squirrel Hunter XP", F_R11);
  display.fillRect(0, H - 4, W, 4, INK);
}

void drawSplash() {
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(PAPER);
    textC(8, "SQUIRREL HUNTER XP", F_B15);
    textC(26, "on YouTube", F_R11);
    display.drawFastHLine(10, 44, 180, INK);
    textC(52, "WEATHER", F_B24);
    textC(80, "RECON", F_B24);
    { char hdr[48]; if (cfg.town[0]) textC(110, hdr, townHeader(cfg.town, hdr, sizeof hdr, W - 8)); }
    display.drawFastHLine(20, 138, 160, INK);
    textC(146, "Connecting to Wi-Fi:", F_B11);
    textC(162, cfg.ssid, F_B13);
    textC(186, APP_VERSION, F_R11);
  } while (display.nextPage());
}

// ------------------------------------------------------------- hardware ----
// Battery voltage in mV, or -1 when no battery is connected.
// No battery: the charger output jumps around (or sits near 0), so a wide
// spread between quick readings, or a voltage outside 2.8-4.35 V, = no battery.
RTC_DATA_ATTR int lastBatMv = 0;

int readBattMv() {
  int lo = 99999, hi = 0;
  long sum = 0;
  for (int i = 0; i < 16; i++) {
    int mv = analogReadMilliVolts(BAT_ADC) * 2;
    sum += mv;
    if (mv < lo) lo = mv;
    if (mv > hi) hi = mv;
    delay(2);
  }
  int mv = (int)(sum / 16);
  if (hi - lo > 300 || mv < 2800 || mv > 4350) return -1;
  return mv;
}

// The board has no "USB plugged in" wire, so charging is worked out from the
// battery: the charger holds it at 4.18 V+ near full, and while it charges the
// voltage climbs between updates (on battery alone it only goes down).
int batteryForScreen() {
  int mv = readBattMv();
  if (mv < 0) { batCharging = false; lastBatMv = 0; return -1; }
  bool rising = lastBatMv > 0 && mv - lastBatMv >= 20;
  bool falling = lastBatMv > 0 && lastBatMv - mv >= 20;
  if (mv >= 4180 || rising) batCharging = true;
  else if (falling) batCharging = false;   // unplugging makes it drop right away
                                           // otherwise: keep the last state
  Serial.printf("Battery %d mV (last %d) %s\n", mv, lastBatMv, batCharging ? "CHARGING" : "on battery");
  lastBatMv = mv;
  return mv;
}

// Pins that must keep their level while the ESP32 deep-sleeps (battery mode):
// power latch ON, panel power ON (so the panel keeps the last picture in its
// memory for the next no-flash update), panel reset/CS idle, audio OFF.
static const int HOLD_PINS[] = { BAT_EN, EPD_PWR, EPD_RST, EPD_CS, AUDIO_PWR, PA_EN };

void powerPinsAwake() {
  pinMode(BAT_EN, OUTPUT);    digitalWrite(BAT_EN, HIGH);     // first thing: stay powered
  pinMode(EPD_PWR, OUTPUT);   digitalWrite(EPD_PWR, LOW);     // panel on
  pinMode(EPD_RST, OUTPUT);   digitalWrite(EPD_RST, HIGH);
  pinMode(EPD_CS, OUTPUT);    digitalWrite(EPD_CS, HIGH);
  pinMode(AUDIO_PWR, OUTPUT); digitalWrite(AUDIO_PWR, HIGH);  // codec off
  pinMode(PA_EN, OUTPUT);     digitalWrite(PA_EN, LOW);       // amp off
  pinMode(BTN_BOOT, INPUT_PULLUP);
  pinMode(BTN_PWR, INPUT_PULLUP);
  for (int p : HOLD_PINS) gpio_hold_dis((gpio_num_t)p);       // let go of the sleep hold
}

void holdPinsForSleep() {
  digitalWrite(BAT_EN, HIGH);
  digitalWrite(EPD_PWR, LOW);
  digitalWrite(EPD_RST, HIGH);
  digitalWrite(EPD_CS, HIGH);
  digitalWrite(AUDIO_PWR, HIGH);
  digitalWrite(PA_EN, LOW);
  for (int p : HOLD_PINS) gpio_hold_en((gpio_num_t)p);
#if !SOC_GPIO_SUPPORT_HOLD_SINGLE_IO_IN_DSLP
  gpio_deep_sleep_hold_en();
#endif
}

time_t nextUpdateTime(time_t now) {
  const time_t step = UPDATE_MINUTES * 60;
  if (now < 1700000000) return 0;      // clock not set yet
  time_t next = (now / step + 1) * step + 3;
  if (next - now < 60) next += step;
  return next;
}

void sleepUntilNext(time_t now) {      // battery mode only
  time_t next = nextUpdateTime(now);
  uint32_t secs = next ? (uint32_t)(next - now) : UPDATE_MINUTES * 60;
  if (Serial) { Serial.printf("Sleeping %lu s\n", (unsigned long)secs); Serial.flush(); }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  holdPinsForSleep();
  esp_sleep_enable_timer_wakeup((uint64_t)secs * 1000000ULL);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);   // BOOT wakes it up (silences an alarm)
  esp_deep_sleep_start();
}

// ---------------------------------------------------------------- sound ----
#if ENABLE_SOUND
I2SClass i2s;
#endif
volatile bool soundAborted = false;

bool bootPressed() { return digitalRead(BTN_BOOT) == LOW; }

#if ENABLE_SOUND
bool esWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

// ES8311 codec: I2S slave, MCLK = 256 x 16 kHz from the ESP32, 16-bit, DAC on
bool es8311Init(uint8_t vol) {
  if (!esWrite(0x00, 0x1F)) return false;     // reset (also checks it answers)
  delay(20);
  static const uint8_t REGS[][2] = {
    {0x00, 0x00}, {0x44, 0x08}, {0x44, 0x08},
    {0x01, 0x30}, {0x02, 0x00}, {0x03, 0x10}, {0x16, 0x24}, {0x04, 0x10},
    {0x05, 0x00}, {0x0B, 0x00}, {0x0C, 0x00}, {0x10, 0x1F}, {0x11, 0x7F},
    {0x00, 0x80}, {0x01, 0x3F},
    {0x02, 0x00}, {0x05, 0x00}, {0x03, 0x10}, {0x04, 0x10},
    {0x07, 0x00}, {0x08, 0xFF}, {0x06, 0x03},
    {0x13, 0x10}, {0x1B, 0x0A}, {0x1C, 0x6A},
    {0x09, 0x0C}, {0x0A, 0x0C},
    {0x17, 0xBF}, {0x0E, 0x02}, {0x12, 0x00}, {0x14, 0x1A},
    {0x0D, 0x01}, {0x15, 0x40}, {0x37, 0x08}, {0x45, 0x00},
  };
  for (auto& r : REGS) if (!esWrite(r[0], r[1])) return false;
  return esWrite(0x32, vol) && esWrite(0x31, 0x00);           // volume, unmute
}

uint32_t swallowBtnUntil = 0;          // button presses before this were used to stop a sound

uint8_t volReg(bool loud) {
  static const uint8_t REG[] = { 0xA7, 0xB3, SPEAKER_VOL };   // about -12 dB, -6 dB, full
  return loud ? SPEAKER_VOL : REG[sVolume > 2 ? 2 : sVolume];
}

bool audioOn(bool loud = false) {
  digitalWrite(AUDIO_PWR, LOW);
  digitalWrite(PA_EN, LOW);
  delay(30);
  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  i2s.setPins(I2S_BCLK, I2S_WS, I2S_DOUT, I2S_DIN, I2S_MCLK);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    digitalWrite(AUDIO_PWR, HIGH);
    return false;
  }
  delay(10);
  if (!es8311Init(volReg(loud))) { i2s.end(); digitalWrite(AUDIO_PWR, HIGH); return false; }
  digitalWrite(PA_EN, HIGH);
  delay(20);
  soundAborted = false;
  return true;
}

void audioOff() {
  digitalWrite(PA_EN, LOW);
  i2s.end();
  digitalWrite(AUDIO_PWR, HIGH);
  swallowBtnUntil = millis() + 60;
}

// Square-wave tone; freq2 != freq makes a sweep; freq 0 = silence. BOOT aborts (if abortable).
void playTone(uint16_t freq, uint16_t ms, bool abortable, uint16_t freq2 = 0, int16_t amp = 6000) {
  static int16_t buf[256 * 2];
  uint32_t total = (uint32_t)ms * 16, done = 0, phase = 0;
  if (!freq2) freq2 = freq;
  while (done < total && !soundAborted) {
    int n = (total - done) < 256 ? (int)(total - done) : 256;
    uint32_t f = freq + (int32_t)(freq2 - freq) * (int32_t)done / (int32_t)total;
    for (int i = 0; i < n; i++) {
      int16_t v = 0;
      if (f) {
        phase += f;
        if (phase >= 16000) phase -= 16000;
        v = phase < 8000 ? amp : -amp;
      }
      buf[2 * i] = v; buf[2 * i + 1] = v;
    }
    i2s.write((uint8_t*)buf, n * 4);
    done += n;
    if (abortable && bootPressed()) soundAborted = true;
  }
}

int16_t ulawDecode(uint8_t u) {
  u = ~u;
  int sign = u & 0x80, exponent = (u >> 4) & 0x07, mantissa = u & 0x0F;
  int s = (((mantissa << 3) + 0x84) << exponent) - 0x84;
  return (int16_t)(sign ? -s : s);
}

// Plays a voice clip (8 kHz mu-law, doubled up to 16 kHz). gain 0..1
void playVoice(uint8_t id, float gain, bool abortable) {
  if (id >= V_COUNT) return;
  const VoiceClip& c = VOICES[id];
  static int16_t buf[128 * 4];
  int prev = 0;
  uint32_t i = 0;
  while (i < c.len && !soundAborted) {
    int n = 0;
    while (n < 128 && i < c.len) {
      int s = (int)(ulawDecode(pgm_read_byte(&c.data[i])) * gain);
      int mid = (prev + s) / 2;
      buf[4 * n] = mid; buf[4 * n + 1] = mid;      // in-between sample
      buf[4 * n + 2] = s; buf[4 * n + 3] = s;
      prev = s; n++; i++;
    }
    i2s.write((uint8_t*)buf, n * 8);
    if (abortable && bootPressed()) soundAborted = true;
  }
}

// Pure (sine) tone with a 4 ms fade in/out so it doesn't click
void playSine(uint16_t freq, uint16_t ms, int16_t amp, bool abortable) {
  static int16_t table[256];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < 256; i++) table[i] = (int16_t)lroundf(32767.f * sinf(2.f * PI * i / 256.f));
    ready = true;
  }
  static int16_t buf[256 * 2];
  const uint32_t total = (uint32_t)ms * 16, fade = 64;
  const uint32_t inc = (uint32_t)(((uint64_t)freq << 32) / 16000u);
  uint32_t done = 0, phase = 0;
  while (done < total && !soundAborted) {
    int n = (total - done) < 256 ? (int)(total - done) : 256;
    for (int i = 0; i < n; i++) {
      uint32_t k = done + i;
      int32_t v = (int32_t)table[phase >> 24] * amp / 32767;
      if (k < fade) v = v * (int32_t)k / (int32_t)fade;
      else if (total - k < fade) v = v * (int32_t)(total - k) / (int32_t)fade;
      phase += inc;
      buf[2 * i] = (int16_t)v; buf[2 * i + 1] = (int16_t)v;
    }
    i2s.write((uint8_t*)buf, n * 4);
    done += n;
    if (abortable && bootPressed()) soundAborted = true;
  }
}

// The Apache master warning tone, matched to the real recording:
// pure tone 2086 Hz 255 ms, 55 ms gap, 2766 Hz 150 ms, 25 ms gap - the pair twice
void warningTone(int16_t amp, bool abortable) {
  for (int i = 0; i < 2 && !soundAborted; i++) {
    playSine(2086, 255, amp, abortable);
    playTone(0, 55, abortable);
    playSine(2766, 150, amp, abortable);
    playTone(0, 25, abortable);
  }
}

// Apache engine-out style 700 -> 1700 Hz sweep (x3)
void engineOutSweep(int16_t amp, bool abortable) {
  for (int i = 0; i < 3 && !soundAborted; i++) {
    playTone(700, 500, abortable, 1700, amp);
    playTone(0, 60, abortable);
  }
}

void cautionTone(int16_t amp) {
  playTone(1000, 200, false, 0, amp);
  playTone(0, 120, false);
  playTone(1000, 200, false, 0, amp);
}
#endif

void playStartup() {
#if ENABLE_SOUND
  if (!audioOn()) return;
  playTone(0, 20, false);
  playTone(523, 120, false, 0, AMP_CHIME); playTone(0, 30, false);
  playTone(659, 120, false, 0, AMP_CHIME); playTone(0, 30, false);
  playTone(784, 220, false, 0, AMP_CHIME); playTone(0, 200, false);
  playTone(0, 80, false);
  audioOff();
#endif
}

void playVoiceAlone(uint8_t id, float gain) {
#if ENABLE_SOUND
  if (!audioOn()) return;
  playTone(0, 20, false);
  playVoice(id, gain, true);
  playTone(0, 80, false);
  audioOff();
#endif
}

void playClick() {                     // "got it" for the 3-second hold
#if ENABLE_SOUND
  if (!audioOn()) return;
  playSine(2000, 40, 12000, false);
  audioOff();
#endif
}

void playWatchBeep() {
#if ENABLE_SOUND
  if (!audioOn()) return;
  playTone(0, 20, false);
  cautionTone(AMP_CAUTION);
  playTone(0, 80, false);
  audioOff();
#endif
}

// One alarm. full = the 1-minute cycle (tone every 10 s, callout after the first
// and last tone); otherwise a single reminder (tone + callout).
// Cold / wind (AL_MILD) are voice only. Returns true if BOOT silenced it.
bool playAlarm(uint8_t level, uint8_t voice, bool full) {
#if ENABLE_SOUND
  if (!audioOn(level == AL_URGENT)) return false;      // tornado-level ignores the volume setting
  int16_t amp = level == AL_URGENT ? AMP_URGENT : (level == AL_MAJOR ? AMP_MAJOR : AMP_MILD);
  float gain = level == AL_MILD ? (float)AMP_MILD / 30000.f : 1.0f;
  playTone(0, 20, true);
  if (level == AL_MILD) {
    playVoice(voice, gain, true);                 // voice only, like the Apache voice messages
  } else {
    int cycles = full ? 6 : 1;
    for (int k = 0; k < cycles && !soundAborted; k++) {
      uint32_t t0 = millis();
      if (k == 0 && level == AL_URGENT) { engineOutSweep(amp, true); playTone(0, 200, true); }
      warningTone(amp, true);
      if (k == 0 || k == cycles - 1) { playTone(0, 700, true); playVoice(voice, gain, true); }
      if (k < cycles - 1) {                       // wait out the rest of the 10 seconds
        uint32_t used = millis() - t0;
        if (used < 10000) playTone(0, (uint16_t)(10000 - used), true);
      }
    }
  }
  playTone(0, 80, false);
  bool silenced = soundAborted;
  audioOff();
  return silenced;
#else
  (void)level; (void)voice; (void)full;
  return false;
#endif
}

// Hold-BOOT test, like the Apache fire test. BOOT stops it.
void playAlarmTest() {
#if ENABLE_SOUND
  if (!audioOn(true)) return;
  playTone(0, 20, true);
  // ---- TEST 1: every tone, loudest first
  playSine(1000, 400, 32000, true);             // single beep, as loud as it goes
  playTone(0, 300, true);
  playTone(200, 700, true, 0, 32000);           // buzz, as loud as it goes
  playTone(0, 400, true);
  warningTone(32000, true);                     // master warning tone
  playTone(0, 500, true);
  engineOutSweep(30000, true);                  // engine-out sweep (tornado / extreme wind)
  playTone(0, 400, true);
  cautionTone(12000);                           // caution tone (watches)
  playTone(0, 900, true);
  // ---- TEST 2: every voice callout, once each
  static const uint8_t CALLS[] = { V_TEST, V_TORNADO, V_EXTREME_WIND, V_FLASH_FLOOD, V_BLIZZARD,
                                   V_SNOW_SQUALL, V_SEVERE_STORM, V_ICE_STORM, V_WINTER_STORM,
                                   V_LAKE_EFFECT, V_EXTREME_COLD, V_HIGH_WIND, V_EXTREME_HEAT, V_FLOOD,
                                   V_BIKE_OPEN60, V_BIKE_OPEN30, V_BIKE_OPEN, V_BIKE_CLOSE60,
                                   V_BIKE_CLOSE30, V_POWER_OFF, V_WIND_CHILL, V_FF_EMERGENCY,
                                   V_BATT20, V_BATT10, V_BIKE_CLOSED, V_NO_BIKE_TODAY,
                                   V_WIFI_OK, V_WIFI_LOST, V_DRUM_CHANGED, V_SETUP,
                                   V_TORNADO_EMERG, V_TSUNAMI, V_EVACUATE, V_SHELTER, V_HURRICANE,
                                   V_TROPICAL, V_SURGE, V_COASTAL, V_DUST, V_FIRE, V_AVALANCHE,
                                   V_CIVIL, V_RED_FLAG };
  for (uint8_t v : CALLS) {
    if (soundAborted) break;
    playVoice(v, 1.0f, true);
    playTone(0, 500, true);
  }
  playTone(0, 80, false);
  audioOff();
#endif
}

// ---------------------------------------------------------------- alarms ---
// Alerts already announced are remembered in flash, so a restart doesn't
// set the alarm off again for the same warning.
Preferences prefs;

bool announced(uint32_t h) {
  uint32_t list[16] = {0};
  prefs.getBytes("ann", list, sizeof(list));
  for (uint32_t x : list) if (x == h) return true;
  return false;
}

void markAnnounced(uint32_t h) {
  if (announced(h)) return;
  uint32_t list[16] = {0};
  prefs.getBytes("ann", list, sizeof(list));
  uint8_t idx = prefs.getUChar("annIdx", 0) % 16;
  list[idx] = h;
  prefs.putBytes("ann", list, sizeof(list));
  prefs.putUChar("annIdx", (idx + 1) % 16);
}

void silenceAlarm() {
  if (alarmHash) { alarmPlays = 3; markAnnounced(alarmHash); }
}

void showAlertsPage(time_t now);        // below

void handleAlarms(time_t now) {
  if (wx.alertKind == ALK_NONE || !wx.alertHash) return;
  uint32_t h = wx.alertHash;
  bool night = isQuiet(now);
  if (wx.alertKind == ALK_WATCH) {
    if (!night && !announced(h)) { if (sAlertSound) playWatchBeep(); markAnnounced(h); }
    return;
  }
  if (alarmHash != h) {
    if (announced(h)) return;          // done before (or silenced, or before a restart)
    alarmHash = h; alarmPlays = 0; alarmLast = 0;
  }
  if (alarmPlays >= 3) return;
  if (night && !wx.alertNight) return; // waits for 7 AM if it's still active
  if (alarmPlays > 0 && now - alarmLast < UPDATE_MINUTES * 60 - 10) return;
  uint8_t level, voice;
  alertSound(wx.alert, wx.alertNight, level, voice);
  if (!sAlertSound && voice != V_TORNADO) { markAnnounced(h); alarmPlays = 3; return; }   // sounds off
  markAnnounced(h);
  if (alarmPlays == 0) showAlertsPage(now);     // jump to the Alerts page so you see what it's about
  bool silenced = playAlarm(level, voice, alarmPlays == 0);   // 1-minute cycle, then reminders
  alarmPlays++;
  alarmLast = now;
  if (silenced) alarmPlays = 3;
}

// --------------------------------------------------------------- network ---
bool waitWiFi(uint32_t ms) {
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - t0 > ms) return false;
    if (bootPressed()) silenceAlarm();
    delay(50);
  }
  return true;
}

bool connectWiFi() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  if (apChannel > 0) {                 // quick reconnect to the access point we used last time
    WiFi.begin(cfg.ssid, cfg.pass[0] ? cfg.pass : nullptr, apChannel, apBssid);
    if (waitWiFi(7000)) return true;
    WiFi.disconnect();
    delay(100);
  }
  WiFi.begin(cfg.ssid, cfg.pass[0] ? cfg.pass : nullptr);
  if (waitWiFi(15000)) {
    memcpy(apBssid, WiFi.BSSID(), 6);
    apChannel = WiFi.channel();
    return true;
  }
  apChannel = 0;
  return false;
}

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

void syncClock(bool firstTime) {
  configTzTime(cfg.tz, "pool.ntp.org", "time.google.com");
  uint32_t t0 = millis(), limit = firstTime ? 10000 : 3000;
  while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED && millis() - t0 < limit) delay(50);
}

bool httpGet(const char* url, String& body, const char* accept) {
  WiFiClientSecure client;
  client.setInsecure();                // public weather data - skip certificate checks
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(12000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(client, url)) return false;
  http.setUserAgent("WeatherRecon/1.0 (ESP32 e-paper)");
  if (accept) http.addHeader("Accept", accept);
  int code = http.GET();
  if (code == HTTP_CODE_OK) body = http.getString();
  if (Serial) Serial.printf("GET %.40s... -> %d (%u bytes)\n", url, code, (unsigned)body.length());
  http.end();
  return code == HTTP_CODE_OK && body.length() > 0;
}

bool fetchWeather() {
  String body;
  if (!httpGet(urlWeather, body, "application/json")) return false;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  JsonObject cur = doc["current"];
  if (cur.isNull() || cur["temperature_2m"].isNull()) return false;

  static Wx n;                         // big - keep it off the stack
  n = wx;                              // keeps alerts / Fort Drum / Kp from the other sources
  n.temp    = cur["temperature_2m"] | 0.0f;
  n.hum     = cur["relative_humidity_2m"] | 0;
  n.code    = cur["weather_code"] | 0;
  n.wind    = cur["wind_speed_10m"] | 0.0f;
  n.gust    = cur["wind_gusts_10m"] | 0.0f;
  n.windDir = cur["wind_direction_10m"] | 0;
  n.isDay   = cur["is_day"] | 1;

  JsonArray mt = doc["minutely_15"]["time"];
  JsonArray mp = doc["minutely_15"]["precipitation"];
  JsonArray ms = doc["minutely_15"]["snowfall"];
  n.nMin = 0;
  if (!mt.isNull() && mt.size() > 0) {
    n.minT0 = (time_t)(mt[0] | 0UL);
    n.nMin = mt.size() < (size_t)MAX_MIN ? mt.size() : MAX_MIN;
    for (int i = 0; i < n.nMin; i++) { n.minP[i] = mp[i] | 0.0f; n.minS[i] = ms[i] | 0.0f; }
  }
  JsonObject hr = doc["hourly"];
  JsonArray ht = hr["time"];
  n.nHr = 0;
  if (!ht.isNull() && ht.size() > 0) {
    n.hrT0 = (time_t)(ht[0] | 0UL);
    n.nHr = ht.size() < (size_t)MAX_HR ? ht.size() : MAX_HR;
    JsonArray a = hr["temperature_2m"], p = hr["precipitation"], s = hr["snowfall"];
    JsonArray pp = hr["precipitation_probability"], g = hr["wind_gusts_10m"], cc = hr["cloud_cover"];
    JsonArray uv = hr["uv_index"], wsp = hr["wind_speed_10m"];
    for (int i = 0; i < n.nHr; i++) {
      n.hrT[i] = a[i] | n.temp;
      n.hrP[i] = p[i] | 0.0f;
      n.hrS[i] = s[i] | 0.0f;
      n.hrPop[i] = (uint8_t)(pp[i] | 0);
      int gv = (int)lroundf(g[i] | 0.0f);
      n.hrGust[i] = (uint8_t)(gv > 255 ? 255 : (gv < 0 ? 0 : gv));
      int wv = (int)lroundf(wsp[i] | 0.0f);
      n.hrWind[i] = (uint8_t)(wv > 255 ? 255 : (wv < 0 ? 0 : wv));
      n.hrCloud[i] = (uint8_t)(cc[i] | 0);
      int u = (int)lroundf((uv[i] | 0.0f) * 10.f);
      n.hrUV[i] = (uint8_t)(u > 255 ? 255 : (u < 0 ? 0 : u));
    }
  }
  JsonObject dl = doc["daily"];
  JsonArray dt = dl["time"];
  n.nDay = 0;
  if (!dt.isNull()) {
    n.nDay = dt.size() < (size_t)MAX_DAY ? dt.size() : MAX_DAY;
    for (int d = 0; d < n.nDay; d++) {
      n.dayT[d]    = (time_t)(dt[d] | 0UL);
      n.dCode[d]   = (uint8_t)(dl["weather_code"][d] | 0);
      n.dPop[d]    = (uint8_t)(dl["precipitation_probability_max"][d] | 0);
      n.dMax[d]    = dl["temperature_2m_max"][d] | 0.0f;
      n.dMin[d]    = dl["temperature_2m_min"][d] | 0.0f;
      n.dSnow[d]   = dl["snowfall_sum"][d] | 0.0f;
      n.dWind[d]   = dl["wind_speed_10m_max"][d] | 0.0f;
      n.dRain[d]   = dl["precipitation_sum"][d] | 0.0f;
      n.dGust[d]   = dl["wind_gusts_10m_max"][d] | 0.0f;
      n.dUV[d]     = dl["uv_index_max"][d] | 0.0f;
      n.sunrise[d] = (time_t)(dl["sunrise"][d] | 0UL);
      n.sunset[d]  = (time_t)(dl["sunset"][d] | 0UL);
    }
  }
  n.magic = WX_MAGIC;
  n.valid = true;
  n.fetched = time(nullptr);
  wx = n;
  return true;
}

int gustMaxNext12h(time_t now) {
  int g = (int)lroundf(wx.gust);
  int cur = hourIndex(wx, now);
  for (int i = cur; cur >= 0 && i < cur + 12 && i < wx.nHr; i++) if (wx.hrGust[i] > g) g = wx.hrGust[i];
  return g;
}

bool fetchAlerts(time_t now) {
  String body;
  if (!urlAlerts[0]) return true;            // outside the US: no NWS alerts
  if (!httpGet(urlAlerts, body, "application/geo+json")) return false;
  JsonDocument filter;
  filter["features"][0]["properties"]["event"] = true;
  filter["features"][0]["properties"]["status"] = true;
  filter["features"][0]["properties"]["onset"] = true;
  filter["features"][0]["properties"]["headline"] = true;
  filter["features"][0]["properties"]["description"] = true;
  filter["features"][0]["properties"]["ends"] = true;
  filter["features"][0]["properties"]["expires"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return false;
  JsonArray feats = doc["features"];
  if (feats.isNull()) return false;

  int gustMax = gustMaxNext12h(now);
  const char* best = nullptr; const char* bestOnset = ""; const char* bestEnds = ""; int bestGust = 0;
  AlertInfo bestInfo = { ALK_NONE, false, -1 };
  int count = 0;
  for (JsonObject f : feats) {
    JsonObject p = f["properties"];
    const char* status = p["status"] | "Actual";
    if (strcmp(status, "Actual") != 0) continue;     // skip tests / exercises
    const char* ev = p["event"] | "";
    const char* desc = p["description"] | "";
    const char* head = p["headline"] | "";
    bool emergency = findCI(desc, "FLASH FLOOD EMERGENCY") || findCI(head, "EMERGENCY");
    if (!strcmp(ev, "Tornado Warning") && (findCI(desc, "TORNADO EMERGENCY") || findCI(head, "TORNADO EMERGENCY")))
      ev = "Tornado Emergency";        // the worst kind: shown and called out as its own thing
    int g = nwsGustMph(desc);
    int hg = nwsGustMph(head);
    if (hg > g) g = hg;
    AlertInfo info = classifyAlert(ev, emergency, g > gustMax ? g : gustMax);
    if (info.kind == ALK_NONE) continue;
    count++;
    if (info.rank > bestInfo.rank) {
      bestInfo = info; best = ev; bestOnset = p["onset"] | ""; bestGust = g;
      bestEnds = p["ends"] | "";
      if (!bestEnds[0]) bestEnds = p["expires"] | "";
    }
  }
  wx.alert[0] = 0;
  wx.alertKind = ALK_NONE;
  wx.alertHash = 0;
  wx.alertNight = false;
  wx.alertEnds = 0;
  wx.alertGust = 0;
  if (best) {
    wx.alertEnds = bestEnds[0] ? parseUtc(bestEnds) : 0;
    wx.alertGust = (uint8_t)(bestGust > 255 ? 255 : bestGust);
    char a[44];
    snprintf(a, sizeof(a), "%s", best);
    upcase(a);
    if (count > 1 && strlen(a) + 4 < sizeof(a)) {
      char more[8]; snprintf(more, sizeof(more), " +%d", count - 1);
      strcat(a, more);
    }
    strcpy(wx.alert, a);
    wx.alertKind = bestInfo.kind;
    wx.alertNight = bestInfo.night;
    char onsetDay[11];                 // same warning, updated later = same date
    snprintf(onsetDay, sizeof(onsetDay), "%s", bestOnset);
    wx.alertHash = fnv1a(onsetDay, fnv1a(best));
  }
  return true;
}

bool fetchDrum() {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);                // plain (not chunked) stream so we can scan it
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(client, DRUM_URL)) return false;
  http.setUserAgent("Mozilla/5.0 (X11; Linux x86_64) WeatherRecon/1.0");
  int code = http.GET();
  if (Serial) Serial.printf("GET Fort Drum -> %d\n", code);
  if (code != HTTP_CODE_OK) { http.end(); return false; }

  static DrumScan scan;                // big buffer - keep it off the stack
  scan = DrumScan();
  auto* stream = http.getStreamPtr();
  uint8_t buf[512];
  uint32_t lastData = millis(), started = millis();
  while ((http.connected() || stream->available()) && !scan.done) {
    int avail = stream->available();
    if (avail > 0) {
      int got = stream->readBytes(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
      for (int i = 0; i < got; i++) drumFeed(scan, (char)buf[i]);
      lastData = millis();
    } else {
      if (millis() - lastData > 6000) break;
      delay(5);
    }
    if (millis() - started > 25000) break;
  }
  http.end();
  if (Serial) Serial.printf("Fort Drum section (%s): %s\n", scan.found ? "found" : "NOT found", scan.text);
  if (!scan.found) return false;
  DrumResult r = drumResult(scan.text);
  strcpy(wx.post1, r.line1);
  strcpy(wx.post2, r.line2);
  wx.postStyle = r.style;
  return true;
}

// Open-Meteo air quality: US AQI now + the worst hour today
bool fetchAir(time_t now) {
  String body;
  if (!httpGet(urlAir, body, "application/json")) return false;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  JsonVariant cur = doc["current"]["us_aqi"];
  if (cur.isNull()) return false;
  wx.aqiNow = (int16_t)(cur | -1);
  wx.aqiMax = -1; wx.aqiMaxAt = 0;
  JsonArray t = doc["hourly"]["time"], a = doc["hourly"]["us_aqi"];
  for (size_t i = 0; i < t.size() && i < a.size(); i++) {
    if (a[i].isNull()) continue;
    time_t ts = (time_t)(t[i] | 0UL);
    int v = a[i] | -1;
    if (ts + 3600 > now && sameLocalDay(ts, now) && v > wx.aqiMax) { wx.aqiMax = v; wx.aqiMaxAt = ts; }
  }
  wx.aqiFetched = now;
  return true;
}

// NOAA planetary Kp forecast: highest Kp between 20:00 tonight and 04:00
bool fetchKp(time_t now) {
  String body;
  if (!httpGet(KP_URL, body, "application/json")) return false;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  JsonArray rows = doc.as<JsonArray>();
  if (rows.isNull()) return false;
  struct tm t; localtime_r(&now, &t);
  time_t start = localTimeOf(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, 20, 0);
  if (t.tm_hour < 4) start -= 86400;
  time_t end = start + 8 * 3600;
  float best = 0;
  for (JsonVariant row : rows) {
    const char* tag = nullptr; float kp = -1;
    if (row.is<JsonArray>()) {
      tag = row[0] | "";
      if (row[1].is<const char*>()) kp = atof(row[1] | "0"); else kp = row[1] | -1.0f;
    } else if (row.is<JsonObject>()) {
      tag = row["time_tag"] | "";
      if (row["kp"].is<const char*>()) kp = atof(row["kp"] | "0"); else kp = row["kp"] | -1.0f;
    }
    if (!tag || !isdigit((uint8_t)tag[0]) || kp < 0) continue;   // header row etc.
    time_t ts = parseUtc(tag);
    if (ts + 3 * 3600 > start && ts < end && kp > best) best = kp;   // 3-hour blocks
  }
  wx.kpTonight = (uint8_t)lroundf(best);
  wx.kpFetched = now;
  return true;
}

// ---------------------------------------------------------- update cycle ---
uint8_t lastFails = 0;
time_t nextAt = 0;
uint32_t nextAtMs = 0;
int lastBat = -1;                      // battery mV from the last update (-1 = none)
uint32_t lastInteractMs = 0;           // last button press (for the 30 s page timeout)
BikeAnn bikeAnn = { 0, 0, 0 };
RTC_DATA_ATTR bool offSleep = false;   // asleep because PWR turned it "off" while on USB

// ------------------------------------------------------------- SD card -----
// Weather log on the TF card. Every update: /weather/YYYY-MM.csv. Once a day:
// /weather/daily.csv. A missing, full or bad card only shows "SD: ..." on the
// Settings page - the weather keeps going.
DayLog dayLog = { 0, 0, 0, 0, "" };

bool sdMount() {
#if USE_SD_CARD
  if (sdState == 1) return true;
  SD_MMC.end();
  if (!SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0)) { sdState = 2; return false; }
  if (!SD_MMC.begin("/sdcard", true, false, 20000)) {   // 1-bit bus, don't format
    sdState = 0;
    if (Serial) Serial.println("SD: no card");
    return false;
  }
  if (!SD_MMC.exists("/weather")) SD_MMC.mkdir("/weather");
  sdState = 1;
  if (Serial) Serial.printf("SD: card OK, %llu MB\n", (unsigned long long)(SD_MMC.cardSize() >> 20));
  return true;
#else
  return false;
#endif
}

// Appends one line (with a header if the file is new). Drops the card on error.
bool sdAppend(const char* path, const char* header, const char* line) {
  if (!sdMount()) return false;
  bool isNew = !SD_MMC.exists(path);
  File f = SD_MMC.open(path, FILE_APPEND);
  if (!f) { sdState = 2; SD_MMC.end(); return false; }
  size_t ok = 1;
  if (isNew) ok = f.println(header);
  ok = ok && f.println(line);
  f.close();
  if (!ok) { sdState = 2; SD_MMC.end(); return false; }
  return true;
}

// CSV field: quoted, inner quotes doubled
void csvText(char* out, size_t n, const char* s) {
  size_t j = 0;
  if (j < n - 1) out[j++] = '"';
  for (; *s && j < n - 3; s++) { if (*s == '"') out[j++] = '"'; out[j++] = *s; }
  out[j++] = '"'; out[j] = 0;
}

long dayKeyOf(time_t t) { struct tm m; localtime_r(&t, &m); return (m.tm_year + 1900) * 10000L + (m.tm_mon + 1) * 100 + m.tm_mday; }

void logUpdate(time_t now, uint8_t fails, int bat) {
  if (!wx.valid || now < 1700000000 || (fails & F_WX)) return;
  // ---- day summary when the date changes
  long key = dayKeyOf(now);
  if (dayLog.key && dayLog.key != key && prefs.getUInt("sdDay", 0) != (uint32_t)dayLog.key) {
    int y = -1;                                  // the forecast's day row for that date
    for (int d = 0; d < wx.nDay; d++) if (dayKeyOf(wx.dayT[d] + 43200) == dayLog.key) y = d;
    char al[80], line[200];
    csvText(al, sizeof al, dayLog.alerts);
    if (y >= 0)
      snprintf(line, sizeof line, "%04ld-%02ld-%02ld,%.0f,%.0f,%d,%.0f,%.0f,%.2f,%.1f,%s",
               dayLog.key / 10000, dayLog.key / 100 % 100, dayLog.key % 100, dayLog.hi, dayLog.lo, dayLog.gust,
               wx.dMax[y], wx.dMin[y], wx.dRain[y] / 25.4f, wx.dSnow[y] / 2.54f, al);
    else
      snprintf(line, sizeof line, "%04ld-%02ld-%02ld,%.0f,%.0f,%d,,,,,%s",
               dayLog.key / 10000, dayLog.key / 100 % 100, dayLog.key % 100, dayLog.hi, dayLog.lo, dayLog.gust, al);
    if (sdAppend("/weather/daily.csv",
                 "date,high_F,low_F,top_gust_mph,forecast_high_F,forecast_low_F,rain_in,snow_in,alerts", line))
      prefs.putUInt("sdDay", (uint32_t)dayLog.key);
  }
  if (dayLog.key != key) { dayLog.key = key; dayLog.hi = -999; dayLog.lo = 999; dayLog.gust = 0; dayLog.alerts[0] = 0; }
  if (wx.temp > dayLog.hi) dayLog.hi = wx.temp;
  if (wx.temp < dayLog.lo) dayLog.lo = wx.temp;
  if ((int)lroundf(wx.gust) > dayLog.gust) dayLog.gust = (int)lroundf(wx.gust);
  if (wx.alert[0] && !strstr(dayLog.alerts, wx.alert) && strlen(dayLog.alerts) + strlen(wx.alert) + 3 < sizeof dayLog.alerts) {
    if (dayLog.alerts[0]) strcat(dayLog.alerts, "; ");
    strcat(dayLog.alerts, wx.alert);
  }
  // ---- this update
  struct tm t; localtime_r(&now, &t);
  char path[40], al[60], fd[110], line[360];
  snprintf(path, sizeof path, "/weather/%04d-%02d.csv", t.tm_year + 1900, t.tm_mon + 1);
  csvText(al, sizeof al, wx.alert);
  char fdRaw[100];
  snprintf(fdRaw, sizeof fdRaw, "%s%s%s", wx.post1[0] ? wx.post1 : ((fails & F_FD) ? "?" : "Normal"), wx.post2[0] ? " / " : "", wx.post2);
  csvText(fd, sizeof fd, fdRaw);
  int k = wx.nMin > 0 ? (int)((now - wx.minT0) / 900) : -1;
  float p15 = (k >= 0 && k < wx.nMin) ? wx.minP[k] : 0, s15 = (k >= 0 && k < wx.nMin) ? wx.minS[k] : 0;
  int i = hourIndex(wx, now);
  snprintf(line, sizeof line, "%04d-%02d-%02d,%02d:%02d,%.1f,%.0f,%d,%.0f,%.0f,%d,%d,\"%s\",%.1f,%.1f,%d,%.1f,%s,%s,%d,%d,%d",
           t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min,
           wx.temp, feelsLike(wx.temp, wx.wind, wx.hum), wx.hum, wx.wind, wx.gust, wx.windDir, wx.code,
           condText(wx.code, wx.isDay), p15, s15, wx.aqiNow, i >= 0 ? wx.hrUV[i] / 10.f : 0.f, al, fd,
           bat, batCharging ? 1 : 0, fails);
  sdAppend(path, "date,time,temp_F,feels_F,humidity,wind_mph,gust_mph,wind_dir,code,conditions,"
                 "precip_15min_mm,snow_15min_cm,us_aqi,uv,alert,fort_drum,battery_mV,charging,fails", line);
}

// --------------------------------------------------------- spoken status ---
RTC_DATA_ATTR uint8_t wifiFailRun = 0;  // updates in a row without Wi-Fi
RTC_DATA_ATTR bool wifiLostSaid = false;
uint32_t drumHash = 0;                  // Fort Drum status we last saw (0 = none yet)
uint8_t battSaid = 0;                   // 20 or 10 = that battery call was made
long noBikeSaidDay = 0;

void sayIfAwake(uint8_t v, time_t now) { if (now > 1700000000 && !isQuiet(now)) playVoiceAlone(v, 0.9f); }

void voiceEvents(time_t now, uint8_t fails, bool firstTime) {
  // Wi-Fi: "not found" after 2 misses in a row, "connected" when it comes back
  if (fails & F_WIFI) {
    if (wifiFailRun < 255) wifiFailRun++;
    if (wifiFailRun >= 2 && !wifiLostSaid && !isQuiet(now)) { playVoiceAlone(V_WIFI_LOST, 0.9f); wifiLostSaid = true; }
  } else {
    if (wifiLostSaid) sayIfAwake(V_WIFI_OK, now);
    wifiFailRun = 0; wifiLostSaid = false;
  }
  // Fort Drum: status changed since the last check
  if (!(fails & (F_WIFI | F_FD))) {
    uint32_t h = fnv1a(wx.post2, fnv1a(wx.post1)) | 1;
    if (drumHash && h != drumHash && sFortDrum && !isQuiet(now)) {
      showAlertsPage(now);
      playVoiceAlone(V_DRUM_CHANGED, 0.9f);
    }
    drumHash = h;
  }
  // Battery 20% / 10% (once each per discharge)
  if (lastBat > 0 && !batCharging) {
    int pct = battPct(lastBat);
    if (pct <= 10 && battSaid != 10 && !isQuiet(now)) { playVoiceAlone(V_BATT10, 0.9f); battSaid = 10; }
    else if (pct <= 20 && pct > 10 && battSaid == 0 && !isQuiet(now)) { playVoiceAlone(V_BATT20, 0.9f); battSaid = 20; }
  } else if (batCharging || lastBat < 0) {
    battSaid = 0;
  }
  (void)firstTime;
}

// "No bike window today" at 09:00 - only when a ride day is coming up in the next
// days (all-winter "too cold all week" stays quiet)
void checkNoBikeToday(time_t now) {
  if (!wx.valid || !cfg.outside || !sBikeAnn || now < 1700000000 || localHour(now) != NO_BIKE_HOUR) return;
  long key = dayKeyOf(now);
  if (noBikeSaidDay == key) return;
  noBikeSaidDay = key;
  RideDay today = rideDay(wx, localMidnight(now, 0), 0);
  if (today.why == RW_OK || today.why == RW_NODATA) return;
  bool soon = false;
  for (int k = 1; k < 5; k++) if (rideDay(wx, localMidnight(now, k), 0).why == RW_OK) soon = true;
  if (soon && !isQuiet(now)) playVoiceAlone(V_NO_BIKE_TODAY, 0.9f);
}

// newBattery = take a fresh battery reading (updates only; page flips reuse the last one)
void drawScreen(time_t now, uint8_t fails, bool newBattery = true) {
  bool full = !USE_PARTIAL || wakesSinceFull >= FULL_REFRESH_EVERY;
  if (full) { display.setFullWindow(); wakesSinceFull = 0; }
  else      { display.setPartialWindow(0, 0, W, H); wakesSinceFull++; }
  if (newBattery) lastBat = batteryForScreen();
  display.firstPage();
  do { drawPage(now, fails, lastBat); } while (display.nextPage());
#if PLUGGED_IN
  display.powerOff();
#else
  display.hibernate();
#endif
}

void redraw() { drawScreen(time(nullptr), lastFails, false); }

void showAlertsPage(time_t now) {
  if (page == PG_ALERTS) return;
  page = PG_ALERTS;
  lastInteractMs = millis();
  drawScreen(now, lastFails, false);
}

// ------------------------------------------------------------- settings ---
void loadSettings() {
  sAlertSound = prefs.getBool("sAl", true);
  sBikeAnn    = prefs.getBool("sBk", true);
  sFortDrum   = prefs.getBool("sFd", false);   // public: off until turned on
  sForecast5  = prefs.getBool("sFc5", true);
  sVolume     = prefs.getUChar("sVol", 2);
  if (sVolume > 2) sVolume = 2;
}

void saveSettings() {
  prefs.putBool("sAl", sAlertSound);
  prefs.putBool("sBk", sBikeAnn);
  prefs.putBool("sFd", sFortDrum);
  prefs.putBool("sFc5", sForecast5);
  prefs.putUChar("sVol", sVolume);
}

// ------------------------------------------------------------ power off ----
// Hold PWR: "POWERED OFF" screen, then the board cuts its own battery power.
// On USB the power can't be cut, so it sleeps until PWR is pressed.
void powerOff(bool lowBatt) {
  time_t now = time(nullptr);
  if (!lowBatt && now > 1700000000 && !isQuiet(now)) playVoiceAlone(V_POWER_OFF, 0.9f);
  display.setFullWindow();
  display.firstPage();
  do { drawOffScreen(lowBatt); } while (display.nextPage());
  display.hibernate();
  wakesSinceFull = 255;
  while (digitalRead(BTN_PWR) == LOW) delay(20);   // let go of PWR first
  delay(200);
  digitalWrite(BAT_EN, LOW);           // on battery: power is gone right here
  delay(800);
  // still running = on USB: sleep until PWR is pressed
  offSleep = true;
  digitalWrite(EPD_PWR, HIGH);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)BTN_PWR, 0);
  rtc_gpio_pullup_en((gpio_num_t)BTN_PWR);
  rtc_gpio_pulldown_dis((gpio_num_t)BTN_PWR);
  esp_deep_sleep_start();
}

// ------------------------------------------------------------ buttons ------
// A small task watches both buttons every 10 ms, so presses are caught even
// while the board is busy with Wi-Fi or the screen. It sends finished events.
enum : uint8_t { EV_BOOT_1 = 1, EV_BOOT_2, EV_BOOT_HOLD, EV_PWR_TAP, EV_PWR_HOLD };
struct BtnMsg { uint8_t ev; uint8_t count; uint32_t t; };
QueueHandle_t btnQ = nullptr;

void btnTask(void*) {
  struct B { int pin; bool down; uint8_t same; uint32_t downAt; bool held; uint8_t taps; uint32_t lastUp; bool armed; uint32_t tapStart; };
  B b[2] = { { BTN_BOOT, false, 0, 0, false, 0, 0, true, 0 }, { BTN_PWR, false, 0, 0, false, 0, 0, true, 0 } };
  for (auto& x : b) {                  // a button already held at power-on (PWR!) waits for a release
    x.down = digitalRead(x.pin) == LOW;
    x.armed = !x.down;
  }
  for (;;) {
    uint32_t now = millis();
    for (int k = 0; k < 2; k++) {
      B& x = b[k];
      bool raw = digitalRead(x.pin) == LOW;
      if (raw != x.down) {
        if (++x.same >= 3) {           // 30 ms the same = real change
          x.same = 0;
          x.down = raw;
          if (x.down) { if (x.armed) { x.downAt = now; x.held = false; } }
          else if (!x.armed) x.armed = true;
          else if (!x.held) { if (!x.taps) x.tapStart = x.downAt; x.taps++; x.lastUp = now; }
        }
      } else x.same = 0;
      if (x.armed && x.down && !x.held && now - x.downAt >= 3000) {
        x.held = true; x.taps = 0;
        BtnMsg m = { (uint8_t)(k == 0 ? EV_BOOT_HOLD : EV_PWR_HOLD), 1, x.downAt };
        xQueueSend(btnQ, &m, 0);
      }
      if (!x.down && x.taps && now - x.lastUp > 350) {
        BtnMsg m;
        m.ev = k == 0 ? (x.taps >= 2 ? EV_BOOT_2 : EV_BOOT_1) : EV_PWR_TAP;
        m.count = x.taps; m.t = x.tapStart;      // when the first press started
        xQueueSend(btnQ, &m, 0);
        x.taps = 0;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void runUpdate(bool firstTime);        // below

void nextPage(uint8_t n) {
  while (n--) {
    if (page == PG_SETTINGS) {
      resetArmed = false;
      if (++setRow >= SET_ROWS) { setRow = 0; page = PG_MAIN; }
    } else {
      page++;
      if (page == PG_BIKE && !cfg.outside) page++;     // outside window turned off in setup
      if (page == PG_SETTINGS) setRow = 0;
    }
  }
}

void bootAction() {
  if (wx.alertKind == ALK_WARN && alarmHash && alarmPlays < 3) { silenceAlarm(); return; }  // silence first
  if (page == PG_BIKE && cfg.outside) { sBikeAnn = !sBikeAnn; saveSettings(); redraw(); return; }
  if (page == PG_SETTINGS) {
    switch (setRow) {
      case 0: sAlertSound = !sAlertSound; break;
      case 1: if (cfg.outside) sBikeAnn = !sBikeAnn; break;
      case 2: sFortDrum = !sFortDrum; break;
      case 3: sVolume = (sVolume + 1) % 3; break;
      case 4: sForecast5 = !sForecast5; break;
      case 5: runSetup(false); return;                    // restarts when done
      default:
        if (!resetArmed) { resetArmed = true; redraw(); return; }
        factoryReset();
        display.setFullWindow(); display.firstPage();
        do { display.fillScreen(PAPER); textC(70, "RESET DONE", F_B15); textC(100, "Starting setup...", F_B13); } while (display.nextPage());
        delay(1500);
        ESP.restart();
    }
    saveSettings();
    redraw();
    if (setRow == 3) playVoiceAlone(V_TEST, 0.9f);      // hear the new volume
    return;
  }
  silenceAlarm();
}

void processButtons() {
  BtnMsg m;
  while (btnQ && xQueueReceive(btnQ, &m, 0) == pdTRUE) {
    if ((int32_t)(m.t - swallowBtnUntil) < 0) continue;    // that press stopped a sound
    lastInteractMs = millis();
    switch (m.ev) {
      case EV_BOOT_HOLD:
        playClick();
        while (bootPressed()) delay(20);
        playAlarmTest();
        break;
      case EV_BOOT_1:   bootAction(); break;
      case EV_BOOT_2:   runUpdate(false); break;           // update now
      case EV_PWR_TAP:  nextPage(m.count); redraw(); break;
      case EV_PWR_HOLD: powerOff(false); break;
    }
  }
}

// ---------------------------------------------------- bike announcements ---
void checkBikeAnnounce(time_t now) {
  if (!wx.valid || now < 1700000000) return;
  RideDay r = rideDay(wx, localMidnight(now, 0), now);
  uint8_t v = bikeAnnounceDue(wx, r, now, bikeAnn);    // keeps its bookkeeping even when muted
  if (v == BA_NONE || !cfg.outside || !sBikeAnn || isQuiet(now)) return;
  playVoiceAlone(v, 0.9f);
}

void runUpdate(bool firstTime) {
  uint8_t fails = 0;
  if (connectWiFi()) {
    syncClock(firstTime);
    time_t now = time(nullptr);
    wx.lastWifiOk = now;
    if (!fetchWeather()) fails |= F_WX;
    if (!fetchAlerts(now)) fails |= F_NWS;
#if CHECK_FORT_DRUM
    if (sFortDrum && !fetchDrum()) fails |= F_FD;
#endif
    if (now - wx.kpFetched > 3 * 3600) fetchKp(now);   // every 3 hours is plenty
    if (now - wx.aqiFetched >= AIR_EVERY_MIN * 60 - 30) fetchAir(now);
    wifiOff();
  } else {
    fails |= F_WIFI;
    wifiOff();
  }
  time_t now = time(nullptr);
  lastFails = fails;
  drawScreen(now, fails);
  if (lastBat > 0 && lastBat < LOW_BATT_MV && !batCharging) powerOff(true);   // don't leave old weather on a dead board
  logUpdate(now, fails, lastBat);
  handleAlarms(now);
  if (!firstTime) { voiceEvents(now, fails, false); checkBikeAnnounce(now); }
  nextAt = nextUpdateTime(now);
  nextAtMs = millis() + UPDATE_MINUTES * 60000UL;
}

// ---------------------------------------------------------- setup/loop -----
// Battery mode only (PLUGGED_IN 0): short press = silence an alarm, hold 3 s = alarm test.
void checkBootButton() {
  if (!bootPressed()) return;
  uint32_t t0 = millis();
  while (bootPressed() && millis() - t0 < 3000) delay(20);
  if (bootPressed()) {
    while (bootPressed()) delay(20);   // wait for release, then play the test
    playAlarmTest();
  } else {
    silenceAlarm();
  }
}

// ============================================================ setup portal ==
// First start (or Settings > "Wi-Fi / town setup"): the board makes its own
// Wi-Fi called WeatherRecon-Setup. Any phone, tablet or laptop joins it, the
// setup page opens (192.168.4.1), and you type your Wi-Fi, town and the
// outside-window limits. No phone? A setup.txt file on the SD card does the
// same thing (see the User Guide).
static const char* const SHORT_FROM[] = { "SAINT ", "MOUNT ", "FORT ", "PORT ", "NORTH ", "SOUTH ", "EAST ", "WEST ",
                                          " STATION", " HEIGHTS", " SPRINGS", " CENTER", " JUNCTION", " BEACH" };
static const char* const SHORT_TO[]   = { "ST ", "MT ", "FT ", "PT ", "N ", "S ", "E ", "W ",
                                          " STA", " HTS", " SPGS", " CTR", " JCT", " BCH" };
static const char* const DROP_WORDS[] = { "CITY OF ", "TOWN OF ", "VILLAGE OF ", " TOWNSHIP", " VILLAGE", " CITY" };

// The town name for the top bar: biggest font that fits, then short forms, then cut with a dot.
const FontX& townHeader(const char* name, char* out, size_t n, int maxW) {
  static const FontX* const F[] = { &F_B24, &F_B15, &F_B13 };
  String s = name; s.toUpperCase();
  for (const char* d : DROP_WORDS) if (s.length() > 10) s.replace(d, "");
  s.trim();
  snprintf(out, n, "%s", s.c_str());
  for (const FontX* f : F) if (textW(out, *f) <= maxW) return *f;
  for (size_t i = 0; i < sizeof(SHORT_FROM) / sizeof(SHORT_FROM[0]); i++) s.replace(SHORT_FROM[i], SHORT_TO[i]);
  snprintf(out, n, "%s", s.c_str());
  if (textW(out, F_B13) <= maxW) return F_B13;
  size_t len = strlen(out);
  while (len > 2 && textW(out, F_B13) > maxW) { out[--len] = 0; out[len - 1] = '.'; }
  return F_B13;
}

// Top of the main page: the town, centered in the 26 px band
void townBar() {
  char hdr[48];
  const FontX& f = townHeader(cfg.town[0] ? cfg.town : "WEATHER RECON", hdr, sizeof hdr, W - 6);
  textC(f.px >= 24 ? 0 : (f.px >= 15 ? 4 : 6), hdr, f);
}

// ---- saved settings (NVS "wrcfg")
void cfgDefaultsOutside(Cfg& c, uint8_t act) {
  c.act = act > ACT_ANY ? ACT_WALK : act;
  c.tMin = ACT_TMIN[c.act]; c.tMax = ACT_TMAX[c.act]; c.gustMax = ACT_GUST[c.act];
  c.popMax = 60; c.minHours = c.act == ACT_BIKE ? 2 : 1;
}

void loadCfg() {
  Preferences p; p.begin("wrcfg", true);
  memset(&cfg, 0, sizeof cfg);
  cfg.ok = p.getBool("ok", false);
  p.getString("ssid", cfg.ssid, sizeof cfg.ssid);
  p.getString("pass", cfg.pass, sizeof cfg.pass);
  p.getString("town", cfg.town, sizeof cfg.town);
  p.getString("state", cfg.state, sizeof cfg.state);
  p.getString("cc", cfg.cc, sizeof cfg.cc);
  p.getString("tz", cfg.tz, sizeof cfg.tz);
  p.getString("tzn", cfg.tzName, sizeof cfg.tzName);
  cfg.lat = p.getFloat("lat", 0); cfg.lon = p.getFloat("lon", 0);
  cfg.outside = p.getBool("out", false);
  cfgDefaultsOutside(cfg, p.getUChar("act", ACT_WALK));
  cfg.tMin = p.getChar("tmin", cfg.tMin); cfg.tMax = p.getChar("tmax", cfg.tMax);
  cfg.gustMax = p.getUChar("gust", cfg.gustMax); cfg.popMax = p.getUChar("pop", cfg.popMax);
  cfg.minHours = p.getUChar("hrs", cfg.minHours);
  p.end();
  if (!cfg.tz[0]) strcpy(cfg.tz, "UTC0");
  if (cfg.minHours < 1) cfg.minHours = 1;
}

void saveCfg() {
  Preferences p; p.begin("wrcfg", false);
  p.putBool("ok", cfg.ok);
  p.putString("ssid", cfg.ssid); p.putString("pass", cfg.pass);
  p.putString("town", cfg.town); p.putString("state", cfg.state); p.putString("cc", cfg.cc);
  p.putString("tz", cfg.tz); p.putString("tzn", cfg.tzName);
  p.putFloat("lat", cfg.lat); p.putFloat("lon", cfg.lon);
  p.putBool("out", cfg.outside); p.putUChar("act", cfg.act);
  p.putChar("tmin", cfg.tMin); p.putChar("tmax", cfg.tMax);
  p.putUChar("gust", cfg.gustMax); p.putUChar("pop", cfg.popMax); p.putUChar("hrs", cfg.minHours);
  p.end();
}

// Settings > Reset to default: forget Wi-Fi, town, limits and all settings
void factoryReset() {
  Preferences p;
  p.begin("wrcfg", false); p.clear(); p.end();
  prefs.clear();
}

void urlEncTo(const char* s, char* out, size_t n) {
  static const char* hex = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < n; s++) {
    uint8_t c = (uint8_t)*s;
    if (isalnum(c) || c == '-' || c == '.' || c == '_') out[o++] = (char)c;
    else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
  }
  out[o] = 0;
}

void buildUrls() {
  char tzq[64]; urlEncTo(cfg.tzName[0] ? cfg.tzName : "auto", tzq, sizeof tzq);
  snprintf(urlWeather, sizeof urlWeather,
    "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
    "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,"
    "wind_direction_10m,wind_gusts_10m,is_day"
    "&minutely_15=precipitation,snowfall"
    "&hourly=temperature_2m,precipitation,snowfall,precipitation_probability,wind_gusts_10m,cloud_cover,uv_index,wind_speed_10m"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,"
    "snowfall_sum,wind_speed_10m_max,sunrise,sunset,precipitation_sum,wind_gusts_10m_max,uv_index_max"
    "&temperature_unit=fahrenheit&wind_speed_unit=mph"
    "&timezone=%s&timeformat=unixtime"
    "&past_days=1&forecast_days=6&forecast_minutely_15=28&past_minutely_15=1", cfg.lat, cfg.lon, tzq);
  snprintf(urlAir, sizeof urlAir,
    "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.4f&longitude=%.4f"
    "&current=us_aqi&hourly=us_aqi&timezone=%s&timeformat=unixtime&forecast_days=1", cfg.lat, cfg.lon, tzq);
  if (!strcmp(cfg.cc, "US") || !strcmp(cfg.cc, "PR") || !strcmp(cfg.cc, "GU") || !strcmp(cfg.cc, "VI"))
    snprintf(urlAlerts, sizeof urlAlerts, "https://api.weather.gov/alerts/active?point=%.4f,%.4f", cfg.lat, cfg.lon);
  else urlAlerts[0] = 0;               // NWS only covers the US
}

// ---- time zone: Open-Meteo gives the zone name (America/Chicago); the clock needs
// the rule string (CST6CDT,...). Zones not in the list use the fixed offset (no DST).
void tzFromName(const char* name, long offsetSec, char* out, size_t n) {
  static const struct { const char* pre; const char* posix; } Z[] = {
    { "America/Indiana/Knox", "CST6CDT,M3.2.0,M11.1.0" }, { "America/Indiana/Tell_City", "CST6CDT,M3.2.0,M11.1.0" },
    { "America/New_York", "EST5EDT,M3.2.0,M11.1.0" }, { "America/Detroit", "EST5EDT,M3.2.0,M11.1.0" },
    { "America/Indiana/", "EST5EDT,M3.2.0,M11.1.0" }, { "America/Kentucky/", "EST5EDT,M3.2.0,M11.1.0" },
    { "America/Toronto", "EST5EDT,M3.2.0,M11.1.0" }, { "America/Chicago", "CST6CDT,M3.2.0,M11.1.0" },
    { "America/Menominee", "CST6CDT,M3.2.0,M11.1.0" }, { "America/North_Dakota/", "CST6CDT,M3.2.0,M11.1.0" },
    { "America/Winnipeg", "CST6CDT,M3.2.0,M11.1.0" }, { "America/Denver", "MST7MDT,M3.2.0,M11.1.0" },
    { "America/Boise", "MST7MDT,M3.2.0,M11.1.0" }, { "America/Edmonton", "MST7MDT,M3.2.0,M11.1.0" },
    { "America/Phoenix", "MST7" }, { "America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0" },
    { "America/Vancouver", "PST8PDT,M3.2.0,M11.1.0" }, { "America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0" },
    { "America/Juneau", "AKST9AKDT,M3.2.0,M11.1.0" }, { "America/Sitka", "AKST9AKDT,M3.2.0,M11.1.0" },
    { "America/Nome", "AKST9AKDT,M3.2.0,M11.1.0" }, { "America/Yakutat", "AKST9AKDT,M3.2.0,M11.1.0" },
    { "America/Metlakatla", "AKST9AKDT,M3.2.0,M11.1.0" }, { "America/Adak", "HST10HDT,M3.2.0,M11.1.0" },
    { "Pacific/Honolulu", "HST10" }, { "America/Puerto_Rico", "AST4" }, { "America/St_Thomas", "AST4" },
    { "Pacific/Guam", "ChST-10" }, { "America/Halifax", "AST4ADT,M3.2.0,M11.1.0" },
    { "America/St_Johns", "NST3:30NDT,M3.2.0,M11.1.0" }, { "America/Regina", "CST6" },
    { "Europe/London", "GMT0BST,M3.5.0/1,M10.5.0" }, { "Europe/Dublin", "IST-1GMT0,M10.5.0,M3.5.0/1" },
    { "Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0" },
    { "Europe/Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4" }, { "Europe/Athens", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Europe/Bucharest", "EET-2EEST,M3.5.0/3,M10.5.0/4" }, { "Europe/Kyiv", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Europe/Kiev", "EET-2EEST,M3.5.0/3,M10.5.0/4" }, { "Europe/Sofia", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Europe/Riga", "EET-2EEST,M3.5.0/3,M10.5.0/4" }, { "Europe/Vilnius", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Europe/Tallinn", "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Europe/", "CET-1CEST,M3.5.0,M10.5.0/3" },   // the rest of the EU zones
    { "Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3" }, { "Australia/Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3" },
    { "Australia/Brisbane", "AEST-10" }, { "Australia/Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3" },
    { "Australia/Perth", "AWST-8" }, { "Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3" },
  };
  // Europe/ catch-all must not swallow the non-EU ones
  bool euNoDst = !strncmp(name, "Europe/Moscow", 13) || !strncmp(name, "Europe/Istanbul", 15) || !strncmp(name, "Europe/Minsk", 12);
  if (!euNoDst)
    for (auto& z : Z) if (!strncmp(name, z.pre, strlen(z.pre))) { snprintf(out, n, "%s", z.posix); return; }
  long m = offsetSec / 60;             // fixed offset: POSIX sign is backwards (UTC+2 = "<+02>-2")
  long a = labs(m);
  if (a % 60) snprintf(out, n, "<%c%02ld%02ld>%c%ld:%02ld", m >= 0 ? '+' : '-', a / 60, a % 60, m >= 0 ? '-' : '+', a / 60, a % 60);
  else        snprintf(out, n, "<%c%02ld>%c%ld", m >= 0 ? '+' : '-', a / 60, m >= 0 ? '-' : '+', a / 60);
}

// ---- portal state
WebServer* setupWeb = nullptr;
DNSServer* setupDns = nullptr;
SetupStage sStage = SS_FORM;
Cfg draft;                             // what the form typed, saved only after "Is this right?"
String sTown, sMsg;
Place places[5];
int nPlaces = 0, pickIdx = 0;
bool portalUp = false;

void portalPump() { if (portalUp) { setupDns->processNextRequest(); setupWeb->handleClient(); } }

void setupShow(void (*draw)()) {
  display.setFullWindow();
  display.firstPage();
  do { display.fillScreen(PAPER); draw(); } while (display.nextPage());
}

void setupTitle(const char* t) {
  display.fillRect(0, 0, W, 20, INK);
  textC(2, t, textW(t, F_B15) <= W - 6 ? F_B15 : F_B13, PAPER);
}

void drawQR(const uint8_t* rows, int n, int bpr, int x, int y, int px) {
  for (int r = 0; r < n; r++)
    for (int c = 0; c < n; c++)
      if (pgm_read_byte(rows + r * bpr + c / 8) & (0x80 >> (c % 8))) display.fillRect(x + c * px, y + r * px, px, px, INK);
}

void drawSetupQR() {
  setupTitle("WEATHER SETUP");
  textAt(8, 23, "1 JOIN WI-FI", F_B11);
  textAt(114, 23, "2 OPEN PAGE", F_B11);
  drawQR(&QR_WIFI[0][0], QR_WIFI_N, sizeof(QR_WIFI[0]), 8, 38, 3);
  drawQR(&QR_PAGE[0][0], QR_PAGE_N, sizeof(QR_PAGE[0]), 114, 44, 3);
  textAt(4, 131, "Wi-Fi: " SETUP_AP_NAME, F_B11);
  textAt(4, 146, "Page:  192.168.4.1", F_B11);
  textAt(4, 163, "Then type your Wi-Fi + town.", F_R11);
  display.drawFastHLine(0, 183, W, INK);
  textAt(4, 186, cfg.ok ? "Hold BOOT 5 s = cancel" : "Phone, tablet or laptop", F_R11);
}

String sLine1, sLine2;
void drawSetupMsg() {
  setupTitle("WEATHER SETUP");
  const FontX* const L[] = { &F_B15, &F_B13, &F_B11 };
  textC(70, sLine1.c_str(), fitIn(sLine1.c_str(), W - 8, L, 3));
  textC(100, sLine2.c_str(), fitIn(sLine2.c_str(), W - 8, L + 1, 2));
}
void setupMsg(const String& a, const String& b) { sLine1 = a; sLine2 = b; setupShow(drawSetupMsg); }

void drawSetupConfirm() {
  setupTitle("IS THIS RIGHT?");
  const Place& p = places[pickIdx];
  char hdr[48];
  textC(36, hdr, townHeader(p.name, hdr, sizeof hdr, W - 8));
  const FontX* const L[] = { &F_B15, &F_B13, &F_B11 };
  textC(72, p.state, fitIn(p.state, W - 8, L, 3));
  textC(94, p.country, fitIn(p.country, W - 8, L + 1, 2));
  char buf[24]; snprintf(buf, sizeof buf, "%d of %d", pickIdx + 1, nPlaces);
  textC(118, buf, F_R11);
  display.fillRect(0, 140, W, 20, INK);
  textC(143, "BOOT = YES", F_B13, PAPER);
  textC(164, nPlaces > 1 ? "PWR = NEXT MATCH" : "PWR = START OVER", F_B13);
}

String htmlEsc(const String& s) {
  String o; o.reserve(s.length() + 8);
  for (char c : s) { if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;"; else o += c; }
  return o;
}

void handleSetupRoot() {
  String nets;
  int n = WiFi.scanComplete();
  for (int i = 0; i < n && i < 12; i++) {
    String s = WiFi.SSID(i);
    if (!s.length() || s == SETUP_AP_NAME || nets.indexOf(">" + htmlEsc(s) + "<") >= 0) continue;
    nets += "<button type=button class=net onclick=\"document.getElementById('s').value=this.innerText\">" + htmlEsc(s) + "</button>";
  }
  if (n == WIFI_SCAN_FAILED || n == -2) WiFi.scanNetworks(true);
  const Cfg& c = cfg.ok ? cfg : draft;
  String town = c.town; if (c.state[0]) { town += " "; town += c.state; }
  String page;
  page.reserve(5200);
  page += F("<!doctype html><html><head><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Weather setup</title><style>body{font-family:sans-serif;margin:16px;background:#f4f3ee;color:#111;max-width:520px}"
    "h1{font-size:22px;margin:0 0 8px}h2{font-size:19px;margin:22px 0 0;border-top:2px solid #111;padding-top:12px}"
    "label{display:block;font-weight:bold;margin:14px 0 4px}"
    "input,select{width:100%;font-size:20px;padding:10px;box-sizing:border-box;border:2px solid #111;border-radius:6px;background:#fff}"
    ".row{display:flex;gap:10px}.row>div{flex:1}"
    ".net{font-size:17px;padding:10px 12px;margin:4px 4px 0 0;border:2px solid #111;border-radius:6px;background:#fff}"
    ".act{font-size:19px;padding:14px 16px}.on{background:#111;color:#fff}"
    ".chk{display:flex;align-items:center;gap:10px;font-weight:bold;margin-top:12px}.chk input{width:28px;height:28px}"
    ".go{width:100%;font-size:22px;padding:14px;margin-top:22px;background:#111;color:#fff;border:0;border-radius:8px}"
    ".msg{background:#111;color:#fff;padding:10px;border-radius:6px;margin:8px 0}small{color:#555}</style></head><body>"
    "<h1>Weather Recon setup</h1>");
  if (sMsg.length()) page += "<div class=msg>" + htmlEsc(sMsg) + "</div>";
  page += F("<form method=post action=/save><label>Your Wi-Fi (tap one or type it)</label>");
  page += nets.length() ? nets : String(F("<small>Looking for networks... reload in a few seconds.</small>"));
  page += "<input id=s name=s required autocomplete=off placeholder='Wi-Fi name' value=\"" + htmlEsc(c.ssid) + "\">";
  page += F("<label>Wi-Fi password</label><input name=p type=password placeholder='");
  page += cfg.ok ? F("blank = keep the saved one") : F("blank if none");
  page += "'><label>Your town or ZIP</label><input name=t required placeholder='Springfield IL  or  62701' value=\"" + htmlEsc(town) + "\">";
  page += F("<small>Add the state for towns with the same name (Springfield IL). Outside the US: town name only.</small>"
            "<h2>Outside window</h2><small>Tells you the hours that are good to get outside: not raining, "
            "not too cold, hot or gusty, and daylight.</small>"
            "<label class=chk><input type=checkbox name=o value=1");
  if (c.outside) page += F(" checked");
  page += F(">Show the outside window</label><label>What do you do outside? (tap one)</label>");
  page += "<input type=hidden name=a id=a value=" + String(c.act) + ">";     // big buttons, no dropdown (phones)
  for (int i = 0; i <= ACT_ANY; i++) {
    page += "<button type=button class=\"net act" + String(c.act == i ? " on" : "") + "\" id=b" + String(i) +
            " onclick=pick(" + String(i) + ")>" + ACT_NAME[i] + "</button>";
  }
  page += "<div class=row><div><label>Coldest &deg;F</label><input name=lo id=lo type=number min=-40 max=100 value=" + String(c.tMin) +
          "></div><div><label>Hottest &deg;F</label><input name=hi id=hi type=number min=0 max=120 value=" + String(c.tMax) + "></div></div>";
  page += "<div class=row><div><label>Gusts under (mph)</label><input name=g id=g type=number min=5 max=80 value=" + String(c.gustMax) +
          "></div><div><label>Rain chance under %</label><input name=r id=r type=number min=10 max=100 value=" + String(c.popMax) + "></div></div>";
  page += "<label>Window has to last at least (hours)</label><input name=h id=h type=number min=1 max=8 value=" + String(c.minHours) + ">";
  page += F("<small>Picking an activity fills in its usual limits. Change any box you want.</small>"
            "<button class=go>Save to board</button></form>"
            "<p><small>2.4 GHz Wi-Fi only. The board can't use 5 GHz.</small></p><script>"
            "var D=[[55,80,25,60,2],[40,85,30,60,1],[45,75,25,60,1],[45,85,30,60,1]];"
            "function pick(n){document.getElementById('a').value=n;for(var i=0;i<4;i++)document.getElementById('b'+i).className='net act'+(i==n?' on':'');"
            "var d=D[n];['lo','hi','g','r','h'].forEach(function(k,i){document.getElementById(k).value=d[i];});}"
            "</script></body></html>");
  setupWeb->send(200, "text/html", page);
}

int argInt(const char* k, int dflt, int lo, int hi) {
  if (!setupWeb->hasArg(k) || !setupWeb->arg(k).length()) return dflt;
  int v = setupWeb->arg(k).toInt();
  return v < lo ? lo : (v > hi ? hi : v);
}

void handleSetupSave() {
  String s = setupWeb->arg("s"), p = setupWeb->arg("p");
  s.trim();
  draft = cfg;
  snprintf(draft.ssid, sizeof draft.ssid, "%s", s.c_str());
  if (p.length() || !cfg.ok || strcmp(cfg.ssid, draft.ssid)) snprintf(draft.pass, sizeof draft.pass, "%s", p.c_str());
  sTown = setupWeb->arg("t"); sTown.trim();
  draft.outside = setupWeb->hasArg("o");
  draft.act = (uint8_t)argInt("a", ACT_WALK, 0, ACT_ANY);
  draft.tMin = (int8_t)argInt("lo", ACT_TMIN[draft.act], -40, 100);
  draft.tMax = (int8_t)argInt("hi", ACT_TMAX[draft.act], 0, 120);
  if (draft.tMax <= draft.tMin) draft.tMax = draft.tMin + 10;
  draft.gustMax = (uint8_t)argInt("g", ACT_GUST[draft.act], 5, 80);
  draft.popMax = (uint8_t)argInt("r", 60, 10, 100);
  draft.minHours = (uint8_t)argInt("h", 1, 1, 8);
  setupWeb->send(200, "text/html",
    F("<!doctype html><html><head><meta name=viewport content='width=device-width,initial-scale=1'></head>"
      "<body style='font-family:sans-serif;margin:16px;font-size:20px;background:#f4f3ee'>"
      "<h2>Saved. Look at the board.</h2><p>It joins your Wi-Fi and finds your town (about 20 seconds).</p>"
      "<p>Board asks <b>Is this right?</b><br>BOOT = yes, PWR = next match.</p>"
      "<p>If it can't join, this page comes back with a message. Reload it in a minute.</p></body></html>"));
  sStage = SS_CONNECT;
}

void handleSetupRedirect() {
  setupWeb->sendHeader("Location", "http://192.168.4.1/", true);
  setupWeb->send(302, "text/plain", "");
}

void startPortal() {
  if (!setupWeb) { setupWeb = new WebServer(80); setupDns = new DNSServer(); }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_AP_NAME);
  delay(200);
  setupDns->start(53, "*", WiFi.softAPIP());
  setupWeb->on("/", HTTP_GET, handleSetupRoot);
  setupWeb->on("/save", HTTP_POST, handleSetupSave);
  setupWeb->onNotFound(handleSetupRedirect);
  setupWeb->begin();
  WiFi.scanNetworks(true);
  portalUp = true;
}

void stopPortal() {
  if (!portalUp) return;
  setupWeb->stop(); setupDns->stop();
  WiFi.softAPdisconnect(true);
  portalUp = false;
}

bool getJsonUrl(const String& url, JsonDocument& doc) {
  WiFiClientSecure sec; WiFiClient plain;
  HTTPClient http;
  http.setTimeout(10000);
  sec.setInsecure();
  bool ok = url.startsWith("https") ? http.begin(sec, url.c_str()) : http.begin(plain, url.c_str());
  if (!ok) return false;
  http.setUserAgent("WeatherRecon/1.0 (ESP32 e-paper)");
  int code = http.GET();
  if (code != 200) { http.end(); return false; }
  DeserializationError e = deserializeJson(doc, http.getString());
  http.end();
  return !e;
}

static const char* const ST_AB[] = { "AL","AK","AZ","AR","CA","CO","CT","DE","FL","GA","HI","ID","IL","IN","IA","KS","KY","LA","ME","MD",
  "MA","MI","MN","MS","MO","MT","NE","NV","NH","NJ","NM","NY","NC","ND","OH","OK","OR","PA","RI","SC","SD","TN","TX","UT","VT","VA","WA","WV","WI","WY","DC","PR" };
static const char* const ST_NAME[] = { "Alabama","Alaska","Arizona","Arkansas","California","Colorado","Connecticut","Delaware","Florida","Georgia",
  "Hawaii","Idaho","Illinois","Indiana","Iowa","Kansas","Kentucky","Louisiana","Maine","Maryland","Massachusetts","Michigan","Minnesota",
  "Mississippi","Missouri","Montana","Nebraska","Nevada","New Hampshire","New Jersey","New Mexico","New York","North Carolina","North Dakota",
  "Ohio","Oklahoma","Oregon","Pennsylvania","Rhode Island","South Carolina","South Dakota","Tennessee","Texas","Utah","Vermont","Virginia",
  "Washington","West Virginia","Wisconsin","Wyoming","District of Columbia","Puerto Rico" };

// "62701" -> US ZIP lookup; "Springfield IL" / "Springfield, Illinois" -> name search, the state sorts first
void findTown(const String& in) {
  nPlaces = 0; pickIdx = 0;
  String t = in; t.trim();
  bool zip = t.length() == 5;
  for (char c : t) if (!isdigit((uint8_t)c)) zip = false;
  JsonDocument doc;
  if (zip) {
    if (!getJsonUrl("http://api.zippopotam.us/us/" + t, doc)) return;
    JsonArray pl = doc["places"];
    for (JsonObject p : pl) {
      if (nPlaces >= 5) break;
      Place& q = places[nPlaces++];
      snprintf(q.name, sizeof q.name, "%s", (const char*)(p["place name"] | "?"));
      snprintf(q.state, sizeof q.state, "%s", (const char*)(p["state"] | ""));
      snprintf(q.country, sizeof q.country, "United States");
      snprintf(q.cc, sizeof q.cc, "US");
      q.lat = String((const char*)(p["latitude"] | "0")).toFloat();
      q.lon = String((const char*)(p["longitude"] | "0")).toFloat();
    }
    return;
  }
  String name = t, want = "";
  t.replace(",", " ");
  t.trim();
  String tu = t; tu.toUpperCase();
  const int NS = (int)(sizeof(ST_AB) / sizeof(ST_AB[0]));
  int best = -1, bestLen = 0;                          // longest full name wins (West Virginia, not Virginia)
  for (int i = 0; i < NS; i++) {
    String full = String(" ") + ST_NAME[i]; full.toUpperCase();
    if (tu.endsWith(full) && (int)full.length() > bestLen) { best = i; bestLen = full.length(); }
  }
  if (best < 0)
    for (int i = 0; i < NS; i++)
      if (tu.endsWith(String(" ") + ST_AB[i])) { best = i; bestLen = 3; break; }
  if (best >= 0) { name = t.substring(0, t.length() - bestLen); want = ST_NAME[best]; }
  name.trim();
  char enc[100]; urlEncTo(name.c_str(), enc, sizeof enc);
  if (!getJsonUrl(String("https://geocoding-api.open-meteo.com/v1/search?count=10&language=en&format=json&name=") + enc, doc)) return;
  JsonArray res = doc["results"];
  for (int pass = 0; pass < 3 && nPlaces < 5; pass++) {    // wanted state, rest of US, everywhere else
    for (JsonObject r : res) {
      if (nPlaces >= 5) break;
      String st = r["admin1"] | "", cc = r["country_code"] | "";
      bool inState = want.length() && st.equalsIgnoreCase(want);
      bool us = cc == "US";
      if ((pass == 0 && !inState) || (pass == 1 && (inState || !us)) || (pass == 2 && us)) continue;
      if (pass == 0 && !want.length()) continue;
      Place& q = places[nPlaces++];
      snprintf(q.name, sizeof q.name, "%s", (const char*)(r["name"] | "?"));
      snprintf(q.state, sizeof q.state, "%s", st.c_str());
      snprintf(q.country, sizeof q.country, "%s", (const char*)(r["country"] | ""));
      snprintf(q.cc, sizeof q.cc, "%s", cc.c_str());
      q.lat = r["latitude"] | 0.0f; q.lon = r["longitude"] | 0.0f;
    }
  }
}

// Ask Open-Meteo for the picked town's time zone
bool lookupTz(Cfg& c) {
  JsonDocument doc;
  char url[200];
  snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m&timezone=auto", c.lat, c.lon);
  if (!getJsonUrl(url, doc)) return false;
  snprintf(c.tzName, sizeof c.tzName, "%s", (const char*)(doc["timezone"] | "UTC"));
  tzFromName(c.tzName, doc["utc_offset_seconds"] | 0L, c.tz, sizeof c.tz);
  return true;
}

bool joinFor(const char* ssid, const char* pass, uint32_t ms) {
  WiFi.begin(ssid, pass[0] ? pass : nullptr);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < ms) { delay(200); portalPump(); }
  return WiFi.status() == WL_CONNECTED;
}

bool pinDown(int pin) { return digitalRead(pin) == LOW; }
uint8_t readBtn(int pin) {             // 0 nothing, 1 short press, 2 held 5 s
  if (!pinDown(pin)) return 0;
  uint32_t t0 = millis();
  while (pinDown(pin)) {
    if (millis() - t0 > 5000) return 2;
    delay(10);
    portalPump();
  }
  return millis() - t0 > 40 ? 1 : 0;
}

// ---- setup.txt on the SD card (no phone needed)
//   wifi=MyHouse
//   password=hunter22
//   town=Springfield IL
//   outside=on
//   activity=walk        (bike, walk, run or any - fills in its usual limits)
//   coldest=40   hottest=85   gusts=30   rain=60   hours=1   (each on its own line, all optional)
bool readSetupTxt() {
  if (sdState != 1 || !SD_MMC.exists("/setup.txt")) return false;
  File f = SD_MMC.open("/setup.txt", FILE_READ);
  if (!f) return false;
  draft = cfg;
  cfgDefaultsOutside(draft, cfg.ok ? cfg.act : ACT_WALK);
  bool gotWifi = false, gotTown = false, gotPass = false, actSet = false;
  int lo = -999, hi = -999, g = -1, r = -1, h = -1;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    int eq = line.indexOf('=');
    if (eq < 1) continue;
    String k = line.substring(0, eq), v = line.substring(eq + 1);
    k.trim(); k.toLowerCase(); v.trim();
    if (k == "wifi") { snprintf(draft.ssid, sizeof draft.ssid, "%s", v.c_str()); gotWifi = v.length() > 0; }
    else if (k == "password") { snprintf(draft.pass, sizeof draft.pass, "%s", v.c_str()); gotPass = true; }
    else if (k == "town") { sTown = v; gotTown = v.length() > 0; }
    else if (k == "outside") { v.toLowerCase(); draft.outside = v == "on" || v == "yes" || v == "1"; }
    else if (k == "activity") {
      v.toLowerCase();
      uint8_t a = v.startsWith("bike") ? ACT_BIKE : v.startsWith("run") ? ACT_RUN : v.startsWith("any") ? ACT_ANY : ACT_WALK;
      cfgDefaultsOutside(draft, a); actSet = true;
    }
    else if (k == "coldest") lo = v.toInt();
    else if (k == "hottest") hi = v.toInt();
    else if (k == "gusts") g = v.toInt();
    else if (k == "rain") r = v.toInt();
    else if (k == "hours") h = v.toInt();
  }
  f.close();
  (void)actSet;
  if (!gotPass && strcmp(draft.ssid, cfg.ssid)) draft.pass[0] = 0;
  if (lo > -999) draft.tMin = (int8_t)constrain(lo, -40, 100);
  if (hi > -999) draft.tMax = (int8_t)constrain(hi, 0, 120);
  if (draft.tMax <= draft.tMin) draft.tMax = draft.tMin + 10;
  if (g > 0) draft.gustMax = (uint8_t)constrain(g, 5, 80);
  if (r > 0) draft.popMax = (uint8_t)constrain(r, 10, 100);
  if (h > 0) draft.minHours = (uint8_t)constrain(h, 1, 8);
  // used: rename it so it doesn't run again, and leave the password out of the copy
  File in = SD_MMC.open("/setup.txt", FILE_READ);
  File out = SD_MMC.open("/setup_used.txt", FILE_WRITE);
  if (in && out) {
    while (in.available()) {
      String line = in.readStringUntil('\n');
      String t = line; t.trim(); t.toLowerCase();
      if (t.startsWith("password")) line = "password=(removed after setup)";
      out.println(line);
    }
  }
  if (in) in.close();
  if (out) out.close();
  SD_MMC.remove("/setup.txt");
  if (!gotWifi && cfg.ok) snprintf(draft.ssid, sizeof draft.ssid, "%s", cfg.ssid);
  if (!gotTown && cfg.ok) { sTown = cfg.town; if (cfg.state[0]) { sTown += " "; sTown += cfg.state; } }
  return draft.ssid[0] && sTown.length();
}

// Runs the whole setup. Only comes back to restart the board.
void runSetup(bool fromCard) {
  sMsg = ""; sStage = fromCard ? SS_CONNECT : SS_FORM;
  if (!fromCard) { draft = cfg; if (!cfg.ok) cfgDefaultsOutside(draft, ACT_WALK); }
  if (!fromCard) {
    startPortal();
    setupShow(drawSetupQR);
    playVoiceAlone(V_SETUP, 0.9f);     // "Setup mode. Scan the code..."
  }
  for (;;) {
    portalPump();
    uint8_t b = readBtn(BTN_BOOT);
    if (b == 2) {                      // hold BOOT 5 s
      if (cfg.ok) { setupMsg("Setup cancelled", "Restarting..."); delay(1500); ESP.restart(); }
      draft = cfg; cfgDefaultsOutside(draft, ACT_WALK); sMsg = "";
      sStage = SS_FORM; startPortal(); setupShow(drawSetupQR);
      continue;
    }
    switch (sStage) {
      case SS_FORM: delay(10); break;

      case SS_CONNECT:
        setupMsg("Joining Wi-Fi...", draft.ssid);
        if (!portalUp) WiFi.mode(WIFI_STA);
        if (!joinFor(draft.ssid, draft.pass, 20000)) {
          sMsg = String("Couldn't join \"") + draft.ssid + "\". Check the name and password (2.4 GHz only).";
          setupMsg("Wi-Fi not found", fromCard ? "Use the setup page" : "Look at your screen");
          playVoiceAlone(V_WIFI_LOST, 0.9f);
          delay(4000);
          WiFi.disconnect(false);
          fromCard = false;
          if (!portalUp) startPortal();
          sStage = SS_FORM; setupShow(drawSetupQR);
          break;
        }
        setupMsg("Finding your town...", sTown);
        findTown(sTown);
        if (nPlaces == 0) {
          sMsg = "Couldn't find \"" + sTown + "\". Try the ZIP, or add the state (Springfield IL).";
          setupMsg("Town not found", fromCard ? "Use the setup page" : "Look at your screen");
          delay(4000);
          fromCard = false;
          if (!portalUp) startPortal();
          sStage = SS_FORM; setupShow(drawSetupQR);
          break;
        }
        sStage = SS_CONFIRM;
        setupShow(drawSetupConfirm);
        break;

      case SS_CONFIRM:
        if (b == 1) {                  // BOOT = yes
          const Place& p = places[pickIdx];
          snprintf(draft.town, sizeof draft.town, "%s", p.name);
          snprintf(draft.state, sizeof draft.state, "%s", p.state);
          snprintf(draft.cc, sizeof draft.cc, "%s", p.cc);
          draft.lat = p.lat; draft.lon = p.lon;
          setupMsg("Saving...", p.name);
          if (!lookupTz(draft)) { draft.tzName[0] = 0; tzFromName("", 0, draft.tz, sizeof draft.tz); }
          draft.ok = true;
          cfg = draft;
          saveCfg();
          stopPortal();
          playVoiceAlone(V_WIFI_OK, 0.9f);
          setupMsg("SETUP DONE", "Getting your weather...");
          delay(1200);
          ESP.restart();
        }
        if (readBtn(BTN_PWR) == 1) {   // PWR = next match / start over
          if (nPlaces > 1) { pickIdx = (pickIdx + 1) % nPlaces; setupShow(drawSetupConfirm); }
          else { sMsg = "Type the town again (or the ZIP)."; if (!portalUp) startPortal(); sStage = SS_FORM; setupShow(drawSetupQR); }
        }
        delay(10);
        break;
    }
  }
}

void setup() {
  powerPinsAwake();
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && !ARDUINO_USB_MODE
  Serial.setTxTimeoutMs(0);            // don't stall if no computer is listening
#elif ARDUINO_USB_CDC_ON_BOOT
  HWCDCSerial.setTxTimeoutMs(0);
#endif
  loadCfg();
  buildUrls();
  setenv("TZ", cfg.tz, 1);
  tzset();
  prefs.begin("wrx", false);
  loadSettings();

  esp_sleep_wakeup_cause_t why = esp_sleep_get_wakeup_cause();
  bool wasOff = offSleep;              // woken by PWR after "power off" on USB = a fresh start
  offSleep = false;
  rtc_gpio_deinit((gpio_num_t)BTN_PWR);
  pinMode(BTN_PWR, INPUT_PULLUP);
  bool fromSleep = !wasOff && (why == ESP_SLEEP_WAKEUP_TIMER || why == ESP_SLEEP_WAKEUP_EXT0);
  if (!fromSleep || wx.magic != WX_MAGIC) {
    memset(&wx, 0, sizeof(wx));
    wakesSinceFull = 255;              // first weather picture = full refresh
    alarmHash = 0; alarmPlays = 0;
  }
  if (wx.magic != WX_MAGIC || !fromSleep) { wx.aqiNow = -1; wx.aqiMax = -1; }
  if (fromSleep && why == ESP_SLEEP_WAKEUP_EXT0) checkBootButton();   // BOOT pressed while asleep

  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  display.init(0, !fromSleep, 20, false);   // after sleep the panel still holds the last picture
  display.setRotation(SCREEN_ROTATION);
  display.setTextWrap(false);
  sdMount();
  if (!fromSleep) {
    pinMode(BTN_BOOT, INPUT_PULLUP);
    if (readSetupTxt()) runSetup(true);       // setup.txt on the SD card (no phone needed)
    if (!cfg.ok) runSetup(false);             // first start: setup page + QR codes
    drawSplash();
  }

#if PLUGGED_IN
  btnQ = xQueueCreate(16, sizeof(BtnMsg));
  xTaskCreatePinnedToCore(btnTask, "buttons", 3072, nullptr, 2, nullptr, 0);
#endif

  runUpdate(!fromSleep);
  if (!(lastFails & (F_WIFI | F_FD))) drumHash = fnv1a(wx.post2, fnv1a(wx.post1)) | 1;   // baseline, no voice
  // startup chime + voice = sound test (only once the clock is known, and not in quiet hours,
  // so a power blip at 3 AM stays silent)
  time_t now = time(nullptr);
  if (!fromSleep && now > 1700000000 && !isQuiet(now)) {
    playStartup();
    playVoiceAlone((lastFails & F_WIFI) ? V_WIFI_LOST : V_WIFI_OK, 0.9f);
    if (lastFails & F_WIFI) { wifiLostSaid = true; wifiFailRun = 2; }
    // already in a bike window at power-on? say so (once)
    RideDay r = rideDay(wx, localMidnight(now, 0), now);
    bikeAnnounceDue(wx, r, now, bikeAnn);            // sets up the bookkeeping
    if (rideOpenNow(r, now)) {
      bikeAnn.done |= BA_OPEN | BA_OPEN30 | BA_OPEN60;
      if (sBikeAnn && cfg.outside) playVoiceAlone(V_BIKE_OPEN, 0.9f);
    }
  }
#if !PLUGGED_IN
  sleepUntilNext(time(nullptr));
#endif
}

void loop() {
#if PLUGGED_IN
  // stays awake: buttons any time; update on the 5-minute marks
  processButtons();
  if (page != PG_MAIN && millis() - lastInteractMs > PAGE_TIMEOUT_S * 1000UL) {
    page = PG_MAIN; setRow = 0;
    redraw();
  }
  time_t now = time(nullptr);
  bool due = nextAt ? (now >= nextAt) : ((int32_t)(millis() - nextAtMs) >= 0);
  if (due) runUpdate(false);
  static uint32_t lastBikeCheck = 0;   // between updates too, once a minute
  if (millis() - lastBikeCheck > 60000) {
    lastBikeCheck = millis();
    checkBikeAnnounce(time(nullptr));
    checkNoBikeToday(time(nullptr));
  }
  delay(20);
#endif
}
