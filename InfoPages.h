/*
 * InfoPages.h
 * Main page (/), eClock status (/status) and temperatures (/nice) in the same
 * look and feel as the setup page. Needs UiTheme.h.
 */
#ifndef INFOPAGES_H
#define INFOPAGES_H

#include "UiTheme.h"
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <LittleFS.h>

/* These are defined further down in eClock32.ino, after this file is included. */
static void ReadSensor(void);
static void BuildDateTimeString(time_t dtime, bool shortmode);
static String GetLiveTime(void);
static uint8_t GetResetReason(int cpucore);
static void HexDumpEEP(void);
static uint16_t WdtCrashCount(void);
static const char* WdtCrashStageName(void);

/******************************************************************************************************
** SHARED PIECES **************************************************************************************
*******************************************************************************************************
*/

/* One range line: where the current temperature sits between a minimum and a maximum.
   tag puts the current temperature as a small label just above the dot. */
static void UiRange(const char* label, float mn, float mx, bool tag = false)
{
	if (!(mx > mn)) return;
	float p = (int_temp - mn) / (mx - mn);
	if (p < 0) p = 0;
	if (p > 1) p = 1;
	webString += tag ? F("<div class=\"range tg\" style=\"--c:") : F("<div class=\"range\" style=\"--c:");
	webString += UiColor(EEP.htmlcolors[2]);
	webString += F("\" role=\"img\" aria-label=\"Current temperature between the minimum and maximum\">");
	if (*label) {
		webString += F("<b>");
		webString += label;
		webString += F("</b>");
	}
	webString += F("<span>");
	webString += String(mn, 1);
	webString += F("&deg;</span><div class=\"track\"><i style=\"left:");
	webString += String(p * 100, 0);
	webString += F("%\"></i>");
	if (tag) {
		webString += F("<em style=\"left:");
		webString += String(p * 100, 0);
		webString += F("%\">");
		webString += String(int_temp, 1);
		webString += F("&deg;C</em>");
	}
	webString += F("</div><span>");
	webString += String(mx, 1);
	webString += F("&deg;</span></div>");
}

/* Big current temperature, with a range line. With the 24 hour tracking on there are two: today's minimum and maximum, and the all time ones. */
static void UiBigValue(const char* caption)
{
	webString += F("<div class=\"big\"><span class=\"tc\" style=\"--tc:");
	webString += UiColor(EEP.htmlcolors[2]);
	webString += F("\">");
	webString += String(int_temp, 1);
	webString += F("<small>&deg;C</small></span></div><div class=\"cap\">");
	webString += caption;
	webString += F("</div>");
}

static void UiHero(const char* caption)
{
	webString += F("<section class=\"hero\">");
	UiBigValue(caption);
	if (EEP.minmaxenable) {
		UiRange("Today", EEP.tempmin, EEP.tempmax);
		UiRange("All time", EEP.abstempmin, EEP.abstempmax);
	}
	else if (EEP.showabsminmax) UiRange("", EEP.abstempmin, EEP.abstempmax);
	else UiRange("", EEP.tempmin, EEP.tempmax);
	webString += F("</section>");
}

/* Main page: only the range lines, no big temperature. The current temperature sits above the dot of each line. */
static void UiRangesOnly(bool big = false)
{
	if (big) {
		webString += F("<section class=\"hero\">");
		UiBigValue("Inside now");
	}
	else webString += F("<section class=\"hero rg\">");
	if (EEP.minmaxenable) {
		UiRange("Today", EEP.tempmin, EEP.tempmax, !big);
		UiRange("All time", EEP.abstempmin, EEP.abstempmax, !big);
	}
	else if (EEP.showabsminmax) UiRange("", EEP.abstempmin, EEP.abstempmax, !big);
	else UiRange("", EEP.tempmin, EEP.tempmax, !big);
	webString += F("</section>");
}

/* One reading. colorIndex picks the colour you chose on the setup page for this value. */
static void UiReading(const char* label, const String& value, const char* unit, int colorIndex, const char* sub = nullptr)
{
	webString += F("<div class=\"rd\" style=\"--c:");
	webString += UiColor(EEP.htmlcolors[colorIndex]);
	webString += F("\"><div class=\"k\"><i></i>");
	webString += label;
	webString += F("</div><div class=\"v\">");
	webString += value;
	webString += F("<small>");
	webString += unit;
	webString += F("</small></div>");
	if (sub && *sub) {
		webString += F("<div class=\"s\">");
		webString += sub;
		webString += F("</div>");
	}
	webString += F("</div>");
}

/* The minimum and maximum rows. ab = all time values, otherwise today's. */
static void UiMinMax(bool ab)
{
	String sub;

	if (EEP.showtimeinhtml) {
		BuildDateTimeString(ab ? EEP.absmintime : EEP.mintime, true);
		sub = nowTime;
	}
	UiReading("Minimum", String(ab ? EEP.abstempmin : EEP.tempmin, 1), "&deg;C", 3, sub.c_str());
	sub = "";
	if (EEP.showtimeinhtml) {
		BuildDateTimeString(ab ? EEP.absmaxtime : EEP.maxtime, true);
		sub = nowTime;
	}
	UiReading("Maximum", String(ab ? EEP.abstempmax : EEP.tempmax, 1), "&deg;C", 4, sub.c_str());
}

