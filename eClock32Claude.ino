#include <esp32/rom/rtc.h>
#include <esp_task_wdt.h>
#include <esp_system.h>
#include <time.h>
#include <TimeLib.h>
#include <esp_crc.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiGeneric.h>
#include <WiFiClientSecure.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <HTTPUpdateServer.h>
#include <ArduinoOTA.h>
#include <Dusk2Dawn.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <ESPhash.h>
#include <SHA1Builder.h>
#include <SHA2Builder.h>
#include <Update.h>
#include <string.h>
#include <EEPROM.h>
#include <DHT.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BMP085.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_AHTX0.h>
#include <TelnetSpy.h>
#include <ArduinoFTPClient.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include "Parola_Fonts_data.h"
#include "Woeper_Fonts.h"
#include "Segments_Font.h"
#include "AQI_Graphcics_L.h"
#include "AQI_Graphcics_H.h"
#include <Ticker.h>
#include <MySQL_Connection.h>
#include <MySQL_Cursor.h>
#include <portmacro.h>


#define MAJOR_VERSION		2
#define MINOR_VERSION		6
#define PATCH_VERSION		0

#define PORT_SPEED			115200

#define HARDWARE_TYPE		MD_MAX72XX::FC16_HW

#define MAX_DEVICES			4

#define DATAPIN				27 
#define LATCHPIN			26 
#define CLOCKPIN			25 
#define SENSOR_DATA			23
#define SCL					22
#define SDA					21

#define SENSOR_AHT10		1
#define SENSOR_AHT20		2
#define SENSOR_AM2302       3
#define SENSOR_BMP180       1
#define SENSOR_BMP280       2

#define LED_BUILTIN			2
#define LED_OFF				LOW
#define LED_ON				HIGH

#define READ				0
#define WRITE				1
#define EEPROM_START		0

#define LAN_US				1
#define LAN_NL				2
#define LAN_FR				3

#define NIGHT				0
#define DAY					1

#define D_MAINLOOP			0
#define D_INTERNAL			1
#define D_EXTERNAL			2
#define D_OPTIONAL			3
#define D_AIRQ				4
#define D_SUNUPDN			5
#define D_WRITESQL			6
#define D_STARTUP			7
#define D_WEBSETUP			8
#define D_OTAUPD			9
#define D_FTP				10
#define D_EEPROM			11
#define D_UPDATING			12
#define D_WIFI				13
#define D_PRESSURE			14
#define D_CLOUD				15
#define D_SUNPOWER          16
#define D_BRENTOIL          17
#define D_GOLDPRICE         18
#define D_ELECTRICITYPRICE  19
#define D_WEBREQUEST        20
#define D_P1METER           21
#define D_HISTORY           22
#define D_PEAK              23
#define D_NOTIFY            24

static bool Debug(uint8_t code);			// declared here because the headers use it

#define WiFiEvent_t			arduino_event_id_t
#define WiFiEventInfo_t		arduino_event_info_t
#define WiFiEventId_t		wifi_event_id_t

#define EEPROM_SIGNATURE	0x55AA

#define TELNET				LogOut				// everything printed to TELNET also goes to the /log page

const char					compile_date[] = __DATE__ " " __TIME__;

/******************************************************************************************************
** WATCHDOG *******************************************************************************************
*******************************************************************************************************
* Three safety nets, so a clock that hangs restarts by itself instead of needing a power cycle:
* 1. The task watchdog. The main loop feeds it all the time, also while it waits for a display
*    animation, for a server to answer or for a download. When nothing feeds it for WDT_TIMEOUT_MS
*    the clock restarts. The two idle tasks are watched too.
* 2. A time limit on a single display animation (ANIMATION_MAX_MS), so a stuck animation is
*    aborted and the clock carries on.
* 3. A note in RTC memory of what the clock was doing. After a watchdog or crash restart the status
*    page shows it, so the cause can be found. It survives restarts, not a power cycle.
*/
#define WDT_TIMEOUT_MS		120000
#define NUMBER_OF_CORES		2
#define ANIMATION_MAX_MS	90000
#define RTC_MAGIC			0xEC320001

enum WdtStage : uint8_t {
	STG_NONE, STG_STARTUP, STG_SLOGAN, STG_DATE, STG_TIME, STG_TEMPERATURE, STG_AIR_QUALITY, STG_AIR_VALUES,
	STG_HUMIDITY, STG_PRESSURE, STG_PRICES, STG_WIFI_SIGNAL, STG_FETCH, STG_SQL, STG_CLOUD, STG_UPDATE, STG_COUNT
};
static const char* const STAGE_NAME[STG_COUNT] = {
	"Unknown", "Start up", "Display: slogan", "Display: date", "Display: time", "Display: temperature",
	"Display: air quality", "Display: TVOC or eCO2", "Display: humidity", "Display: pressure",
	"Display: sun power or prices", "Display: Wi-Fi signal", "Reading a remote sensor", "Writing to SQL",
	"Cloud backup or restore", "Firmware update"
};

static RTC_NOINIT_ATTR uint32_t rtcMagic;
static RTC_NOINIT_ATTR uint8_t	rtcStage;
static RTC_NOINIT_ATTR uint8_t	rtcCrashStage;
static RTC_NOINIT_ATTR uint16_t	rtcCrashes;

static esp_task_wdt_config_t twdt_config = {
	.timeout_ms = WDT_TIMEOUT_MS,
	.idle_core_mask = (1 << NUMBER_OF_CORES) - 1,
	.trigger_panic = true
};

static inline void WdtFeed(void) { esp_task_wdt_reset(); }
static inline void Stage(uint8_t s) { rtcStage = s; }

/* Marks what the clock is doing for as long as the scope lasts, and feeds the watchdog on the way in and out. */
struct StageScope {
	uint8_t prev;
	explicit StageScope(uint8_t s) : prev(rtcStage) { rtcStage = s; esp_task_wdt_reset(); }
	~StageScope() { rtcStage = prev; esp_task_wdt_reset(); }
};

/* First thing in setup(): was the last restart a crash or a watchdog reset, and what was going on then? */
static void WdtBoot(void)
{
	esp_reset_reason_t r = esp_reset_reason();

	if (r == ESP_RST_POWERON || rtcMagic != RTC_MAGIC) {
		rtcMagic = RTC_MAGIC;
		rtcStage = STG_NONE;
		rtcCrashStage = STG_NONE;
		rtcCrashes = 0;
	}
	else if (r == ESP_RST_TASK_WDT || r == ESP_RST_INT_WDT || r == ESP_RST_WDT || r == ESP_RST_PANIC) {
		if (rtcCrashes < 65535) rtcCrashes++;
		rtcCrashStage = (rtcStage < STG_COUNT) ? rtcStage : STG_NONE;
	};
	rtcStage = STG_STARTUP;
}

/* Starts the task watchdog for the main loop. Called once the Wi-Fi is up. */
static void WdtInit(void)
{
	esp_task_wdt_deinit();
	esp_task_wdt_init(&twdt_config);
	esp_task_wdt_add(NULL);
}

/* For the status page. */
static uint16_t WdtCrashCount(void) { return rtcCrashes; }
static const char* WdtCrashStageName(void) { return STAGE_NAME[(rtcCrashStage < STG_COUNT) ? rtcCrashStage : 0]; }

struct Animation_Structure
{
	textEffect_t	effect;
	uint16_t		speed;
	const char* desc;
};

struct WiFi_Error_Structure {
	int			error;
	const char* description;
};

struct Places_Structure {
	int			sequence;
	const char* city;
	int			cityID;
	int			cityLEVEL;
};

struct sunsetparameters {
	char		sunrisetime[6];
	char		sunsettime[6];
	int8_t		sunrisehour;
	int8_t		sunriseminute;
	int8_t		sunsethour;
	int8_t		sunsetminute;
	int8_t		daylengthhour;
	int8_t		daylengthminute;
	int8_t		daygainminutes;
	int16_t		sunrise;
	int16_t 	sunset;
	int16_t		sunriseyesterday;
	int16_t		sunsetyesterday;
	int16_t		daylength;
	int16_t		daylengthyesterday;
	bool		sunstatus;
};


struct Parameters_Structure {
	float		corhum;						// correction added to the measured humidity, %
	float		cortmp;						// correction added to the measured temperature, degrees
	float		tempmin;					// lowest temperature of the last 24 hours (or today)
	float		tempmax;					// highest temperature of the last 24 hours (or today)
	time_t		mintime;					// time of that lowest temperature
	time_t		maxtime;					// time of that highest temperature
	float		abstempmin;					// lowest temperature ever measured
	float		abstempmax;					// highest temperature ever measured
	time_t		absmintime;					// time of the lowest temperature ever
	time_t		absmaxtime;					// time of the highest temperature ever
	bool		showabsminmax;				// show the all time minimum and maximum (true) or those of today (false)
	time_t		lastupdate;					// time of the last firmware update
	bool		updatestatus;				// the new settings still have to be sent to the cloud after an update
	bool		updateenable;				// install firmware updates automatically
	bool		updateforced;				// install the update even when the version is the same
	uint16_t	lookdelaytime;				// how long the time stays on the display, ms
	uint8_t		lumlow;						// dim brightness level, 0 to 9
	uint8_t		lumhigh;					// bright brightness level, 0 to 9
	uint16_t	scrollspeed;				// scroll speed of long texts, 0 to 99
	bool		showtime;					// show the time
	bool		showtemp;					// show the inside temperature
	bool		showext;					// show the outside temperature
	bool		showaqi;					// show the air quality
	bool		showaqilong;				// air quality as a graph (true) or as text (false)
	bool		aqifont;					// alternate font for the air quality graph
	bool		showaqifill;				// fill the air quality graph
	uint8_t		aqionlyfrom;				// show the air quality only from this level (1 best, 5 worst)
	bool		showtvoc;					// show the total volatile organic compounds
	bool		showeco2;					// show the equivalent CO2
	uint16_t	extport;					// port of the outside temperature sensor
	uint16_t	sunport;					// port of the SolarEdge monitor
	bool		autosearchsun;				// find the SolarEdge monitor automatically
	uint8_t		language;					// language of the clock texts: 1 English, 2 Dutch, 3 French
	bool		sqlactive;					// save the measurements to the SQL database
	bool		master;						// member of the master list on the network
	bool		autosearchext;				// find the outside temperature sensor automatically
	bool		showmainslogan;				// show the main slogan
	uint8_t		mainsloganloops;			// show the main slogan every this many rounds
	bool		showguestslogan;			// show the guest slogan
	uint8_t		guestsloganloops;			// show the guest slogan every this many rounds
	bool		showlogo;					// show the logo at startup
	bool		showhumidity;				// show the humidity
	uint8_t		humidityloops;				// show the humidity every this many rounds
	bool		showdate;					// show the date
	bool		datemode;					// date style: long (false) or short (true)
	uint8_t		dateloops;					// show the date every this many rounds
	uint16_t	lookdelayother;				// how long the other items stay on the display, ms
	uint16_t	hidedelay;					// pause between two items, ms
	uint8_t		runspeed;					// animation speed, 0 to 99
	uint8_t		scrollmodein;				// animation used to bring an item in
	uint8_t		scrollmodeout;				// animation used to take an item out
	bool		showopt;					// show the optional temperature
	uint16_t	optport;					// port of the optional temperature sensor
	char		opturl[41];					// address of the optional temperature sensor
	char		timezone[41];				// time zone as a POSIX text, for example CET-1CEST,M3.5.0,M10.5.0/3
	char		sunurl[41];					// address of the SolarEdge monitor
	char		ntpserver[41];				// name of the NTP time server
	char		description[41];			// name of this clock, shown on the pages
	char		exturl[41];					// address or name of the outside temperature sensor
	char		sqltable[41];				// SQL table for the measurements
	char		sqltableM[41];				// SQL table for the minimum and maximum values
	char		sqlserver[41];				// address of the SQL server
	char		sqluser[41];				// SQL user name
	char		sqlpswd[41];				// SQL password
	bool		wifitosql;					// also save the Wi-Fi signal to SQL
	bool		minmaxenable;				// track the minimum and maximum over 24 hours
	bool		saveminmaxsql;				// save the minimum and maximum to SQL
	char		mainslogan[256];			// text of the main slogan, with $ placeholders
	char		guestslogan[256];			// text of the guest slogan, with $ placeholders
	char		pressureurl[41];			// address of the pressure source
	uint8_t		brightness[24];				// brightness level for each hour of the day
	bool		pressureshow;				// show the pressure
	uint8_t		pressureloops;				// show the pressure every this many rounds
	uint8_t		pressuremode;				// where the pressure comes from: 1 own sensor, 2 another eClock, 3 a web request
	int			pressurelocation;			// nearest city, used to correct the pressure to sea level
	bool		addother;					// add other sensors to the temperatures page
	bool		pressuresql;				// save the pressure to SQL
	bool		pressurereference;			// show the local pressure (true) or the sea level pressure (false)
	bool		resetwifi;					// forget the Wi-Fi network at the next restart
	bool		showsunpower;				// show the solar power
	bool		displaytest;				// test the display at startup
	float		longitude;					// longitude of the clock, for sunrise and sunset
	float		latitude;					// latitude of the clock, for sunrise and sunset
	uint8_t		gmt;						// offset from GMT in hours, for sunrise and sunset
	bool		usesunstatus;				// dim and brighten the display with sunrise and sunset
	bool		showsuntime;				// show the sunrise and sunset times
	bool		usedynamicmdns;				// publish dynamic mDNS records, applies after a restart
	uint8_t		font;						// font used on the display
	bool		autosearchair;				// find the air quality sensor automatically
	char		airurl[41];					// address or name of the air quality sensor
	uint16_t	airport;					// port of the air quality sensor
	bool		showtimeinhtml;				// show the times of the minimum and maximum on the pages
	char		htmlcolors[6][10];			// colors of the web page, six texts
	bool		addpressure;				// add the pressure to the temperatures page
	char		ftpuser[41];				// FTP user name, for the cloud backup
	char		ftppswd[41];				// FTP password
	char		ftpserver[41];				// FTP server address
	bool		showstock;					// show the stock price
	bool		getstockexternal;			// read the stock price from an external source
	char		stockapikey[66];			// API key of the stock price service
	char		stockurl[41];				// address of the stock price source
	uint16_t 	stockport;					// port of the stock price source
	bool		showgold;					// show the gold price
	bool 		getgoldexternal;			// read the gold price from an external source
	char		goldapikey[66];				// API key of the gold price service
	char		goldurl[41];				// address of the gold price source
	uint16_t 	goldport;					// port of the gold price source
	char		elecurl[41];				// address of the electricity price source
	uint16_t 	elecport;					// port of the electricity price source
	bool		showelectricity;			// show the electricity price
	bool		getelecexternal;			// read the electricity price from an external source
	char		opttitle[21];				// title of the optional temperature on the pages
	bool		ledblue;					// blue status LED on or off
	bool		showemu;					// main page: true = display emulation, false = big temperature
	bool		userelay;					// outside temperature through the JSON relay server
	bool		useoptrelay;				// optional temperature through the JSON relay server
	bool		useairrelay;				// air quality through the JSON relay server
	char		airname[41];				// name of the air quality sensor in the relay list
	char		relayurl[41];				// full address of the relay, for example http://erelay.woeper.be:1060/json
	char		optname[41];				// name of the optional sensor in the relay list
	bool		showp1;						// show the current power of the HomeWizard P1 meter
	bool		showp1peak;					// show the monthly peak of the HomeWizard P1 meter
	char		p1url[41];					// address of the P1 meter
	bool		p1sql;						// save the P1 values to SQL, whatever the clock displays
	char		p1sqltable[41];				// SQL table of the P1 values
	uint16_t	p1sqlfreq;					// minutes between two saves
	bool		p1v2;						// read the P1 meter with API v2 (HTTPS and token)
	char		p1token[65];				// bearer token of API v2
	char		license[24];				// license key that activates the P1 meter code, XXXX-XXXX-XXXX-XXXX
	float		caprate;					// capacity tariff, euro per kW per year, without VAT
	float		capvat;						// VAT on it, percent
	uint8_t		capmonth;					// month (1-12) in which the yearly bill period starts
	char		pushuser[31];				// Pushover user key
	char		pushtoken[31];				// Pushover application token of the temperature alarm
	char		pushtoken2[31];				// Pushover application token of the P1 peak alarm
	char		pushdevice[31];				// Pushover device name, empty = all devices
	bool		pushtemp;					// alarm on the inside temperature
	float		pushtmax;					// alarm above this temperature
	float		pushtmin;					// alarm below this temperature
	uint16_t	pushrepeat;					// minutes between repeated temperature alarms, 0 = once
	bool		pushp1;						// alarm on a dangerous quarter hour peak of the P1 meter
	uint16_t	pushp1limit;				// W, 0 = the peak of this month (at least 2.5 kW)
	uint8_t		pushp1poll;					// seconds between two P1 readings while the alarm is on (10-60)
	uint16_t	pushp1wait;					// seconds into a quarter hour before the alarm may judge
	uint16_t	pushp1step;					// W the projection must climb for a second warning, 0 = no second warning
	bool		pricesql;					// save the oil, gold and electricity prices to SQL
	char		pricesqltable[41];			// SQL table of the prices (columns time, oil, gold, power)
	bool		pricesqloil;				// fill the oil column
	bool		pricesqlgold;				// fill the gold column
	bool		pricesqlpower;				// fill the power column
	uint16_t	pricesqlfreq;				// minutes between two saves
	int16_t		signature;					// identifies this layout of the settings, a change resets all settings
};


const char* resetreasons[] = PROGMEM{
	"No Error",
	"Power Reset",
	"External pin reset",
	"Software Reset",
	"Watchdog Reset",
	"Deep Sleep Reset",
	"Reset by SLC module",
	"Timer Group0 Watch Dog",
	"Timer Group1 Watch Dog"
	"RTC Watch Dog Reset",
	"Instrusion tested reset",
	"Time group reset",
	"Software Reset",
	"RTC Watch Dog Reset",
	"VDD voltage is not stable",
	"CPU Reset by other Core",
	"RTC Watchdog reset"
};

const char info[25][10] = PROGMEM
{ "MAINLOOP", "INTERNAL", "EXTERNAL",
	"OPTIONAL", "EAIRQUAL", "ESUNUPDN",
	"WRITESQL", "STARTUP", "WEBSETUP",
	"OTAUPDATE", "FTPWRITE", "EEPROMIO",
	"UPDATING", "SETWIFI", "PRESSURE",
	"CLOUDBKP", "SUNPOWER", "BRENTOIL",
	"GOLDPRIC", "ELECPRIC", "WEBACCES",
	"P1METER", "HISTORY", "P1PEAK",
	"NOTIFY"
};

WiFi_Error_Structure WiFi_Error[] =
{
	{ 0, "Unknown error" },
	{ 1, "Invalid parameter" },
	{ 2, "Authentication expired" },
	{ 3, "Deauthenticated" },
	{ 4, "Association expired" },
	{ 5, "4-way Handshake timeout" },
	{ 6, "Group Key Handshake timeout" },
	{ 7, "Handshake timeout" },
	{ 8, "Deauthentication" },
	{ 9, "Handshake timeout" },
	{ 10, "No AP found" },
	{ 11, "Auth fail" },
	{ 12, "Association fail" },
	{ 13, "Auth timeout" },
	{ 14, "Message Integrity Check failure" },
	{ 15, "4-way Handshake timeout" },
	{ 16, "Group Key Handshake timeout" },
	{ 17, "Handshake timeout" },
	{ 18, "Deauthentication" },
	{ 19, "Handshake timeout" },
	{ 200, "Beacon timeout" },
	{ 201, "Out of range" },
	{ 202, "Failed security handshake" },
	{ 203, "Association failed" },
	{ 209, "Security Association Timeout" },
};

#define WIFIERRORCOUNT 25

Animation_Structure  scroll[] =
{
 { PA_PRINT, 1, "Print" },
 { PA_SCROLL_UP,12, "Scroll Up" },
 { PA_SCROLL_DOWN,12,"Scroll Down" },
 { PA_SCROLL_LEFT,8, "Scroll Left" },
 { PA_SCROLL_RIGHT,8, "Scroll Right" },
 { PA_SPRITE,8, "Pacman" },
 { PA_SLICE,1, "Slice" },
 { PA_MESH,20, "Mesh" },
 { PA_FADE,20, "Fade" },
 { PA_DISSOLVE,32, "Dissolve" },
 { PA_BLINDS,16, "Blinds" },
 { PA_RANDOM,2, "Random" },
 { PA_WIPE,8, "Wipe" },
 { PA_WIPE_CURSOR,8, "Wipe with Cursor" },
 { PA_SCAN_HORIZ,12, "Scan Horizontal" },
 { PA_SCAN_HORIZX,12, "Scan Horizontal Inverted" },
 { PA_SCAN_VERT,16, "Scan Vertical" },
 { PA_SCAN_VERTX,16, "Scan Vertical Inverted" },
 { PA_OPENING,8, "Opening" },
 { PA_OPENING_CURSOR,8, "Opening with Cursor" },
 { PA_CLOSING,8, "Closing" },
 { PA_CLOSING_CURSOR,8, "Closing with Cursor" },
 { PA_SCROLL_UP_LEFT,16, "Scroll Up Left" },
 { PA_SCROLL_UP_RIGHT,16, "Scroll Up Right" },
 { PA_SCROLL_DOWN_LEFT,16, "Scroll Down Left" },
 { PA_SCROLL_DOWN_RIGHT,16, "Scroll Down Right" },
 { PA_GROW_UP,16, "Grow Up" },
 { PA_GROW_DOWN,16, "Grow Down" }
};

#define SCROLLMODES 28

Places_Structure PLACE[] PROGMEM =
{
	{ 0, "Brussels", 2800866, 34 },
	{ 1, "Kortenberg", 2794071, 45 },
	{ 2, "Oostduinkerke", 2794167, 5 },
	{ 3, "Tubize", 2785169, 43 },
	{ 4, "Grimbergen", 2784604, 34 },
	{ 5, "Brugge", 2800931, 12 },
	{ 6, "Boortmeerbeek",2801483, 9 },
	{ 7, "Ekeren", 2798873, 6 },
	{ 8, "Zedelgem", 2783309, 9 },
	{ 9, "Wezembeek",3333250, 71 },
	{ 10, "Middelkerke", 2794167, 5 },
	{ 11, "Coin-Spain", 2519367, 202 }
};

#define PLACESCOUNT 12

const char* WeekDays_US_S[]  PROGMEM = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
const char* WeekDays_FR_S[]  PROGMEM = { "Dim", "Lun", "Mar", "Mer", "Jeu", "Ven", "Sam" };
const char* WeekDays_NL_S[]  PROGMEM = { "Zon", "Maan", "Din", "Woe", "Don", "Vrij", "Zat" };

const char* WeekDays_US_L[]  PROGMEM = { "Sunday", "Monday", "Tueday", "Wednesday", "Thursday", "Friday", "Saterday" };
const char* WeekDays_FR_L[]  PROGMEM = { "Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi" };
const char* WeekDays_NL_L[]  PROGMEM = { "Zondag", "Maandag", "Dinsdag", "Woensdag", "Donderdag", "Vrijdag", "Zaterdag" };

