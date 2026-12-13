/* Notify.h - Pushover notifications of the eClock32.
   Two alarms: the inside temperature above a maximum or below a minimum, and a dangerous
   quarter hour peak of the P1 meter. Messages wait in a small queue and are sent one by one
   from NotifyMinute(), so a Pushover outage never holds the clock up for long. */
#pragma once

#define PUSH_QUEUE	4
#define PUSH_TRIES	5				// a message is dropped after this many failed attempts
#define PUSH_HYST	0.5f			// degrees back inside the limits before the temperature alarm resets

struct PushMsg {
	char	title[40];
	char	text[160];
	int8_t	prio;
	uint8_t	which;				// 0 = temperature application, 1 = P1 application
	uint8_t	tries;
};

static PushMsg	pushQ[PUSH_QUEUE];
static uint8_t	pushN = 0;
static uint8_t	pushTState = 0;			// temperature alarm: 0 = in range, 1 = too high, 2 = too low
static time_t	pushTLast = 0;			// when the temperature alarm was last sent
static time_t	pushP1Quarter = 0;		// quarter hour in which the P1 alarm was sent
static double	pushP1Last = 0;			// projection in that last message, W

static const char* PushToken(uint8_t which)
{
	return which ? EEP.pushtoken2 : EEP.pushtoken;
}

static bool PushConfigured(uint8_t which = 0)
{
	return EEP.pushuser[0] && PushToken(which)[0];
}

static String PushEncode(const char* s)
{
	String o;
	char b[4];
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
		else if (c == ' ') o += '+';
		else { snprintf(b, sizeof(b), "%%%02X", c); o += b; }
	}
	return o;
}

/* One try. Returns the HTTP code, 200 = delivered. */
static int PushPost(const char* title, const char* text, int prio, uint8_t which)
{
	if (WiFi.status() != WL_CONNECTED) return -1;
	WiFiClientSecure sclient;				/* declared before the HTTPClient, see GetRelayTemperature */
	sclient.setInsecure();
	sclient.setTimeout(5);
	HTTPClient h;
	if (!h.begin(sclient, "https://api.pushover.net/1/messages.json")) return -2;
	h.setTimeout(5000);
	h.addHeader("Content-Type", "application/x-www-form-urlencoded");
	String body = "token=" + PushEncode(PushToken(which)) + "&user=" + PushEncode(EEP.pushuser);
	if (EEP.pushdevice[0]) body += "&device=" + PushEncode(EEP.pushdevice);
	body += "&title=" + PushEncode(title) + "&message=" + PushEncode(text) + "&priority=" + String(prio);
	if (prio >= 2) body += "&retry=60&expire=600";
	int code = h.POST(body);
	h.end();
	return code;
}

/* Puts a message in the queue. A full queue drops the oldest one. */
static void PushQueue(const char* title, const char* text, int prio, uint8_t which)
{
	if (!PushConfigured(which)) return;
	if (pushN >= PUSH_QUEUE) {
		for (uint8_t i = 1; i < PUSH_QUEUE; i++) pushQ[i - 1] = pushQ[i];
		pushN = PUSH_QUEUE - 1;
	}
	PushMsg& m = pushQ[pushN++];
	strlcpy(m.title, title, sizeof(m.title));
	strlcpy(m.text, text, sizeof(m.text));
	m.prio = prio;
	m.which = which;
	m.tries = 0;
	if (Debug(D_NOTIFY)) TELNET.printf("Queued: %s - %s\r\n", title, text);
}

/* Sends the oldest message now. Used by the test button too: returns the HTTP code, 0 when the queue is empty. */
static int PushSendFirst(void)
{
	if (!pushN) return 0;
	PushMsg m = pushQ[0];
	int code = PushPost(m.title, m.text, m.prio, m.which);
	if (Debug(D_NOTIFY)) TELNET.printf("Pushover answered %d for: %s\r\n", code, m.text);
	if (code == 200 || (code >= 400 && code < 500) || ++pushQ[0].tries >= PUSH_TRIES) {	/* delivered, refused for good, or given up */
		for (uint8_t i = 1; i < pushN; i++) pushQ[i - 1] = pushQ[i];
		pushN--;
		if (code == 200) {
			pushLastT = now();
			snprintf(pushLastMsg, sizeof(pushLastMsg), "%s", m.text);
		}
		else {
			pushLastT = now();
			snprintf(pushLastMsg, sizeof(pushLastMsg), "Failed (HTTP %d): %.40s", code, m.text);
		}
	}
	return code;
}