static void UiGroup(const char* title)
{
	webString += F("<div class=\"sh g\"><h3>");
	webString += title;
	webString += F("</h3></div>");
}

static void UiKV(const char* label, const String& value)
{
	webString += F("<div class=\"kv\"><span>");
	webString += label;
	webString += F("</span><b>");
	webString += SEsc(value.c_str());
	webString += F("</b></div>");
}

static void UiPill(const char* text, int level)
{
	webString += F("<span class=\"pill");
	webString += (level == 2) ? F(" ok") : (level == 1) ? F("") : F(" n");
	webString += F("\">");
	webString += text;
	webString += F("</span>");
}

/* The sun path of today: the day arc between sunrise and sunset, the night before (left) and the night
   after (right) as two bowls, and the sun at its place for the time of day. Left to right is 00:00 to 24:00.
   Redrawn on every refresh, so the sun moves. */
static void UiSunGraphic(void)
{
	const float PI_F = 3.14159265f;
	const float HX = 90.0f, SX = 250.0f;		/* sunrise and sunset on the horizon, x */
	const float HY = 60.0f, BOT = 100.0f;		/* horizon and bottom of the night bowls */
	const float RB = 40.0f;						/* radius of the bowl corners */
	char buf[900];
	int rise = SUN.sunrise, set = SUN.sunset;
	int cur = hour() * 60 + minute();
	float sx, sy, clipL = 0, clipR = 0;

	if (rise <= 0 || set <= rise || set >= 1440) return;	/* no sunrise or no sunset today */

	if (cur > rise && cur < set) {						/* day: along the arc */
		float t = (float)(cur - rise) / (float)(set - rise);
		sx = 170.0f - 80.0f * cosf(PI_F * t);
		sy = HY - 60.0f * sinf(PI_F * t);
		clipL = 340.0f;							/* the night before is over */
	}
	else if (cur <= rise) {							/* night before: flat part, then up the corner */
		float s = (float)cur / (float)rise * (RB + PI_F * RB / 2);
		if (s <= RB) { sx = 10.0f + s; sy = BOT; }
		else { float a = PI_F / 2 - (s - RB) / RB; sx = 50.0f + RB * cosf(a); sy = HY + RB * sinf(a); }
		clipL = sx;
	}
	else {											/* night after: down the corner, then the flat part */
		float s = (float)(cur - set) / (float)(1440 - set) * (RB + PI_F * RB / 2);
		if (s <= PI_F * RB / 2) { float a = PI_F - s / RB; sx = 290.0f + RB * cosf(a); sy = HY + RB * sinf(a); }
		else { sx = 290.0f + (s - PI_F * RB / 2); sy = BOT; }
		clipL = 340.0f;							/* the night before is over */
		clipR = sx;
	}
	snprintf(buf, sizeof(buf),
		"<svg class=\"sunv\" viewBox=\"-8 -14 356 128\" role=\"img\" aria-label=\"Sun path\">"
		"<defs><clipPath id=\"sl\"><rect x=\"0\" y=\"0\" width=\"%.1f\" height=\"112\"/></clipPath>"
		"<clipPath id=\"sr\"><rect x=\"0\" y=\"0\" width=\"%.1f\" height=\"112\"/></clipPath></defs>"
		"<path class=\"nf\" clip-path=\"url(#sl)\" d=\"M10 60H90A40 40 0 0 1 50 100H10Z\"/>"
		"<path class=\"nf\" clip-path=\"url(#sr)\" d=\"M250 60A40 40 0 0 0 290 100H330V60Z\"/>"
		"<path class=\"nt\" d=\"M10 60H90A40 40 0 0 1 50 100H10Z\"/>"
		"<path class=\"nt\" d=\"M250 60A40 40 0 0 0 290 100H330V60Z\"/>"
		"<path class=\"hz\" d=\"M90 60H250\"/>"
		"<path class=\"ar\" d=\"M90 60A80 60 0 0 1 250 60\"/>"
		"<circle class=\"sg\" cx=\"%.1f\" cy=\"%.1f\" r=\"11\"/><circle class=\"sd\" cx=\"%.1f\" cy=\"%.1f\" r=\"10\"/></svg>",
		clipL, clipR, sx, sy, sx, sy);
	webString += buf;
}

static String UiSubWithWifi(const char* text);			// defined with the status page below

/* The "Last 24 hours" chart of the eSensor32 (History.h): drawn in the browser by /hist.js from /hist. */
static void UiChart(void)
{
	webString += F("<section class=\"chartbox\"><div class=\"chhead\"><b>Last 24 hours</b><span id=\"chtip\" data-d=\"\"></span></div>"
		"<div id=\"chart\" data-h=\"1\"></div>"
		"<div class=\"chleg\"><span><i></i>Temperature</span><span><i class=\"h\"></i>Humidity</span></div>"
		"</section><script src=\"/hist.js?v=");
	webString += histRev;
	webString += F("\" defer></script>");
}