const char* MonthDays_US_S[]  PROGMEM = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
const char* MonthDays_FR_S[]  PROGMEM = { "Jan", "Fev", "Mar", "Avr", "Mai", "Jun", "Jul", "Aou", "Sep", "Oct", "Nov", "Dec" };
const char* MonthDays_NL_S[]  PROGMEM = { "Jan", "Feb", "Mrt", "Apr", "Mei", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dec" };
const char* MonthDays_US_L[]  PROGMEM = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
const char* MonthDays_FR_L[]  PROGMEM = { "Janvier", "Fevrier", "Mars", "Avril", "Mai", "Juin", "Juillet", "Aout", "Septembre", "Octobre", "Novembre", "Decembre" };
const char* MonthDays_NL_L[]  PROGMEM = { "Januari", "Februari", "Maart", "April", "Mei", "Juni", "Juli", "Augustus", "September", "Oktober", "November", "December" };

const char* PROGMEM Words_1_US[] PROGMEM = { "shorter", "longer" };
const char* PROGMEM Words_1_FR[] PROGMEM = { "court", "long" };
const char* PROGMEM Words_1_NL[] PROGMEM = { "korter", "langer" };

const char* PROGMEM Words_2_US[] PROGMEM = { "minute", "minutes" };
const char* PROGMEM Words_2_FR[] PROGMEM = { "minute", "minutes" };
const char* PROGMEM Words_2_NL[] PROGMEM = { "minuut", "minuten" };
const char* PROGMEM Words_3_US[] PROGMEM = { "day", "night" };	/* P1 tariff */
const char* PROGMEM Words_3_FR[] PROGMEM = { "jour", "nuit" };
const char* PROGMEM Words_3_NL[] PROGMEM = { "dag", "nacht" };

// Sprite Definitions
const uint8_t		F_PMAN1 = 6;
const uint8_t		W_PMAN1 = 8;
static const		uint8_t PROGMEM pacman1[F_PMAN1 * W_PMAN1] =  // gobbling pacman animation
{
  0x00, 0x81, 0xc3, 0xe7, 0xff, 0x7e, 0x7e, 0x3c,
  0x00, 0x42, 0xe7, 0xe7, 0xff, 0xff, 0x7e, 0x3c,
  0x24, 0x66, 0xe7, 0xff, 0xff, 0xff, 0x7e, 0x3c,
  0x3c, 0x7e, 0xff, 0xff, 0xff, 0xff, 0x7e, 0x3c,
  0x24, 0x66, 0xe7, 0xff, 0xff, 0xff, 0x7e, 0x3c,
  0x00, 0x42, 0xe7, 0xe7, 0xff, 0xff, 0x7e, 0x3c,
};

const char			apikeypressure[] PROGMEM = "";						// openweathermap api key for pressure

MD_Parola			Matrix = MD_Parola(HARDWARE_TYPE, DATAPIN, CLOCKPIN, LATCHPIN, MAX_DEVICES);
MD_MAX72XX			M = MD_MAX72XX(HARDWARE_TYPE, DATAPIN, CLOCKPIN, LATCHPIN, MAX_DEVICES);

DHT					dht(SENSOR_DATA, DHT22);
Adafruit_AHTX0		AHT;
Adafruit_BMP085		BMP180;
Adafruit_BMP280		BMP280;
Adafruit_Sensor* bmp_temp = BMP280.getTemperatureSensor();
Adafruit_Sensor* bmp_pressure = BMP280.getPressureSensor();


Ticker				ticker;
Ticker				live;

TelnetSpy			SerialAndTelnet;

/* The last 8 KB of everything sent to telnet and serial, shown on the /log page (SendLogPage in InfoPages.h). */
#define LOG_SIZE			8192			/* a power of two, so the counter can wrap */
static char			logBuf[LOG_SIZE];
static uint32_t		logHead = 0;			/* bytes written since the start */
static portMUX_TYPE	logMux = portMUX_INITIALIZER_UNLOCKED;

static void LogPut(const uint8_t* b, size_t n)
{
	portENTER_CRITICAL(&logMux);
	for (size_t i = 0; i < n; i++) logBuf[logHead++ % LOG_SIZE] = (char)b[i];
	portEXIT_CRITICAL(&logMux);
}

/* Print that copies to the log and passes everything on to telnet and serial. */
class LogTee : public Print {
public:
	size_t write(uint8_t c) { LogPut(&c, 1); return static_cast<Print&>(SerialAndTelnet).write(c); }
	size_t write(const uint8_t* b, size_t n) { LogPut(b, n); return static_cast<Print&>(SerialAndTelnet).write(b, n); }
	void begin(unsigned long speed) { SerialAndTelnet.begin(speed); }
	void flush() { SerialAndTelnet.flush(); }
	void setDebugOutput(bool on) { SerialAndTelnet.setDebugOutput(on); }
};
LogTee				LogOut;

WebServer			server(80);
WiFiClient			client;
HTTPClient			http;
HTTPClient          update;
WiFiClient			cmd;
WiFiClient			data;
FTPClient			ftpclient(cmd, data);

HTTPUpdateServer	httpUpdater;
MySQL_Connection	conn(&client);
MySQL_Cursor* cursor;

sunsetparameters	SUN;

Parameters_Structure	EEP;

String				webString;
String				WorkString;
String				fileString;
String				Parameter;
String				Value;

float				int_temp, ext_temp, opt_temp, int_hum;
float				int_temp_prev, ext_temp_prev, opt_temp_prev, int_hum_prev;
float				int_pressure, int_pressure_prev;
float				sunpower;
float				p1Power = 0.0, p1Peak = 0.0, p1Volt = 0.0, p1Amp = 0.0;	/* HomeWizard P1 meter: W, W, V, A */
bool				p1Valid = false;
uint32_t			p1FastMs = 0;			/* millis of the last fast P1 reading */
time_t				pushLastT = 0;			/* last Pushover message (Notify.h) */
char				pushLastMsg[64] = "";
bool				enableP1 = false;		/* true: this clock may use the P1 meter code: set per clock in SetSpecificNodeParameters or by a license key (License.h) */
bool				licensedP1 = false;		/* the license key in the settings is valid for this clock */
float				p1Avg15 = -1.0;			/* the meter's average of this quarter hour, W; -1 = not reported */
char				p1PeakAt[17] = "";		/* when the meter's month peak happened: yyyy-mm-dd hh:mm */
bool				p1HasPeak = false;
uint8_t				p1Tariff = 0;			/* 1 = day, 2 = night, 0 = not known */
float				brentPrice = 0.0;
float				goldPrice = 0.0;
float				electricityPrice = 0.0;

bool				prevsearchext = false;
bool				prevsearchair = false;
bool				prevsearchsun = false;
bool				PSpresent = false;
bool				debug = false;
bool				logPageActive = false;		// the /log page is open: debug is forced on until the page stops asking
bool				debugBeforeLog = false;		// what debug was before that
uint32_t			logPageLast = 0;			// millis() of the last request of the /log page
#define LOG_PAGE_TIMEOUT	15000
bool				debugBootOff = false;		// debug was switched off automatically one hour after the boot
#define DEBUG_BOOT_HOURS	1
/* What the status page shows about the data sources, the update check, the Wi-Fi and the time. */
struct SrcState {
	time_t lastok; time_t lasttry; int code; bool ok; bool relay;
	void note(bool okk, int c, bool rel) {		/* a method: the Arduino preprocessor then has no function prototype to place before this type */
		lasttry = now(); ok = okk; code = c; relay = rel;
		if (ok) lastok = lasttry;
	}
};
SrcState			srcExt{}, srcOpt{}, srcAir{}, srcP1{};
time_t				sqlLastOk = 0, sqlLastTry = 0;
bool				sqlLastResult = false;
time_t				updLastCheck = 0;
char				updResult[48] = "Not checked yet";
char				updServer[16] = "";
uint32_t			wifiUpMs = 0;				// millis() when the Wi-Fi last got its address
uint32_t			timeSyncMs = 0;				// millis() of the last successful time sync
uint16_t			timeSyncCount = 0;
uint32_t			sketchSpace = 0;			// read once at boot: ESP.getSketchSize() hashes the whole firmware and takes long
uint32_t			sketchUsed = 0;
bool				state = false;
bool				daylightsavingstate;
bool				wifisignal = 0;
bool				needconfigrestore = false;
bool				firstStartDefaults = false;	/* true only on the first start after the settings were reset: defaults of SetSpecificNodeParameters that may be changed later */

uint8_t				lastminute;
uint8_t				loops;
uint8_t				dateloops;
uint8_t				mainsloganloops;
uint8_t				guestsloganloops;
uint8_t				pressureloops;
uint8_t				sensortype;
uint8_t				pressuresensor;
uint8_t				displaymodule;
uint8_t				Bootuptime_hour;
uint8_t				Bootuptime_min;
uint8_t				AQI = 1;

time_t				tme;
time_t				BootTime;

uint16_t			wifireconnections;
uint16_t			Bootuptime_day;
uint16_t			TVOC;
uint16_t			eCO2;
uint16_t			EEPsignature;
uint16_t			counter;

char				SavedSSID[40]{};
char				SavedPWD[40]{};
char				RequestString[384];
char				arrayToStore[256];
char				Hostname[16];
char				nowTime[40];
char				workChar[80];
char				wifiresetreason[40];
char				cpuresetreason[40];
char				mDNSname[80];
char				MyID[100];
char				SloganResult[512];
char				brentPriceDate[20];
int					priceCode = 0;		/* result of the last price read: >0 HTTP code, -1 no connection, -97 no price in answer, -98 bad JSON, other <0 HTTPClient error */
char				goldPriceDate[20];
char				electricityPriceDate[20];


/******************************************************************************************************
******* STRING HELPERS ********************************************************************************
*******************************************************************************************************
*/
/* Copies at most size-1 characters and always ends the string. A null source gives an empty string. */
static void CopyStr(char* dst, size_t size, const char* src)
{
	if (size == 0) return;
	snprintf(dst, size, "%s", src ? src : "");
}

static void RestoreLine(const String& line);
static bool CopyColor(char* dst, size_t size, const String& v);

#include			"License.h"
#include			"SetupPage.h"
#include			"History.h"
#include			"InfoPages.h"
#include			"PeakPage.h"
#include			"Notify.h"				// Pushover alarms: temperature and P1 peak
#define FSB_UITHEME								// the /fs pages in the same look as the other pages
#include			"FsBackup.h"			// /fs: export and import of all LittleFS files

/******************************************************************************************************
******* SETUP *****************************************************************************************
*******************************************************************************************************
*/
void setup(void)
{
	WdtBoot();
	WiFiManager wifiManager;
	uint32_t chipId = 0;
	char TempString[180];
	Adafruit_Sensor* aht_humidity = nullptr, * aht_temp = nullptr;

	debug = true;								// Enable serial debug output
	sketchSpace = ESP.getFreeSketchSpace();
	sketchUsed = ESP.getSketchSize();
	wifireconnections = 0;
	strcpy(SavedPWD, "");
	strcpy(SavedSSID, "");
	displaymodule = 1;
	strcpy(wifiresetreason, "None");
	for (int i = 0; i < 17; i = i + 8) {
		chipId |= ((ESP.getEfuseMac() >> (40 - i)) & 0xff) << i;
	};
	snprintf(Hostname, sizeof(Hostname), "eCLOCK32_%06X", chipId);
	snprintf(TempString, sizeof(TempString), "ARDUINO eClock32 Made by WOEPER Ver %d.%d.%d\r\nCompiled: %s\r\n", MAJOR_VERSION, MINOR_VERSION, PATCH_VERSION, compile_date);
	SerialAndTelnet.setWelcomeMsg(TempString);
	SerialAndTelnet.setCallbackOnConnect(telnetConnected);
	SerialAndTelnet.setCallbackOnDisconnect(telnetDisconnected);
	SerialAndTelnet.setBufferSize(512);
	TELNET.setDebugOutput(false);
	TELNET.begin(PORT_SPEED);
	TELNET.flush();
	TELNET.println();
	TELNET.println();
	if (Debug(D_STARTUP)) TELNET.printf("eClock Hostname = %s\r\n", Hostname);
	if (Debug(D_STARTUP)) TELNET.print("Booting version = " + String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION) + "\r\n");
	if (Debug(D_STARTUP)) TELNET.printf("Free heap = %d\r\n", ESP.getFreeHeap());
	if (Debug(D_STARTUP)) TELNET.printf("Heap size = %d\r\n", ESP.getHeapSize());
	if (Debug(D_STARTUP)) TELNET.printf("MaxAllocHeap = %d\r\n", ESP.getMaxAllocHeap());
	EEPsignature = EEPROM_SIGNATURE + (MAJOR_VERSION * 100) + (MINOR_VERSION * 10) + PATCH_VERSION;
	if (HandleEEPROM(READ))
	{
		memset(&EEP, 0, sizeof(EEP));
		ClearEEPROM();
		EEP.signature = EEPsignature;
		firstStartDefaults = true;
		EEP.cortmp = 0;
		EEP.corhum = 0;
		EEP.tempmin = 50.0;
		EEP.tempmax = -50.0;
		EEP.abstempmax = -50.0;
		EEP.abstempmin = 50.0;
		EEP.absmintime = now();
		EEP.absmaxtime = now();
		EEP.lumlow = 0;
		EEP.lumhigh = 1;
		EEP.showmainslogan = false;
		EEP.mainsloganloops = 5;
		EEP.showguestslogan = false;
		EEP.guestsloganloops = 5;
		EEP.showtime = true;
		EEP.showtemp = true;
		EEP.showhumidity = true;
		EEP.humidityloops = 1;
		EEP.showext = false;
		EEP.airport = 80;
		EEP.showaqi = false;
		EEP.aqionlyfrom = 1;
		EEP.showaqilong = false;
		EEP.aqifont = false;
		EEP.showaqifill = false;
		EEP.showtvoc = false;
		EEP.showeco2 = false;
		EEP.addother = false;
		EEP.mintime = now();
		EEP.maxtime = now();
		EEP.showabsminmax = true;
		EEP.lastupdate = now();
		EEP.updatestatus = true;
		EEP.updateenable = true;
		EEP.updateforced = false;
		EEP.language = LAN_US;
		EEP.extport = 80;
		EEP.optport = 80;
		EEP.sqlactive = false;
		EEP.saveminmaxsql = false;
		EEP.minmaxenable = false;
		EEP.autosearchext = true;
		EEP.autosearchsun = true;
		EEP.master = false;
		EEP.showopt = false;
		EEP.showdate = false;
		EEP.dateloops = 1;
		EEP.datemode = false;
		EEP.showlogo = false;
		EEP.runspeed = 2;
		EEP.lookdelayother = 800;
		EEP.lookdelaytime = 3000;
		EEP.hidedelay = 100;
		EEP.scrollmodein = 18;
		EEP.scrollmodeout = 18;
		EEP.scrollspeed = 3;
		EEP.pressureshow = false;
		EEP.pressureloops = 1;
		EEP.pressuremode = 2;
		EEP.pressurereference = true;
		EEP.pressurelocation = 0;
		EEP.pressuresql = false;
		EEP.displaytest = false;
		EEP.showsunpower = false;
		EEP.showstock = false;
		EEP.sunport = 80;
		EEP.usesunstatus = true;
		EEP.longitude = 51.128460;
		EEP.latitude = 2.695666;
		EEP.gmt = 1;
		EEP.showsuntime = false;
		EEP.usedynamicmdns = false;
		EEP.font = 2;
		EEP.resetwifi = false;
		EEP.autosearchair = true;
		EEP.showtimeinhtml = true;
		EEP.addpressure = false;
		EEP.wifitosql = false;
		EEP.getstockexternal = true;
		EEP.showgold = false;
		EEP.stockport = 80;
		EEP.goldport = 80;
		EEP.elecport = 80;
		EEP.getgoldexternal = true;
		EEP.showelectricity = false;
		EEP.getelecexternal = false;
		strcpy(EEP.htmlcolors[0], "#808080");
		strcpy(EEP.htmlcolors[1], "#ff8000");
		strcpy(EEP.htmlcolors[2], "#00ff00");
		strcpy(EEP.htmlcolors[3], "#0000ff");
		strcpy(EEP.htmlcolors[4], "#ff0000");
		strcpy(EEP.htmlcolors[5], "#ff8040");
		strcpy(EEP.pressureurl, "");
		strcpy(EEP.opturl, "");
		strcpy(EEP.opttitle, "");
		EEP.ledblue = false;
		EEP.showemu = true;
		EEP.userelay = false;
		EEP.useoptrelay = false;
		EEP.useairrelay = false;
		strcpy(EEP.airname, "");
		strcpy(EEP.relayurl, "http://erelay.woeper.be:1060/json");
		strcpy(EEP.optname, "");
		EEP.showp1 = false;
		EEP.showp1peak = false;
		strcpy(EEP.p1url, "");
		EEP.p1sql = false;
		strcpy(EEP.p1sqltable, "");
		EEP.p1sqlfreq = 15;
		EEP.pricesql = false;
		strcpy(EEP.pricesqltable, "sensors.prices");
		EEP.pricesqloil = false;
		EEP.pricesqlgold = false;
		EEP.pricesqlpower = false;
		EEP.pricesqlfreq = 30;
		EEP.p1v2 = false;
		strcpy(EEP.p1token, "");
		EEP.caprate = 56.93;
		EEP.capvat = 6.0;
		EEP.capmonth = 1;
		EEP.pushuser[0] = '\0';
		EEP.pushtoken[0] = '\0';
		EEP.pushtoken2[0] = '\0';
		EEP.pushdevice[0] = '\0';
		EEP.pushtemp = false;
		EEP.pushtmax = 30.0;
		EEP.pushtmin = 5.0;
		EEP.pushrepeat = 60;
		EEP.pushp1 = false;
		EEP.pushp1limit = 0;
		EEP.pushp1poll = 60;
		EEP.pushp1wait = 120;
		EEP.pushp1step = 0;
		EEP.license[0] = '\0';
		strcpy(EEP.airurl, "");
		strcpy(EEP.ntpserver, "pool.ntp.org");
		strcpy(EEP.description, "eClock");
		strcpy(EEP.exturl, "");
		strcpy(EEP.mainslogan, "");
		strcpy(EEP.guestslogan, "");
		strcpy(EEP.stockurl, "");
		strcpy(EEP.goldurl, "");
		strcpy(EEP.elecurl, "");
		strcpy(EEP.sqlserver, "");
		strcpy(EEP.sqltable, "sensors.xxx");
		strcpy(EEP.sqltableM, "sensors.xxxM");
		strcpy(EEP.sqluser, "");
		strcpy(EEP.sqlpswd, "");
		strcpy(EEP.timezone, "CET-1CEST,M3.5.0,M10.5.0/3");
		strcpy(EEP.ftpserver, "");
		strcpy(EEP.ftpuser, "");
		strcpy(EEP.ftppswd, "");
		strcpy(EEP.stockapikey, "");
		strcpy(EEP.goldapikey, "");
		SetBrightnessToNormal();
		HandleEEPROM(WRITE);
		needconfigrestore = true;
	};

	SetSpecificNodeParameters();
	licensedP1 = LicenseP1Valid();			// a valid license key switches the P1 meter code on for this clock
	if (licensedP1) enableP1 = true;
	HandleEEPROM(WRITE);

	M.begin();
	if (displaymodule == 2) M.setModuleType(MD_MAX72XX::ICSTATION_HW);
	if (EEP.displaytest == true) {
		TestDisplay();
		EEP.displaytest = false;
		HandleEEPROM(WRITE);
	};
	Matrix.begin();
	if (displaymodule == 2)  Matrix.getGraphicObject()->setModuleType(MD_MAX72XX::ICSTATION_HW);
	Matrix.setSpriteData(pacman1, W_PMAN1, F_PMAN1, pacman1, W_PMAN1, F_PMAN1);
	Matrix.setInvert(false);
	Matrix.setFont(ExtASCII);
	Matrix.setTextAlignment(PA_CENTER);
	Matrix.setCharSpacing(1);
	Matrix.displayClear();
	pinMode(LED_BUILTIN, OUTPUT);			// Status LED output pin on micro controller
	digitalWrite(LED_BUILTIN, LED_ON);		// LED ON
	ticker.attach(0.6, tick);
	if (EEP.resetwifi) {
		wifiManager.resetSettings();
		EEP.resetwifi = false;
		HandleEEPROM(WRITE);
	};
	wifiManager.setDebugOutput(debug, "00:00:00-STARTWIFI: ");
	wifiManager.setClass("invert");
	wifiManager.setConfigPortalTimeout(720);
	wifiManager.setShowStaticFields(false);
	wifiManager.setShowDnsFields(false);
	wifiManager.setAPCallback(configModeCallback);
	wifiManager.setWiFiAutoReconnect(false);
	wifiManager.setConnectRetries(5);
	wifiManager.setConnectTimeout(30);
	wifiManager.setCleanConnect(false);
	wifiManager.setHostname(Hostname);
	if (strcmp(SavedSSID, "") != 0) {
		wifiManager.preloadWiFi(SavedSSID, SavedPWD);
		if (Debug(D_STARTUP)) TELNET.printf(F("Preset SSID = %s\r\n"), SavedSSID);
		if (Debug(D_STARTUP)) TELNET.printf(F("Preset password = %s\r\n"), SavedPWD);
	};
	if (!wifiManager.autoConnect("eCLOCK32-SETUP"))
		ESP.restart();
	ticker.detach();
	WdtInit();								// from here on a hang restarts the clock
	strcpy(SavedSSID, wifiManager.getWiFiSSID().c_str());
	strcpy(SavedPWD, wifiManager.getWiFiPass().c_str());
	WiFi.onEvent(WiFiStationConnected, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_CONNECTED);
	WiFi.onEvent(WiFiGotIP, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_GOT_IP);
	WiFi.onEvent(WiFiStationDisconnected, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
	if (WiFi.status() == WL_CONNECTED) wifiUpMs = millis();		/* the first connection was made before these events were registered */


	digitalWrite(LED_BUILTIN, LED_OFF);
	Wire.begin(SDA, SCL);
	sensortype = SENSOR_AM2302;
	AHT.begin();
	if (AHT.getStatus() != 255)
	{
		sensortype = ((AHT.getStatus() == 24) ? SENSOR_AHT20 : SENSOR_AHT10);
		if (Debug(D_STARTUP)) TELNET.printf(F("Aosong sensor %s is present.\r\n"), (sensortype == SENSOR_AHT20) ? "AHT20" : "AHT10");
	}
	else
	{
		if (Debug(D_STARTUP)) TELNET.println(F("ASAIN sensor AM2302 is present."));
		dht.begin();
	};
	PSpresent = BMP280.begin();
	if (Debug(D_STARTUP)) TELNET.print(PSpresent ? (F("Bosch sensor BMP280 is present\r\n")) : (F("Bosch BMP280 is not connected or fail\r\n")));
	if (PSpresent) {
		pressuresensor = SENSOR_BMP280;
		BMP280.setSampling(Adafruit_BMP280::MODE_NORMAL,     /* Operating Mode. */
			Adafruit_BMP280::SAMPLING_X2,     /* Temp. oversampling */
			Adafruit_BMP280::SAMPLING_X16,    /* Pressure oversampling */
			Adafruit_BMP280::FILTER_X16,      /* Filtering. */
			Adafruit_BMP280::STANDBY_MS_500); /* Standby time. */
	};
	if (PSpresent == 0) {
		PSpresent = BMP180.begin();
		if (Debug(D_STARTUP)) TELNET.print(PSpresent ? (F("Bosch sensor BMP180 is present\r\n")) : (F("Bosch BMP180 is not connected or fail\r\n")));
		if (PSpresent) 	pressuresensor = SENSOR_BMP180;
	};

	setSyncProvider(timesyncer);
	setSyncInterval(30);
	if (Debug(D_STARTUP)) TELNET.println(F("Waiting for time sync."));
	while (timeStatus() != timeSet) {
		delay(100);
		counter++;
		if (counter > 300) { // Timeout after 30 seconds
			if (Debug(D_STARTUP)) TELNET.println(F("Time sync failed."));
			break;
		};
	};
	if (debug && counter < 300) {
		if (Debug(D_STARTUP)) TELNET.println(F("Time sync done."));
	};
	snprintf(MyID, sizeof(MyID), "%s[%s] %d.%d.%d", Hostname, EEP.description, MAJOR_VERSION, MINOR_VERSION, PATCH_VERSION);	// the update server log shows the installed version
	strcpy(mDNSname, "eCLOCK32[");
	strcat(mDNSname, EEP.description);
	strcat(mDNSname, "]");
	MDNS.begin(Hostname);
	MDNS.setInstanceName(mDNSname);
	MDNS.addService("http", "tcp", 80);
	if (EEP.master == 1) {
		MDNS.addService("emaster", "tcp", 80);
		MDNS.addServiceTxt("emaster", "tcp", "Status", "Active");
	};
	MDNS.addServiceTxt("http", "tcp", "Name", String(EEP.description));
	MDNS.addServiceTxt("http", "tcp", "Version", String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION));
	MDNS.addServiceTxt("http", "tcp", "Manufacturer", "WOEPER");
	MDNS.addServiceTxt("http", "tcp", "MAC address", WiFi.macAddress());

	ArduinoOTA.setHostname(Hostname);
	ArduinoOTA.setRebootOnSuccess(false);
	ArduinoOTA.setPort(3232);
	ArduinoOTA.begin();

	BootTime = now();
	StartupLiveTime();
	if (EEP.lastupdate < 100000)
		EEP.lastupdate = now();
	if (PSpresent)
		if (EEP.pressuremode != 1) {
			EEP.pressuremode = 1;
			EEP.pressuresql = 1;
		};
	HandleEEPROM(WRITE);
	loops = 1;
	dateloops = 1;
	mainsloganloops = 1;
	pressureloops = 1;

	httpUpdater.setup(&server);
	UiRegisterAssets();						// /ui.css, /ui.js, /setup.css, /setup.js, /favicon.ico
	HistBegin();							// last 24 hours of temperature for the chart (/hist, /hist.js)
	PeakBegin();							// /peak, /peakdata, /peakset (month peak of the capacity tariff)
	FsBackupBegin(server, HistSave);		// /fs, /fs/export, /fs/import (saves the chart history first on export)
	server.begin();
	StreamBegin();							// live display stream for an app on port 81
	http.setReuse(false);
	http.setTimeout(3000);					// a server that does not answer must not hold the clock up
	http.setConnectTimeout(3000);
	update.setReuse(false);
	lastminute = minute() - 1;
	if (EEP.showstock || EEP.showmainslogan || EEP.showguestslogan) {
		if (EEP.getstockexternal == false) GetStockExchange("BRENT_CRUDE_USD");
		if (EEP.getstockexternal == true) GetStockExchangeExternal();
	};
	if (EEP.showgold || EEP.showmainslogan || EEP.showguestslogan) {
		if (EEP.getgoldexternal == false) GetGoldPrice();
		if (EEP.getgoldexternal == true) GetGoldPriceExternal();
	}
	if (EEP.showelectricity || EEP.showmainslogan || EEP.showguestslogan) {
		if (EEP.getelecexternal == false) GetElectricityPrice();
		if (EEP.getelecexternal == true) GetElectricityPriceExternal();
	}

	if (EEP.showaqi || EEP.showtvoc || EEP.showeco2 || EEP.showmainslogan || EEP.showguestslogan) {
		GetAirQuality();
	};

	CheckSunSetSunRise(daylightsavingstate);

	uint8_t pwon = GetResetReason(xPortGetCoreID());
	if (pwon == 14)
		if (EEP.showlogo) {
			SetLuminance();
			snprintf(TempString, sizeof(TempString), "eClock32 Ver %d.%d.%d  WIFI: %s  IP: %s", MAJOR_VERSION, MINOR_VERSION, PATCH_VERSION, (char*)WiFi.SSID().c_str(), (char*)WiFi.localIP().toString().c_str());
			DisplayString(TempString, EEP.lookdelaytime, false);
		};


	// ***************** END OF SETUP *************************************************************************


/******************************************************************************************************
******* ESP WEBSERVER PAGES FOR REQUESTS **************************************************************
*******************************************************************************************************
	*/

	server.on("/tmp", []() {
		ReadSensor();
		snprintf(RequestString, sizeof(RequestString), "%.1f", int_temp);
		server.send(200, "text/plain", RequestString);
		DebugInfo("TMP");
	});
	server.on("/hum", []() {
		ReadSensor();
		snprintf(RequestString, sizeof(RequestString), "%.1f", int_hum);
		server.send(200, "text/plain", RequestString);
	});
	server.on("/pre", []() {
		snprintf(RequestString, sizeof(RequestString), "%.1f", int_pressure);
		server.send(200, "text/plain", RequestString);
		DebugInfo("PRE");
	});
	server.on("/all", []() {
		ReadSensor();
		snprintf(RequestString, sizeof(RequestString), "%.1f|%.1f|%.1f|%.1f|%s", int_temp, EEP.tempmin, EEP.tempmax, int_hum, EEP.description);
		server.send(200, "text/plain", RequestString);
		DebugInfo("ALL");
	});
	server.on("/json", []() {
		JsonDocument doc;
		doc["hostname"] = Hostname;
		doc["description"] = EEP.description;
		doc["cur_temp"] = String(int_temp, 1);
		doc["cur_hum"] = String(int_hum, 1);
		doc["version"] = String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION);
		doc["led_blue"] = EEP.ledblue;						/* colour of the display emulation, for the app */
		doc["track24"] = EEP.minmaxenable;					/* true: min / max of today and all time are both shown */
		doc["show_abs"] = EEP.showabsminmax;				/* with tracking off: all time (true) or today (false) */
		doc["abs_min_temp"] = String(EEP.abstempmin, 1);
		doc["abs_max_temp"] = String(EEP.abstempmax, 1);
		doc["min_temp"] = String(EEP.tempmin, 1);
		BuildDateTimeString(EEP.mintime, false);
		doc["min_time"] = String(nowTime);
		doc["max_temp"] = String(EEP.tempmax, 1);
		BuildDateTimeString(EEP.maxtime, false);
		doc["max_time"] = String(nowTime);
		if(PSpresent) {
			doc["cur_pres"] = String(int_pressure, 1);
		}
		doc["prices"]["brentprice"] = String(brentPrice, 1);
		doc["prices"]["goldprice"] = String(goldPrice, 1);
		doc["prices"]["electricityprice"] = String(electricityPrice, 3);
		if (enableP1 && p1Valid) {
			doc["P1meter"]["power"] = String(p1Power, 0);							/* W used, negative while injecting */
			if (p1Tariff == 1) doc["P1meter"]["rate"] = "day";
			if (p1Tariff == 2) doc["P1meter"]["rate"] = "night";
		}
		String jsonOut;							/* not RequestString: that is only 384 bytes and the answer can be longer */
		serializeJsonPretty(doc, jsonOut);
		server.send(200, "text/plain", jsonOut);
		DebugInfo("JSON");
	});
	server.on("/stock", []() {
		JsonDocument doc;
		doc["description"] = "BRENT_OIL_US";
		doc["price"] = String(brentPrice, 1);
		doc["date"] = String(brentPriceDate);
		String jsonOut;							/* not RequestString: that is only 384 bytes and the answer can be longer */
		serializeJsonPretty(doc, jsonOut);
		server.send(200, "text/plain", jsonOut);
		DebugInfo("STOCK");
	});
	server.on("/gold", []() {
		JsonDocument doc;
		doc["description"] = "GOLD_PRICE_AEX";
		doc["price"] = String(goldPrice, 1);
		doc["date"] = String(goldPriceDate);
		String jsonOut;							/* not RequestString: that is only 384 bytes and the answer can be longer */
		serializeJsonPretty(doc, jsonOut);
		server.send(200, "text/plain", jsonOut);
		DebugInfo("GOLD");
	});
	server.on("/elec", []() {
		JsonDocument doc;
		doc["description"] = "EPEX_SPOT";
		doc["price"] = String(electricityPrice, 3);
		doc["date"] = String(electricityPriceDate);
		String jsonOut;							/* not RequestString: that is only 384 bytes and the answer can be longer */
		serializeJsonPretty(doc, jsonOut);
		server.send(200, "text/plain", jsonOut);
		DebugInfo("ELEC");
	});


	/******************************************************************************************************
	******* OVER THE AIR UPDATE ROUTINES  *****************************************************************
	*******************************************************************************************************
	*/

	ArduinoOTA.onStart([]() {
		Matrix.setFont(ExtASCII);
		Matrix.printf("Flash");
		delay(1000);
		if (Debug(D_OTAUPD)) TELNET.printf("OTA started\r\n");
	});
	ArduinoOTA.onEnd([]() {
		Matrix.printf("Done");
		delay(1000);
		EEP.lastupdate = now();
		EEP.updatestatus = true;
		HandleEEPROM(WRITE);
		if (Debug(D_OTAUPD)) TELNET.printf("OTA ended\r\n");
		Matrix.printf("Boot");
		delay(1000);
		HistSave();
		ESP.restart();
	});
	ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
		Matrix.printf("%d%%", progress / (total / 100));
	});
	ArduinoOTA.onError([](ota_error_t error) {
		Matrix.printf("Error %d", error);
		if (Debug(D_OTAUPD)) TELNET.printf("OTA error [%u]: ", error);
		if (error == OTA_AUTH_ERROR)    TELNET.println("Auth failed");
		else if (error == OTA_BEGIN_ERROR)   TELNET.println("Begin failed");
		else if (error == OTA_CONNECT_ERROR) TELNET.println("Connect failed");
		else if (error == OTA_RECEIVE_ERROR) TELNET.println("Receive failed");
		else if (error == OTA_END_ERROR)     TELNET.println("End failed");
	});

	/******************************************************************************************************
	******* ESP WEBSERVER PAGES FOR CONFIG ****************************************************************
	*******************************************************************************************************
	*/
	server.on("/", []() {
		SendMainPage();
	});
	server.on("/maintenance", []() {
		SendMaintenancePage();
	});
	server.on("/cloudrestore", []() {
		if (RestoreConfigFromCloud(false))
			SendResultPage("Restore from the cloud", "Cloud restore finished", "Settings from the cloud copy are now stored on the clock.", true, "/maintenance");
		else
			SendResultPage("Restore from the cloud", "Cloud restore failed", "Check the FTP settings in Setup, under Logging &amp; backup.", false, "/maintenance");
	});
	server.on("/cloudbackup", []() {
		if (SaveConfigToCloud(false))
			SendResultPage("Back up to the cloud", "Cloud backup finished", "Your settings were sent to the cloud.", true, "/maintenance");
		else
			SendResultPage("Back up to the cloud", "Cloud backup failed", "Check the FTP settings in Setup, under Logging &amp; backup.", false, "/maintenance");
	});
	server.on("/config", []() {
		ReadSensor();
		SendSetupPage();
	});
	server.on("/status", []() {
		SendStatusPage();
	});
	server.on("/hist", HTTP_GET, []() { HistSendJson(true); });	// last 24 hours for the chart on /nice
	server.on("/display", HTTP_GET, SendDisplayState);			// the pixels now on the LED display, for the emulation on the main page
	server.on("/nice", []() {
		SendTemperaturePage();
	});
	server.on("/log", []() {
		SendLogPage();
	});
	server.on("/logdata", HTTP_GET, []() {
		SendLogData();
	});
	server.on("/statusjson", HTTP_GET, []() {
		SendStatusJson();
	});
	server.on("/hexdump", []() {
		HandleEEPROM(READ);
		SendHexdumpPage();
	});
	server.on("/restore", HTTP_GET, []() {
		SendRestorePage();
	});
	server.on("/restore", HTTP_POST, []() {
		SendResultPage("Restore from a file", "Restore complete", "The settings from the file are now stored on the clock.", true, "/maintenance");
	}, [&]() {
		HTTPUpload& upload = server.upload();
		if (upload.status == UPLOAD_FILE_START) {
			WorkString.clear();
		}
		else if (upload.status == UPLOAD_FILE_WRITE) {
			/* currentSize is the size of this chunk only. A line may continue in the next chunk. */
			for (size_t i = 0; i < upload.currentSize; i++) {
				char c = (char)upload.buf[i];
				if (c == '\n') {
					RestoreLine(WorkString);
					WorkString.clear();
				}
				else if (c != '\r' && WorkString.length() < 300) WorkString += c;
			};
		}
		else if (upload.status == UPLOAD_FILE_END) {
			RestoreLine(WorkString);
			WorkString.clear();
			HandleEEPROM(WRITE);
		};
	});
	server.on("/backup", HTTP_GET, []() {
		SendBackupPage();
	});
	server.on("/backup", HTTP_POST, []() {
		BuildConfig();
		snprintf(workChar, sizeof(workChar), "attachment; filename=%s.cnf", Hostname);
		server.sendHeader("Content-Disposition", workChar);
		server.send(200, "application/text", fileString);
		fileString.clear();
	});
	server.on("/fetchprices", HTTP_POST, []() {				/* the buttons of the Prices section: read one price now, whatever the schedule says */
		char line[160], why[48];
		String w = server.arg("w");
		priceCode = 0;
		if (w == "stock") {
			if (EEP.getstockexternal) GetStockExchangeExternal(); else GetStockExchange("BRENT_CRUDE_USD");
			snprintf(line, sizeof(line), "Brent oil %.1f $ (%s)", brentPrice, brentPriceDate[0] ? brentPriceDate : "not read");
		}
		else if (w == "gold") {
			if (EEP.getgoldexternal) GetGoldPriceExternal(); else GetGoldPrice();
			snprintf(line, sizeof(line), "Gold %.1f (%s)", goldPrice, goldPriceDate[0] ? goldPriceDate : "not read");
		}
		else if (w == "elec") {
			if (EEP.getelecexternal) GetElectricityPriceExternal(); else GetElectricityPrice();
			snprintf(line, sizeof(line), "Electricity %.3f (%s)", electricityPrice, electricityPriceDate[0] ? electricityPriceDate : "not read");
		}
		else if (w == "p1") {
			GetP1Meter();
			if (p1Valid) snprintf(line, sizeof(line), "P1 meter %.0f W, peak %.0f W", p1Power, p1Peak);
			else strcpy(line, "P1 meter not read");
		}
		else if (w == "p1sql") {
			if (WriteP1ToSql()) snprintf(line, sizeof(line), "Saved to SQL: %.2f kW, %.1f V, %.2f A, peak %.2f kW", p1Power / 1000.0, p1Volt, p1Amp, p1Peak / 1000.0);
			else strcpy(line, "Not saved to SQL");
		}
		else if (w == "pricesql") {
			if (WritePricesToSql()) snprintf(line, sizeof(line), "Saved to SQL: oil %.1f, gold %.1f, power %.3f", brentPrice, goldPrice, electricityPrice);
			else strcpy(line, "Not saved to SQL");
		}
		else if (w == "push" || w == "push2") {
			uint8_t which = (w == "push2") ? 1 : 0;
			if (!PushConfigured(which)) { server.send(200, "text/plain", "Fill in the user key and the application token first."); return; }
			priceCode = PushTest(which);
			strcpy(line, (priceCode == 200) ? "Test message sent" : "Test message not sent");
		}
		else strcpy(line, "Unknown price");
		if (priceCode == HTTP_CODE_OK) strcpy(why, "HTTP 200 OK");
		else if (priceCode > 0) snprintf(why, sizeof(why), "HTTP %d", priceCode);
		else if (priceCode == -1) strcpy(why, "no connection");
		else if (priceCode == -97) strcpy(why, "no price in the answer");
		else if (priceCode == -98) strcpy(why, "answer is not valid JSON");
		else if (priceCode == -96) strcpy(why, "SQL write failed, see the telnet log");
		else if (priceCode == -95) strcpy(why, "no table name");
		else if (priceCode == -94) strcpy(why, "no column chosen");
		else if (priceCode < 0) snprintf(why, sizeof(why), "error %d %s", priceCode, HTTPClient::errorToString(priceCode).c_str());
		else strcpy(why, "no answer");
		strncat(line, " - ", sizeof(line) - strlen(line) - 1);
		strncat(line, why, sizeof(line) - strlen(line) - 1);
		server.send(200, "text/plain", line);
		DebugInfo("FETCHPRICES");
	});
	server.on("/p1token", HTTP_POST, []() {
		if (!enableP1) { server.send(404, "text/plain", "off|No P1 meter on this clock"); return; }
		/* asks the P1 meter (API v2) for a token. The meter only hands one out just after its button has been pressed,
		   so the setup page asks again every few seconds until it gets one. The answer is "status|text". */
		char url[90], body[80], user[32];
		const char* host = EEP.p1url;
		String name = server.arg("name");
		String reply;
		size_t u = 0;
		for (size_t i = 0; i < name.length() && u < 30; i++) {
			char ch = name[i];
			if (isalnum((unsigned char)ch) || ch == '_' || ch == '-') user[u++] = ch;
		}
		user[u] = 0;
		if (u == 0) { server.send(200, "text/plain", "err|Give a user name with letters and digits."); return; }
		if (host[0] == 0) { server.send(200, "text/plain", "err|Enter the meter address and save it first."); return; }
		if (strncmp(host, "http://", 7) == 0) host += 7;
		if (strncmp(host, "https://", 8) == 0) host += 8;
		snprintf(url, sizeof(url), "https://%s/api/user", host);
		snprintf(body, sizeof(body), "{\"name\":\"local/%s\"}", user);
		static uint32_t tokenLast = 0;		/* counts the requests of one session, to follow them in the telnet log */
		static uint16_t tokenTries = 0;
		if (tokenTries == 0 || (millis() - tokenLast) > 15000) tokenTries = 0;
		tokenTries++;
		tokenLast = millis();
		if (Debug(D_P1METER)) TELNET.printf(F("Token request %u for local/%s\r\n"), tokenTries, user);
		if (Debug(D_P1METER)) TELNET.printf(F("Token URL = %s\r\n"), url);
		WiFiClientSecure sclient;		/* declared before the HTTPClient, see GetRelayTemperature */
		HTTPClient http;
		sclient.setInsecure();
		http.setTimeout(6000);
		http.setConnectTimeout(6000);
		if (!http.begin(sclient, url)) reply = "err|Could not open the connection to the meter.";
		else {
			http.addHeader("Content-Type", "application/json");
			http.addHeader("X-Api-Version", "2");
			int code = http.POST(body);
			if (Debug(D_P1METER)) TELNET.printf(F("Token request %u: HTTP return code = (%d)\r\n"), tokenTries, code);
			if (code > 0) {
				String answer = http.getString();
				if (code == HTTP_CODE_OK) {
					JsonDocument doc;
					deserializeJson(doc, answer);
					const char* tk = doc["token"] | "";
					if (tk[0]) {
						reply = String("ok|") + tk;
						if (Debug(D_P1METER)) TELNET.printf(F("Token received (%u characters), the setup page saves it\r\n"), (unsigned)strlen(tk));
						tokenTries = 0;
					}
					else {
						reply = "err|The meter answered without a token.";
						if (Debug(D_P1METER)) TELNET.println(F("The meter answered without a token"));
					}
				}
				else if (code == 403 && answer.indexOf("creation-not-enabled") >= 0) {
					reply = "wait|";
					if (Debug(D_P1METER)) TELNET.println(F("Waiting for the button on the P1 meter, press it briefly (less than 2 seconds)"));
				}
				else {
					reply = "err|The meter answered HTTP " + String(code) + " " + answer;
					if (Debug(D_P1METER)) TELNET.printf(F("The meter refused the request: HTTP %d\r\n"), code);
					tokenTries = 0;
				}
			}
			else {
				reply = "err|No connection to the meter (" + http.errorToString(code) + ")";
				if (Debug(D_P1METER)) TELNET.printf(F("No connection to the meter: %s\r\n"), http.errorToString(code).c_str());
				tokenTries = 0;
			}
		}
		http.end();
		server.send(200, "text/plain", reply);
	});
	server.on("/reset", []() {
		ReadSensor();
		if (timeStatus() == timeSet) {
			tme = now();
			EEP.tempmin = int_temp;			/* the daily range restarts too, otherwise it could end up wider than the all time range */
			EEP.tempmax = int_temp;
			EEP.mintime = tme;
			EEP.maxtime = tme;
			EEP.abstempmin = int_temp;
			EEP.abstempmax = int_temp;
			EEP.absmintime = tme;
			EEP.absmaxtime = tme;
			HandleEEPROM(WRITE);
			SendResultPage("Minimum and maximum", "Minimum and maximum are reset", "They start again from the current temperature.", true);
		}
		else {
			SendResultPage("Minimum and maximum", "Not reset", "The clock has no time sync yet.", false);
		};
	});
	server.on("/setup", []() {
		int argnumb = 0;
		int offset;
		do {
			const String name = server.argName(argnumb);
			const String val = server.arg(argnumb);
			if (Debug(D_WEBSETUP)) {
				TELNET.print(F("|"));
				TELNET.print(name);
				TELNET.print("|=|");
				TELNET.print(val);
				TELNET.println("|");
			};
			if (name == "language")			EEP.language = val.toInt();
			if (name == "pressuresql")		EEP.pressuresql = val.toInt();
			if (name == "sqlactive") 		EEP.sqlactive = val.toInt();
			if (name == "minmaxenable")		EEP.minmaxenable = val.toInt();
			if (name == "saveminmaxsql")	EEP.saveminmaxsql = val.toInt();
			if (name == "showabsminmax")	EEP.showabsminmax = val.toInt();
			if (name == "extport")			EEP.extport = val.toInt();
			if (name == "optport")			EEP.optport = val.toInt();
			if (name == "airport")			EEP.airport = val.toInt();
			if (name == "sunport")		    EEP.sunport = val.toInt();
			if (name == "showmainslogan")	EEP.showmainslogan = val.toInt();
			if (name == "showguestslogan")	EEP.showguestslogan = val.toInt();
			if (name == "addother")			EEP.addother = val.toInt();
			if (name == "showext")			EEP.showext = val.toInt();
			if (name == "showaqi")			EEP.showaqi = val.toInt();
			if (name == "showaqilong")		EEP.showaqilong = val.toInt();
			if (name == "showaqifill")		EEP.showaqifill = val.toInt();
			if (name == "aqionlyfrom")		EEP.aqionlyfrom = val.toInt();
			if (name == "showtvoc")			EEP.showtvoc = val.toInt();
			if (name == "showeco2")			EEP.showeco2 = val.toInt();
			if (name == "showtime")			EEP.showtime = val.toInt();
			if (name == "showtemp")			EEP.showtemp = val.toInt();
			if (name == "showhum")			EEP.showhumidity = val.toInt();
			if (name == "showopt")			EEP.showopt = val.toInt();
			if (name == "showlogo")			EEP.showlogo = val.toInt();
			if (name == "mainsloganloops")	EEP.mainsloganloops = val.toInt();
			if (name == "guestsloganloops")	EEP.guestsloganloops = val.toInt();
			if (name == "pressureshow")		EEP.pressureshow = val.toInt();
			if (name == "pressurereference")EEP.pressurereference = val.toInt();
			if (name == "pressurelocation")	EEP.pressurelocation = val.toInt();
			if (name == "pressureloops")	EEP.pressureloops = val.toInt();
			if (name == "scrollmodein")		EEP.scrollmodein = val.toInt();
			if (name == "scrollmodeout")	EEP.scrollmodeout = val.toInt();
			if (name == "autosearchext") 	EEP.autosearchext = val.toInt();
			if (name == "autosearchair") 	EEP.autosearchair = val.toInt();
			if (name == "autosearchsun") 	EEP.autosearchsun = val.toInt();
			if (name == "master")			EEP.master = val.toInt();
			if (name == "runspeed")			EEP.runspeed = val.toInt();
			if (name == "scrollspeed")		EEP.scrollspeed = val.toInt();
			if (name == "humcycles")		EEP.humidityloops = val.toInt();
			if (name == "tmpcor") 			EEP.cortmp = val.toFloat();
			if (name == "humcor") 			EEP.corhum = val.toFloat();
			if (name == "lumlow") 			EEP.lumlow = val.toInt();
			if (name == "lumhigh")			EEP.lumhigh = val.toInt();
			if (name == "pressuremode")		EEP.pressuremode = val.toInt();
			if (name == "showdate")			EEP.showdate = val.toInt();
			if (name == "datemode")			EEP.datemode = val.toInt();
			if (name == "dateloops")		EEP.dateloops = val.toInt();
			if (name == "displaytest")		EEP.displaytest = val.toInt();
			if (name == "longitude") 	    EEP.longitude = val.toFloat();
			if (name == "latitude") 	    EEP.latitude = val.toFloat();
			if (name == "gmt")           	EEP.gmt = val.toInt();
			if (name == "usesunstatus")     EEP.usesunstatus = val.toInt();
			if (name == "wifitosql")     	EEP.wifitosql = val.toInt();
			if (name == "resetwifi")		EEP.resetwifi = val.toInt();
			if (name == "debug")			debug = val.toInt();
			if (name == "showifi")			wifisignal = val.toInt();
			if (name == "updateenable")		EEP.updateenable = val.toInt();
			if (name == "updateforced")		EEP.updateforced = val.toInt();
			if (name == "lastupdate")		EEP.lastupdate = val.toInt();
			if (name == "showsunpower")		EEP.showsunpower = val.toInt();
			if (name == "license") {
				String k = val;
				k.trim();
				k.toUpperCase();
				k.toCharArray(EEP.license, sizeof(EEP.license));
				licensedP1 = LicenseP1Valid();
				if (licensedP1) enableP1 = true;		// active right away; a removed key switches it off after a restart
			}
			if (enableP1 && name == "showp1")			EEP.showp1 = val.toInt();
			if (enableP1 && name == "showp1peak")		EEP.showp1peak = val.toInt();
			if (enableP1 && name == "p1url")			val.toCharArray(EEP.p1url, sizeof(EEP.p1url));
			if (enableP1 && name == "p1sql")			EEP.p1sql = val.toInt();
			if (enableP1 && name == "p1v2")				EEP.p1v2 = val.toInt();
			if (enableP1 && name == "caprate")			EEP.caprate = val.toFloat();
			if (enableP1 && name == "capvat")			EEP.capvat = val.toFloat();
			if (enableP1 && name == "capmonth")			EEP.capmonth = constrain(val.toInt(), 1, 12);
			if (name == "pushuser")			{ String v = val; v.trim(); v.toCharArray(EEP.pushuser, sizeof(EEP.pushuser)); }
			if (name == "pushtoken")		{ String v = val; v.trim(); v.toCharArray(EEP.pushtoken, sizeof(EEP.pushtoken)); }
			if (name == "pushtoken2")		{ String v = val; v.trim(); v.toCharArray(EEP.pushtoken2, sizeof(EEP.pushtoken2)); }
			if (name == "pushdevice")		{ String v = val; v.trim(); v.toCharArray(EEP.pushdevice, sizeof(EEP.pushdevice)); }
			if (name == "pushtemp")			EEP.pushtemp = val.toInt();
			if (name == "pushtmax")			EEP.pushtmax = constrain(val.toFloat(), -40.0f, 80.0f);
			if (name == "pushtmin")			EEP.pushtmin = constrain(val.toFloat(), -40.0f, 80.0f);
			if (name == "pushrepeat")		EEP.pushrepeat = constrain(val.toInt(), 0, 1440);
			if (name == "pushp1")			EEP.pushp1 = val.toInt();
			if (name == "pushp1poll")		EEP.pushp1poll = constrain(val.toInt(), 10, 60);
			if (name == "pushp1wait")		EEP.pushp1wait = constrain(val.toInt(), 30, 600);
			if (name == "pushp1step")		EEP.pushp1step = constrain(val.toInt(), 0, 5000);
			if (name == "pushp1limit")		EEP.pushp1limit = constrain(val.toInt(), 0, 20000);
			if (enableP1 && name == "p1token")			val.toCharArray(EEP.p1token, sizeof(EEP.p1token));
			if (enableP1 && name == "p1sqltable")		val.toCharArray(EEP.p1sqltable, sizeof(EEP.p1sqltable));
			if (enableP1 && name == "p1sqlfreq") {
				EEP.p1sqlfreq = val.toInt();
				if (EEP.p1sqlfreq < 1) EEP.p1sqlfreq = 1;
				if (EEP.p1sqlfreq > 1440) EEP.p1sqlfreq = 1440;
			};
			if (name == "pricesql")			EEP.pricesql = val.toInt();
			if (name == "pricesqltable")	val.toCharArray(EEP.pricesqltable, sizeof(EEP.pricesqltable));
			if (name == "pricesqloil")		EEP.pricesqloil = val.toInt();
			if (name == "pricesqlgold")		EEP.pricesqlgold = val.toInt();
			if (name == "pricesqlpower")	EEP.pricesqlpower = val.toInt();
			if (name == "pricesqlfreq")		EEP.pricesqlfreq = constrain(val.toInt(), 5, 1440);
			if (name == "usedynamicmdns")	EEP.usedynamicmdns = val.toInt();
			if (name == "showsuntime")		EEP.showsuntime = val.toInt();
			if (name == "showstock")		EEP.showstock = val.toInt();
			if (name == "showtimeinhtml")	EEP.showtimeinhtml = val.toInt();
			if (name == "addpressure")		EEP.addpressure = val.toInt();
			if (name == "aqifont")			EEP.aqifont = val.toInt();
			if (name == "prevsearchext")	prevsearchext = val.toInt();
			if (name == "getstockexternal")	EEP.getstockexternal = val.toInt();
			if (name == "stockport")		EEP.stockport = val.toInt();
			if (name == "showgold")			EEP.showgold = val.toInt();
			if (name == "getgoldexternal")	EEP.getgoldexternal = val.toInt();
			if (name == "showelectricity")	EEP.showelectricity = val.toInt();
			if (name == "getelecexternal")	EEP.getelecexternal = val.toInt();
			if (name == "elecport")			EEP.elecport = val.toInt();
			if (name == "elecurl")			val.toCharArray(EEP.elecurl, sizeof(EEP.elecurl));
			if (name == "goldurl")			val.toCharArray(EEP.goldurl, sizeof(EEP.goldurl));
			if (name == "goldapikey")		val.toCharArray(EEP.goldapikey, sizeof(EEP.goldapikey));
			if (name == "stockurl")			val.toCharArray(EEP.stockurl, sizeof(EEP.stockurl));
			if (name == "stockapikey") 		val.toCharArray(EEP.stockapikey, sizeof(EEP.stockapikey));
			if (name == "sunurl")			val.toCharArray(EEP.sunurl, sizeof(EEP.sunurl));
			if (name == "ntp")				val.toCharArray(EEP.ntpserver, sizeof(EEP.ntpserver));
			if (name == "tz") 				val.toCharArray(EEP.timezone, sizeof(EEP.timezone));
			if (name == "title")			val.toCharArray(EEP.description, sizeof(EEP.description));
			if (name == "exturl")			val.toCharArray(EEP.exturl, sizeof(EEP.exturl));
			if (name == "airurl")			val.toCharArray(EEP.airurl, sizeof(EEP.airurl));
			if (name == "opturl")			val.toCharArray(EEP.opturl, sizeof(EEP.opturl));
			if (name == "opttitle")		val.toCharArray(EEP.opttitle, sizeof(EEP.opttitle));
			if (name == "ledblue")		EEP.ledblue = val.toInt();
			if (name == "showemu")		EEP.showemu = val.toInt();
			if (name == "userelay")		EEP.userelay = val.toInt();
			if (name == "useoptrelay")	EEP.useoptrelay = val.toInt();
			if (name == "useairrelay")	EEP.useairrelay = val.toInt();
			if (name == "airname")		val.toCharArray(EEP.airname, sizeof(EEP.airname));
			if (name == "relayurl")		val.toCharArray(EEP.relayurl, sizeof(EEP.relayurl));
			if (name == "optname")		val.toCharArray(EEP.optname, sizeof(EEP.optname));
			if (name == "pressureurl")		val.toCharArray(EEP.pressureurl, sizeof(EEP.pressureurl));
			if (name == "mainslogan")		val.toCharArray(EEP.mainslogan, sizeof(EEP.mainslogan));
			if (name == "guestslogan")		val.toCharArray(EEP.guestslogan, sizeof(EEP.guestslogan));
			if (name == "sqlserver")		val.toCharArray(EEP.sqlserver, sizeof(EEP.sqlserver));
			if (name == "sqltable") 		val.toCharArray(EEP.sqltable, sizeof(EEP.sqltable));
			if (name == "sqltableM") 		val.toCharArray(EEP.sqltableM, sizeof(EEP.sqltableM));
			if (name == "sqluser") 			val.toCharArray(EEP.sqluser, sizeof(EEP.sqluser));
			if (name == "sqlpswd") 			val.toCharArray(EEP.sqlpswd, sizeof(EEP.sqlpswd));
			if (name == "ftpserver") 		val.toCharArray(EEP.ftpserver, sizeof(EEP.ftpserver));
			if (name == "ftpuser") 			val.toCharArray(EEP.ftpuser, sizeof(EEP.ftpuser));
			if (name == "ftppswd") 			val.toCharArray(EEP.ftppswd, sizeof(EEP.ftppswd));
			if (name.startsWith("hcolor")) {
				int ci = name.charAt(6) - '0';
				if (ci >= 0 && ci < 6) val.toCharArray(EEP.htmlcolors[ci], sizeof(EEP.htmlcolors[0]));
			};
			if (name == "font") {
				EEP.font = val.toInt();
				Matrix.displayReset();
				switch (EEP.font) {
				case 1:	Matrix.setFont(NULL); break;
				case 2:	Matrix.setFont(ExtASCII); break;
				case 3:	Matrix.setFont(WoeperFonts); break;
				case 4:	Matrix.setFont(Segments); break;
				};
			};
			if (name == "settime") {
				val.toCharArray(arrayToStore, sizeof(arrayToStore));
				setTime(ConvertToTimeElement(arrayToStore, true));
			};
			if (name.charAt(0) == 'H') {
				if (sscanf(name.c_str(), "H%d", &offset) == 1 && offset >= 0 && offset < 24)
					EEP.brightness[offset] = val.toInt();
			};
			if (name == "lookdelayother") {
				EEP.lookdelayother = val.toInt();
				if (EEP.lookdelayother > 5000) EEP.lookdelayother = 5000;
				if (EEP.lookdelayother < 0) EEP.lookdelayother = 500;
			};
			if (name == "lookdelaytime") {
				EEP.lookdelaytime = val.toInt();
				if (EEP.lookdelaytime > 8000) EEP.lookdelaytime = 8000;
				if (EEP.lookdelaytime < 0) EEP.lookdelaytime = 500;
			};
			if (name == "hidedelay") {
				EEP.hidedelay = val.toInt();
				if (EEP.hidedelay > 1000) EEP.hidedelay = 1000;
				if (EEP.hidedelay < 0) EEP.hidedelay = 10;
			};
			if (name == "reboot") {
				if (val.toInt() == 1) {
					HandleEEPROM(WRITE);
					SendResultPage("Restart", "Restarting the clock", "It is back in about 15 seconds.", true);
					delay(5000);
					HistSave();
					ESP.restart();
				};
			};
		} while (argnumb++ < (server.args() - 1));
		HandleEEPROM(WRITE);
		SendResultPage("Setup", "Settings saved", "Your changes are stored on the clock.", true);
	});
}