/* Direct test from the setup page. */
static int PushTest(uint8_t which)
{
	char t[48];
	snprintf(t, sizeof(t), "%s", EEP.description);
	int code = PushPost(t, which ? "Test message of the P1 peak alarm." : "Test message of the temperature alarm.", 0, which);
	pushLastT = now();
	if (code == 200) snprintf(pushLastMsg, sizeof(pushLastMsg), "Test message");
	else snprintf(pushLastMsg, sizeof(pushLastMsg), "Test failed (HTTP %d)", code);
	return code;
}

/* Temperature alarm: called once a minute with the fresh inside temperature. */
static void PushCheckTemp(void)
{
	if (!EEP.pushtemp) { pushTState = 0; return; }
	char tt[40], msg[160];
	snprintf(tt, sizeof(tt), "%s: temperature", EEP.description);
	time_t t = now();
	uint8_t want = pushTState;
	if (int_temp > EEP.pushtmax) want = 1;
	else if (int_temp < EEP.pushtmin) want = 2;
	else if (pushTState == 1 && int_temp <= EEP.pushtmax - PUSH_HYST) want = 0;
	else if (pushTState == 2 && int_temp >= EEP.pushtmin + PUSH_HYST) want = 0;
	if (want != pushTState) {
		pushTState = want;
		pushTLast = t;
		if (want == 1) snprintf(msg, sizeof(msg), "Too warm: %.1f °C, the maximum is %.1f °C.", int_temp, EEP.pushtmax);
		else if (want == 2) snprintf(msg, sizeof(msg), "Too cold: %.1f °C, the minimum is %.1f °C.", int_temp, EEP.pushtmin);
		else snprintf(msg, sizeof(msg), "Back in range: %.1f °C.", int_temp);
		PushQueue(tt, msg, want ? 0 : -1, 0);
	}
	else if (want && EEP.pushrepeat && (t - pushTLast) >= (time_t)EEP.pushrepeat * 60) {
		pushTLast = t;
		snprintf(msg, sizeof(msg), "Still %s: %.1f °C.", (want == 1) ? "too warm" : "too cold", int_temp);
		PushQueue(tt, msg, 0, 0);
	}
}

/* P1 alarm: the quarter hour is heading for a peak above the limit. Once per quarter hour, plus a new one each time it climbs by the chosen step. */
static void PushCheckP1(void)
{
	if (!enableP1 || !EEP.pushp1 || !EEP.p1url[0]) return;
	double proj;
	int limit;
	if (!PkProjection(&proj, &limit)) return;
	if (EEP.pushp1limit > 0) limit = EEP.pushp1limit;
	time_t q = now() - now() % 900;
	bool again = (pushP1Quarter == q) && EEP.pushp1step && proj > limit && proj >= pushP1Last + EEP.pushp1step;	// it keeps climbing after the first warning
	if (proj > limit && (pushP1Quarter != q || again)) {
		pushP1Quarter = q;
		pushP1Last = proj;
		char tt[40], msg[160];
		snprintf(tt, sizeof(tt), "%s: P1 peak", EEP.description);
		snprintf(msg, sizeof(msg), "This quarter hour is heading for %.2f kW, above %.2f kW. Switch something off.", proj / 1000.0, limit / 1000.0);
		PushQueue(tt, msg, 1, 1);
	}
}

/* Once a minute from the main loop. */
static void NotifyMinute(void)
{
	if (!PushConfigured(0) && !PushConfigured(1)) return;
	PushCheckTemp();
	PushCheckP1();
	if (pushN) PushSendFirst();
}

/* From the main loop at the chosen interval (seconds): check the P1 alarm and send its message at once. */
static void NotifyP1(void)
{
	if (!PushConfigured(1)) return;
	PushCheckP1();
	if (pushN) PushSendFirst();
}