/******************************************************************************************************
** TEMPERATURES (/nice) *******************************************************************************
*******************************************************************************************************
*/
static void SendTemperaturePage(void)
{
	char cap[64];
	bool any;

	ReadSensor();
	UiPageStart(EEP.description, 10);
	String subw = UiSubWithWifi("Temperatures");
	UiTopBar(EEP.description, subw.c_str(),
		"<a class=\"ghost\" href=\"/status\">Status</a>", true);

	strcpy(cap, "Inside now");
	if (EEP.showtimeinhtml) {
		BuildDateTimeString(now(), true);
		snprintf(cap, sizeof(cap), "Inside now, %s", nowTime);
	}
	UiHero(cap);
	UiChart();

	/* minimum and maximum: today and all time with 24 hour tracking, otherwise the one chosen in Setup */
	if (EEP.minmaxenable) {
		UiGroup("Today");
		UiMinMax(false);
		UiGroup("All time");
		UiMinMax(true);
	}
	else UiMinMax(EEP.showabsminmax);
	if (EEP.minmaxenable) UiGroup("Humidity");
	UiReading("Humidity", String(int_hum, 1), "%", 5);

	/* other sensors */
	any = EEP.addpressure || EEP.showext || EEP.showopt;
	if (any) UiGroup("Other sensors");
	if (EEP.addpressure) UiReading("Pressure", String(int_pressure, 1), "mb", 1);
	if (EEP.showext) UiReading("Outside", String(ext_temp, 1), "&deg;C", 5);
	if (EEP.showopt) UiReading(EEP.opttitle[0] ? SEsc(EEP.opttitle).c_str() : "Optional", String(opt_temp, 1), "&deg;C", 5);

	/* sun */
	if (EEP.showsuntime) {
		UiGroup("Sun");
		UiSunGraphic();
		UiReading("Sunrise", String(SUN.sunrisetime), "", 1);
		UiReading("Sunset", String(SUN.sunsettime), "", 1);
	}
	UiPageEnd();
}

/******************************************************************************************************
** STATUS (/status) ***********************************************************************************
*******************************************************************************************************
*/
/* Wi-Fi signal icon for the header sub line, lit by the script in UI_JS from the data-rssi value. */
static const char WIFI_ICON_SVG[] PROGMEM = "<svg viewBox=\"0 0 24 20\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2.2\" stroke-linecap=\"round\" aria-hidden=\"true\">"
	"<circle class=\"b\" data-l=\"1\" cx=\"12\" cy=\"18.5\" r=\"1.7\"/>"
	"<path class=\"b\" data-l=\"2\" d=\"M9.17 15.67A4.0 4.0 0 0 1 14.83 15.67\"/>"
	"<path class=\"b\" data-l=\"3\" d=\"M6.70 13.20A7.5 7.5 0 0 1 17.30 13.20\"/>"
	"<path class=\"b\" data-l=\"4\" d=\"M4.22 10.72A11.0 11.0 0 0 1 19.78 10.72\"/>"
	"<path class=\"b\" data-l=\"5\" d=\"M1.75 8.25A14.5 14.5 0 0 1 22.25 8.25\"/></svg>";

static String UiSubWithWifi(const char* text)
{
	String sub = text;
	sub += F("<span id=\"wifi\" role=\"img\" aria-label=\"Wi-Fi\" title=\"Wi-Fi\" data-rssi=\"");
	sub += (WiFi.status() == WL_CONNECTED) ? String(WiFi.RSSI()) : String("");
	sub += F("\">");
	sub += WIFI_ICON_SVG;
	sub += F("</span>");
	return sub;
}

/* "1580224 bytes (50.2 %)": a size and its share of a total. */
static String BytesAndPercent(uint32_t value, uint32_t total)
{
	String s = String(value) + " bytes";
	if (total > 0) s += " (" + String(100.0 * value / total, 1) + " %)";
	return s;
}

/* "5 min ago", "2 h 10 min ago", "never" */
static String AgoText(time_t t)
{
	if (t == 0 || timeStatus() == timeNotSet) return String("never");
	long d = (long)(now() - t);
	if (d < 0) d = 0;
	if (d < 60) return String(d) + " s ago";
	if (d < 3600) return String(d / 60) + " min ago";
	if (d < 86400) return String(d / 3600) + " h " + String((d % 3600) / 60) + " min ago";
	return String(d / 86400) + " days " + String((d % 86400) / 3600) + " h ago";
}

/* a duration from a millis() value, for example "1 h 5 min" */
static String SinceMs(uint32_t ms)
{
	if (ms == 0) return String("never");
	uint32_t d = (millis() - ms) / 1000;
	if (d < 60) return String(d) + " s";
	if (d < 3600) return String(d / 60) + " min";
	if (d < 86400) return String(d / 3600) + " h " + String((d % 3600) / 60) + " min";
	return String(d / 86400) + " days " + String((d % 86400) / 3600) + " h";
}

static String SrcText(const SrcState& s)
{
	if (s.lasttry == 0) return String("Not read yet");
	String r = s.ok ? "OK" : "Failed";
	r += s.relay ? String(", through the relay") : (", HTTP " + String(s.code));
	r += ", last try " + AgoText(s.lasttry);
	if (!s.ok) r += ", last good " + AgoText(s.lastok);
	return r;
}