/******************************************************************************************************
******* MAIN PROGRAM LOOP *****************************************************************************
*******************************************************************************************************
*/
void loop(void)
{
	WdtFeed();
	if (needconfigrestore) {
		if (RestoreConfigFromCloud(false))
			needconfigrestore = false;
	};
	if (Debug(D_MAINLOOP)) TELNET.printf("eClock ID = %s\r\n", MyID);
	if (Debug(D_MAINLOOP)) TELNET.printf(F("IP Address = %s\r\n"), WiFi.localIP().toString().c_str());
	if (Debug(D_MAINLOOP)) TELNET.printf(F("Live time = %s\r\n"), GetLiveTime().c_str());
	if (Debug(D_MAINLOOP)) TELNET.printf(F("Free heap = %d\r\n"), ESP.getFreeHeap());
	if (Debug(D_MAINLOOP)) TELNET.print(F("Time status = "));
	if (debug) {
		if (timeStatus() == timeNotSet)  TELNET.println(F("NOT SET"));
		if (timeStatus() == timeNeedsSync) TELNET.println(F("NEED SYNC"));
		if (timeStatus() == timeSet)  TELNET.println(F("SYNCED"));
	};

	//******************************************************* Display Main Slogan 
	Stage(STG_SLOGAN);
	if (EEP.showmainslogan)
		if (mainsloganloops++ >= EEP.mainsloganloops) {
			if (strlen(EEP.mainslogan) != 0) {
				SetLuminance();
				ProcessSlogan(EEP.mainslogan);
				DisplayString(SloganResult, EEP.lookdelayother, false);
				LookDelay(EEP.hidedelay, false);
			};
			mainsloganloops = 1;
		};
	//******************************************************* Display Secondary Slogan 
	Stage(STG_SLOGAN);
	if (EEP.showguestslogan)
		if (guestsloganloops++ >= EEP.guestsloganloops) {
			if (strlen(EEP.guestslogan) != 0) {
				SetLuminance();
				ProcessSlogan(EEP.guestslogan);
				DisplayString(SloganResult, EEP.lookdelayother, false);
				LookDelay(EEP.hidedelay, false);
			};
			guestsloganloops = 1;
		};
	//******************************************************* Display Date and Time 
	Stage(STG_DATE);
	if (EEP.showdate)
		if (dateloops++ >= EEP.dateloops) {
			if (!EEP.datemode) {
				SetLuminance();
				DisplayShortDateToDisplay(now(), true);
				LookDelay(EEP.hidedelay, false);
			};
			if (EEP.datemode) {
				SetLuminance();
				DisplayLongDateToDisplay(now());
				LookDelay(EEP.hidedelay, false);
			};
			dateloops = 1;
		};
	//******************************************************* Display Time 
	Stage(STG_TIME);
	if (EEP.showtime) {
		SetLuminance();
		DisplayTimeToMatrix();
		LookDelay(EEP.hidedelay, false);
	};
	//******************************************************* Display Internal Temperature 
	Stage(STG_TEMPERATURE);
	if (EEP.showtemp) {
		SetLuminance();
		DisplayTempToMatrix(int_temp);
		LookDelay(EEP.hidedelay, false);
	};
	//*********************************************** Display External Temperature 
	if (EEP.showext) {
		SetLuminance();
		DisplayTempToMatrix(ext_temp);
		LookDelay(EEP.hidedelay, false);
	};
	//*********************************************** Display Optional Temperature 
	if (EEP.showopt) {
		SetLuminance();
		DisplayTempToMatrix(opt_temp);
		LookDelay(EEP.hidedelay, false);
	};
	//******************************************************* Display AQI
	Stage(STG_AIR_QUALITY);
	if (EEP.showaqi)
		if (AQI >= EEP.aqionlyfrom) {
			SetLuminance();
			DisplayAirQualityToDisplay(AQI, EEP.showaqilong, EEP.showaqifill);
		}
	//******************************************************* Display TVOC 
	Stage(STG_AIR_VALUES);
	if (EEP.showtvoc) {
		SetLuminance();
		DisplayeTVOCToMatrix();
		LookDelay(EEP.hidedelay, false);
	};
	//******************************************************* Display eCO2 
	if (EEP.showeco2) {
		SetLuminance();
		DisplayeCO2ToMatrix();
		LookDelay(EEP.hidedelay, false);
	};
	//******************************************************* Display Humidity 
	Stage(STG_HUMIDITY);
	if (loops++ >= (EEP.humidityloops)) {
		if (EEP.showhumidity) {
			SetLuminance();
			DisplayHumidityToMatrix(int_hum);
			LookDelay(EEP.hidedelay, false);
		};
		loops = 1;
	};
	//******************************************************* Display Pressure 
	Stage(STG_PRESSURE);
	if (pressureloops++ >= (EEP.pressureloops)) {
		if (EEP.pressureshow) {
			SetLuminance();
			DisplayPressureToMatrix(int_pressure);
			LookDelay(EEP.hidedelay, false);
		};
		pressureloops = 1;
	};
	//******************************************************* Display SunPower 
	Stage(STG_PRICES);
	if (EEP.showsunpower) {
		SetLuminance();
		DisplaySunPowerToMatrix();
		LookDelay(EEP.hidedelay, false);
	};

	//******************************************************* Display P1 meter 
	if (enableP1 && EEP.showp1 && p1Valid) {
		SetLuminance();
		DisplayP1PowerToMatrix();
		LookDelay(EEP.hidedelay, false);
	};
	if (enableP1 && EEP.showp1peak && p1Valid) {
		SetLuminance();
		DisplayP1PeakToMatrix();
		LookDelay(EEP.hidedelay, false);
	};

	//******************************************************* Display Brent Oil price 
	if (EEP.showstock) {
		SetLuminance();
		DisplayBrentOilPriceToMatrix();
		LookDelay(EEP.hidedelay, false);
	};

	//******************************************************* Display Gold price 
	if (EEP.showgold) {
		SetLuminance();
		DisplayGoldPrice();
		LookDelay(EEP.hidedelay, false);
	};

	//******************************************************* Display Electricity price 
	if (EEP.showelectricity) {
		SetLuminance();
		DisplayElectricityPrice();
		LookDelay(EEP.hidedelay, false);
	};
	//******************************************************* Display Wifi Signal 
	Stage(STG_WIFI_SIGNAL);
	if (wifisignal) {
		SetLuminance();
		DisplayWifiSignalToMatrix();
		LookDelay(EEP.hidedelay, false);
	};

}