static void SendStatusPage(void)
{
	String w;

	ReadSensor();
	UiPageStart(EEP.description, 0);
	String subw = UiSubWithWifi("Status");
	UiTopBar(EEP.description, subw.c_str(), nullptr, true);

	/* glance row */
	int signal = abs(WiFi.RSSI());
	String quality;
	if (signal < 67) quality = "Amazing";
	else if (signal < 70) quality = "Very good";
	else if (signal < 80) quality = "Good";
	else if (signal > 80) quality = "Bad";
	else quality = "Not Good";
	bool wifiok = (signal < 80);
	bool synced = (timeStatus() == timeSet);

	webString += F("<div class=\"pills\">");
	UiPill(synced ? "Time synced" : (timeStatus() == timeNeedsSync ? "Time needs sync" : "Time not set"), synced ? 2 : 1);
	w = "Wi-Fi " + quality;
	UiPill(w.c_str(), wifiok ? 2 : 1);
	w = "Up " + GetLiveTime();
	UiPill(w.c_str(), 0);
	webString += F("</div>");

	UiGroup("Firmware");
	UiKV("Firmware version", String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION));
	UiKV("Compile date", compile_date);
	BuildDateTimeString(EEP.lastupdate, true);
	UiKV("Last update", nowTime);
	UiKV("Send config", EEP.updatestatus ? "Pending" : "Done");
	UiKV("Automatic updates", EEP.updateenable ? "On" : "Off");
	UiKV("Last update check", AgoText(updLastCheck));
	UiKV("Result of the check", String(updResult));
	UiKV("Version on the server", updServer[0] ? String(updServer) : String("unknown"));
	if (EEP.pushuser[0] && (EEP.pushtoken[0] || EEP.pushtoken2[0])) UiKV("Last notification", pushLastT ? AgoText(pushLastT) + ": " + String(pushLastMsg) : String("none yet"));
	UiKV("Settings in EEPROM", String(sizeof(EEP)) + " bytes");
	SFlush();

	UiGroup("Flash memory");
	{
		const esp_partition_t* run = esp_ota_get_running_partition();
		uint32_t flashsize = ESP.getFlashChipSize();
		uint32_t slot = run ? run->size : 0;
		uint32_t sketch = sketchUsed;
		uint32_t sketchfree = (slot > sketch) ? (slot - sketch) : 0;
		uint32_t nextslot = sketchSpace;
		uint32_t mode = ESP.getFlashChipMode();
		UiKV("Flash chip size", String(flashsize) + " bytes (" + String(flashsize / 1048576.0, 1) + " MB)");
		UiKV("Flash speed", String(ESP.getFlashChipSpeed() / 1000000) + " MHz, " + String((mode == FM_QIO) ? "QIO" : (mode == FM_QOUT) ? "QOUT" : (mode == FM_DIO) ? "DIO" : (mode == FM_DOUT) ? "DOUT" : "other"));
		UiKV("Program partition", String(run ? (run->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1 ? "OTA_1" : "OTA_0") : "?") + ", " + BytesAndPercent(slot, flashsize) + " of the flash");
		UiKV("Program size", BytesAndPercent(sketch, slot) + " of the partition");
		UiKV("Program space left", BytesAndPercent(sketchfree, slot) + " of the partition");
		UiKV("Space for the next update", BytesAndPercent(nextslot, flashsize) + " of the flash");
		{
			/* which update slot the firmware runs from, and where the next update goes (they swap at every update) */
			const esp_partition_t* nxt = esp_ota_get_next_update_partition(NULL);
			UiKV("Running from", run ? (run->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1 ? "OTA_1" : "OTA_0") : "unknown");
			UiKV("Next update goes to", nxt ? (nxt->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1 ? "OTA_1" : "OTA_0") : "none (no update slot)");
			UiKV("LittleFS", BytesAndPercent(LittleFS.usedBytes(), LittleFS.totalBytes()) + " used of " + String(LittleFS.totalBytes()) + " bytes");
		}
		UiKV("Rest of the flash", BytesAndPercent((flashsize > 2 * slot) ? (flashsize - 2 * slot) : 0, flashsize) + ", for the second program, settings and files");
	}
	SFlush();

	UiGroup("Hardware");
	UiKV("Board", "NodeMCU-32S (ESP32)");
	UiKV("Chip model", String(ESP.getChipModel()));
	UiKV("Chip revision", String(ESP.getChipRevision()));
	UiKV("CPU cores", String(ESP.getChipCores()));
	UiKV("CPU frequency", String(ESP.getCpuFreqMHz()) + " MHz");
	UiKV("SDK version", String(ESP.getSdkVersion()));
	UiKV("Internal temperature", String(int_temp, 1) + " \u00B0C");
	UiKV("Internal humidity", String(int_hum, 1) + " %");
	UiKV("Heap size", String(ESP.getHeapSize()) + " bytes");
	UiKV("Free heap", BytesAndPercent(ESP.getFreeHeap(), ESP.getHeapSize()));
	UiKV("Lowest free heap since boot", BytesAndPercent(ESP.getMinFreeHeap(), ESP.getHeapSize()));
	UiKV("Largest free block", String(ESP.getMaxAllocHeap()) + " bytes");
	UiKV("Display type", (displaymodule == 2) ? "IC:STATION" : "FC16");
	w = "Asair AM2302";
	if (sensortype == SENSOR_AHT10) w = "Aosong AHT10";
	if (sensortype == SENSOR_AHT20) w = "Aosong AHT20";
	UiKV("Temperature sensor", w);
	UiKV("Pressure sensor", PSpresent ? ((pressuresensor == SENSOR_BMP180) ? "Bosch BMP180" : "Bosch BMP280") : "Not present");
	SFlush();

	UiGroup("Running");
	BuildDateTimeString(BootTime, true);
	UiKV("Booted", nowTime);
	UiKV("Up time", GetLiveTime());
	GetResetReason(0);
	UiKV("Reset reason, CPU 0", String(cpuresetreason));
	GetResetReason(1);
	UiKV("Reset reason, CPU 1", String(cpuresetreason));
	UiKV("Crash or watchdog restarts", String(WdtCrashCount()));
	if (WdtCrashCount()) UiKV("Doing at the last crash", WdtCrashStageName());
	UiKV("Debug mode", debug ? "On" : "Off");
	UiKV("Wi-Fi signal on display", wifisignal ? "On" : "Off");
	SFlush();

	UiGroup("Data sources");
	UiKV("Outside temperature", SrcText(srcExt));
	UiKV("Optional temperature", SrcText(srcOpt));
	UiKV("Air quality", SrcText(srcAir));
	if (enableP1) UiKV("P1 meter", SrcText(srcP1));
	UiKV("SQL database", (sqlLastTry == 0) ? String("Not written yet") : String(sqlLastResult ? "OK" : "Failed") + ", last try " + AgoText(sqlLastTry) + (sqlLastResult ? String("") : String(", last good ") + AgoText(sqlLastOk)));
	SFlush();

	UiGroup("Time");
	UiKV("Time zone", String(EEP.timezone));
	UiKV("NTP server", String(EEP.ntpserver));
	UiKV("Last time sync", SinceMs(timeSyncMs) + (timeSyncMs ? " ago" : "") + ", " + String(timeSyncCount) + " in total");
	UiKV("Daylight saving", daylightsavingstate ? "Summer time" : "Winter time");
	SFlush();

	UiGroup("Network");
	UiKV("Network name", WiFi.SSID());
	UiKV("Signal", quality + " (-" + String(signal) + " dB)");
	UiKV("Channel", String(WiFi.channel()));
	UiKV("Access point (BSSID)", WiFi.BSSIDstr());
	UiKV("Connected for", SinceMs(wifiUpMs));
	UiKV("Reconnects", String(wifireconnections));
	UiKV("Last Wi-Fi error", String(wifiresetreason));
	UiKV("IP address", WiFi.localIP().toString());
	UiKV("Gateway", WiFi.gatewayIP().toString());
	UiKV("Subnet mask", WiFi.subnetMask().toString());
	UiKV("DNS 1", WiFi.dnsIP(0).toString());
	UiKV("DNS 2", WiFi.dnsIP(1).toString());
	UiKV("Hostname", String(WiFi.getHostname()));
	UiKV("MAC address", WiFi.macAddress());

	webString += F("<div class=\"panel\" style=\"margin-top:18px\"><label style=\"display:flex;gap:8px;align-items:center\">"
		"<input type=\"checkbox\" id=\"ar\">Refresh this page every 5 seconds</label>"
		"<p style=\"margin:8px 0 0\"><a href=\"/statusjson\">The same values as JSON</a></p></div>"
		"<script>(function(){var c=document.getElementById('ar'),k='eclockStatusRefresh',t=null;"
		"try{c.checked=localStorage.getItem(k)==='1'}catch(e){}"
		"function go(){if(t){clearInterval(t);t=null}if(c.checked)t=setInterval(function(){location.reload()},5000)}"
		"c.addEventListener('change',function(){try{localStorage.setItem(k,c.checked?'1':'0')}catch(e){}go()});go()})();</script>");
	UiPageEnd();
}

/* /statusjson: the values of the status page as JSON. */
static void SendStatusJson(void)
{
	JsonDocument doc;
	const esp_partition_t* run = esp_ota_get_running_partition();
	uint32_t slot = run ? run->size : 0;
	uint32_t sketch = sketchUsed;
	doc["version"] = String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION);
	doc["uptime"] = GetLiveTime();
	doc["debug"] = debug;
	doc["flash"]["chip_bytes"] = ESP.getFlashChipSize();
	doc["flash"]["partition_bytes"] = slot;
	doc["flash"]["program_bytes"] = sketch;
	doc["flash"]["program_free_bytes"] = (slot > sketch) ? (slot - sketch) : 0;
	doc["flash"]["program_used_percent"] = slot ? round(1000.0 * sketch / slot) / 10.0 : 0;
	doc["heap"]["size"] = ESP.getHeapSize();
	doc["heap"]["free"] = ESP.getFreeHeap();
	doc["heap"]["lowest_free"] = ESP.getMinFreeHeap();
	doc["heap"]["largest_block"] = ESP.getMaxAllocHeap();
	doc["wifi"]["ssid"] = WiFi.SSID();
	doc["wifi"]["rssi"] = WiFi.RSSI();
	doc["wifi"]["channel"] = WiFi.channel();
	doc["wifi"]["bssid"] = WiFi.BSSIDstr();
	doc["wifi"]["reconnects"] = wifireconnections;
	doc["wifi"]["ip"] = WiFi.localIP().toString();
	doc["internal"]["temp"] = String(int_temp, 1);
	doc["internal"]["humidity"] = String(int_hum, 1);
	const char* names[4] = { "outside", "optional", "air", "p1" };
	const SrcState* src[4] = { &srcExt, &srcOpt, &srcAir, &srcP1 };
	for (int n = 0; n < 4; n++) {
		doc["sources"][names[n]]["ok"] = src[n]->ok;
		doc["sources"][names[n]]["code"] = src[n]->code;
		doc["sources"][names[n]]["relay"] = src[n]->relay;
		doc["sources"][names[n]]["last_try"] = AgoText(src[n]->lasttry);
		doc["sources"][names[n]]["last_ok"] = AgoText(src[n]->lastok);
	}
	doc["sql"]["ok"] = sqlLastResult;
	doc["sql"]["last_try"] = AgoText(sqlLastTry);
	doc["update"]["last_check"] = AgoText(updLastCheck);
	doc["update"]["result"] = updResult;
	doc["update"]["server_version"] = updServer;
	doc["time"]["zone"] = EEP.timezone;
	doc["time"]["ntp"] = EEP.ntpserver;
	doc["time"]["synced"] = (timeStatus() == timeSet);
	doc["time"]["summer_time"] = (bool)daylightsavingstate;
	String out;
	serializeJson(doc, out);
	server.sendHeader(F("Cache-Control"), F("no-store"));
	server.send(200, "application/json", out);
}