/******************************************************************************************************
** WRITE TO SQL WITH RETRY ****************************************************************************
*******************************************************************************************************
*/
static bool WriteSqlRetry(bool pressure, bool wifi, bool minmax, bool dominmax) {
	for (uint8_t attempt = 0; attempt < 3; attempt++) {
		sqlLastTry = now();
		if (writeToSQL(pressure, wifi, minmax, dominmax)) { sqlLastResult = true; sqlLastOk = sqlLastTry; return true; }
		delay(1000);
	};
	sqlLastResult = false;
	return false;
}

/******************************************************************************************************
******* DURING LOOKDELAY HANDLE CLIENTS ***************************************************************
*******************************************************************************************************
*/
static void LookDelay(int lookdelay, bool handle) {

	unsigned long Pmillis;
	char t[64];
	char h[64];

	Pmillis = millis();
	while ((millis() - Pmillis) < lookdelay) {
		WdtFeed();
		SerialAndTelnet.handle();
		ArduinoOTA.handle();
		server.handleClient();
		StreamPump();
		if (!debugBootOff && millis() > DEBUG_BOOT_HOURS * 3600000UL) {	/* debug starts on at the boot and is switched off after one hour */
			debugBootOff = true;
			if (logPageActive) debugBeforeLog = false;					/* the log page keeps it on while it is open */
			else debug = false;
		};
		if (logPageActive && millis() - logPageLast > LOG_PAGE_TIMEOUT) {	/* the /log page was left */
			logPageActive = false;
			debug = debugBeforeLog;
		};
		delay(1);						/* lets the other tasks run instead of spinning at full speed */
		if (enableP1 && EEP.pushp1 && EEP.p1url[0] && EEP.pushp1poll < 60 && (millis() - p1FastMs) >= (uint32_t)EEP.pushp1poll * 1000UL) {
			p1FastMs = millis();					/* faster P1 reading for the peak alarm, between the minute readings */
			GetP1Meter();
			NotifyP1();
		}
		if (handle)
			if (minute() != lastminute) {
				lastminute = minute();
				if (EEP.updateforced) CheckIfUpdatePossible(true);
				if (minute() == 0) CheckSunSetSunRise(daylightsavingstate);
				ReadSensor();
				snprintf(t, 64, "%.1f °C", int_temp);
				snprintf(h, 64, "%.1f %%", int_hum);
				MDNS.addServiceTxt("http", "tcp", "Temperature", (const char*)t);
				MDNS.addServiceTxt("http", "tcp", "Humidity", (const char*)h);
				BuildDateTimeString(BootTime, true);
				MDNS.addServiceTxt("http", "tcp", "Boot Time", (const char*)nowTime);
				snprintf(t, 64, "%d Days %d Hours %d Minutes", Bootuptime_day, Bootuptime_hour, Bootuptime_min);
				MDNS.addServiceTxt("http", "tcp", "Up Time", (const char*)t);
				if (EEP.showsunpower)  GetSunPower();
				if (enableP1 && EEP.p1url[0]) GetP1Meter();		/* every minute: it also feeds the month peak page (peak of the month, quarter hour average) */
				NotifyMinute();								/* Pushover: temperature and P1 peak alarms */
				if (EEP.showaqi || EEP.showtvoc || EEP.showeco2 || EEP.showmainslogan || EEP.showguestslogan) GetAirQuality();
				if (EEP.showext || EEP.showmainslogan || EEP.showguestslogan) GetExternalTemperature();
				if (EEP.showopt || EEP.showmainslogan || EEP.showguestslogan) GetOptionalTemperature();
				if (EEP.pressuremode == 1) if (PSpresent) GetSensorPressure(EEP.pressurereference);
				if (EEP.pressureshow || EEP.showmainslogan || EEP.showguestslogan) {
					if (EEP.pressuremode == 2)  GetPressureFromEclock();
					if (EEP.pressuremode == 3) if ((minute() % 15) == 0) GetWebPressure();
				};
				if (hour() >= 7 && hour() <= 22)
					if (weekday() >= 2 && weekday() <= 6)		/* TimeLib: 1 = Sunday, so 2 to 6 is Monday to Friday */
						if ((minute() % 30) == 0) {
							if (EEP.showstock || EEP.showmainslogan || EEP.showguestslogan)
								if (EEP.getstockexternal == false) GetStockExchange("BRENT_OIL_USD");
							if (EEP.showgold || EEP.showmainslogan || EEP.showguestslogan)
								if (EEP.getgoldexternal == false) GetGoldPrice();
						};
				if ((minute() % 30) == 0) {
					if (EEP.showelectricity || EEP.showmainslogan || EEP.showguestslogan)
						if (EEP.getelecexternal == false) GetElectricityPrice();
				};
				if ((minute() % 30) == 1) {
					if (EEP.showstock || EEP.showmainslogan || EEP.showguestslogan)
						if (EEP.getstockexternal == true) GetStockExchangeExternal();
					if (EEP.showgold || EEP.showmainslogan || EEP.showguestslogan)
						if (EEP.getgoldexternal == true) GetGoldPriceExternal();
					if (EEP.showelectricity || EEP.showmainslogan || EEP.showguestslogan)
						if (EEP.getelecexternal == true) GetElectricityPriceExternal();
				};
				if (minute() == 0 && hour() != 0) {
					if (EEP.minmaxenable == true)
					{
						WriteSqlRetry(EEP.pressuresql, EEP.wifitosql, EEP.saveminmaxsql, true);
					};
				};
				if (hour() == 23 && minute() == 59)
					if (EEP.minmaxenable == true) {
						WriteSqlRetry(EEP.pressuresql, EEP.wifitosql, EEP.saveminmaxsql, true);
						EEP.tempmin = int_temp;
						EEP.tempmax = int_temp;
						tme = now();
						EEP.mintime = tme;
						EEP.maxtime = tme;
						HandleEEPROM(WRITE);
					};
				if ((minute() % 5) == 0) {
					if (EEP.sqlactive) {
						WriteSqlRetry(EEP.pressuresql, EEP.wifitosql, EEP.saveminmaxsql, false);
					};
				};
				if (enableP1 && EEP.p1sql && EEP.p1sqlfreq > 0 && ((hour() * 60 + minute()) % EEP.p1sqlfreq) == 0) WriteP1ToSql();
				if (EEP.pricesql && EEP.pricesqlfreq > 0 && ((hour() * 60 + minute() + 1438) % 1440 % EEP.pricesqlfreq) == 0) WritePricesToSql();		/* 2 minutes after the price reads at :00 and :30 */
				if ((minute() % 20) == 2) {
					if (Bootuptime_min > 5)
						CheckIfUpdatePossible(false);
					if ((EEP.updatestatus) && (Bootuptime_min > 1)) {
						EEP.updatestatus = false;
						HandleEEPROM(WRITE);
						SendConfigToSQL();
					};
				};
				if (minute() == 30) {								/* hourly: what the chart history holds, and LittleFS */
					HistLogState("hourly");
					HistLogFs("hourly");
				};
				if ((minute() % 20) == 3) {
					RestoreConfigFromCloud(true);
					SaveConfigToCloud(true);
				};
			};
	};
}

/******************************************************************************************************
******* SET LUMINANCE *********************************************************************************
*******************************************************************************************************
*/
static void SetLuminance(void) {

	int ch = hour();

	if (EEP.brightness[ch] == 0) {
		Matrix.displayShutdown(true);
	};
	if (EEP.brightness[ch] == 1) {
		Matrix.displayShutdown(false);
		Matrix.setIntensity(EEP.lumlow);
	};
	if (EEP.brightness[ch] == 2) {
		Matrix.displayShutdown(false);
		Matrix.setIntensity(EEP.lumhigh);
	};
}

/******************************************************************************************************
******* READ SENSOR VALUES ****************************************************************************
*******************************************************************************************************
*/
static void ReadSensor(void)
{
	int counter = 0;
	bool save = false;

	if ((sensortype == SENSOR_AHT10) || (sensortype == SENSOR_AHT20)) {
		sensors_event_t humidity, temp;
		AHT.getEvent(&humidity, &temp);
		int_temp = temp.temperature;
		int_hum = humidity.relative_humidity;
	};
	if (sensortype == SENSOR_AM2302) {
		do {
			counter++;
			int_hum = dht.readHumidity();
			int_temp = dht.readTemperature();
			if (isnan(int_hum) || isnan(int_temp) || int_hum > 100) delay(2000);
			if (counter >= 5) {
				int_temp = int_temp_prev;
				int_hum = int_hum_prev;
				break;
			};
		} while (isnan(int_hum) || isnan(int_temp) || int_hum > 100);
	};
	int_temp_prev = int_temp;
	int_hum_prev = int_hum;

	int_hum += EEP.corhum;
	int_temp += EEP.cortmp;

	if (Debug(D_INTERNAL)) TELNET.printf("Temperature = %.1f deg\r\n", int_temp);
	if (Debug(D_INTERNAL)) TELNET.printf("Humidity = %.1f%%\r\n", int_hum);
	HistAdd(int_temp, int_hum);
	if (timeStatus() == timeSet) {
		if (int_temp < EEP.tempmin) {
			EEP.tempmin = int_temp;
			EEP.mintime = now();
			save = true;
			if (Debug(D_INTERNAL)) TELNET.printf("Minimum temperature saved = %.1f deg\r\n", int_temp);
		};
		if (int_temp > EEP.tempmax) {
			EEP.tempmax = int_temp;
			EEP.maxtime = now();
			save = true;
			if (Debug(D_INTERNAL)) TELNET.printf("Maximum temperature saved = %.1f deg\r\n", int_temp);
		};
		/* The all time range always contains the daily range, even after a restore from an older backup. */
		if (EEP.tempmin < EEP.abstempmin) {
			EEP.abstempmin = EEP.tempmin;
			EEP.absmintime = EEP.mintime;
			save = true;
		};
		if (EEP.tempmax > EEP.abstempmax) {
			EEP.abstempmax = EEP.tempmax;
			EEP.absmaxtime = EEP.maxtime;
			save = true;
		};
		if (int_temp < EEP.abstempmin) {
			EEP.abstempmin = int_temp;
			EEP.absmintime = now();
			save = true;
			if (Debug(D_INTERNAL)) TELNET.printf("Absolute minimum temperature saved = %.1f deg\r\n", int_temp);
		};
		if (int_temp > EEP.abstempmax) {
			EEP.abstempmax = int_temp;
			EEP.absmaxtime = now();
			save = true;
			if (Debug(D_INTERNAL)) TELNET.printf("Absolute maximum temperature saved = %.1f deg\r\n", int_temp);
		};
		if (save) HandleEEPROM(WRITE);
	};
}