/* The LED display as it is now, as hex digits: one text per row, 4 pixels per digit, left pixel first. */
#define DISPLAY_FRAME_MAX	(8 * (MAX_DEVICES * 2 + 4) + 40)

static size_t DisplayFrame(char* out, size_t size)
{
	const int W = MAX_DEVICES * 8;
	size_t pos = 0;
	MD_MAX72XX* g = Matrix.getGraphicObject();

	pos += snprintf(out + pos, size - pos, "{\"w\":%d,\"r\":[", W);
	for (int row = 0; row < 8; row++) {
		out[pos++] = '"';
		for (int x = 0; x < W; x += 4) {
			uint8_t nib = 0;
			for (int b = 0; b < 4; b++)
				if (g->getPoint(row, W - 1 - (x + b))) nib |= 8 >> b;	/* column 0 is the right most pixel */
			out[pos++] = "0123456789ABCDEF"[nib];
		}
		out[pos++] = '"';
		if (row < 7) out[pos++] = ',';
	}
	out[pos++] = ']'; out[pos++] = '}'; out[pos] = 0;
	return pos;
}

static void SendDisplayState(void)
{
	char out[DISPLAY_FRAME_MAX];
	DisplayFrame(out, sizeof(out));
	UiNoDelay();
	server.sendHeader(F("Cache-Control"), F("no-store"));
	server.send(200, "application/json", out);
}

/* Live stream of the display for an app: server-sent events on port 81, address http://IP:81/ (any path).
   A new frame is pushed the moment the picture changes, so every step of an animation arrives. The same JSON as /display
   comes in each "data:" line. Up to STREAM_MAX viewers; the frame is only read while someone is connected. */
#define STREAM_MAX		2
static WiFiServer	streamServer(81);
static WiFiClient	streamClient[STREAM_MAX];
static char			streamLast[DISPLAY_FRAME_MAX] = "";
static uint32_t		streamCheckMs = 0, streamPingMs = 0;

static void StreamBegin(void)
{
	streamServer.begin();
	streamServer.setNoDelay(true);
}

static void StreamPump(void)
{
	WiFiClient n = streamServer.accept();
	if (n) {
		uint32_t t0 = millis();
		while (n.connected() && millis() - t0 < 300) {					/* read and ignore the request, at most 300 ms */
			while (n.available()) n.read();
			if (millis() - t0 > 50) break;
		}
		int slot = -1;
		for (int i = 0; i < STREAM_MAX; i++) if (!streamClient[i] || !streamClient[i].connected()) { slot = i; break; }
		if (slot < 0) {
			n.print(F("HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n"));
			n.stop();
		}
		else {
			n.setNoDelay(true);
			n.setTimeout(1);								// seconds: a stuck viewer blocks a write for 1 s at most
			n.print(F("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\nAccess-Control-Allow-Origin: *\r\nConnection: keep-alive\r\n\r\nretry: 1000\r\n\r\n"));
			streamClient[slot] = n;
			streamLast[0] = 0;											/* the new viewer gets the picture straight away */
		}
	}
	bool any = false;
	for (int i = 0; i < STREAM_MAX; i++) {
		if (streamClient[i] && !streamClient[i].connected()) streamClient[i].stop();
		if (streamClient[i] && streamClient[i].connected()) any = true;
	}
	if (!any) return;
	uint32_t ms = millis();
	if (ms - streamCheckMs < 15) return;								/* look at most every 15 ms */
	streamCheckMs = ms;
	char frame[DISPLAY_FRAME_MAX];
	DisplayFrame(frame, sizeof(frame));
	bool changed = strcmp(frame, streamLast) != 0;
	bool ping = (ms - streamPingMs) > 15000;
	if (!changed && !ping) return;
	char msg[DISPLAY_FRAME_MAX + 16];
	int len = changed ? snprintf(msg, sizeof(msg), "data: %s\n\n", frame) : snprintf(msg, sizeof(msg), ": ping\n\n");
	for (int i = 0; i < STREAM_MAX; i++) {
		if (!streamClient[i] || !streamClient[i].connected()) continue;
		if (streamClient[i].write((const uint8_t*)msg, len) != (size_t)len)	/* a viewer that cannot keep up is dropped, it must not hold the clock up */
			streamClient[i].stop();
	}
	if (changed) strcpy(streamLast, frame);
	streamPingMs = ms;
}

/* The LED display emulation: a panel that UI_JS fills from /display. */
static void UiDisplayEmulator(void)
{
	webString += F("<div class=\"ledwrap\"><canvas id=\"led\" data-b=\"");
	webString += EEP.ledblue ? '1' : '0';
	webString += F("\" data-w=\"");
	webString += String(MAX_DEVICES * 8);
	webString += F("\" width=\"");
	webString += String(MAX_DEVICES * 8 * 20);
	webString += F("\" height=\"160\" role=\"img\" aria-label=\"The clock display\"></canvas></div>");
}

/******************************************************************************************************
** MAIN PAGE (/) **************************************************************************************
*******************************************************************************************************
*/
static void UiAction(const char* title, const char* hint, const char* href, const char* confirmText = nullptr)
{
	webString += F("<a class=\"act\" href=\"");
	webString += href;
	webString += '"';
	if (confirmText) {
		webString += F(" data-confirm=\"");
		webString += confirmText;
		webString += '"';
	}
	webString += F("><span><b>");
	webString += title;
	webString += F("</b><small>");
	webString += hint;
	webString += F("</small></span><i class=\"go\"></i></a>");
}

static void SendMainPage(void)
{
	char sub[48];

	snprintf(sub, sizeof(sub), "eClock32 %d.%d.%d", MAJOR_VERSION, MINOR_VERSION, PATCH_VERSION);
	if (!EEP.showemu) ReadSensor();					// the big temperature must be fresh before the page starts
	UiPageStart(EEP.description, EEP.showemu ? 0 : 10);	// the big temperature refreshes by itself, the emulation has its own refresh
	UiTopBar(EEP.description, sub, nullptr, false);
	if (EEP.showemu) {
		UiDisplayEmulator();
		webString += F("<div style=\"border-top:2px solid var(--ink);margin-top:22px\"></div>");	// white line between the display and the chart
		UiChart();								// the last 24 hours, as on the Temperatures page
		ReadSensor();
		UiRangesOnly();
	}
	else {
		UiRangesOnly(true);
		UiChart();
	}

	UiAction("Setup", "What the clock shows, brightness, sensors and slogans", "/config");
	UiAction("Temperatures", "Current, minimum and maximum readings", "/nice?mode=1");
	UiAction("Status", "Hardware, network, memory and up time", "/status");
	if (enableP1 && EEP.p1url[0]) UiAction("Month peak", "Highest quarter hour of the month from the P1 meter", "/peak");
	UiGroup("Maintenance");
	UiAction("Reset minimum and maximum", "Start the minimum and maximum over from now", "/reset", "Reset the minimum and maximum temperatures?");
	UiAction("Backup and restore", "Save your settings to a file or to the cloud", "/maintenance");
	UiAction("Settings hex dump", "The raw settings stored in EEPROM", "/hexdump");
	UiAction("Log", "Everything the clock sends to telnet and serial", "/log");

	UiPageEnd();
}

/******************************************************************************************************
** MAINTENANCE, BACKUP, RESTORE, HEX DUMP AND RESULT PAGES ********************************************
*******************************************************************************************************
*/
static void SendMaintenancePage(void)
{
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "Backup and restore", nullptr, true);
	UiGroup("Local file");
	UiAction("Download a backup", "Save every setting to a file on this computer", "/backup");
	UiAction("Restore from a file", "Load a backup file and apply it to the clock", "/restore");
	UiGroup("Cloud copy");
	UiAction("Back up to the cloud", "Send your settings to the FTP server set in Setup", "/cloudbackup");
	UiAction("Restore from the cloud", "Replace the current settings with the cloud copy", "/cloudrestore",
		"Replace the current settings with the cloud copy?");
	UiGroup("Files");
	UiAction("LittleFS files", "List, export and import the files in LittleFS (the chart history)", "/fs");
	UiGroup("Diagnostics");
	UiAction("Settings hex dump", "The raw settings stored in EEPROM", "/hexdump");
	UiAction("Log", "Everything the clock sends to telnet and serial", "/log");
	UiPageEnd();
}

static void SendBackupPage(void)
{
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "Download a backup", "<a class=\"ghost\" href=\"/maintenance\">Back</a>", true);
	webString += F("<div class=\"panel\"><p>Saves every setting of this clock to one text file. "
		"Load it back later with Restore from a file.</p>"
		"<form method=\"post\" action=\"\" enctype=\"multipart/form-data\">"
		"<input type=\"submit\" name=\"SAVE\" value=\"Download backup\" class=\"btn pri\"></form></div>");
	UiPageEnd();
}

static void SendRestorePage(void)
{
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "Restore from a file", "<a class=\"ghost\" href=\"/maintenance\">Back</a>", true);
	webString += F("<div class=\"panel\"><p>Choose a backup file made with Download a backup. "
		"Its settings are written to the clock as soon as the file is uploaded.</p>"
		"<form method=\"post\" action=\"\" enctype=\"multipart/form-data\">"
		"<input type=\"file\" name=\"filename\" accept=\".cnf,.txt,text/plain\" aria-label=\"Backup file\">"
		"<input type=\"submit\" value=\"Upload and restore\" class=\"btn pri\"></form></div>");
	UiPageEnd();
}