/******************************************************************************************************
******* DISPLAY TIME TO MATRIX ************************************************************************
*******************************************************************************************************
*/
static void DisplayWifiSignalToMatrix(void)
{
	char TempString[20];

	snprintf(TempString, sizeof(TempString), "-%02ddB", abs(WiFi.RSSI()));
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY SUNPOWER TO MATRIX ********************************************************************
*******************************************************************************************************
*/
static void DisplaySunPowerToMatrix(void)
{
	char TempString[20];

	snprintf(TempString, sizeof(TempString), "%.1fkW", sunpower/1000);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY BRENT PRICE TO MATRIX *****************************************************************
*******************************************************************************************************
*/
static void DisplayBrentOilPriceToMatrix(void)
{
	char TempString[20];

	snprintf(TempString, sizeof(TempString), "%.1f$", brentPrice);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY P1 METER TO MATRIX ********************************************************************
*******************************************************************************************************
*/
static void DisplayP1PowerToMatrix(void)
{
	char TempString[20];
	snprintf(TempString, sizeof(TempString), "%.2fkW", p1Power / 1000.0);
	DisplayString(TempString, EEP.lookdelayother, false);
}

static void DisplayP1PeakToMatrix(void)
{
	char TempString[20];
	snprintf(TempString, sizeof(TempString), "%.2fkW", p1Peak / 1000.0);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY GOLD PRICE TO MATRIX ******************************************************************
*******************************************************************************************************
*/
static void DisplayGoldPrice(void)
{
	char TempString[20];
	snprintf(TempString, sizeof(TempString), "%.1f~", goldPrice);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY ELECTRICITY PRICE TO MATRIX ***********************************************************
*******************************************************************************************************
*/
static void DisplayElectricityPrice(void)
{
	char TempString[20];
	snprintf(TempString, sizeof(TempString), "%.2f~", electricityPrice);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY TIME TO MATRIX ************************************************************************
*******************************************************************************************************
*/
static void DisplayTimeToMatrix(void)
{
	char TempString[20];

	snprintf(TempString, sizeof(TempString), "%02d:%02d", hour(), minute());
	DisplayString(TempString, EEP.lookdelaytime, true);
}

/******************************************************************************************************
******* DISPLAY TEMP TO MATRIX ************************************************************************
*******************************************************************************************************
*/
static void DisplayTempToMatrix(float temp)
{
	char TempString[20];

	snprintf(TempString, sizeof(TempString), "%.1f", temp);
	int l = strlen(TempString);
	TempString[l] = char(176);
	TempString[l + 1] = 'C';
	TempString[l + 2] = '\0';
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY HUMIDITY TO DISPLAY *******************************************************************
*******************************************************************************************************
*/
static void DisplayHumidityToMatrix(float hum)
{
	char TempString[20];

	snprintf(TempString, sizeof(TempString), "%.1f%%", hum);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY PRESSURE TO DISPLAY *******************************************************************
*******************************************************************************************************
*/
static void DisplayPressureToMatrix(float pressure)
{
	char TempString[20];
	snprintf(TempString, sizeof(TempString), "%.1f", pressure);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* BUILD SHORT DATE STRING ***********************************************************************
*******************************************************************************************************
*/
static void DisplayShortDateToDisplay(time_t dtime, bool type)
{
	char TempString[40];
	if (type == false) {
		snprintf(TempString, sizeof(TempString), "  %3s %d %3s   ",
			CalculateWeekDay(weekday(dtime), true),
			day(dtime),
			CalculateMonth(month(dtime), true));
		DisplayString(TempString, EEP.lookdelayother, false);
	};
	if (type == true) {
		snprintf(TempString, sizeof(TempString), "%3s", CalculateWeekDay(weekday(dtime), true));
		DisplayString(TempString, EEP.lookdelayother, false);
		LookDelay(EEP.hidedelay, false);
		snprintf(TempString, sizeof(TempString), "%d %3s", day(dtime), CalculateMonth(month(dtime), true));
		DisplayString(TempString, EEP.lookdelayother, false);
		LookDelay(EEP.hidedelay, false);
	};
}

/******************************************************************************************************
******* BUILD LONG DATE STRING ************************************************************************
*******************************************************************************************************
*/
static void DisplayLongDateToDisplay(time_t dtime)
{
	char TempString[40];
	snprintf(TempString, sizeof(TempString), "   %3s %d %3s %4d   ",
		CalculateWeekDay(weekday(dtime), false),
		day(dtime),
		CalculateMonth(month(dtime), false),
		year(dtime));
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* BUILD DATE TIME STRING ************************************************************************
*******************************************************************************************************
*/
static void BuildDateTimeString(time_t dtime, bool shortmode)
{
	char TempString[40];
	if (shortmode) {
		snprintf(TempString, sizeof(TempString), "%3s %d %3s %4d %02d:%02d:%02d",
			CalculateWeekDay(weekday(dtime), true),
			day(dtime),
			CalculateMonth(month(dtime), true),
			year(dtime),
			hour(dtime),
			minute(dtime),
			second(dtime));
	};
	if (!shortmode) {
		snprintf(TempString, sizeof(TempString), "%d %3s %4d %02d:%02d",
			day(dtime),
			CalculateMonth(month(dtime), true),
			year(dtime),
			hour(dtime),
			minute(dtime));
	};
	strcpy(nowTime, TempString);
}


/******************************************************************************************************
******* DISPLAY ANIMATED SHORT STRING *****************************************************************
*******************************************************************************************************
*/
static void DisplayString(char* strng, int delay, bool mode) {

	if (Matrix.getTextColumns(strng) > 32) {
		Matrix.displayText(strng, PA_LEFT, EEP.scrollspeed * 10, 0, PA_SCROLL_LEFT, PA_SCROLL_LEFT);
		AnimateMatrix();
	}
	else {
		Matrix.displayText(strng, PA_CENTER, scroll[EEP.scrollmodein].speed * EEP.runspeed, 0, scroll[EEP.scrollmodein].effect, PA_NO_EFFECT);
		AnimateMatrix();
		LookDelay(delay, mode);
		Matrix.displayText(strng, PA_CENTER, scroll[EEP.scrollmodeout].speed * EEP.runspeed, 0, PA_PRINT, scroll[EEP.scrollmodeout].effect);
		AnimateMatrix();
	};
}

/******************************************************************************************************
******* DISPLAY CO2 TO MATRIX *************************************************************************
*******************************************************************************************************
*/
static void DisplayeCO2ToMatrix(void)
{
	char TempString[20];
	float feco2;

	feco2 = (float)eCO2 / 1000;
	if (eCO2 < 1000) snprintf(TempString, sizeof(TempString), "%dpm", eCO2);
	if (eCO2 >= 1000) snprintf(TempString, sizeof(TempString), "%.1fkpm", feco2);
	DisplayString(TempString, EEP.lookdelayother, false);
}

/******************************************************************************************************
******* DISPLAY TVOC TO MATRIX ************************************************************************
*******************************************************************************************************
*/
static void DisplayeTVOCToMatrix(void)
{
	char TempString[20];
	float ftvoc;

	ftvoc = (float)TVOC / 1000;
	if (TVOC < 1000) snprintf(TempString, sizeof(TempString), "%dpb", TVOC);
	if (TVOC >= 1000) snprintf(TempString, sizeof(TempString), "%.1fkpb", ftvoc);
	DisplayString(TempString, EEP.lookdelayother, false);
}
/******************************************************************************************************
******* DISPLAY AIR QUALITY TO MATRIX *****************************************************************
*******************************************************************************************************
*/
static void DisplayAirQualityToDisplay(uint8_t value, bool mode, bool fill)
{
	char	TempString[60]{};
	char	chr[] = " ";
	uint8_t x;

	if (value > 5) value = 5;				/* never more than five symbols, the text buffer is small */
	if (mode) {
		snprintf(TempString, sizeof(TempString), "%s %s", AirQualityDescription(0), AirQualityDescription(AQI == 0 ? 1 : AQI));
		DisplayString(TempString, EEP.lookdelayother, true);
		return;
	};
	Matrix.setFont(EEP.aqifont ? AQI_Graphcics_L : AQI_Graphcics_H);
	strcpy(TempString, " ");
	for (x = 0; x < value; x++) {
		chr[0] = '0' + x;
		strcat(TempString, chr);
	}
	for (x; x < 5; x++) {
		chr[0] = '5' + x;
		strcat(TempString, fill ? chr : ":");
	};
	DisplayString(TempString, EEP.lookdelayother, true);
	SetFont();
}


/******************************************************************************************************
******* WAIT TO COMPLETE DISPLAY ANIMATION ************************************************************
*******************************************************************************************************
*/
static void AnimateMatrix(void) {
	bool returncode;
	unsigned long started = millis();

	do {
		server.handleClient();
		StreamPump();
		returncode = Matrix.displayAnimate();
		delay(1);							/* lets the other tasks run */
		if (millis() - started > ANIMATION_MAX_MS) {		/* an animation that never ends must not hang the clock */
			if (Debug(D_MAINLOOP)) TELNET.println(F("Animation took too long, aborted."));
			Matrix.displayClear();
			break;
		};
		WdtFeed();
	} while (!returncode);
}

/******************************************************************************************************
** SET FONT *******************************************************************************************
*******************************************************************************************************
*/

static void SetFont(void) {

	if (EEP.font < 1 || EEP.font > 3) EEP.font = 2;
	if (EEP.font == 1) Matrix.setFont(NULL);
	if (EEP.font == 2) Matrix.setFont(ExtASCII);
	if (EEP.font == 3) Matrix.setFont(WoeperFonts);
	if (EEP.font == 4) Matrix.setFont(Segments);
};

/*******************************************************************************************************
 ******* WEEKDAY CALCULATION ***************************************************************************
 *******************************************************************************************************
*/
static const char* CalculateWeekDay(int WeekDay, bool mode)
{
	if (EEP.language == LAN_US) return (mode ? WeekDays_US_S[WeekDay - 1] : WeekDays_US_L[WeekDay - 1]);
	if (EEP.language == LAN_FR) return (mode ? WeekDays_FR_S[WeekDay - 1] : WeekDays_FR_L[WeekDay - 1]);
	if (EEP.language == LAN_NL) return (mode ? WeekDays_NL_S[WeekDay - 1] : WeekDays_NL_L[WeekDay - 1]);
	return(NULL);
}

/*******************************************************************************************************
 ******* CALCULATE MONTH STRING ************************************************************************
 *******************************************************************************************************
*/
static const char* CalculateMonth(int Month, bool mode)
{
	if (EEP.language == LAN_US) return (mode ? MonthDays_US_S[Month - 1] : MonthDays_US_L[Month - 1]);
	if (EEP.language == LAN_FR) return (mode ? MonthDays_FR_S[Month - 1] : MonthDays_FR_L[Month - 1]);
	if (EEP.language == LAN_NL) return (mode ? MonthDays_NL_S[Month - 1] : MonthDays_NL_L[Month - 1]);
	return(NULL);
}

/******************************************************************************************************
 ******* AIR QUALITY STRING CALCULATION ***************************************************************
 ******************************************************************************************************
*/
static const char* AirQualityDescription(uint8_t value)
{
	static const char* const AIR_Quality_US[] = { "Air quality is", "excellent", "good", "moderate", "poor", "bad" };
	static const char* const AIR_Quality_FR[] = { "Qualite de l'air est","excellent" ,"bon", "acceptable", "faible", "mauvais" };
	static const char* const AIR_Quality_NL[] = { "Lucht kwaliteit is", "uitstekend", "goed", "matig", "onvoldoende", "slecht" };

	if (EEP.language < 1 || EEP.language > 3) EEP.language = 1;
	if (value > 5) value = 0;			/* a remote sensor could report anything */
	if (EEP.language == LAN_US) return AIR_Quality_US[value];
	if (EEP.language == LAN_FR) return AIR_Quality_FR[value];
	if (EEP.language == LAN_NL) return AIR_Quality_NL[value];
	return(NULL);
}

/******************************************************************************************************
** READ EXTERNAL TEMP SENSOR VIA RELAY ****************************************************************
*******************************************************************************************************
*/
/* Temperature of one sensor from the JSON relay server. It answers {"eSENSOR32_A23A9C":{"description":"OUTSIDE","temp":"8.9",...},...};
   the entry is the sensor's name, with or without ".local". Returns true when the sensor is listed and has a temperature. */
static bool GetRelayTemperature(const char* relayurl, const char* name, float& temp, char* desc, size_t dsize, uint8_t dbg) {
	WiFiClient client;							// declared before http: ~HTTPClient stops its client, which must still exist then
	HTTPClient http;							// its own HTTP client: the global one can still point at a WiFi client that no longer exists
	JsonDocument doc;
	JsonDocument filter;
	char key[41];
	bool found = false;

	CopyStr(key, sizeof(key), name);
	size_t kl = strlen(key);
	if (kl > 6 && strcasecmp(key + kl - 6, ".local") == 0) key[kl - 6] = '\0';
	if (Debug(dbg)) TELNET.printf("Relay = %s\r\n", relayurl);
	if (Debug(dbg)) TELNET.printf("Looking for = %s\r\n", key);
	filter["*"]["description"] = true;
	filter["*"]["temp"] = true;
	uint32_t t0 = millis();
	if (Debug(dbg)) TELNET.println(F("Relay: begin"));
	http.setTimeout(3000);
	http.begin(client, relayurl);
	int httpCode = http.GET();
	if (Debug(dbg)) TELNET.printf("Relay answer = %d in %lu ms\r\n", httpCode, (unsigned long)(millis() - t0));
	if (httpCode == HTTP_CODE_OK) {
		String body = http.getString();
		DeserializationError je = deserializeJson(doc, body, DeserializationOption::Filter(filter));
		if (Debug(dbg)) TELNET.printf("Relay sent %u bytes, JSON %s\r\n", body.length(), je.c_str());
		if (!je) {
			JsonObject all = doc.as<JsonObject>();
			for (JsonPair kv : all) {
				if (strcasecmp(kv.key().c_str(), key) != 0) continue;
				JsonVariant t = kv.value()["temp"];
				CopyStr(desc, dsize, kv.value()["description"] | "");
				if (t.is<const char*>()) { temp = atof(t.as<const char*>()); found = true; }
				else if (t.is<float>()) { temp = t.as<float>(); found = true; }
				else if (Debug(dbg)) TELNET.println(F("The entry has no usable temp"));
				break;
			};
			if (!found && Debug(dbg)) TELNET.printf("%s not found on the relay\r\n", key);
		};
	};
	http.end();
	if (Debug(dbg)) TELNET.printf("Relay: done, %s\r\n", found ? "found" : "not found");
	return found;
}


/******************************************************************************************************
** READ EXTERNAL TEMP SENSOR **************************************************************************
*******************************************************************************************************
*/
static void GetExternalTemperature(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;							// declared before http, see GetRelayTemperature
	HTTPClient http;							// its own HTTP client, see GetRelayTemperature
	JsonDocument doc;
	char targetr[40]{};
	char targetf[40]{};
	char payload[40]{};
	IPAddress IP;
	int  n;
	bool connected = false;
	int ReturnCode;

	client.setTimeout(3000);
	http.setTimeout(3000);
	ext_temp = 99;
	if (EEP.userelay) {
		/* Through the JSON relay server. The sensor's name is the Sensor address (typed, or found by the automatic search). */
		if (EEP.autosearchext && prevsearchext == false) {
			n = MDNS.queryService("esensor", "tcp");
			if (n == 1) {
				prevsearchext = true;
				strcpy(targetr, MDNS.hostname(0).c_str());
				strcat(targetr, ".local");
				strcpy(targetf, EEP.exturl);
				if (strcmp(strupr(targetf), strupr(targetr)) != 0) {
					strcpy(EEP.exturl, MDNS.hostname(0).c_str());
					strcat(EEP.exturl, ".local");
					EEP.extport = MDNS.port(0);
					HandleEEPROM(WRITE);
				};
			};
		};
		strcpy(targetr, "");
		float rt = 0;
		bool rok = GetRelayTemperature(EEP.relayurl, EEP.exturl, rt, targetr, sizeof(targetr), D_EXTERNAL);
		srcExt.note(rok, rok ? 200 : 0, true);
		if (rok) {
			ext_temp = rt;
			ext_temp_prev = ext_temp;
		}
		else {
			ext_temp = ext_temp_prev;
			prevsearchext = false;
		};
		if (Debug(D_EXTERNAL)) TELNET.println(F("Source = JSON relay server"));
		if (Debug(D_EXTERNAL)) TELNET.printf(F("Name = %s\r\n"), EEP.exturl);
		if (Debug(D_EXTERNAL)) TELNET.printf(F("Description = %s\r\n"), targetr);
		if (Debug(D_EXTERNAL)) TELNET.printf(F("Temp = %.1f deg\r\n"), ext_temp);
		return;
	};
	if (EEP.autosearchext) {
		if (prevsearchext == false) {
			n = MDNS.queryService("esensor", "tcp");
			if (n == 1) {
				prevsearchext = true;
				strcpy(targetr, MDNS.hostname(0).c_str());
				strcat(targetr, ".local");
				strcpy(targetf, EEP.exturl);
				if (strcmp(strupr(targetf), strupr(targetr)) != 0) {
					strcpy(EEP.exturl, MDNS.hostname(0).c_str());
					strcat(EEP.exturl, ".local");
					EEP.extport = MDNS.port(0);
					HandleEEPROM(WRITE);
				};
			}
			else {
				if (debug && EEP.autosearchext)
					if (Debug(D_EXTERNAL)) TELNET.printf(F("Found %d port(s) active\r\n"), n);
			};
		};
	};
	{												/* the read itself: with the automatic search off, the typed address is used */
		WiFi.hostByName(EEP.exturl, IP);
		connected = http.begin(client, EEP.exturl, EEP.extport, "/json", false);
		if (connected) {
			ReturnCode = http.GET();
			if (ReturnCode > 0) {
				if (ReturnCode == HTTP_CODE_OK) {
					DeserializationError error = deserializeJson(doc, http.getString().c_str());
					if (!error) {
						CopyStr(targetr, sizeof(targetr), doc["description"]| "none");
						ext_temp = doc["cur_temp"].as<float>();
						ext_temp_prev = ext_temp;
					};
				}
				else prevsearchext = false;
			}
			else prevsearchext = false;
		};
		http.end();
		srcExt.note(ext_temp != 99, connected ? ReturnCode : 0, false);
		if (ext_temp == 99) {
			ext_temp = ext_temp_prev;
			prevsearchext = false;
		};
		if (EEP.autosearchext && Debug(D_EXTERNAL))	TELNET.printf(F("Previous Search  = %s\r\n"), prevsearchext ? F("FOUND") : F("ACTIVE"));
		if (Debug(D_EXTERNAL)) TELNET.printf(F("URL = %s\r\n"), EEP.exturl);
		if (Debug(D_EXTERNAL)) TELNET.printf(F("IP address = %s\r\n"), IP.toString().c_str());
		if (Debug(D_EXTERNAL)) TELNET.printf(F("Port = %d\r\n"), EEP.extport);
		if (Debug(D_EXTERNAL)) TELNET.printf(F("Connection is %s\r\n"), connected ? "OK" : "FAILED");
		if (Debug(D_EXTERNAL)) TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
		if (ReturnCode == HTTP_CODE_OK) {
			if (Debug(D_EXTERNAL)) TELNET.printf(F("Description = %s\r\n"), targetr);
			if (Debug(D_EXTERNAL)) TELNET.printf(F("Temp = %.1f deg\r\n"), ext_temp);
		};
	};
}

/******************************************************************************************************
** READ OPTIONAL TEMP SENSOR **************************************************************************
*******************************************************************************************************
*/
static void GetOptionalTemperature(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;							// declared before http, see GetRelayTemperature
	HTTPClient http;							// its own HTTP client, see GetRelayTemperature
	IPAddress IP;
	char targetr[80]{};
	JsonDocument doc;
	bool connected = false;
	int ReturnCode = 0;

	client.setTimeout(3000);
	http.setTimeout(3000);
	opt_temp = 999;
	if (EEP.useoptrelay) {
		/* Through the JSON relay server, by the sensor's name. */
		float rt = 0;
		bool rok = GetRelayTemperature(EEP.relayurl, EEP.optname, rt, targetr, sizeof(targetr), D_OPTIONAL);
		srcOpt.note(rok, rok ? 200 : 0, true);
		if (rok) {
			opt_temp = rt;
			opt_temp_prev = opt_temp;
		}
		else opt_temp = opt_temp_prev;
		if (Debug(D_OPTIONAL)) TELNET.println(F("Source = JSON relay server"));
		if (Debug(D_OPTIONAL)) TELNET.printf(F("Name = %s\r\n"), EEP.optname);
		if (Debug(D_OPTIONAL)) TELNET.printf(F("Description = %s\r\n"), targetr);
		if (Debug(D_OPTIONAL)) TELNET.printf(F("Temp = %.1f deg\r\n"), opt_temp);
		return;
	};
	WiFi.hostByName(EEP.opturl, IP);
	connected = http.begin(client, EEP.opturl, EEP.optport, "/json");
	if (connected) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				DeserializationError error = deserializeJson(doc, http.getString().c_str());
				if (!error) {
					CopyStr(targetr, sizeof(targetr), doc["description"] | "none");
					opt_temp = doc["cur_temp"].as<float>();
					opt_temp_prev = opt_temp;
				};
			};
		};
	};
	http.end();
	srcOpt.note(opt_temp != 999, ReturnCode, false);
	if (opt_temp == 999) opt_temp = opt_temp_prev;
	if (Debug(D_OPTIONAL))TELNET.printf(F("URL = %s\r\n"), EEP.opturl);
	if (Debug(D_OPTIONAL))TELNET.printf(F("IP = %s\r\n"), IP.toString().c_str());
	if (Debug(D_OPTIONAL))TELNET.printf(F("Port = %d\r\n"), EEP.optport);
	if (Debug(D_OPTIONAL))TELNET.printf("connection is %s\r\n", connected ? "OK" : "FAILED");
	if (Debug(D_OPTIONAL))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		if (Debug(D_OPTIONAL))TELNET.printf(F("Description = %s\r\n"), targetr);
		if (Debug(D_OPTIONAL)) TELNET.printf(F("Temp = %.1f deg\r\n"), opt_temp);
	};

}

/******************************************************************************************************
** READ SUN POWER FROM SOLAREDGE **********************************************************************
*******************************************************************************************************
*/
static void GetSunPower(void) {
	StageScope stage(STG_FETCH);

	WiFiClient	client;
	char		targetr[40]{};
	char		targetf[40]{};
	char		payload[40]{};
	IPAddress	IP;
	uint8_t		n;
	int			ReturnCode = 0;
	JsonDocument doc;

	if (EEP.autosearchsun) {
		if (Debug(D_SUNPOWER))TELNET.print(F("Auto search started\r\n"));
		if (prevsearchsun == false) {
			n = MDNS.queryService("esolar", "tcp");
			if (n == 1) {
				prevsearchsun = true;
				strcpy(targetr, MDNS.hostname(0).c_str());
				strcat(targetr, ".local");
				strcpy(targetf, EEP.sunurl);
				if (strcmp(strupr(targetf), strupr(targetr)) != 0) {
					strcpy(EEP.sunurl, MDNS.hostname(0).c_str());
					strcat(EEP.sunurl, ".local");
					EEP.sunport = MDNS.port(0);
					HandleEEPROM(WRITE);
				};
			};
		};
	};
	WiFi.hostByName(EEP.sunurl, IP);
	if (http.begin(client, EEP.sunurl, EEP.sunport, "/json")) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				String payload = http.getString();
				deserializeJson(doc, payload);
				sunpower = doc["summary"]["production_w"].as<float>();
				if (debug) {
					if (EEP.autosearchsun) {
						if (Debug(D_SUNPOWER))TELNET.printf(F("Previous Search  = %s\r\n"), (prevsearchsun ? F("FOUND") : F("ACTIVE")));
					};
					if (Debug(D_SUNPOWER))TELNET.printf(F("URL = %s\r\n"), EEP.sunurl);
					if (Debug(D_SUNPOWER))TELNET.printf(F("IP = %s\r\n"), IP.toString().c_str());
					if (Debug(D_SUNPOWER))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
					if (Debug(D_SUNPOWER))TELNET.printf(F("Sun Power = %.1fkW\r\n"), sunpower/1000.0);
				};
			};
		};
	};
	http.end();
}

/******************************************************************************************************
** READ THE HOMEWIZARD P1 METER ***********************************************************************
*******************************************************************************************************
*/
static bool GetP1Meter(void) {
	if (!enableP1) return false;
	StageScope stage(STG_FETCH);

	WiFiClient client;				/* both clients are declared before the HTTPClient, see GetRelayTemperature */
	WiFiClientSecure sclient;
	HTTPClient p1http;
	JsonDocument doc;
	JsonDocument filter;
	char url[90];
	const char* host = EEP.p1url;
	const bool v2 = EEP.p1v2;
	/* the two API versions name their values differently */
	const char* kPow = v2 ? "power_w" : "active_power_w";
	const char* kVolt = v2 ? "voltage_l1_v" : "active_voltage_l1_v";
	const char* kAmp = v2 ? "current_a" : "active_current_a";
	/* the current per phase. API v2 gives it with its sign; API v1 gives the size only, the direction is the sign of that phase's power */
	const char* kAmpL[3] = { v2 ? "current_l1_a" : "active_current_l1_a", v2 ? "current_l2_a" : "active_current_l2_a", v2 ? "current_l3_a" : "active_current_l3_a" };
	const char* kPowL[3] = { "active_power_l1_w", "active_power_l2_w", "active_power_l3_w" };
	const char* kTariff = v2 ? "tariff" : "active_tariff";
	const char* kAvg = v2 ? "average_power_15m_w" : "active_power_average_w";		/* the meter's average of the running quarter hour */
	const char* kPeakAt = v2 ? "monthly_power_peak_timestamp" : "montly_power_peak_timestamp";
	const char* kPeak = v2 ? "monthly_power_peak_w" : "montly_power_peak_w";		/* the typo is in the meter's own v1 answer */
	int ReturnCode = 0;
	bool begun;

	priceCode = 0;
	if (host[0] == 0) {
		if (Debug(D_P1METER)) TELNET.println("No P1 meter address");
		priceCode = -1;
		return false;
	}
	if (strncmp(host, "http://", 7) == 0) host += 7;
	if (strncmp(host, "https://", 8) == 0) host += 8;
	if (v2) snprintf(url, sizeof(url), "https://%s/api/measurement", host);
	else snprintf(url, sizeof(url), "http://%s/api/v1/data", host);
	p1http.setTimeout(v2 ? 6000 : 3000);
	p1http.setConnectTimeout(v2 ? 6000 : 3000);
	if (v2) {
		sclient.setInsecure();			/* the meter has a certificate of its own */
		begun = p1http.begin(sclient, url);
	}
	else begun = p1http.begin(client, url);
	if (!begun) {
		if (Debug(D_P1METER)) TELNET.println("HTTP connection failed");
		priceCode = -1;
		return false;
	}
	if (v2) {
		p1http.addHeader("Authorization", String("Bearer ") + EEP.p1token);
		p1http.addHeader("X-Api-Version", "2");
	}
	if (Debug(D_P1METER)) TELNET.printf(F("API version = %d\r\n"), v2 ? 2 : 1);
	if (Debug(D_P1METER)) TELNET.printf(F("URL = %s\r\n"), url);
	ReturnCode = p1http.GET();
	priceCode = ReturnCode;
	if (Debug(D_P1METER)) TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		filter[kPow] = true;
		filter[kPeak] = true;
		filter[kTariff] = true;
		filter[kAvg] = true;
		filter[kPeakAt] = true;
		filter[kVolt] = true;
		filter[kAmp] = true;
		for (uint8_t i = 0; i < 3; i++) {
			filter[kAmpL[i]] = true;
			if (!v2) filter[kPowL[i]] = true;
		}
		String payload = p1http.getString();
		DeserializationError error = deserializeJson(doc, payload, DeserializationOption::Filter(filter));
		if (error) {
			priceCode = -98;
			if (Debug(D_P1METER)) TELNET.printf(F("Json deserialize error code: %s\r\n"), error.c_str());
		}
		else if (doc[kPow].isNull()) {
			priceCode = -97;
		}
		else {
			p1Power = doc[kPow].as<float>();
			p1Peak = doc[kPeak].as<float>();
			p1Volt = doc[kVolt].as<float>();
			p1Tariff = doc[kTariff] | 0;
			/* the meter's total current adds the phases without their sign, so with solar panels it is far too high.
			   The current saved here is the sum of the phases with their sign: negative while injecting. */
			float net = 0.0;
			bool anyphase = false;
			for (uint8_t i = 0; i < 3; i++) {
				if (doc[kAmpL[i]].isNull()) continue;
				float a = doc[kAmpL[i]].as<float>();
				if (!v2 && doc[kPowL[i]].as<float>() < 0.0) a = -a;
				net += a;
				anyphase = true;
			}
			if (anyphase) p1Amp = net;
			else {
				p1Amp = doc[kAmp].as<float>();
				if (!v2 && p1Power < 0.0 && p1Amp > 0.0) p1Amp = -p1Amp;
			}
			p1Valid = true;
			p1Avg15 = doc[kAvg].isNull() ? -1.0 : doc[kAvg].as<float>();
			p1HasPeak = !doc[kPeak].isNull();
			p1PeakAt[0] = '\0';
			{
				char st[40] = "";
				if (doc[kPeakAt].is<const char*>()) strlcpy(st, doc[kPeakAt].as<const char*>(), sizeof(st));
				else if (!doc[kPeakAt].isNull()) snprintf(st, sizeof(st), "%012lld", doc[kPeakAt].as<long long>());
				PkParseStamp(st, p1PeakAt);
			}
			PkFeed(p1Peak, p1PeakAt, p1Avg15, p1Power > 0.0 ? p1Power : 0.0, p1HasPeak);
			if (Debug(D_P1METER)) TELNET.printf(F("Power = %.0f W\r\n"), p1Power);
			if (Debug(D_P1METER)) TELNET.printf(F("Monthly peak = %.0f W\r\n"), p1Peak);
			if (Debug(D_P1METER)) TELNET.printf(F("Voltage = %.1f V\r\n"), p1Volt);
			if (Debug(D_P1METER)) TELNET.printf(F("Tariff = %u\r\n"), p1Tariff);
			if (Debug(D_P1METER)) TELNET.printf(F("Current = %.2f A (net, with sign)\r\n"), p1Amp);
		}
	}
	p1http.end();
	srcP1.note(priceCode == HTTP_CODE_OK, ReturnCode, false);
	return (priceCode == HTTP_CODE_OK);
}

/******************************************************************************************************
** SAVE THE P1 METER VALUES TO SQL ********************************************************************
** Apart from everything else: it reads the meter itself and uses only the SQL server, user and password.
*******************************************************************************************************
*/
static bool WriteP1ToSql(void) {
	if (!enableP1) return false;
	StageScope stage(STG_SQL);
	char query[260];
	char sqltime[20];
	IPAddress sql_server;
	bool writeok = false;

	if (EEP.p1sqltable[0] == 0) {
		if (Debug(D_WRITESQL)) TELNET.println(F("P1 to SQL: no table name"));
		priceCode = -95;
		return false;
	}
	if (!GetP1Meter()) {
		if (Debug(D_WRITESQL)) TELNET.println(F("P1 to SQL: meter not read, nothing saved"));
		return false;
	}
	snprintf(sqltime, sizeof(sqltime), "%04d-%02d-%02d %02d:%02d:00", year(), month(), day(), hour(), minute());
	snprintf(query, sizeof(query), "INSERT INTO %s (time, active_power_w, active_voltage_l1_v, active_current_a, montly_power_peak_w) VALUES ('%s',%.0f,%.1f,%.2f,%.0f)",
		EEP.p1sqltable, sqltime, p1Power, p1Volt, p1Amp, p1Peak);
	if (Debug(D_WRITESQL)) TELNET.println(F("P1 to SQL: periodic saving"));
	WiFi.hostByName(EEP.sqlserver, sql_server);
	for (uint8_t attempt = 0; attempt < 3 && !writeok; attempt++) {
		if (conn.connect(sql_server, 3306, EEP.sqluser, EEP.sqlpswd, NULL)) {
			delay(500);
			MySQL_Cursor* cur_mem = new MySQL_Cursor(&conn);
			writeok = cur_mem->execute(query);
			delete cur_mem;
		}
		else if (Debug(D_WRITESQL)) TELNET.println(F("Connection failed."));
		conn.close();
		if (!writeok) delay(1000);
	}
	if (Debug(D_WRITESQL)) TELNET.printf("P1 to SQL: data write %s.\r\n", writeok ? "successful" : "failed");
	if (!writeok) priceCode = -96;
	return writeok;
}

/******************************************************************************************************
** SAVE THE PRICES TO SQL *****************************************************************************
** One row with the time and the chosen columns: oil (Brent, USD), gold (EUR per gram), power (EUR per kWh).
** A price that has not been read yet is saved as NULL, and nothing is saved when none of the chosen ones is known.
** Table, for example: CREATE TABLE prices (time DATETIME, oil FLOAT NULL, gold FLOAT NULL, power FLOAT NULL);
*******************************************************************************************************
*/
static bool WritePricesToSql(void) {
	StageScope stage(STG_SQL);
	char query[240];
	char sqltime[20];
	char cols[40];
	char vals[60];
	char one[16];
	IPAddress sql_server;
	bool writeok = false;
	bool anyvalue = false;

	if (EEP.pricesqltable[0] == 0) {
		if (Debug(D_WRITESQL)) TELNET.println(F("Prices to SQL: no table name"));
		priceCode = -95;
		return false;
	}
	if (!EEP.pricesqloil && !EEP.pricesqlgold && !EEP.pricesqlpower) {
		if (Debug(D_WRITESQL)) TELNET.println(F("Prices to SQL: no column chosen"));
		priceCode = -94;
		return false;
	}
	cols[0] = 0;
	vals[0] = 0;
	if (EEP.pricesqloil) {
		strcat(cols, ",oil");
		if (brentPrice > 0.0f) { snprintf(one, sizeof(one), ",%.2f", brentPrice); strcat(vals, one); anyvalue = true; } else strcat(vals, ",NULL");
	}
	if (EEP.pricesqlgold) {
		strcat(cols, ",gold");
		if (goldPrice > 0.0f) { snprintf(one, sizeof(one), ",%.2f", goldPrice); strcat(vals, one); anyvalue = true; } else strcat(vals, ",NULL");
	}
	if (EEP.pricesqlpower) {
		strcat(cols, ",power");
		if (electricityPrice != 0.0f) { snprintf(one, sizeof(one), ",%.4f", electricityPrice); strcat(vals, one); anyvalue = true; } else strcat(vals, ",NULL");
	}
	if (!anyvalue) {
		if (Debug(D_WRITESQL)) TELNET.println(F("Prices to SQL: no price read yet, nothing saved"));
		priceCode = -97;
		return false;
	}
	snprintf(sqltime, sizeof(sqltime), "%04d-%02d-%02d %02d:%02d:00", year(), month(), day(), hour(), minute());
	snprintf(query, sizeof(query), "INSERT INTO %s (time%s) VALUES ('%s'%s)", EEP.pricesqltable, cols, sqltime, vals);
	if (Debug(D_WRITESQL)) TELNET.printf("Prices to SQL: %s\r\n", query);
	WiFi.hostByName(EEP.sqlserver, sql_server);
	for (uint8_t attempt = 0; attempt < 3 && !writeok; attempt++) {
		if (conn.connect(sql_server, 3306, EEP.sqluser, EEP.sqlpswd, NULL)) {
			delay(500);
			MySQL_Cursor* cur_mem = new MySQL_Cursor(&conn);
			writeok = cur_mem->execute(query);
			delete cur_mem;
		}
		else if (Debug(D_WRITESQL)) TELNET.println(F("Connection failed."));
		conn.close();
		if (!writeok) delay(1000);
	}
	if (Debug(D_WRITESQL)) TELNET.printf("Prices to SQL: data write %s.\r\n", writeok ? "successful" : "failed");
	if (!writeok) priceCode = -96;
	return writeok;
}

/******************************************************************************************************
** GET PRESSURE FROM OTHER ECLOCK *********************************************************************
*******************************************************************************************************
*/
static void GetPressureFromEclock(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;
	IPAddress  IP;
	int_pressure = 0;
	JsonDocument doc;
	char targetr[80]{};
	bool connected = false;

	WiFi.hostByName(EEP.pressureurl, IP);
	if (Debug(D_PRESSURE)) TELNET.printf("URL = %s\r\n", EEP.pressureurl);
	if (Debug(D_PRESSURE))TELNET.printf("IP = %s\r\n", IP.toString().c_str());

	connected = http.begin(client, EEP.pressureurl, 80, "/json");
	int ReturnCode = http.GET();
	if (ReturnCode > 0) {
		if (ReturnCode == HTTP_CODE_OK) {
			deserializeJson(doc, http.getString().c_str());
			CopyStr(targetr, sizeof(targetr), doc["hostname"] | "");
			int_pressure = doc["cur_pres"].as<float>();
		};
	};
	http.end();
	if (int_pressure == 0)
		int_pressure = int_pressure_prev;
	else
		int_pressure_prev = int_pressure;
	if (Debug(D_PRESSURE)) TELNET.printf(F("Hostname = %s\r\n"), targetr);
	if (Debug(D_PRESSURE)) TELNET.printf("Pressure = %.1fmb\r\n", int_pressure);
}

/******************************************************************************************************
** GET PRESSURE FROM INTERNAL SENSOR ******************************************************************
*******************************************************************************************************
*/
static void GetSensorPressure(int sealevel) {

	sensors_event_t pressure_event;
	float pressure;
	if (pressuresensor == SENSOR_BMP280) {
		bmp_pressure->getEvent(&pressure_event);
		pressure = pressure_event.pressure;
		if (sealevel == 1) 	int_pressure = pressure;
		if (sealevel == 0) 	int_pressure = (pressure) / pow(1.0 - PLACE[EEP.pressurelocation].cityLEVEL / 44330.0, 5.255);
	};
	if (pressuresensor == SENSOR_BMP180) {
		pressure = BMP180.readPressure();
		if (sealevel == 1) int_pressure = pressure * 0.01;
		if (sealevel == 0) int_pressure = (pressure * 0.01) / pow(1.0 - PLACE[EEP.pressurelocation].cityLEVEL / 44330.0, 5.255);
	};
	if (Debug(D_PRESSURE))TELNET.printf("Internal = %.1fmb\r\n", int_pressure);
}

/******************************************************************************************************
** GET PRESSURE FROM UNDERGROUND WEBSITE **************************************************************
*******************************************************************************************************
*/
static void GetWebPressure(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;
	int_pressure = 0;
	int ReturnCode = 0;
	char request[120];
	JsonDocument doc;

	snprintf(request, sizeof(request), "http://api.openweathermap.org/data/2.5/weather?id=%d&appid=%s", PLACE[EEP.pressurelocation].cityID, apikeypressure);
	if (http.begin(client, request)) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				deserializeJson(doc, http.getString().c_str());
				int_pressure = doc["main"]["pressure"].as<float>();
				int_pressure_prev = int_pressure;
			};
		};
	};
	http.end();
	if (int_pressure == 0) int_pressure = int_pressure_prev;
	if (Debug(D_PRESSURE)) TELNET.printf("Web = %.1fmb\r\n", int_pressure);
}


/******************************************************************************************************
**** GET BRENT CRUDE OIL PRICE ************************************************************************
*******************************************************************************************************
*/
bool GetStockExchange(const char* quote)
{
	StageScope stage(STG_FETCH);

	WiFiClientSecure client;
	JsonDocument doc;
	DeserializationError error;
	HTTPClient https;
	time_t timestamp;
	int ReturnCode = 0;
	char request[120];
	const char* url = "https://api.oilpriceapi.com/v1/prices/latest?by_code=";

	snprintf(request, sizeof(request), "%s%s", url, quote);
	client.setInsecure();
	if (!https.begin(client, request)) {
		if (Debug(D_BRENTOIL)) TELNET.println("HTTPS connection failed");
		priceCode = -1;
		return false;
	}
	if (Debug(D_BRENTOIL)) TELNET.println("HTTPS connected");
	String authHeader = "Token " + String(EEP.stockapikey);
	https.addHeader("Authorization", authHeader);
	https.addHeader("Accept", "application/json");
	ReturnCode = https.GET();
	priceCode = ReturnCode;
	if (Debug(D_BRENTOIL))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode != HTTP_CODE_OK) {
		https.end();
		return false;
	};
	error = deserializeJson(doc, https.getStream());
	https.end();
	if (error) {
		priceCode = -98;
		if (Debug(D_BRENTOIL))TELNET.print("Json deserialize error code: ");
		if (Debug(D_BRENTOIL))TELNET.print(error.c_str());
		return false;
	};
	if (doc["status"] != "success" ||
		doc["data"]["price"].isNull()) {
		priceCode = -97;
		return false;
	}
	brentPrice = doc["data"]["price"].as<float>();
	CopyStr(nowTime, sizeof(nowTime), doc["data"]["created_at"] | "");
	timestamp = ConvertToTimeElement(nowTime, true);
	BuildDateTimeString(timestamp, false);
	strcpy(brentPriceDate, nowTime);
	if (Debug(D_BRENTOIL)) TELNET.printf("Last  update: %s\r\n", brentPriceDate);
	if (Debug(D_BRENTOIL)) TELNET.printf("Brent oil price: %.2f$\r\n", brentPrice);
	return true;
}


/******************************************************************************************************
** GET ELECTRICITY PRICE *************************************************************************************
*******************************************************************************************************
*/
static bool GetElectricityPrice(void) {
	StageScope stage(STG_FETCH);
	WiFiClientSecure client;
	JsonDocument doc;
	DeserializationError error;
	HTTPClient http;
	int ReturnCode = 0;
	time_t timestamp;

	const char* url = "https://api.smartprice.be/api/current";

	client.setInsecure();
	if (!http.begin(client, url)) {
		if (Debug(D_ELECTRICITYPRICE)) TELNET.println("HTTPS connection failed");
		priceCode = -1;
		return false;
	};
	if (Debug(D_ELECTRICITYPRICE)) TELNET.println("HTTPS connected");
	ReturnCode = http.GET();
	priceCode = ReturnCode;
	if (Debug(D_ELECTRICITYPRICE))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		String payload = http.getString();
		error = deserializeJson(doc, payload);
		if (error) priceCode = -98;
		if (!error) {
				electricityPrice = doc["current"]["price_eur_kwh"].as<float>();
				CopyStr(nowTime, sizeof(nowTime), doc["current"]["timestamp"] | "");
				timestamp = ConvertToTimeElement(nowTime, true);
				BuildDateTimeString(timestamp, false);
				strcpy(electricityPriceDate, nowTime);
				if (Debug(D_ELECTRICITYPRICE)) TELNET.printf("Last  update: %s\r\n", electricityPriceDate);
				if (Debug(D_ELECTRICITYPRICE))TELNET.printf("Electricity price: %.2f EUR/kWh\r\n", electricityPrice);
		}
	};
	http.end();
	return (ReturnCode == HTTP_CODE_OK);
}



/******************************************************************************************************
** GET GOLD PRICE *************************************************************************************
*******************************************************************************************************
*/
static bool GetGoldPrice(void) {
	StageScope stage(STG_FETCH);
	WiFiClientSecure client;
	JsonDocument doc;
	DeserializationError error;
	HTTPClient http;
	int ReturnCode = 0;
	time_t timestamp;

	const char* url = "https://api.goldprice.dev/v1/carat?currency=EUR";

	client.setInsecure();
	if (!http.begin(client, url)) {
		if (Debug(D_GOLDPRICE)) TELNET.println("HTTPS connection failed");
		priceCode = -1;
		return false;
	};
	if (Debug(D_GOLDPRICE)) TELNET.println("HTTPS connected");
	if (strlen(EEP.goldapikey) != 0) http.addHeader("X-API-Key", EEP.goldapikey);
	ReturnCode = http.GET();
	priceCode = ReturnCode;
	if (Debug(D_GOLDPRICE))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		String payload = http.getString();
		error = deserializeJson(doc, payload);
		if (error) priceCode = -98;
			if (!error) {
			goldPrice = doc["price_gram_24k"].as<float>();
			CopyStr(nowTime, sizeof(nowTime), doc["timestamp"] | "");
			timestamp = ConvertToTimeElement(nowTime, true);
			BuildDateTimeString(timestamp, false);
			strcpy(goldPriceDate, nowTime);
			if (Debug(D_GOLDPRICE)) TELNET.printf("Last  update: %s\r\n", goldPriceDate);
			if (Debug(D_GOLDPRICE))TELNET.printf("Gold price: %.2f EUR/gram\r\n", goldPrice);
		}
	};
	http.end();
	return (ReturnCode == HTTP_CODE_OK);
}

/******************************************************************************************************
** READ BRENT OIL FROM OTHER ECLOCK *******************************************************************
*******************************************************************************************************
*/
static void GetStockExchangeExternal(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;
	HTTPClient http;
	IPAddress IP;
	char targetr[80]{};
	JsonDocument doc;
	bool connected = false;
	int ReturnCode = 0;

	WiFi.hostByName(EEP.stockurl, IP);
	connected = http.begin(client, EEP.stockurl, EEP.stockport, "/stock");
	if (connected) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				DeserializationError error = deserializeJson(doc, http.getString().c_str());
				if (!error) {
					CopyStr(targetr, sizeof(targetr), doc["description"] | "");
					brentPrice = doc["price"].as<float>();
					CopyStr(brentPriceDate, sizeof(brentPriceDate), doc["date"] | "");
				};
			};
		};
	};
	priceCode = connected ? ReturnCode : -1;
	http.end();
	if (EEP.getstockexternal) {
		if (Debug(D_BRENTOIL))TELNET.printf(F("URL = %s\r\n"), EEP.stockurl);
		if (Debug(D_BRENTOIL))TELNET.printf(F("IP = %s\r\n"), IP.toString().c_str());
		if (Debug(D_BRENTOIL))TELNET.printf(F("Port = %d\r\n"), EEP.stockport);
	};
	if (Debug(D_BRENTOIL))TELNET.printf("connection is %s\r\n", connected ? "OK" : "FAILED");
	if (Debug(D_BRENTOIL))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		if (Debug(D_BRENTOIL))TELNET.printf(F("Description = %s\r\n"), targetr);
		if (Debug(D_BRENTOIL)) TELNET.printf(F("Price = %.1f $\r\n"), brentPrice);
		if (Debug(D_BRENTOIL)) TELNET.printf(F("Date = %s\r\n"), brentPriceDate);
	};
}