/* The log page: the last 8 KB sent to telnet and serial, refreshed by /logdata every 1.5 seconds. */
static const char LOG_JS[] PROGMEM = R"LOGJS(<script>
(function(){
var box=document.getElementById('lg'),flt=document.getElementById('lf'),pz=document.getElementById('lp'),as=document.getElementById('la'),
pos=0,paused=false,busy=false,text='';
function show(){var f=flt.value.toLowerCase(),t=text;
if(f)t=text.split('\n').filter(function(l){return l.toLowerCase().indexOf(f)>=0}).join('\n');
box.textContent=t;if(as.checked)box.scrollTop=box.scrollHeight}
function poll(){if(paused||busy)return;busy=true;
fetch('/logdata?from='+pos).then(function(r){return r.text()}).then(function(x){
var i=x.indexOf('\n'),h=+x.slice(0,i),d=x.slice(i+1);
if(h<pos)text='';
pos=h;
if(d){text+=d;if(text.length>60000)text=text.slice(-40000);show()}
busy=false}).catch(function(){busy=false})}
pz.addEventListener('click',function(){paused=!paused;pz.textContent=paused?'Resume':'Pause';if(!paused)poll()});
document.getElementById('lc').addEventListener('click',function(){text='';show()});
flt.addEventListener('input',show);
setInterval(poll,1500);poll()})();
</script>)LOGJS";

/* Debug is switched on as long as the log page asks for data, and back to what it was 15 seconds after the last request. */
static void LogPageTouch(void)
{
	if (!logPageActive) { debugBeforeLog = debug; logPageActive = true; }
	debug = true;
	logPageLast = millis();
}

static void SendLogPage(void)
{
	LogPageTouch();
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "Log", "<a class=\"ghost\" href=\"/maintenance\">Back</a>", true);
	webString += F("<div class=\"panel\"><p>Everything the clock sends to telnet and the serial port, newest at the bottom. "
		"It keeps the last 8 KB since the clock started. Debug output is switched on while this page is open.</p>"
		"<div style=\"display:flex;gap:8px;flex-wrap:wrap;align-items:center\">"
		"<button type=\"button\" class=\"btn\" id=\"lp\">Pause</button>"
		"<button type=\"button\" class=\"btn\" id=\"lc\">Clear</button>"
		"<a class=\"btn\" href=\"/logdata?from=0&amp;raw=1\">Download</a>"
		"<label style=\"display:flex;gap:6px;align-items:center\"><input type=\"checkbox\" id=\"la\" checked>Follow</label>"
		"<input type=\"text\" id=\"lf\" placeholder=\"Filter, for example P1METER\" autocomplete=\"off\" style=\"flex:1;min-width:10em\"></div>"
		"<pre id=\"lg\" style=\"margin-top:12px;height:60vh;overflow:auto;white-space:pre-wrap;word-break:break-all;"
		"font:13px/1.35 ui-monospace,Consolas,monospace;padding:10px;border:1px solid var(--line);border-radius:6px\"></pre></div>");
	webString += LOG_JS;
	UiPageEnd();
}

/* /logdata?from=N: the text after byte N of the log, preceded by a line with the new position. raw=1 sends the text alone, as a download. */
static void SendLogData(void)
{
	LogPageTouch();
	uint32_t from = (uint32_t)strtoul(server.arg("from").c_str(), nullptr, 10);
	bool raw = server.arg("raw") == "1";
	uint32_t head = logHead;
	if (from > head) from = 0;							/* the clock restarted since the page last asked */
	if (head - from > LOG_SIZE) from = head - LOG_SIZE;	/* older text is gone */
	uint32_t n = head - from;
	String out;
	out.reserve(n + 12);
	if (!raw) { out += String(head); out += '\n'; }
	for (uint32_t i = 0; i < n; i++) out += logBuf[(from + i) % LOG_SIZE];
	server.sendHeader(F("Cache-Control"), F("no-store"));
	if (raw) server.sendHeader(F("Content-Disposition"), F("attachment; filename=\"eclock32-log.txt\""));
	server.send(200, "text/plain", out);
}

static void SendHexdumpPage(void)
{
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "Settings hex dump", "<a class=\"ghost\" href=\"/maintenance\">Back</a>", true);
	webString += F("<p class=\"lead\" style=\"margin-top:26px\">The raw settings stored in EEPROM, in hex, with the matching text on the right.</p><pre class=\"hex\">");
	HexDumpEEP();
	webString += F("</pre>");
	UiPageEnd();
}

/* A finished-action page. backHref adds a link back, for example to /maintenance. */
static void SendResultPage(const char* title, const char* headline, const char* detail, bool ok, const char* backHref = nullptr)
{
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, title, nullptr, true);
	webString += F("<section class=\"res\"><span class=\"pill");
	webString += ok ? F(" ok\">Done") : F("\">Did not work");
	webString += F("</span><h2>");
	webString += headline;
	webString += F("</h2><p>");
	webString += detail;
	webString += F("</p>");
	if (backHref) {
		webString += F("<a class=\"btn\" href=\"");
		webString += backHref;
		webString += F("\">Back to maintenance</a>");
	}
	webString += F("</section>");
	UiPageEnd();
}

#endif