/******************************************************************************************************
** READ GOLD PRICE	 FROM OTHER ECLOCK ****************************************************************
*******************************************************************************************************
*/
static void GetGoldPriceExternal(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;
	HTTPClient http;
	IPAddress IP;
	char targetr[80]{};
	JsonDocument doc;
	bool connected = false;
	int ReturnCode = 0;

	WiFi.hostByName(EEP.goldurl, IP);
	connected = http.begin(client, EEP.goldurl, EEP.goldport, "/gold");
	if (connected) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				DeserializationError error = deserializeJson(doc, http.getString().c_str());
				if (!error) {
					CopyStr(targetr, sizeof(targetr), doc["description"] | "");
					goldPrice = doc["price"].as<float>();
					CopyStr(goldPriceDate, sizeof(goldPriceDate), doc["date"] | "");
				};
			};
		};
	};
	priceCode = connected ? ReturnCode : -1;
	http.end();
	if (EEP.getgoldexternal) {
		if (Debug(D_GOLDPRICE))TELNET.printf(F("URL = %s\r\n"), EEP.goldurl);
		if (Debug(D_GOLDPRICE))TELNET.printf(F("IP = %s\r\n"), IP.toString().c_str());
		if (Debug(D_GOLDPRICE))TELNET.printf(F("Port = %d\r\n"), EEP.goldport);
	};
	if (Debug(D_GOLDPRICE))TELNET.printf("connection is %s\r\n", connected ? "OK" : "FAILED");
	if (Debug(D_GOLDPRICE))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		if (Debug(D_GOLDPRICE))TELNET.printf(F("Description = %s\r\n"), targetr);
		if (Debug(D_GOLDPRICE)) TELNET.printf(F("Price = %.1f $\r\n"), goldPrice);
		if (Debug(D_GOLDPRICE)) TELNET.printf(F("Date = %s\r\n"), goldPriceDate);
	};
}



/******************************************************************************************************
** READ ELECTRICITY PRICE	 FROM OTHER ECLOCK ****************************************************************
*******************************************************************************************************
*/
static void GetElectricityPriceExternal(void) {
	StageScope stage(STG_FETCH);

	WiFiClient client;
	HTTPClient http;
	IPAddress IP;
	char targetr[80]{};
	JsonDocument doc;
	bool connected = false;
	int ReturnCode = 0;

	WiFi.hostByName(EEP.elecurl, IP);
	connected = http.begin(client, EEP.elecurl, EEP.elecport, "/elec");
	if (connected) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				DeserializationError error = deserializeJson(doc, http.getString().c_str());
				if (!error) {
					CopyStr(targetr, sizeof(targetr), doc["description"] | "");
					electricityPrice = doc["price"].as<float>();
					CopyStr(electricityPriceDate, sizeof(electricityPriceDate), doc["date"] | "");
				};
			};
		};
	};
	priceCode = connected ? ReturnCode : -1;
	http.end();
	if (EEP.getelecexternal) {
		if (Debug(D_ELECTRICITYPRICE))TELNET.printf(F("URL = %s\r\n"), EEP.elecurl);
		if (Debug(D_ELECTRICITYPRICE))TELNET.printf(F("IP = %s\r\n"), IP.toString().c_str());
		if (Debug(D_ELECTRICITYPRICE))TELNET.printf(F("Port = %d\r\n"), EEP.elecport);
	};
	if (Debug(D_ELECTRICITYPRICE))TELNET.printf("connection is %s\r\n", connected ? "OK" : "FAILED");
	if (Debug(D_ELECTRICITYPRICE))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
	if (ReturnCode == HTTP_CODE_OK) {
		if (Debug(D_ELECTRICITYPRICE))TELNET.printf(F("Description = %s\r\n"), targetr);
		if (Debug(D_ELECTRICITYPRICE)) TELNET.printf(F("Price = %.2f €\r\n"), electricityPrice);
		if (Debug(D_ELECTRICITYPRICE)) TELNET.printf(F("Date = %s\r\n"), electricityPriceDate);
	};
}


/* Air quality of one sensor from the JSON relay server: the entry carries the same aqi, tvoc and eco2 as the eAir's own /json.
   Returns true when the sensor is listed with an aqi. */
static bool GetRelayAir(const char* relayurl, const char* name) {
	WiFiClient client;							// declared before http, see GetRelayTemperature
	HTTPClient http;
	JsonDocument doc;
	JsonDocument filter;
	char key[41];
	bool found = false;

	CopyStr(key, sizeof(key), name);
	size_t kl = strlen(key);
	if (kl > 6 && strcasecmp(key + kl - 6, ".local") == 0) key[kl - 6] = '\0';
	if (Debug(D_AIRQ)) TELNET.printf("Relay = %s\r\n", relayurl);
	if (Debug(D_AIRQ)) TELNET.printf("Looking for = %s\r\n", key);
	filter["*"]["aqi"] = true;
	filter["*"]["tvoc"] = true;
	filter["*"]["eco2"] = true;
	http.setTimeout(3000);
	http.begin(client, relayurl);
	int httpCode = http.GET();
	if (Debug(D_AIRQ)) TELNET.printf("Relay answer = %d\r\n", httpCode);
	if (httpCode == HTTP_CODE_OK) {
		String body = http.getString();
		DeserializationError je = deserializeJson(doc, body, DeserializationOption::Filter(filter));
		if (Debug(D_AIRQ)) TELNET.printf("Relay sent %u bytes, JSON %s\r\n", body.length(), je.c_str());
		if (!je) {
			JsonObject all = doc.as<JsonObject>();
			for (JsonPair kv : all) {
				if (strcasecmp(kv.key().c_str(), key) != 0) continue;
				JsonVariant q = kv.value()["aqi"];
				if (q.isNull()) { if (Debug(D_AIRQ)) TELNET.println(F("The entry has no aqi")); break; };
				AQI = q.is<const char*>() ? atoi(q.as<const char*>()) : q.as<int>();
				if (AQI < 1) AQI = 1;
				if (AQI > 5) AQI = 5;
				JsonVariant v = kv.value()["tvoc"];
				TVOC = v.is<const char*>() ? atoi(v.as<const char*>()) : v.as<int>();
				v = kv.value()["eco2"];
				eCO2 = v.is<const char*>() ? atoi(v.as<const char*>()) : v.as<int>();
				found = true;
				break;
			};
			if (!found && Debug(D_AIRQ)) TELNET.printf("%s not found on the relay\r\n", key);
		};
	};
	http.end();
	return found;
}

/******************************************************************************************************
** READ AIR QUALITY SENSOR ****************************************************************************
*******************************************************************************************************
*/
static void GetAirQuality(void) {
	StageScope stage(STG_FETCH);

	WiFiClient		client;
	JsonDocument	doc;
	char			targetr[40]{};
	char			targetf[40]{};
	char			payload[40]{};
	IPAddress		IP{ 0, 0, 0, 0 };
	int				n = 0;
	bool			AverageMode = false;
	bool			NewDataReady = false;;
	String			NewData;
	bool			connected = false;
	int				ReturnCode = -1;

	if (EEP.autosearchair) {
		if (Debug(D_AIRQ))TELNET.println(F("Search started."));
		if (prevsearchair == false) {
			n = MDNS.queryService("eair", "tcp");
			if (n == 1) {
				prevsearchair = true;
				strcpy(targetr, MDNS.hostname(0).c_str());
				strcat(targetr, ".local");
				strcpy(targetf, EEP.airurl);
				if (strcmp(strupr(targetf), strupr(targetr)) != 0) {
					strcpy(EEP.airurl, MDNS.hostname(0).c_str());
					strcat(EEP.airurl, ".local");
					EEP.airport = MDNS.port(0);
					HandleEEPROM(WRITE);
				};
			}
			else if (Debug(D_AIRQ))	TELNET.print("More than 1 master found\r\n");
		};
	};
	if (EEP.useairrelay) {
		bool rok = GetRelayAir(EEP.relayurl, EEP.airname);
		srcAir.note(rok, rok ? 200 : 0, true);
		if (rok) {
			if (Debug(D_AIRQ)) TELNET.printf(F("Air Quality = %d\r\n"), AQI);
			if (Debug(D_AIRQ)) TELNET.printf(F("Total VOC = %d ppb\r\n"), TVOC);
			if (Debug(D_AIRQ)) TELNET.printf(F("Total eCO2 = %d ppm\r\n"), eCO2);
		};
		return;
	};
	WiFi.hostByName(EEP.airurl, IP);
	connected = http.begin(client, EEP.airurl, EEP.airport, "/json");
	if (connected) {
		ReturnCode = http.GET();
		if (ReturnCode > 0) {
			if (ReturnCode == HTTP_CODE_OK) {
				DeserializationError error = deserializeJson(doc, http.getString().c_str());
				if (!error) {
					CopyStr(targetr, sizeof(targetr), doc["description"] | "none");
					AQI = doc["aqi"].as<int>();
					if (AQI == 0) AQI = 1;		/* a remote sensor could report anything */
					if (AQI > 5) AQI = 5;
					TVOC = doc["tvoc"].as<int>();
					eCO2 = doc["eco2"].as<int>();
					CopyStr(targetf, sizeof(targetf), doc["newdata"] | "false");
					NewData = String(targetf);
					NewDataReady = NewData.equals("true");
					CopyStr(payload, sizeof(payload), doc["averagemode"] | "false");
					NewData = String(payload);
					AverageMode = NewData.equals("true");
				};
			}
			else prevsearchair = false;
		}
		else prevsearchair = false;
	};
	http.end();
	srcAir.note(ReturnCode == HTTP_CODE_OK, ReturnCode, false);
	if (debug) {
		if (EEP.autosearchair)
			if (Debug(D_AIRQ))TELNET.printf(F("Previous Search  = %s\r\n"), (prevsearchair ? F("FOUND") : F("ACTIVE")));
		if (Debug(D_AIRQ))TELNET.printf(F("URL = %s\r\n"), EEP.airurl);
		if (Debug(D_AIRQ))TELNET.printf(F("IP = %s\r\n"), IP.toString().c_str());
		if (Debug(D_AIRQ))TELNET.printf(F("connection to IP is %s\r\n"), connected ? "OK" : "FAILED");
		if (Debug(D_AIRQ))TELNET.printf(F("GET return code = (%d) %s\r\n"), ReturnCode, (ReturnCode == HTTP_CODE_OK) ? "OK" : "FAILED");
		if (ReturnCode == HTTP_CODE_OK) {
			if (Debug(D_AIRQ))TELNET.printf(F("Description = %s\r\n"), targetr);
			if (Debug(D_AIRQ))TELNET.printf(F("Air Quality = %d\r\n"), AQI);
			if (Debug(D_AIRQ))TELNET.printf(F("Total VOC = %d ppb\r\n"), TVOC);
			if (Debug(D_AIRQ))TELNET.printf(F("Total eCO2 = %d ppm\r\n"), eCO2);
			if (Debug(D_AIRQ))TELNET.printf(F("Average Mode = %s\r\n"), AverageMode ? "YES" : "NO");
		};
	};
}

/******************************************************************************************************
** BUILD CONFIG BODY  *********************************************************************************
*******************************************************************************************************
*/
static void BuildConfig(void) {
	uint8_t offset;
	char	schedule[25]{};

	fileString = "HOSTNAME=" + String(Hostname);
	fileString += "\nPAGETITLE=" + String(EEP.description);
	fileString += "\nVERSION=";
	fileString += String(int(MAJOR_VERSION));
	fileString += ".";
	fileString += String(int(MINOR_VERSION));
	fileString += ".";
	fileString += String(int(PATCH_VERSION));
	fileString += "\nWIFISSID=" + String(SavedSSID);
	fileString += "\nWIFIPASSWORD=" + String(SavedPWD);
	fileString += "\nSHOWMAINSLOGAN=" + String(EEP.showmainslogan);
	fileString += "\nMAINSLOGAN=" + String(EEP.mainslogan);
	fileString += "\nMAINSLOGANLOOPS=" + String(EEP.mainsloganloops);
	fileString += "\nSHOWGUESTSLOGAN=" + String(EEP.showguestslogan);
	fileString += "\nGUESTSLOGAN=" + String(EEP.guestslogan);
	fileString += "\nGUESTSLOGANLOOPS=" + String(EEP.guestsloganloops);
	fileString += "\nSHOWLOGO=" + String(EEP.showlogo);
	fileString += "\nSHOWDATE=" + String(EEP.showdate);
	fileString += "\nSHOWTIME=" + String(EEP.showtime);
	fileString += "\nSHOWTEMP=" + String(EEP.showtemp);
	fileString += "\nSHOWEXTERNAL=" + String(EEP.showext);
	fileString += "\nSHOWOPTIONAL=" + String(EEP.showopt);
	fileString += "\nSHOWHUMIDITY=" + String(EEP.showhumidity);
	fileString += "\nSHOWAQI=" + String(EEP.showaqi);
	fileString += "\nSHOWTVOC=" + String(EEP.showtvoc);
	fileString += "\nSHOWECO2=" + String(EEP.showeco2);
	fileString += "\nSHOWSUNPOWER=" + String(EEP.showsunpower);
	fileString += "\nSHOWP1=" + String(EEP.showp1);
	fileString += "\nSHOWP1PEAK=" + String(EEP.showp1peak);
	fileString += "\nP1URL=" + String(EEP.p1url);
	fileString += "\nP1SQL=" + String(EEP.p1sql);
	fileString += "\nP1V2=" + String(EEP.p1v2);
	fileString += "\nP1TOKEN=" + String(EEP.p1token);
	fileString += "\nP1SQLTABLE=" + String(EEP.p1sqltable);
	fileString += "\nP1SQLFREQ=" + String(EEP.p1sqlfreq);
	fileString += "\nPRICESQL=" + String(EEP.pricesql);
	fileString += "\nPRICESQLTABLE=" + String(EEP.pricesqltable);
	fileString += "\nPRICESQLOIL=" + String(EEP.pricesqloil);
	fileString += "\nPRICESQLGOLD=" + String(EEP.pricesqlgold);
	fileString += "\nPRICESQLPOWER=" + String(EEP.pricesqlpower);
	fileString += "\nPRICESQLFREQ=" + String(EEP.pricesqlfreq);
	fileString += "\nCAPRATE=" + String(EEP.caprate, 2);
	fileString += "\nCAPVAT=" + String(EEP.capvat, 1);
	fileString += "\nCAPMONTH=" + String(EEP.capmonth);
	fileString += "\nPUSHUSER=" + String(EEP.pushuser);
	fileString += "\nPUSHTOKEN=" + String(EEP.pushtoken);
	fileString += "\nPUSHTOKEN2=" + String(EEP.pushtoken2);
	fileString += "\nPUSHDEVICE=" + String(EEP.pushdevice);
	fileString += "\nPUSHTEMP=" + String(EEP.pushtemp);
	fileString += "\nPUSHTMAX=" + String(EEP.pushtmax, 1);
	fileString += "\nPUSHTMIN=" + String(EEP.pushtmin, 1);
	fileString += "\nPUSHREPEAT=" + String(EEP.pushrepeat);
	fileString += "\nPUSHP1=" + String(EEP.pushp1);
	fileString += "\nPUSHP1LIMIT=" + String(EEP.pushp1limit);
	fileString += "\nPUSHP1POLL=" + String(EEP.pushp1poll);
	fileString += "\nPUSHP1WAIT=" + String(EEP.pushp1wait);
	fileString += "\nPUSHP1STEP=" + String(EEP.pushp1step);

	fileString += "\nLICENSE=" + String(EEP.license);
	fileString += "\nSHOWAQILONG=" + String(EEP.showaqilong);
	fileString += "\nAQIFONT=" + String(EEP.aqifont);
	fileString += "\nSHOWAQIFILL=" + String(EEP.showaqifill);
	fileString += "\nAQIONLYFROM=" + String(EEP.aqionlyfrom);
	fileString += "\nPRESSURESHOW=" + String(EEP.pressureshow);
	fileString += "\nPRESSURELOCATION=" + String(EEP.pressurelocation);
	fileString += "\nPRESSUREMODE=" + String(EEP.pressuremode);
	fileString += "\nPRESSURESQL=" + String(EEP.pressuresql);
	fileString += "\nPRESSURELOOPS=" + String(EEP.pressureloops);
	fileString += "\nPRESSUREREFERENCE=" + String(EEP.pressurereference);
	fileString += "\nPRESSUREURL=" + String(EEP.pressureurl);
	fileString += "\nHUMIDITYLOOPS=" + String(EEP.humidityloops);
	fileString += "\nDATEMODE=" + String(EEP.datemode);
	fileString += "\nDATELOOPS=" + String(EEP.dateloops);
	fileString += "\nCORTMP=" + String(EEP.cortmp);
	fileString += "\nCORHUM=" + String(EEP.corhum);
	fileString += "\nTEMPMIN=" + String(EEP.tempmin);
	fileString += "\nTEMPMAX=" + String(EEP.tempmax);
	fileString += ConvertFromTimeElement(EEP.mintime, "TIMEMIN");
	fileString += ConvertFromTimeElement(EEP.maxtime, "TIMEMAX");
	fileString += "\nABSTEMPMIN=" + String(EEP.abstempmin);
	fileString += "\nABSTEMPMAX=" + String(EEP.abstempmax);
	fileString += ConvertFromTimeElement(EEP.absmintime, "ABSTIMEMIN");
	fileString += ConvertFromTimeElement(EEP.absmaxtime, "ABSTIMEMAX");
	fileString += "\nUPDATEENABLE=" + String(EEP.updateenable);
	fileString += "\nFTPSERVER=" + String(EEP.ftpserver);
	fileString += "\nFTPUSER=" + String(EEP.ftpuser);
	fileString += "\nFTPPSWD=" + String(EEP.ftppswd);
	fileString += "\nLUMLOW=" + String(EEP.lumlow);
	fileString += "\nLUMHIGH=" + String(EEP.lumhigh);
	fileString += "\nDISPLAYTEST=" + String(EEP.displaytest);
	fileString += "\nSCROLLMODEIN=" + String(EEP.scrollmodein);
	fileString += "\nSCROLLMODEOUT=" + String(EEP.scrollmodeout);
	fileString += "\nRUNSPEED=" + String(EEP.runspeed);
	fileString += "\nSCROLLSPEED=" + String(EEP.scrollspeed);
	fileString += "\nFONT=" + String(EEP.font);
	fileString += "\nLOOKDELAYOTHER=" + String(EEP.lookdelayother);
	fileString += "\nLOOKDELAYTIME=" + String(EEP.lookdelaytime);
	fileString += "\nHIDEDELAY=" + String(EEP.hidedelay);
	for (offset = 0; offset < 24; offset++) schedule[offset] = EEP.brightness[offset] + '0';
	schedule[24] = 0;
	snprintf(arrayToStore, sizeof(arrayToStore), "\nSCHEDULE=%s", schedule);
	fileString += arrayToStore;
	fileString += "\nSCROLLMODEIN=" + String(EEP.scrollmodein);
	fileString += "\nSCROLLMODEOUT=" + String(EEP.scrollmodeout);
	fileString += "\nRUNSPEED=" + String(EEP.runspeed);
	fileString += "\nSCROLLSPEED=" + String(EEP.scrollspeed);
	fileString += "\nLANGUAGE=" + String(EEP.language);
	fileString += "\nSQLACTIVE=" + String(EEP.sqlactive);
	fileString += "\nMINMAXACTIVE=" + String(EEP.minmaxenable);
	fileString += "\nSAVEMINMAXSQL=" + String(EEP.saveminmaxsql);
	fileString += "\nAUTOSEARCHEXT=" + String(EEP.autosearchext);
	fileString += "\nAUTOSEARCHAIR=" + String(EEP.autosearchair);
	fileString += "\nAUTOSEARCHSUN=" + String(EEP.autosearchsun);
	fileString += "\nSHOWGOLD=" + String(EEP.showgold);
	fileString += "\nGETGOLDEXTERNAL=" + String(EEP.getgoldexternal);
	fileString += "\nGOLDAPIKEY=" + String(EEP.goldapikey);
	fileString += "\nGOLDURL=" + String(EEP.goldurl);
	fileString += "\nGOLDPORT=" + String(EEP.goldport);
	fileString += "\nSHOWSTOCK=" + String(EEP.showstock);
	fileString += "\nGETSTOCKEXTERNAL=" + String(EEP.getstockexternal);
	fileString += "\nSTOCKURL=" + String(EEP.stockurl);
	fileString += "\nSTOCKPORT=" + String(EEP.stockport);
	fileString += "\nSTOCKAPIKEY=" + String(EEP.stockapikey);
	fileString += "\nSHOWELEC=" + String(EEP.showelectricity);
	fileString += "\nGETELECEXTERNAL=" + String(EEP.getelecexternal);
	fileString += "\nELECURL=" + String(EEP.elecurl);
	fileString += "\nELECPORT=" + String(EEP.elecport);
	fileString += "\nMASTER=" + String(EEP.master);
	fileString += "\nNTPSERVER=" + String(EEP.ntpserver);
	fileString += "\nSUNURL=" + String(EEP.sunurl);
	fileString += "\nSUNMASTERPORT=" + String(EEP.sunport);
	fileString += "\nTIMEZONE=" + String(EEP.timezone);
	fileString += "\nLONGITUDE=" + String(EEP.longitude, 20);
	fileString += "\nLATITUDE=" + String(EEP.latitude, 20);
	fileString += "\nGMT=" + String(EEP.gmt);
	fileString += "\nUSESUNSTATUS=" + String(EEP.usesunstatus);
	fileString += "\nSHOWSUNTIME=" + String(EEP.showsuntime);
	fileString += "\nUSEDYNAMICMDNS=" + String(EEP.usedynamicmdns);
	fileString += "\nEXTURL=" + String(EEP.exturl);
	fileString += "\nEXTPORT=" + String(EEP.extport);
	fileString += "\nAIRURL=" + String(EEP.airurl);
	fileString += "\nAIRPORT=" + String(EEP.airport);
	fileString += "\nOPTURL=" + String(EEP.opturl);
	fileString += "\nOPTTITLE=" + String(EEP.opttitle);
	fileString += "\nLEDBLUE=" + String(EEP.ledblue);
	fileString += "\nSHOWABSMINMAX=" + String(EEP.showabsminmax);
	fileString += "\nSHOWEMU=" + String(EEP.showemu);
	fileString += "\nUSERELAY=" + String(EEP.userelay);
	fileString += "\nUSEOPTRELAY=" + String(EEP.useoptrelay);
	fileString += "\nUSEAIRRELAY=" + String(EEP.useairrelay);
	fileString += "\nAIRNAME=" + String(EEP.airname);
	fileString += "\nRELAYURL=" + String(EEP.relayurl);
	fileString += "\nOPTNAME=" + String(EEP.optname);
	fileString += "\nOPTPORT=" + String(EEP.optport);
	fileString += "\nSQLSERVER=" + String(EEP.sqlserver);
	fileString += "\nSQLTABLE=" + String(EEP.sqltable);
	fileString += "\nSQLTABLEM=" + String(EEP.sqltableM);
	fileString += "\nSQLUSER=" + String(EEP.sqluser);
	fileString += "\nSQLPSWD=" + String(EEP.sqlpswd);
	fileString += "\nWIFITOSQL=" + String(EEP.wifitosql);
	fileString += "\nHCOLOR0=" + String(EEP.htmlcolors[0]);
	fileString += "\nHCOLOR1=" + String(EEP.htmlcolors[1]);
	fileString += "\nHCOLOR2=" + String(EEP.htmlcolors[2]);
	fileString += "\nHCOLOR3=" + String(EEP.htmlcolors[3]);
	fileString += "\nHCOLOR4=" + String(EEP.htmlcolors[4]);
	fileString += "\nHCOLOR5=" + String(EEP.htmlcolors[5]);
	fileString += "\nSHOWTIMEINHTML=" + String(EEP.showtimeinhtml);
	fileString += "\nADDPRESSURE=" + String(EEP.addpressure);
	fileString += "\nADDOTHER=" + String(EEP.addother);
	fileString += "\nSIGNATURE=" + String(EEP.signature);
	fileString += "\nEOF=EOF";
	fileString += "\n";
};

/******************************************************************************************************
** SAFE RESTORE HELPERS *******************************************************************************
*******************************************************************************************************
*/
/* Accepts only #rrggbb, so a damaged or hand edited backup can never store a broken colour. */
static bool CopyColor(char* dst, size_t size, const String& v)
{
	if (size < 8 || v.length() != 7 || v.charAt(0) != '#') return(false);
	for (int i = 1; i < 7; i++) if (!isxdigit((unsigned char)v.charAt(i))) return(false);
	v.toCharArray(dst, size);
	return(true);
}

/* One "NAME=value" line of a backup file. Blank lines, comments and lines without a name are skipped. */
static void RestoreLine(const String& line)
{
	int eq = line.indexOf('=');
	if (eq <= 0) return;
	String name = line.substring(0, eq);
	String value = line.substring(eq + 1);
	name.trim();
	value.trim();
	if (name.length() == 0 || name.charAt(0) == '#') return;
	ProcessEntry(name, value);
}

/******************************************************************************************************
** PROCESS ENTRY IN STORAGE****************************************************************************
*******************************************************************************************************
*/
static void ProcessEntry(const String& Parameter, const String& Value) {

	int offset;
	char schedule[25];
	char tempstr[40];
	if (Debug(D_WEBSETUP))TELNET.printf("Setup |%s|=|%s|\r\n", Parameter.c_str(), Value.c_str());
	if (Parameter.equals("CORTMP")) EEP.cortmp = Value.toFloat();
	if (Parameter.equals("CORHUM")) EEP.corhum = Value.toFloat();

	if (Parameter.equals("TEMPMIN")) EEP.tempmin = Value.toFloat();
	if (Parameter.equals("TEMPMAX")) EEP.tempmax = Value.toFloat();
	if (Parameter.equals("TIMEMIN")) {
		Value.toCharArray(tempstr, sizeof(tempstr));
		EEP.mintime = ConvertToTimeElement(tempstr, false);
	};
	if (Parameter.equals("TIMEMAX")) {
		Value.toCharArray(tempstr, sizeof(tempstr));
		EEP.maxtime = ConvertToTimeElement(tempstr, false);
	};
	if (Parameter.equals("ABSTEMPMIN")) EEP.abstempmin = Value.toFloat();
	if (Parameter.equals("ABSTEMPMAX")) EEP.abstempmax = Value.toFloat();
	if (Parameter.equals("ABSTIMEMIN")) {
		Value.toCharArray(tempstr, sizeof(tempstr));
		EEP.absmintime = ConvertToTimeElement(tempstr, false);
	};
	if (Parameter.equals("ABSTIMEMAX")) {
		Value.toCharArray(tempstr, sizeof(tempstr));
		EEP.absmaxtime = ConvertToTimeElement(tempstr, false);
	};
	if (Parameter.equals("LUMLOW")) EEP.lumlow = Value.toInt();
	if (Parameter.equals("LUMHIGH")) EEP.lumhigh = Value.toInt();
	if (Parameter.equals("DISPLAYTEST")) EEP.displaytest = Value.toInt();
	if (Parameter.equals("LOOKDELAYOTHER")) EEP.lookdelayother = Value.toInt();
	if (Parameter.equals("LOOKDELAYTIME")) EEP.lookdelaytime = Value.toInt();
	if (Parameter.equals("HIDEDELAY")) EEP.hidedelay = Value.toInt();
	if (Parameter.equals("SHOWLOGO")) EEP.showlogo = Value.toInt();
	if (Parameter.equals("SHOWMAINSLOGAN")) EEP.showmainslogan = Value.toInt();
	if (Parameter.equals("MAINSLOGANLOOPS")) EEP.mainsloganloops = Value.toInt();
	if (Parameter.equals("SHOWGUESTSLOGAN")) EEP.showguestslogan = Value.toInt();
	if (Parameter.equals("GUESTSLOGANLOOPS")) EEP.guestsloganloops = Value.toInt();
	if (Parameter.equals("SCROLLMODEIN")) EEP.scrollmodein = Value.toInt();
	if (Parameter.equals("SCROLLMODEOUT")) EEP.scrollmodeout = Value.toInt();
	if (Parameter.equals("RUNSPEED")) EEP.runspeed = Value.toInt();
	if (Parameter.equals("SCROLLSPEED")) EEP.scrollspeed = Value.toInt();
	if (Parameter.equals("FONT")) EEP.font = Value.toInt();
	if (Parameter.equals("SHOWAQI")) EEP.showaqi = Value.toInt();
	if (Parameter.equals("AQIFONT")) EEP.aqifont = Value.toInt();
	if (Parameter.equals("SHOWTIME")) EEP.showtime = Value.toInt();
	if (Parameter.equals("SHOWTEMP")) EEP.showtemp = Value.toInt();
	if (Parameter.equals("SHOWAQILONG")) EEP.showaqilong = Value.toInt();
	if (Parameter.equals("SHOWAQIFILL")) EEP.showaqifill = Value.toInt();
	if (Parameter.equals("AQIONLYFROM")) EEP.aqionlyfrom = Value.toInt();
	if (Parameter.equals("SHOWTVOC")) EEP.showtvoc = Value.toInt();
	if (Parameter.equals("SHOWECO2")) EEP.showeco2 = Value.toInt();
	if (Parameter.equals("SHOWHUMIDITY")) EEP.showhumidity = Value.toInt();
	if (Parameter.equals("HUMIDITYLOOPS")) EEP.humidityloops = Value.toInt();
	if (Parameter.equals("PRESSURESHOW")) EEP.pressureshow = Value.toInt();
	if (Parameter.equals("PRESSUREMODE")) EEP.pressuremode = Value.toInt();
	if (Parameter.equals("PRESSURESQL")) EEP.pressuresql = Value.toInt();
	if (Parameter.equals("PRESSURELOCATION")) EEP.pressurelocation = Value.toInt();
	if (Parameter.equals("PRESSUREURL")) Value.toCharArray(EEP.pressureurl, sizeof(EEP.pressureurl));
	if (Parameter.equals("PRESSUREREFERENCE")) EEP.pressurereference = Value.toInt();
	if (Parameter.equals("PRESSURELOOPS")) EEP.pressureloops = Value.toInt();
	if (Parameter.equals("SHOWDATE")) EEP.showdate = Value.toInt();
	if (Parameter.equals("DATEMODE")) EEP.datemode = Value.toInt();
	if (Parameter.equals("DATELOOPS")) EEP.dateloops = Value.toInt();
	if (Parameter.equals("SHOWEXTERNAL")) EEP.showext = Value.toInt();
	if (Parameter.equals("SHOWOPTIONAL")) EEP.showopt = Value.toInt();
	if (Parameter.equals("AUTOSEARCHEXT")) EEP.autosearchext = Value.toInt();
	if (Parameter.equals("AUTOSEARCHAIR")) EEP.autosearchair = Value.toInt();
	if (Parameter.equals("AUTOSEARCHSUN")) EEP.autosearchsun = Value.toInt();
	if (Parameter.equals("USEDYNAMICMDNS")) EEP.usedynamicmdns = Value.toInt();
	if (Parameter.equals("EXTPORT")) EEP.extport = Value.toInt();
	if (Parameter.equals("AIRPORT")) EEP.airport = Value.toInt();
	if (Parameter.equals("OPTPORT")) EEP.optport = Value.toInt();
	if (Parameter.equals("LANGUAGE")) EEP.language = Value.toInt();
	if (Parameter.equals("SQLACTIVE")) EEP.sqlactive = Value.toInt();
	if (Parameter.equals("MINMAXACTIVE")) EEP.minmaxenable = Value.toInt();
	if (Parameter.equals("SAVEMINMAXSQL")) EEP.saveminmaxsql = Value.toInt();
	if (Parameter.equals("UPDATEENABLE")) EEP.updateenable = Value.toInt();
	if (Parameter.equals("SUNPORT") || Parameter.equals("SUNMASTERPORT")) EEP.sunport = Value.toInt();
	if (Parameter.equals("SHOWSUNPOWER")) EEP.showsunpower = Value.toInt();
	if (Parameter.equals("SHOWP1")) EEP.showp1 = Value.toInt();
	if (Parameter.equals("SHOWP1PEAK")) EEP.showp1peak = Value.toInt();
	if (Parameter.equals("P1URL")) Value.toCharArray(EEP.p1url, sizeof(EEP.p1url));
	if (Parameter.equals("P1SQL")) EEP.p1sql = Value.toInt();
	if (Parameter.equals("P1V2")) EEP.p1v2 = Value.toInt();
	if (Parameter.equals("CAPRATE")) EEP.caprate = Value.toFloat();
	if (Parameter.equals("CAPVAT")) EEP.capvat = Value.toFloat();
	if (Parameter.equals("CAPMONTH")) EEP.capmonth = constrain(Value.toInt(), 1, 12);
	if (Parameter.equals("PUSHUSER")) Value.toCharArray(EEP.pushuser, sizeof(EEP.pushuser));
	if (Parameter.equals("PUSHTOKEN")) Value.toCharArray(EEP.pushtoken, sizeof(EEP.pushtoken));
	if (Parameter.equals("PUSHTOKEN2")) Value.toCharArray(EEP.pushtoken2, sizeof(EEP.pushtoken2));
	if (Parameter.equals("PUSHDEVICE")) Value.toCharArray(EEP.pushdevice, sizeof(EEP.pushdevice));
	if (Parameter.equals("PUSHTEMP")) EEP.pushtemp = Value.toInt();
	if (Parameter.equals("PUSHTMAX")) EEP.pushtmax = Value.toFloat();
	if (Parameter.equals("PUSHTMIN")) EEP.pushtmin = Value.toFloat();
	if (Parameter.equals("PUSHREPEAT")) EEP.pushrepeat = constrain(Value.toInt(), 0, 1440);
	if (Parameter.equals("PUSHP1")) EEP.pushp1 = Value.toInt();
	if (Parameter.equals("PUSHP1POLL")) EEP.pushp1poll = constrain(Value.toInt(), 10, 60);
	if (Parameter.equals("PUSHP1WAIT")) EEP.pushp1wait = constrain(Value.toInt(), 30, 600);
	if (Parameter.equals("PUSHP1STEP")) EEP.pushp1step = constrain(Value.toInt(), 0, 5000);
	if (Parameter.equals("PUSHP1LIMIT")) EEP.pushp1limit = constrain(Value.toInt(), 0, 20000);
	if (Parameter.equals("P1TOKEN")) Value.toCharArray(EEP.p1token, sizeof(EEP.p1token));
	if (Parameter.equals("P1SQLTABLE")) Value.toCharArray(EEP.p1sqltable, sizeof(EEP.p1sqltable));
	if (Parameter.equals("PRICESQL")) EEP.pricesql = Value.toInt();
	if (Parameter.equals("PRICESQLTABLE")) Value.toCharArray(EEP.pricesqltable, sizeof(EEP.pricesqltable));
	if (Parameter.equals("PRICESQLOIL")) EEP.pricesqloil = Value.toInt();
	if (Parameter.equals("PRICESQLGOLD")) EEP.pricesqlgold = Value.toInt();
	if (Parameter.equals("PRICESQLPOWER")) EEP.pricesqlpower = Value.toInt();
	if (Parameter.equals("PRICESQLFREQ")) { EEP.pricesqlfreq = Value.toInt(); if (EEP.pricesqlfreq < 5 || EEP.pricesqlfreq > 1440) EEP.pricesqlfreq = 30; }
	if (Parameter.equals("P1SQLFREQ")) { EEP.p1sqlfreq = Value.toInt(); if (EEP.p1sqlfreq < 1 || EEP.p1sqlfreq > 1440) EEP.p1sqlfreq = 15; }
	if (Parameter.equals("LICENSE")) {
		String lk = Value;
		lk.trim();
		lk.toCharArray(EEP.license, sizeof(EEP.license));
		licensedP1 = LicenseP1Valid();			// a key that comes back from the cloud copy counts at once
		if (licensedP1) enableP1 = true;
	}
	if (Parameter.equals("LONGITUDE")) EEP.longitude = Value.toFloat();
	if (Parameter.equals("LATITUDE")) EEP.latitude = Value.toFloat();
	if (Parameter.equals("GMT")) EEP.gmt = Value.toInt();
	if (Parameter.equals("ADDOTHER")) EEP.addother = Value.toInt();
	if (Parameter.equals("SHOWSUNTIME")) EEP.showsuntime = Value.toInt();
	if (Parameter.equals("USESUNSTATUS")) EEP.usesunstatus = Value.toInt();
	if (Parameter.equals("MASTER")) EEP.master = Value.toInt();
	if (Parameter.equals("WIFITOSQL")) EEP.wifitosql = Value.toInt();
	if (Parameter.equals("SHOWSTOCK")) EEP.showstock = Value.toInt();
	if (Parameter.equals("SHOWGOLD")) EEP.showgold = Value.toInt();
	if (Parameter.equals("GOLDPORT")) EEP.goldport = Value.toInt();
	if (Parameter.equals("STOCKPORT")) EEP.stockport = Value.toInt();
	if (Parameter.equals("GOLDAPIKEY")) Value.toCharArray(EEP.goldapikey, sizeof(EEP.goldapikey));
	if (Parameter.equals("STOCKAPIKEY")) Value.toCharArray(EEP.stockapikey, sizeof(EEP.stockapikey));
	if (Parameter.equals("STOCKURL")) Value.toCharArray(EEP.stockurl, sizeof(EEP.stockurl));
	if (Parameter.equals("GOLDURL")) Value.toCharArray(EEP.goldurl, sizeof(EEP.goldurl));
	if (Parameter.equals("SHOWELECTRICITY") || Parameter.equals("SHOWELEC")) EEP.showelectricity = Value.toInt();
	if (Parameter.equals("GETGOLDEXTERNAL")) EEP.getgoldexternal = Value.toInt();
	if (Parameter.equals("GETSTOCKEXTERNAL")) EEP.getstockexternal = Value.toInt();
	if (Parameter.equals("GETELECEXTERNAL")) EEP.getelecexternal = Value.toInt();
	if (Parameter.equals("ELECURL")) Value.toCharArray(EEP.elecurl, sizeof(EEP.elecurl));
	if (Parameter.equals("ELECPORT")) EEP.elecport = Value.toInt();
	if (Parameter.equals("FTPSERVER")) Value.toCharArray(EEP.ftpserver, sizeof(EEP.ftpserver));
	if (Parameter.equals("FTPUSER")) Value.toCharArray(EEP.ftpuser, sizeof(EEP.ftpuser));
	if (Parameter.equals("FTPPSWD")) Value.toCharArray(EEP.ftppswd, sizeof(EEP.ftppswd));
	if (Parameter.equals("NTPSERVER")) Value.toCharArray(EEP.ntpserver, sizeof(EEP.ntpserver));
	if (Parameter.equals("TIMEZONE")) Value.toCharArray(EEP.timezone, sizeof(EEP.timezone));
	if (Parameter.equals("PAGETITLE")) Value.toCharArray(EEP.description, sizeof(EEP.description));
	if (Parameter.equals("EXTURL")) Value.toCharArray(EEP.exturl, sizeof(EEP.exturl));
	if (Parameter.equals("AIRURL")) Value.toCharArray(EEP.airurl, sizeof(EEP.airurl));
	if (Parameter.equals("OPTURL")) Value.toCharArray(EEP.opturl, sizeof(EEP.opturl));
	if (Parameter.equals("OPTTITLE")) Value.toCharArray(EEP.opttitle, sizeof(EEP.opttitle));
	if (Parameter.equals("LEDBLUE")) EEP.ledblue = Value.toInt();
	if (Parameter.equals("SHOWABSMINMAX")) EEP.showabsminmax = Value.toInt();
	if (Parameter.equals("SHOWEMU")) EEP.showemu = Value.toInt();
	if (Parameter.equals("USERELAY")) EEP.userelay = Value.toInt();
	if (Parameter.equals("USEOPTRELAY")) EEP.useoptrelay = Value.toInt();
	if (Parameter.equals("USEAIRRELAY")) EEP.useairrelay = Value.toInt();
	if (Parameter.equals("AIRNAME")) Value.toCharArray(EEP.airname, sizeof(EEP.airname));
	if (Parameter.equals("RELAYURL")) Value.toCharArray(EEP.relayurl, sizeof(EEP.relayurl));
	if (Parameter.equals("OPTNAME")) Value.toCharArray(EEP.optname, sizeof(EEP.optname));
	if (Parameter.equals("SQLSERVER")) Value.toCharArray(EEP.sqlserver, sizeof(EEP.sqlserver));
	if (Parameter.equals("SQLTABLE")) Value.toCharArray(EEP.sqltable, sizeof(EEP.sqltable));
	if (Parameter.equals("SQLTABLEM")) Value.toCharArray(EEP.sqltableM, sizeof(EEP.sqltableM));
	if (Parameter.equals("SQLUSER")) Value.toCharArray(EEP.sqluser, sizeof(EEP.sqluser));
	if (Parameter.equals("SQLPSWD")) Value.toCharArray(EEP.sqlpswd, sizeof(EEP.sqlpswd));
	if (Parameter.equals("MAINSLOGAN")) Value.toCharArray(EEP.mainslogan, sizeof(EEP.mainslogan));
	if (Parameter.equals("GUESTSLOGAN")) Value.toCharArray(EEP.guestslogan, sizeof(EEP.guestslogan));
	if (Parameter.equals("SUNURL")) Value.toCharArray(EEP.sunurl, sizeof(EEP.sunurl));
	if (Parameter.equals("HCOLOR0")) CopyColor(EEP.htmlcolors[0], sizeof(EEP.htmlcolors[0]), Value);
	if (Parameter.equals("HCOLOR1")) CopyColor(EEP.htmlcolors[1], sizeof(EEP.htmlcolors[1]), Value);
	if (Parameter.equals("HCOLOR2")) CopyColor(EEP.htmlcolors[2], sizeof(EEP.htmlcolors[2]), Value);
	if (Parameter.equals("HCOLOR3")) CopyColor(EEP.htmlcolors[3], sizeof(EEP.htmlcolors[3]), Value);
	if (Parameter.equals("HCOLOR4")) CopyColor(EEP.htmlcolors[4], sizeof(EEP.htmlcolors[4]), Value);
	if (Parameter.equals("HCOLOR5")) CopyColor(EEP.htmlcolors[5], sizeof(EEP.htmlcolors[5]), Value);
	if (Parameter.equals("SHOWTIMEINHTML")) EEP.showtimeinhtml = Value.toInt();
	if (Parameter.equals("ADDPRESSURE")) EEP.addpressure = Value.toInt();
	if (Parameter.equals("SCHEDULE")) {
		Value.toCharArray(schedule, sizeof(schedule));
		bool valid = (Value.length() >= 24);
		for (offset = 0; offset < 24 && valid; offset++)
			if (schedule[offset] < '0' || schedule[offset] > '2') valid = false;
		if (valid)
			for (offset = 0; offset < 24; offset++)
				EEP.brightness[offset] = schedule[offset] - '0';
	};
}


/******************************************************************************************************
******* LED STATUS CODE *******************************************************************************
*******************************************************************************************************
*/
static void tick()
{
	state = !state;
	M.setPoint(7, 0, state);
	digitalWrite(LED_BUILTIN, state);
}

/******************************************************************************************************
** CALLED WHEN ENTERING SETUP MODE ********************************************************************
*******************************************************************************************************
*/
static void configModeCallback(WiFiManager* myWiFiManager) {
	ticker.attach(0.2, tick);
}

/******************************************************
 **  HTTP SERVER CLIENT REPORTING *********************
 ******************************************************
 */
static void DebugInfo(char* msg) {
	if (Debug(D_WEBREQUEST)) TELNET.printf("HTTP request: /%s client -> IP=%s\r\n", msg, server.client().remoteIP().toString().c_str());
}

/******************************************************************************************************
** DEBUG LINES START LINE INFO*************************************************************************
*******************************************************************************************************
*/
static bool Debug(uint8_t code) {

	if (debug) TELNET.printf("%02d:%02d:%02d-%s: ", hour(), minute(), second(), info[code]);
	return(debug);
}

/******************************************************************************************************
**** GET NTP TIME PROCESSOR ***************************************************************************
*******************************************************************************************************
*/
static time_t timesyncer(void) {
	tmElements_t timeinfo{};
	tm timel;
	configTzTime(EEP.timezone, EEP.ntpserver);
	if (!getLocalTime(&timel)) {
		return((time_t)NULL);
	}
	timeinfo.Day = timel.tm_mday;
	timeinfo.Month = timel.tm_mon + 1;
	timeinfo.Year = timel.tm_year - 70;
	timeinfo.Hour = timel.tm_hour;
	timeinfo.Minute = timel.tm_min;
	timeinfo.Second = timel.tm_sec;
	daylightsavingstate = timel.tm_isdst;
	timeSyncMs = millis();
	timeSyncCount++;
	return(makeTime(timeinfo));
}

/******************************************************************************************************
**** GET WIFI RESET REASON ****************************************************************************
*******************************************************************************************************
*/
static void GetWiFiErrorMeaning(int reason) {

	for (uint8_t r = 0; r < WIFIERRORCOUNT; r++) {
		if (reason == WiFi_Error[r].error) {
			snprintf(wifiresetreason, sizeof(wifiresetreason), "(%d) %s", reason, WiFi_Error[r].description);
			return;
		};
	};
}

/******************************************************************************************************
**** GET CPU RESET REASON *****************************************************************************
*******************************************************************************************************
*/
static uint8_t GetResetReason(int cpucore) {

	uint8_t error = rtc_get_reset_reason(cpucore);
	if (error > 16) error = 0;
	strcpy(cpuresetreason, resetreasons[error]);
	return (error);
}

/******************************************************************************************************
** CONVERT TIMESTRING TO TIME ELEMENT *****************************************************************
*******************************************************************************************************
*/
static time_t ConvertToTimeElement(char* tempstr, bool separator)
{
	tmElements_t ttm{};
	int dd, mm, yy, HH, MM, SS;
	uint8_t r;
	SS = 0;
	if (separator == false)
		r = sscanf(tempstr, "%d/%d/%d %d:%d:%d", &dd, &mm, &yy, &HH, &MM, &SS);
	if (separator == true)
		r = sscanf(tempstr, "%d-%d-%dT%d:%d", &yy, &mm, &dd, &HH, &MM) + 1;
	if (r == 6) {
		ttm.Year = yy - 1970;
		ttm.Month = mm;
		ttm.Day = dd;
		ttm.Hour = HH;
		ttm.Minute = MM;
		ttm.Second = SS;
		return(makeTime(ttm));
	};
	return((time_t)0);
};

/******************************************************************************************************
** CONVERT TIMESTRING FROM TIME ELEMENT ***************************************************************
*******************************************************************************************************
*/
static char* ConvertFromTimeElement(time_t timestamp, const char* sel) {

	snprintf(workChar, sizeof(workChar), "\n%s=%d/%d/%4d %02d:%02d:%02d",
		sel,
		day(timestamp),
		month(timestamp),
		year(timestamp),
		hour(timestamp),
		minute(timestamp),
		second(timestamp));
	return(workChar);
};

/******************************************************************************************************
** CONVERT SLOGAN TO DISPLAY STRING *******************************************************************
*******************************************************************************************************
*/
static void ProcessSlogan(char* src) {

	char temp[40];
	int16_t offsets;
	int16_t offsetr;
	int16_t templ;
	int16_t currentminute;
	int16_t dayremain;
	int16_t beforeday;
	int8_t  rhour;
	int8_t  rminute;

	offsetr = 0;
	int srclen = strlen(src);
	memset(SloganResult, 0, 512);
	for (offsets = 0; offsets < srclen; offsets++) {
		if (offsetr > 460) break;		/* SloganResult is 512 bytes, one placeholder adds at most 40 */
		if (src[offsets] == '$') {
			switch (src[++offsets]) {
			case('0'):
				snprintf(temp, sizeof(temp), "%02d:%02d", hour(), minute());
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('1'):
				snprintf(temp, sizeof(temp), "%.1f", int_temp);
				templ = strlen(temp);
				temp[templ] = char(176);
				temp[templ + 1] = 'C';
				temp[templ + 2] = '\0';
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('2'):
				snprintf(temp, sizeof(temp), "%.1f", ext_temp);
				templ = strlen(temp);
				temp[templ] = char(176);
				temp[templ + 1] = 'C';
				temp[templ + 2] = '\0';
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('3'):
				snprintf(temp, sizeof(temp), "%.1f", opt_temp);
				templ = strlen(temp);
				temp[templ] = char(176);
				temp[templ + 1] = 'C';
				temp[templ + 2] = '\0';
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('4'):
				snprintf(temp, sizeof(temp), "%.1f", int_hum);
				strcat(temp, "%");
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('5'):
				snprintf(temp, sizeof(temp), "%02d:%02d", SUN.sunrisehour, SUN.sunriseminute);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('6'):
				snprintf(temp, sizeof(temp), "%02d:%02d", SUN.sunsethour, SUN.sunsetminute);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('7'):
				snprintf(temp, sizeof(temp), "%.1f", int_pressure);
				templ = strlen(temp);
				temp[templ] = 'm';
				temp[templ + 1] = 'B';
				temp[templ + 2] = '\0';
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('8'):
				Dusk2Dawn::min2str(temp, SUN.daylength);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('9'):
				snprintf(temp, sizeof(temp), "%d", SUN.daygainminutes);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('A'):
				snprintf(temp, sizeof(temp), "%d", abs(SUN.daygainminutes));
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('B'):
				if (EEP.language == LAN_US) strcpy(temp, Words_1_US[SUN.daygainminutes < 0 ? 0 : 1]);
				if (EEP.language == LAN_FR) strcpy(temp, Words_1_FR[SUN.daygainminutes < 0 ? 0 : 1]);
				if (EEP.language == LAN_NL) strcpy(temp, Words_1_NL[SUN.daygainminutes < 0 ? 0 : 1]);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('C'):
				if (EEP.language == LAN_US) strcpy(temp, Words_2_US[abs(SUN.daygainminutes) == 1 ? 0 : 1]);
				if (EEP.language == LAN_FR) strcpy(temp, Words_2_FR[abs(SUN.daygainminutes) == 1 ? 0 : 1]);
				if (EEP.language == LAN_NL) strcpy(temp, Words_2_NL[abs(SUN.daygainminutes) == 1 ? 0 : 1]);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('D'):
				currentminute = hour() * 60 + minute();
				dayremain = SUN.sunset - currentminute;
				if (dayremain > (SUN.sunset - SUN.sunrise)) dayremain = SUN.sunset - SUN.sunrise;
				if (dayremain < 0) dayremain = 0;
				rhour = dayremain / 60;
				rminute = dayremain % 60;
				snprintf(temp, sizeof(temp), "%02d:%02d", rhour, rminute);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('E'):
				currentminute = hour() * 60 + minute();
				beforeday = SUN.sunrise - currentminute;
				if (beforeday < 0) beforeday = 0;
				rhour = beforeday / 60;
				rminute = beforeday % 60;
				snprintf(temp, sizeof(temp), "%02d:%02d", rhour, rminute);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('F'):
				snprintf(temp, sizeof(temp), "%.1f$", brentPrice);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('G'):
				snprintf(temp, sizeof(temp), "%.1f~", goldPrice);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('H'):
				snprintf(temp, sizeof(temp), "%.3f~", electricityPrice);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('P'):
				snprintf(temp, sizeof(temp), "%.2fkW", p1Power / 1000.0);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('Q'):
				snprintf(temp, sizeof(temp), "%.2fkW", p1Peak / 1000.0);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('T'):
				temp[0] = '\0';
				if (p1Tariff == 1 || p1Tariff == 2) {
					if (EEP.language == LAN_US) strcpy(temp, Words_3_US[p1Tariff - 1]);
					if (EEP.language == LAN_FR) strcpy(temp, Words_3_FR[p1Tariff - 1]);
					if (EEP.language == LAN_NL) strcpy(temp, Words_3_NL[p1Tariff - 1]);
				}
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('K'):
				snprintf(temp, sizeof(temp), "%d", AQI);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('L'):
				snprintf(temp, sizeof(temp), "%s", AirQualityDescription(AQI == 0 ? 1 : AQI));
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('M'):
				snprintf(temp, sizeof(temp), "%d", eCO2);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('N'):
				snprintf(temp, sizeof(temp), "%d", TVOC);
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('W'):
				snprintf(temp, sizeof(temp), "%d", day());
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('X'):
				snprintf(temp, sizeof(temp), "%s", CalculateMonth(month(), false));
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('Y'):
				snprintf(temp, sizeof(temp), "%d", year());
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			case('Z'):
				snprintf(temp, sizeof(temp), "%s", CalculateWeekDay(weekday(), false));
				strcat(SloganResult, temp);
				offsetr += strlen(temp);
				break;
			};
		}
		else	SloganResult[offsetr++] = src[offsets];
	};
	SloganResult[offsetr] = 0;
}


/******************************************************
******* CALCULATE SUNSET SUNRISE  *********************
*******************************************************
*/
static void CheckSunSetSunRise(bool daylightsaving) {


	Dusk2Dawn location(EEP.longitude, EEP.latitude, EEP.gmt);
	SUN.sunrise = location.sunrise(year(), month(), day(), daylightsaving);
	SUN.sunset = location.sunset(year(), month(), day(), daylightsaving);

	SUN.sunsethour = SUN.sunset / 60;
	SUN.sunsetminute = SUN.sunset % 60;
	SUN.sunrisehour = SUN.sunrise / 60;
	SUN.sunriseminute = SUN.sunrise % 60;
	SUN.daylength = SUN.sunset - SUN.sunrise;
	SUN.daylengthhour = (SUN.sunset - SUN.sunrise) / 60;
	SUN.daylengthminute = (SUN.sunset - SUN.sunrise) % 60;

	setSyncProvider(NULL);
	setTime(now() - 86400);  // now - 1 day
	SUN.sunriseyesterday = location.sunrise(year(), month(), day(), daylightsaving);
	SUN.sunsetyesterday = location.sunset(year(), month(), day(), daylightsaving);
	setTime(timesyncer());
	setSyncProvider(timesyncer);
	SUN.daylengthyesterday = (SUN.sunsetyesterday - SUN.sunriseyesterday);
	SUN.daygainminutes = SUN.daylength - SUN.daylengthyesterday;

	int currentminute = hour() * 60 + minute();
	if (currentminute > SUN.sunrise && currentminute < SUN.sunset)
		SUN.sunstatus = DAY;
	else
		SUN.sunstatus = NIGHT;
	Dusk2Dawn::min2str(SUN.sunrisetime, SUN.sunrise);
	Dusk2Dawn::min2str(SUN.sunsettime, SUN.sunset);
	if (Debug(D_SUNUPDN))TELNET.printf("Yesterday : %d\r\n", SUN.daylengthyesterday);
	if (Debug(D_SUNUPDN))TELNET.printf("Today : %d\r\n", SUN.daylength);
	if (Debug(D_SUNUPDN))TELNET.printf("Gain : %d\r\n", SUN.daygainminutes);
}

/******************************************************************************************************
 ** WRITE DATA TO SQL SERVER **************************************************************************
 ******************************************************************************************************
 */
static bool writeToSQL(bool mode, bool extended, bool nominmax, bool dominmax)
{
	StageScope stage(STG_SQL);
	char INSERT_DATA_S_N_M[] = "INSERT INTO %s (time, temp, hum, min, max) VALUES ('%s',%.1f,%.1f,%.1f,%.1f)";
	char INSERT_DATA_F_N_M[] = "INSERT INTO %s (time, temp, hum, pres, min, max) VALUES ('%s',%.1f,%.1f,%.1f,%.1f,%.1f)";
	char INSERT_DATA_S_E_M[] = "INSERT INTO %s (time, temp, hum, wifi, min, max) VALUES ('%s',%.1f,%.1f,%.1f,%.1f,%.1f)";
	char INSERT_DATA_F_E_M[] = "INSERT INTO %s (time, temp, hum, pres, wifi, min, max) VALUES ('%s',%.1f,%.1f,%.1f,%.1f,%.1f,%.1f)";
	char INSERT_DATA_S_N[] = "INSERT INTO %s (time, temp, hum) VALUES ('%s',%.1f,%.1f)";
	char INSERT_DATA_F_N[] = "INSERT INTO %s (time, temp, hum, pres) VALUES ('%s',%.1f,%.1f,%.1f)";
	char INSERT_DATA_S_E[] = "INSERT INTO %s (time, temp, hum, wifi) VALUES ('%s',%.1f,%.1f,%.1f)";
	char INSERT_DATA_F_E[] = "INSERT INTO %s (time, temp, hum, pres, wifi) VALUES ('%s',%.1f,%.1f,%.1f,%.1f)";
	char INSERT_DATA_M[] = "INSERT INTO %s "
		"(`time`, `min`, `max`, `average`, `count`) "
		"SELECT "
		"new.`time`, "
		"new.`min`, "
		"new.`max`, "
		"new.`average`, "
		"new.`count` "
		"FROM( "
		"SELECT "
		"DATE(`time`) AS `time`, "
		"MIN(`temp`) AS `min`, "
		"MAX(`temp`) AS `max`, "
		"ROUND(AVG(`temp`), 1) AS `average`, "
		"COUNT(`temp`) AS `count` "
		"FROM %s "
		"WHERE `time` >= '%s' "
		"AND `time` < '%s' "
		"GROUP BY DATE(`time`) "
		") AS new "
		"ON DUPLICATE KEY UPDATE "
		"`min` = new.`min`, "
		"`max` = new.`max`, "
		"`average` = new.`average`, "
		"`count` = new.`count`;";

	char query[600];
	char sqltime[20];
	char sqldatestr[20];
	char sqldateend[20];

	IPAddress sql_server;
	bool writeok = false;

	WiFi.hostByName(EEP.sqlserver, sql_server);
	if (conn.connect(sql_server, 3306, EEP.sqluser, EEP.sqlpswd, NULL)) {
		delay(500);
		MySQL_Cursor* cur_mem = new MySQL_Cursor(&conn);

		if (dominmax) {
			snprintf(sqldatestr, sizeof(sqldatestr), "%04d-%02d-%02d 00:00:00", year(), month(), day());
			time_t dtime = now() + 86400;
			struct tm* daylater;
			daylater = localtime(&dtime);
			snprintf(sqldateend, sizeof(sqldateend), "%04d-%02d-%02d 00:00:00", daylater->tm_year + 1900, daylater->tm_mon + 1, daylater->tm_mday);
			snprintf(query, sizeof(query), INSERT_DATA_M, EEP.sqltableM, EEP.sqltable, sqldatestr, sqldateend);
			if (Debug(D_WRITESQL)) TELNET.println(F("Hourly M database update."));
			writeok = cur_mem->execute(query);
			if (Debug(D_WRITESQL)) TELNET.printf("Write data %s.\r\n", writeok ? "successful" : "failed");
			delete cur_mem;
		}
		else {
			snprintf(sqltime, sizeof(sqltime), "%04d-%02d-%02d %02d:%02d:00", year(), month(), day(), hour(), minute());
			if (!mode && !extended && nominmax) snprintf(query, sizeof(query), INSERT_DATA_S_N_M, EEP.sqltable, sqltime, int_temp, int_hum, EEP.tempmin, EEP.tempmax);
			if (mode && !extended && nominmax)  snprintf(query, sizeof(query), INSERT_DATA_F_N_M, EEP.sqltable, sqltime, int_temp, int_hum, int_pressure, EEP.tempmin, EEP.tempmax);
			if (!mode && extended && nominmax)  snprintf(query, sizeof(query), INSERT_DATA_S_E_M, EEP.sqltable, sqltime, int_temp, int_hum, (float)WiFi.RSSI(), EEP.tempmin, EEP.tempmax);
			if (mode && extended && nominmax)   snprintf(query, sizeof(query), INSERT_DATA_F_E_M, EEP.sqltable, sqltime, int_temp, int_hum, int_pressure, (float)WiFi.RSSI(), EEP.tempmin, EEP.tempmax);
			if (!mode && !extended && !nominmax) snprintf(query, sizeof(query), INSERT_DATA_S_N, EEP.sqltable, sqltime, int_temp, int_hum);
			if (mode && !extended && !nominmax)  snprintf(query, sizeof(query), INSERT_DATA_F_N, EEP.sqltable, sqltime, int_temp, int_hum, int_pressure);
			if (!mode && extended && !nominmax)  snprintf(query, sizeof(query), INSERT_DATA_S_E, EEP.sqltable, sqltime, int_temp, int_hum, (float)WiFi.RSSI());
			if (mode && extended && !nominmax)   snprintf(query, sizeof(query), INSERT_DATA_F_E, EEP.sqltable, sqltime, int_temp, int_hum, int_pressure, (float)WiFi.RSSI());
			if (Debug(D_WRITESQL)) TELNET.println(F("Periodic 5 minutes reporting"));
			writeok = cur_mem->execute(query);
			delete cur_mem;
			if (Debug(D_WRITESQL)) TELNET.printf("Data write %s.\r\n", writeok ? "successful" : "failed");
		};
	}
	else if (Debug(D_WRITESQL))TELNET.println(F("Connection failed."));
	conn.close();
	return(writeok);
}



/******************************************************************************************************
******* SEND CONFIG TO SQL ****************************************************************************
*******************************************************************************************************
*/
void SendConfigToSQL(void) {
	StageScope stage(STG_SQL);

	if (Debug(D_WRITESQL)) TELNET.println(F("Reporting of update to SQL"));
	char REPORT_DATA[] = "INSERT INTO woeper.updates (time,hostname,title,ssid,pwd,version,ip,gw,dns) VALUES ('%s','%s','%s','%s','%s','%s','%s','%s','%s')";
	char query[512];
	char ver[8];
	char ipa[16];
	char ipg[16];
	char ipd[16];
	char updtime[40];
	IPAddress sql_server;
	bool writeok = false;

	WiFi.hostByName(EEP.sqlserver, sql_server);
	if (conn.connect(sql_server, 3306, EEP.sqluser, EEP.sqlpswd, NULL)) {
		if (Debug(D_WRITESQL)) TELNET.println(F("Connection opened to MySQL"));
		delay(500);
		MySQL_Cursor* cur_mem = new MySQL_Cursor(&conn);
		snprintf(ver, sizeof(ver), "%d.%d.%d", MAJOR_VERSION, MINOR_VERSION, PATCH_VERSION);
		strcpy(ipa, WiFi.localIP().toString().c_str());
		strcpy(ipg, WiFi.gatewayIP().toString().c_str());
		strcpy(ipd, WiFi.dnsIP(0).toString().c_str());
		snprintf(updtime, sizeof(updtime), "%04d-%02d-%02d %02d:%02d:%02d", year(EEP.lastupdate), month(EEP.lastupdate), day(EEP.lastupdate), hour(EEP.lastupdate), minute(EEP.lastupdate), second(EEP.lastupdate));
		snprintf(query, sizeof(query), REPORT_DATA, updtime, Hostname, EEP.description, SavedSSID, SavedPWD, ver, ipa, ipg, ipd);
		writeok = cur_mem->execute(query);
		if (Debug(D_WRITESQL)) TELNET.printf("Write data %s.\r\n", writeok ? "successful" : "failed");
		delete cur_mem;
	}
	else {
		if (Debug(D_WRITESQL)) TELNET.println(F("Connection failed."));
	};
	conn.close();
}


/******************************************************************************************************
 ** HANDLE EEPROM TRANSFER   **************************************************************************
 ******************************************************************************************************
 */
static bool HandleEEPROM(bool RW) {

	uint32_t crc32c, crc32r;
	byte EEPCRC[sizeof(EEP)]{};
	int offset;
	bool error = false;

	crc32c = 0;
	crc32r = 0;
	EEPROM.begin(sizeof(EEP) + 4);
	if (RW) {
		if (Debug(D_EEPROM)) TELNET.println(F("Writing request."));
		EEPROM.put(EEPROM_START, EEP);
		for (offset = 0; offset < sizeof(EEP); offset++)
			EEPCRC[offset] = EEPROM.read(EEPROM_START + offset);
		crc32c = esp_crc32_be(0, EEPCRC, sizeof(EEP));
		if (crc32c == 0) crc32c++;
		EEPROM.get(EEPROM_START + sizeof(EEP), crc32r);
		if (crc32r != crc32c) {
			EEPROM.put(EEPROM_START + sizeof(EEP), crc32c);
			bool rt = EEPROM.commit();
			if (Debug(D_EEPROM))TELNET.printf("Updated : %s\r\n", rt ? F("OK") : F("ERROR"));
			crc32r = crc32c;
		}
		else if (Debug(D_EEPROM))TELNET.println(F("Nothing changed"));

	}
	else {
		if (Debug(D_EEPROM))TELNET.println(F("Reading request."));
		EEPROM.get(EEPROM_START, EEP);
		EEPROM.get(EEPROM_START + sizeof(EEP), crc32r);
		for (offset = 0; offset < sizeof(EEP); offset++)
			EEPCRC[offset] = EEPROM.read(EEPROM_START + offset);
		crc32c = esp_crc32_be(0, EEPCRC, sizeof(EEP));
		if (EEP.signature != EEPsignature) {
			crc32c = 1;
			if (Debug(D_EEPROM))TELNET.println(F("Signature not found need reset."));
		};
	};
	EEPROM.end();
	if (!RW) {
		if (Debug(D_EEPROM))TELNET.printf("CRC read = %04X\r\n", crc32r);
		if (Debug(D_EEPROM))TELNET.printf("CRC test = %04X\r\n", crc32c);
		if (Debug(D_EEPROM))TELNET.printf("Returning : %s\r\n", crc32r != crc32c ? F("ERROR") : F("OK"));
	};
	return(crc32r != crc32c);
}

/******************************************************************************************************
 ** CLEAR FULL EEPROM *********************************************************************************
 ******************************************************************************************************
 */
static void ClearEEPROM(void) {
	bool result;
	EEPROM.begin(sizeof(EEP) + 4);
	for (unsigned int offset = 0; offset < sizeof(EEP); offset++)
		EEPROM.write(EEPROM_START + offset, 0);
	result = EEPROM.commit();
	EEPROM.end();
	if (debug) {
		if (Debug(D_EEPROM))TELNET.println(F("Clear request."));
		if (Debug(D_EEPROM))TELNET.println(result ? F("Completed") : F("Failed"));
	};
}

/******************************************************************************************************
 ** START UPTIME COUNTER ******************************************************************************
 ******************************************************************************************************
 */
static void StartupLiveTime(void) {
	Bootuptime_day = 0;
	Bootuptime_hour = 0;
	Bootuptime_min = 0;
	live.attach(60, LiveTicker);
}

/******************************************************************************************************
 ** GET UPTIME COUNTER ********************************************************************************
 ******************************************************************************************************
 */
static String GetLiveTime(void) {
	char LiveTime[40];

	snprintf(LiveTime, sizeof(LiveTime), "%d Days %d Hours %d Minutes", Bootuptime_day, Bootuptime_hour, Bootuptime_min);
	return(String(LiveTime));
}

/******************************************************************************************************
 **  UPTIME COUNTER TICKER ****************************************************************************
 ******************************************************************************************************
 */
static void LiveTicker(void) {
	Bootuptime_min++;
	if (Bootuptime_min == 60) {
		Bootuptime_min = 0;
		Bootuptime_hour++;
	};
	if (Bootuptime_hour == 24) {
		Bootuptime_hour = 0;
		Bootuptime_day++;
	};
}

/******************************************************************************************************
 **  SAVE CONFIG TO CLOUD *****************************************************************************
 ******************************************************************************************************
 */
static bool SaveConfigToCloud(bool request) {
	StageScope stage(STG_CLOUD);

	char ftpfilename[80];
	IPAddress ftpip;
	HTTPClient http;

	http.setReuse(false);
	http.setUserAgent(MyID);
	if (request) {
		snprintf(RequestString, sizeof(RequestString), "http://update.woeper.be/Configs/%s.request", Hostname);
		http.begin(String(RequestString));
		int ReturnCode = http.GET();
		http.end();
		if (ReturnCode != HTTP_CODE_OK) {
			if (Debug(D_CLOUD)) TELNET.println("No save request found.");
			return(false);
		};
	};
	if (Debug(D_CLOUD))	TELNET.println("Save config request.");
	if (Debug(D_FTP)) TELNET.println("Config file store started.");
	WiFi.hostByName(EEP.ftpserver, ftpip);
	if (ftpclient.begin(ftpip, EEP.ftpuser, EEP.ftppswd)) {
		if (request) {
			snprintf(ftpfilename, sizeof(ftpfilename), "%s.request", Hostname);
			ftpclient.remove(ftpfilename);
		};
		snprintf(ftpfilename, sizeof(ftpfilename), "%s.cnf", Hostname);
		bool ret = ftpclient.remove(ftpfilename);
		if (Debug(D_FTP))TELNET.printf("Old config file deleted with %s.\r\n", ret ? "sucses" : "failure");
		FTPFile ftpfile = ftpclient.open(ftpfilename, WRITE_MODE);
		BuildConfig();
		size_t writelen = ftpfile.print(fileString);
		if (Debug(D_FTP))TELNET.printf("%d bytes written\r\n", writelen);
		if (writelen != fileString.length()) {
			ftpfile.close();
			ftpclient.end();
			if (Debug(D_FTP)) TELNET.println("File not fully written.");
			return(false);
		};
		ftpfile.close();
		ftpclient.end();
		return(true);
	}
	else {
		ftpclient.end();
		if (Debug(D_FTP))TELNET.printf("Unable to create the file %s\r\n", ftpfilename);
		return(false);
	};
}

/******************************************************************************************************
 *** RESTORE CONFIG FROM CLOUD ************************************************************************
 ******************************************************************************************************
 */
static bool RestoreConfigFromCloud(bool forced)
{
	StageScope stage(STG_CLOUD);
	int retcode;
	char buffer[256];
	char ftpfilename[80];
	IPAddress ftpip;
	HTTPClient http;

	http.setReuse(false);
	http.setUserAgent(Hostname);

	if (forced) {
		snprintf(RequestString, sizeof(RequestString), "http://update.woeper.be/Configs/%s.setup", Hostname);
		http.begin(String(RequestString));
		int ReturnCode = http.GET();
		http.end();
		if (ReturnCode != HTTP_CODE_OK) {
			if (Debug(D_CLOUD))	TELNET.println("No setup request found.");
			return(false);
		};
		if (Debug(D_CLOUD))TELNET.println("Executing setup request");
		WiFi.hostByName(EEP.ftpserver, ftpip);
		if (ftpclient.begin(ftpip, EEP.ftpuser, EEP.ftppswd)) {
			snprintf(ftpfilename, sizeof(ftpfilename), "%s.setup", Hostname);
			ftpclient.remove(ftpfilename);
			ftpclient.end();
		};
	};

	if (Debug(D_CLOUD)) TELNET.println("Config restore started");
	snprintf(RequestString, sizeof(RequestString), "http://update.woeper.be/Configs/%s.cnf", Hostname);
	if (!http.begin(String(RequestString))) {
		if (Debug(D_CLOUD))	TELNET.println("Config file not found!");
		return(false);
	};
	retcode = http.GET();
	if (retcode > 0) {
		if (retcode == HTTP_CODE_OK) {
			int len = http.getSize();
			WiFiClient* stream = http.getStreamPtr();
			while (http.connected() && (len > 0 || len == -1)) {
				WdtFeed();
				size_t size = stream->available();
				if (size > 0) {
					int c = stream->readBytesUntil('\n', buffer, sizeof(buffer) - 1);
					buffer[c] = '\0';
					WorkString = buffer;
					RestoreLine(WorkString);
					WorkString.clear();
					size -= c;
				}
				else {
					stream->stop();
					http.end();
					break;
				};
			};
		}
		else return(false);
	}
	else return(false);
	if (Debug(D_CLOUD))	TELNET.println(F("Restore completed."));
	HandleEEPROM(WRITE);
	return(true);
}

/*******************************************************************************************************
*******TELNET CONNECTION STARTED************************************************************************
********************************************************************************************************
*/
static void telnetConnected() {
	if (logPageActive) debugBeforeLog = true;
	else debug = true;
}

/********************************************************************************************************
******* TELNET CONNECTION STOPED ************************************************************************
*********************************************************************************************************
*/
static void telnetDisconnected() {
	if (logPageActive) debugBeforeLog = false;		/* the log page keeps debug on, it is restored later */
	else debug = false;
}

/********************************************************************************************************
******* WIFI IS CONNECTED *******************************************************************************
*********************************************************************************************************
*/
static void WiFiStationConnected(WiFiEvent_t event, WiFiEventInfo_t info) {
	if (Debug(D_WIFI))TELNET.println(F("Connection to AP successful."));
}

/********************************************************************************************************
******* WIFI GOT IP *************************************************************************************
*********************************************************************************************************
*/
static void WiFiGotIP(WiFiEvent_t event, WiFiEventInfo_t info) {
	if (Debug(D_WIFI))TELNET.println(F("connected"));
	if (Debug(D_WIFI))TELNET.printf(F("IP address: %s\r\n"), WiFi.localIP().toString().c_str());
	wifireconnections++;
	wifiUpMs = millis();
}

/********************************************************************************************************
******* WIFI LOST CONNECTION ****************************************************************************
*********************************************************************************************************
*/
static void WiFiStationDisconnected(WiFiEvent_t event, WiFiEventInfo_t info) {
	GetWiFiErrorMeaning(info.wifi_sta_disconnected.reason);
	if (Debug(D_WIFI))TELNET.println(F("Disconnected"));
	if (Debug(D_WIFI))TELNET.printf(F("Reason: %s\r\n"), wifiresetreason);
	if (Debug(D_WIFI))TELNET.println(F("Trying to Reconnect"));
	WiFi.begin(SavedSSID, SavedPWD);
}

/******************************************************
 **  FIRMWARE DOWNLOAD CHECKED WITH SHA-256 *************
 ******************************************************
 */
/* The server holds eClock32.bin and eClock32.bin.sha256 (the 64 hex characters of the SHA-256 of the .bin, optionally followed
   by a file name, like sha256sum writes it). The hash is fetched first. The image is then streamed into the spare flash partition
   while its SHA-256 is calculated, and the partition only becomes bootable when the hash is equal. Without a hash file, or with a
   wrong one, nothing is flashed. */
static void update_started();
static void update_progress(int progress, int total);
static void update_error(int err);

static bool FetchFirmwareHash(const char* url, char* hex, size_t hsize) {
	WiFiClient client;							// declared before http, see GetRelayTemperature
	HTTPClient http;
	bool ok = false;

	http.setTimeout(5000);
	http.begin(client, url);
	int code = http.GET();
	if (code == HTTP_CODE_OK) {
		String body = http.getString();
		body.trim();
		if (body.length() >= 64 && hsize >= 65) {
			bool hexok = true;
			for (int i = 0; i < 64; i++) if (!isxdigit((unsigned char)body[i])) hexok = false;
			if (hexok && (body.length() == 64 || isspace((unsigned char)body[64]))) {
				for (int i = 0; i < 64; i++) hex[i] = tolower((unsigned char)body[i]);
				hex[64] = '\0';
				ok = true;
			};
		};
	};
	if (Debug(D_UPDATING)) TELNET.printf("SHA-256 file answer = %d, %s\r\n", code, ok ? "valid" : "missing or not valid");
	http.end();
	return ok;
}

static bool FlashFirmwareChecked(const char* binurl, const char* expected) {
	WiFiClient client;							// declared before http, see GetRelayTemperature
	HTTPClient http;
	SHA256Builder sha;
	uint8_t buf[1024];
	bool ok = false;

	http.setTimeout(10000);
	http.begin(client, binurl);
	int code = http.GET();
	if (code != HTTP_CODE_OK) {
		if (Debug(D_UPDATING)) TELNET.printf("Firmware download answer = %d\r\n", code);
		http.end();
		update_error(code > 0 ? code : 1);
		return false;
	};
	int total = http.getSize();
	if (total <= 0) {
		if (Debug(D_UPDATING)) TELNET.println(F("Firmware size unknown, refused"));
		http.end();
		update_error(2);
		return false;
	};
	if (!Update.begin(total)) {
		if (Debug(D_UPDATING)) TELNET.printf("Update.begin failed, error %d\r\n", Update.getError());
		http.end();
		update_error(3);
		return false;
	};
	update_started();
	sha.begin();
	WiFiClient* stream = http.getStreamPtr();
	int done = 0;
	uint32_t lastdata = millis();
	uint8_t lastpct = 255;
	while (done < total) {
		size_t avail = stream->available();
		if (avail == 0) {
			if (!http.connected() || millis() - lastdata > 20000) break;
			delay(2);
			continue;
		};
		size_t n = stream->readBytes(buf, (avail < sizeof(buf)) ? avail : sizeof(buf));
		if (n == 0) continue;
		lastdata = millis();
		if (Update.write(buf, n) != n) break;
		sha.add(buf, n);
		done += n;
		uint8_t pct = (uint8_t)((int64_t)done * 100 / total);
		if (pct != lastpct) { lastpct = pct; update_progress(done, total); }
		else WdtFeed();
	};
	http.end();
	if (done == total) {
		sha.calculate();
		String got = sha.toString();
		got.toLowerCase();
		if (Debug(D_UPDATING)) TELNET.printf("SHA-256 expected = %s\r\n", expected);
		if (Debug(D_UPDATING)) TELNET.printf("SHA-256 received = %s\r\n", got.c_str());
		if (got.equals(expected)) {
			if (Update.end(true)) ok = true;
			else if (Debug(D_UPDATING)) TELNET.printf("Update.end failed, error %d\r\n", Update.getError());
		}
		else if (Debug(D_UPDATING)) TELNET.println(F("SHA-256 does not match, firmware not installed"));
	}
	else if (Debug(D_UPDATING)) TELNET.printf("Download incomplete, %d of %d bytes\r\n", done, total);
	if (!ok) {
		Update.abort();
		update_error(4);
	};
	return ok;
}

/******************************************************
 **  AUTO UPDATE PROCESS OVER HTTP REQUEST ************
 ******************************************************
 */
static void CheckIfUpdatePossible(bool forced) {
	StageScope stage(STG_UPDATE);

	WiFiClient client;
	SHA1Builder sha;
	char cvh[41];
	char cvr[41];
	char nv[16]{};						// room for versions like 2.1.10
	char cv[16]{};
	int major_u;
	int minor_u;
	int patch_u;

	if (EEP.updateenable == false && forced == false)
		return;
	updLastCheck = now();
	strcpy(updResult, "Checking");
	update.setUserAgent(MyID);
	snprintf(RequestString, sizeof(RequestString), "http://update.woeper.be/$eClock32/Hosts/%s", Hostname);
	update.begin(client, RequestString);
	int ReturnCode = update.GET();
	update.end();
	if (ReturnCode > 0)
		if (ReturnCode != HTTP_CODE_OK) {
			if (Debug(D_UPDATING))TELNET.print(F("HTTP update remotely not allowed\r\n"));
			strcpy(updResult, "Not allowed for this host");
			return;
		};
	if (Debug(D_UPDATING))TELNET.print(F("HTTP update allowed at host\r\n"));

	update.begin(client, "http://update.woeper.be/$eClock32/version.txt");
	ReturnCode = update.GET();
	if (Debug(D_UPDATING))TELNET.printf("version.txt answer = %d\r\n", ReturnCode);
	if (ReturnCode > 0) {
		if (ReturnCode == HTTP_CODE_OK) {
			CopyStr(nv, sizeof(nv), update.getString().c_str());
			update.end();
			if (Debug(D_UPDATING))TELNET.printf("version.txt = \"%s\" (%d characters)\r\n", nv, (int)strlen(nv));
			CopyStr(updServer, sizeof(updServer), nv);
			if (strlen(nv) < 5 || strlen(nv) > 12) {
				if (Debug(D_UPDATING))TELNET.println("version.txt has an invalid length, update stopped");
				strcpy(updResult, "version.txt not valid");
				strcpy(nv, "");
				return;
			};
		};
	};
	sha.begin();
	sha.add(String(nv));
	sha.calculate();
	String result = sha.toString();
	CopyStr(cvh, sizeof(cvh), result.c_str());
	update.begin(client, "http://update.woeper.be/$eClock32/version.sha");
	ReturnCode = update.GET();
	if (Debug(D_UPDATING))TELNET.printf("version.sha answer = %d\r\n", ReturnCode);
	if (ReturnCode > 0) {
		if (ReturnCode == HTTP_CODE_OK) {
			CopyStr(cvr, sizeof(cvr), update.getString().c_str());
			update.end();
			if (Debug(D_UPDATING))TELNET.printf("version.sha on server = %s\r\n", cvr);
			if (strlen(cvr) != 40) {
				if (Debug(D_UPDATING))TELNET.println("version.sha has an invalid length, update stopped");
				strcpy(updResult, "version.sha not valid");
				return;
			};
		};
	};
	if (Debug(D_UPDATING))TELNET.printf("version.sha calculated = %s\r\n", cvh);
	if (strncmp(cvr, cvh, 40) != 0) {		// Check if SHA key is correct
		if (Debug(D_UPDATING))TELNET.println("SHA mismatchs or not present");
		strcpy(updResult, "version.sha does not match");
		return;
	};
	if (Debug(D_UPDATING))TELNET.println("SHA correct proceeding ...");
	sscanf(nv, "%d.%d.%d", &major_u, &minor_u, &patch_u);
	if (Debug(D_UPDATING)) TELNET.printf("New version: %d.%d.%d\r\n", major_u, minor_u, patch_u);
	if (Debug(D_UPDATING)) TELNET.printf("Old version: %d.%d.%d\r\n", MAJOR_VERSION, MINOR_VERSION, PATCH_VERSION);
	if (debug && EEP.updateforced) if (Debug(D_UPDATING))TELNET.printf("Update forced\r\n");
	if (EEP.updateforced == false)
		if (major_u == MAJOR_VERSION && minor_u == MINOR_VERSION && patch_u == PATCH_VERSION) {
			if (Debug(D_UPDATING))TELNET.println("eClock is up to date");
			strcpy(updResult, "Up to date");
			return;
		};
	char binhash[65]{};
	if (!FetchFirmwareHash("http://update.woeper.be/$eClock32/eClock32.bin.sha256", binhash, sizeof(binhash))) {
		if (Debug(D_UPDATING))TELNET.println("No valid eClock32.bin.sha256, firmware not installed");
		strcpy(updResult, "eClock32.bin.sha256 missing or not valid");
		return;
	};
	if (Debug(D_UPDATING))TELNET.println("Executing backup for secure restore after update");
	SaveConfigToCloud(false);
	ticker.detach();

	bool flashed = FlashFirmwareChecked("http://update.woeper.be/$eClock32/eClock32.bin", binhash);
	strcpy(updResult, flashed ? "Installed, restarting" : "Download or SHA-256 check failed");
	if (flashed) {
		if (Debug(D_UPDATING))TELNET.println("Firmware checked and installed");
		EEP.lastupdate = now();
		EEP.updateforced = false;
		EEP.updatestatus = true;
		HandleEEPROM(WRITE);
		delay(2000);
		HistSave();
		ESP.restart();
	}
}

/******************************************************
 **  HTTP OTA UPDATE CALLBACK FUNCTIONS ***************
 ******************************************************
 */
static void update_started() {
	Matrix.setTextAlignment(PA_CENTER);
	Matrix.setFont(ExtASCII);
	Matrix.print("Flash");
	delay(2000);
}
static void update_progress(int progress, int total) {
	WdtFeed();
	snprintf(arrayToStore, sizeof(arrayToStore), "%3d%%", (total > 0) ? (int)((int64_t)progress * 100 / total) : 0);
	Matrix.setTextAlignment(PA_CENTER);
	Matrix.setFont(ExtASCII);
	Matrix.print(arrayToStore);
}
static void update_error(int err) {
	Matrix.displayClear();
	snprintf(arrayToStore, sizeof(arrayToStore), "Error %d", err);
	Matrix.setTextAlignment(PA_CENTER);
	Matrix.setFont(ExtASCII);
	Matrix.print(arrayToStore);
}

/******************************************************************************************************
 **  HEX DUMP EEP STORAGE *****************************************************************************
 ******************************************************************************************************
 */
static void HexDumpEEP(void) {

	int row = 0;
	unsigned int x;
	int offset = 0;
	char ascii[17]{};
	int asciioffset = 0;
	char subs[64];

	EEPROM.begin(sizeof(EEP) + 4);
	snprintf(subs, sizeof(subs), "\r\n%04X", 0);
	webString += subs;
	for (offset = 0; offset < (sizeof(EEP) + 4); offset++) {
		x = EEPROM.read(EEPROM_START + offset);
		snprintf(subs, sizeof(subs), " %02X", x);
		webString += subs;
		if (x > 0x7e) x = '.';
		if (x < 0x20) x = '.';
		if (x == 0x3C) x = '.';
		if (x == 0x3E) x = '.';
		ascii[asciioffset++] = x;
		row++;

		if (row == 16) {
			row = 0;
			asciioffset = 0;
			ascii[16] = '\0';
			snprintf(subs, sizeof(subs), " %s\r\n%04X", ascii, offset + 1);
			webString += subs;
			SFlush();
		};
	};
	ascii[asciioffset] = '\0';
	while (row < 16) {
		row++;
		webString += "   ";
	};
	for (int sl = strlen(ascii); sl < 16; sl++) strcat(ascii, " ");
	snprintf(subs, sizeof(subs), " %s\r\n", ascii);
	webString += subs;
	EEPROM.end();
};

/******************************************************************************************************
 **  TEST DISPLAY *************************************************************************************
 ******************************************************************************************************
 */
static void TestDisplay(void) {

	M.clear();
	for (uint8_t col = 0; col < M.getColumnCount(); col++)
		M.setColumn(col, 0xff);
	delay(3000);
	M.clear();
};

/******************************************************************************************************
 **  SET DEFAULT BRIGHTNESS STANDARD ******************************************************************
 ******************************************************************************************************
 */
static void SetBrightnessToNormal(void) {

	int values[24] = { 0,0,0,0,0,0,1,1,1,1,2,2,2,2,2,2,2,2,2,1,1,1,1,0 };
	for (int c = 0; c < 24; c++) {
		EEP.brightness[c] = values[c];
	};
};

/******************************************************************************************************
 **  SPECIFIC NODE SETTINGS ***************************************************************************
 ** Settings that are forced on one clock at every start, found by its host name (eCLOCK32_xxxxxx, shown
 ** on the setup page). Add your own blocks here, for example:
 **
 **   if (strcmp(Hostname, "eCLOCK32_0DAFF8") == 0) {
 **       strcpy(EEP.description, "Labo");
 **       if (firstStartDefaults) EEP.minmaxenable = true;   // only on the very first start, so the setup page keeps working
 **   }
 ******************************************************************************************************
 */
static void SetSpecificNodeParameters(void) {
	/* nothing forced: every setting comes from the setup page */
};
