/*
 * PeakPage.h
 * The month peak of the Belgian capacity tariff (capaciteitstarief), from the HomeWizard P1 meter.
 *
 * The digital meter averages the power taken from the grid per quarter hour (:00, :15, :30, :45). The highest
 * quarter of a month is the month peak, and the bill uses the 12 monthly peaks (each at least 2.5 kW).
 *
 * - The meter reports its own quarter average and month peak; both are used as they are. When the meter does not
 *   report the quarter average, the clock integrates the grid import power itself (one reading a minute).
 * - The month peaks are kept in LittleFS /peaks.txt, one line per month: "yyyymm W yyyy-mm-dd hh:mm"
 *   (the same file format as esolard). Months before the clock was started can be added on the page.
 * - /peak shows the page, /peakdata the numbers as JSON (the page reads them every 10 seconds).
 *
 * Needs UiTheme.h, InfoPages.h, History.h (histFs), the P1 globals of the sketch, TimeLib and LittleFS.
 */
#ifndef PEAKPAGE_H
#define PEAKPAGE_H

#include <LittleFS.h>

#define PK_MONTHS	36
#define PK_FLOOR_W	2500
#define PK_FILE		"/peaks.txt"

struct PkMonth { int ym; int w; char at[17]; };				// ym = yyyymm, at = "yyyy-mm-dd hh:mm" (start of the quarter)

static PkMonth	pkM[PK_MONTHS];
static int		pkN = 0;
static bool		pkLoaded = false;
static time_t	pkQ = 0;									// start of the running quarter (local time), 0 = none yet
static double	pkQWs = 0;									// import energy in it so far, W*s (own integration)
static int		pkQCover = 0;								// seconds of the quarter covered by readings
static time_t	pkPrevT = 0;
static double	pkPrevW = 0, pkNowW = 0;
static time_t	pkReadT = 0;								// time of the last P1 reading
static float	pkMeterAvg = -1;							// the meter's quarter average, W (-1 = not reported)
static time_t	pkMeterAvgT = 0;							// time of that value
static bool		pkMeterPeak = false;						// the meter reports a month peak

static int PkYm(time_t t)
{
	tmElements_t tm;
	breakTime(t, tm);
	return (tmYearToCalendar(tm.Year)) * 100 + tm.Month;
}

static PkMonth* PkGet(int ym, bool make)					// sorted by month
{
	int i = 0;
	while (i < pkN && pkM[i].ym < ym) i++;
	if (i < pkN && pkM[i].ym == ym) return &pkM[i];
	if (!make) return NULL;
	if (pkN == PK_MONTHS) {									// full: drop the oldest
		if (i == 0) return NULL;
		memmove(&pkM[0], &pkM[1], (PK_MONTHS - 1) * sizeof(PkMonth));
		pkN--; i--;
	}
	memmove(&pkM[i + 1], &pkM[i], (pkN - i) * sizeof(PkMonth));
	pkN++;
	memset(&pkM[i], 0, sizeof(PkMonth));
	pkM[i].ym = ym;
	return &pkM[i];
}

static void PkSave(void)
{
	if (!histFs) return;
	File f = LittleFS.open(PK_FILE, "w");
	if (!f) {
		if (Debug(D_PEAK)) TELNET.println(F("cannot write " PK_FILE));
		return;
	}
	f.print("# eClock32 month peaks: yyyymm W yyyy-mm-dd hh:mm\n");
	for (int i = 0; i < pkN; i++) f.printf("%d %d %s\n", pkM[i].ym, pkM[i].w, pkM[i].at[0] ? pkM[i].at : "-");
	f.close();
}

static void PkLoad(void)
{
	pkN = 0;
	if (!histFs || !LittleFS.exists(PK_FILE)) return;
	File f = LittleFS.open(PK_FILE, "r");
	if (!f) return;
	while (f.available()) {
		String line = f.readStringUntil('\n');
		int ym, w;
		char d[12] = "", h[8] = "";
		if (line.length() == 0 || line[0] == '#') continue;
		if (sscanf(line.c_str(), "%d %d %10s %5s", &ym, &w, d, h) < 2 || ym < 190001 || w < 0) continue;
		PkMonth* m = PkGet(ym, true);
		if (!m) continue;
		m->w = w;
		if (d[0] && d[0] != '-') snprintf(m->at, sizeof(m->at), "%.10s %.5s", d, h);
	}
	f.close();
	if (Debug(D_PEAK)) TELNET.printf("%d month(s) from %s\r\n", pkN, PK_FILE);
}

static bool PkSet(int ym, int w, const char* at)			// keeps the highest value of the month, true when it changed
{
	PkMonth* m = PkGet(ym, true);
	if (!m || w <= m->w) return false;
	m->w = w;
	snprintf(m->at, sizeof(m->at), "%.16s", at ? at : "");
	return true;
}

static void PkAtText(time_t q, char* out)					// "yyyy-mm-dd hh:mm" of a time
{
	tmElements_t tm;
	breakTime(q, tm);
	snprintf(out, 17, "%04d-%02d-%02d %02d:%02d", tmYearToCalendar(tm.Year), tm.Month, tm.Day, tm.Hour, tm.Minute);
}

/* The meter's time stamp of the month peak: YYMMDDhhmmss (v1, a number) or an ISO text (v2) -> "yyyy-mm-dd hh:mm". */
static bool PkParseStamp(const char* s, char* out)
{
	int y, mo, d, h, mi;
	out[0] = '\0';
	if (!s || !s[0]) return false;
	if (strlen(s) >= 16 && s[4] == '-' && s[7] == '-') {
		if (sscanf(s, "%4d-%2d-%2d%*c%2d:%2d", &y, &mo, &d, &h, &mi) != 5) return false;
	}
	else if (strlen(s) == 12) {
		int yy;
		if (sscanf(s, "%2d%2d%2d%2d%2d", &yy, &mo, &d, &h, &mi) != 5) return false;
		y = 2000 + yy;
	}
	else return false;
	if (mo < 1 || mo > 12 || d < 1 || d > 31) return false;
	snprintf(out, 17, "%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
	return true;
}

static void PkCloseQuarter(time_t q, double ws, int cover)	// own integration: a finished quarter
{
	if (pkMeterPeak) return;								// the meter keeps the month peak itself
	int w = (int)lround(ws / 900.0);
	char at[17];
	PkAtText(q, at);
	if (PkSet(PkYm(q), w, at)) {
		PkSave();
		if (Debug(D_PEAK)) TELNET.printf("new month peak %.2f kW, quarter from %s%s\r\n", w / 1000.0, at + 11, cover < 840 ? " (partly measured)" : "");
	}
}

/* Called after each good P1 reading: the month peak and the quarter average of the meter (-1 when not reported),
   the import power now (W, 0 while injecting) and whether the meter reports a month peak at all. */
static void PkFeed(float peakW, const char* peakAt, float avgW, float importW, bool hasPeak)
{
	if (timeStatus() != timeSet) return;
	time_t t = now();
	pkReadT = t;
	pkMeterPeak = hasPeak;
	pkNowW = importW;
	if (avgW >= 0) { pkMeterAvg = avgW; pkMeterAvgT = t; }

	/* own integration of the quarter, trapezium between two readings, split at the quarter ends */
	time_t q = t - t % 900;									// the local time is a whole number of hours from UTC
	if (pkQ == 0) { pkQ = q; pkQWs = 0; pkQCover = 0; }
	if (pkPrevT && t > pkPrevT && t - pkPrevT <= 300) {
		time_t t0 = pkPrevT;
		while (t0 < t) {
			time_t qEnd = pkQ + 900, t1 = (t < qEnd) ? t : qEnd;
			double a = pkPrevW + (importW - pkPrevW) * (double)(t0 - pkPrevT) / (double)(t - pkPrevT);
			double b = pkPrevW + (importW - pkPrevW) * (double)(t1 - pkPrevT) / (double)(t - pkPrevT);
			pkQWs += (a + b) / 2.0 * (double)(t1 - t0);
			pkQCover += (int)(t1 - t0);
			t0 = t1;
			if (t1 == qEnd) { PkCloseQuarter(pkQ, pkQWs, pkQCover); pkQ = qEnd; pkQWs = 0; pkQCover = 0; }
		}
	}
	if (q != pkQ) {											// a gap in the readings: start again in this quarter
		if (pkQCover > 0 && q > pkQ) PkCloseQuarter(pkQ, pkQWs, pkQCover);
		pkQ = q; pkQWs = 0; pkQCover = 0;
	}
	pkPrevT = t;
	pkPrevW = importW;

	/* the month peak of the meter */
	if (hasPeak && peakW > 0) {
		int ym = PkYm(t);
		char at[17];
		if (peakAt && peakAt[0]) strncpy(at, peakAt, 16), at[16] = '\0';
		else PkAtText((t - 60) - (t - 60) % 900, at);		// no time stamp: the quarter that just ended
		bool thisMonth = (atoi(at + 5) == ym % 100);		// the meter can still report last month's peak just after the month change
		if (thisMonth && PkSet(ym, (int)lround(peakW), at)) {
			PkSave();
			if (Debug(D_PEAK)) TELNET.printf("month peak %.2f kW at %s\r\n", peakW / 1000.0, at);
		}
	}
}

/* Average of the 12 months that end with ym (each at least the floor), and how many of them have a value. */
static int PkAvg12(int ym, int* nUsed)
{
	int y = ym / 100, mo = ym % 100, n = 0;
	long sum = 0;
	for (int k = 0; k < 12; k++) {
		PkMonth* m = PkGet(y * 100 + mo, false);
		if (m) { sum += (m->w < PK_FLOOR_W) ? PK_FLOOR_W : m->w; n++; }
		if (--mo == 0) { mo = 12; y--; }
	}
	if (nUsed) *nUsed = n;
	return n ? (int)(sum / n) : 0;
}

/* The month the running billing year started: the latest month number EEP.capmonth on or before ym. */
static int PkYearStart(int ym)
{
	int sm = (EEP.capmonth >= 1 && EEP.capmonth <= 12) ? EEP.capmonth : 1;
	int y = ym / 100, mo = ym % 100;
	if (mo < sm) y--;
	return y * 100 + sm;
}

/* The billing peak of the running billing year (it starts in the month EEP.capmonth): the monthly peaks since then,
   each at least the floor, weighted by the days of their month. nUsed = months counted. */
static int PkBill(int ym, int* nUsed)
{
	static const int dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	int start = PkYearStart(ym);
	int y = start / 100, mo = start % 100, n = 0;
	double sum = 0, days = 0;
	for (int k = 0; k < 12 && y * 100 + mo <= ym; k++) {
		PkMonth* m = PkGet(y * 100 + mo, false);
		if (m) {
			int d = dm[mo - 1] + (mo == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
			sum += (double)((m->w < PK_FLOOR_W) ? PK_FLOOR_W : m->w) * d; days += d; n++;
		}
		if (++mo == 13) { mo = 1; y++; }
	}
	if (nUsed) *nUsed = n;
	return days > 0 ? (int)lround(sum / days) : 0;
}

/* /peakdata: everything the page needs. */
static bool PkProjection(double* proj, int* limit)			// where this quarter hour is heading, and the peak it would exceed (for the alarm)
{
	time_t t = now();
	if (timeStatus() != timeSet || !p1Valid || pkReadT == 0 || (t - pkReadT) >= 240) return false;
	time_t q = t - t % 900;
	int el = (int)(t - q);
	if (el < (int)EEP.pushp1wait) return false;								// too early in the quarter hour to say anything
	double avg;
	if (pkMeterAvg >= 0 && pkMeterAvgT >= q) avg = pkMeterAvg;
	else if (pkQ == q) avg = pkQWs / 900.0;
	else return false;
	*proj = avg + pkNowW * (900 - el) / 900.0;
	PkMonth* m = PkGet(PkYm(t), false);
	int mp = m ? m->w : 0;
	*limit = (mp < PK_FLOOR_W) ? PK_FLOOR_W : mp;
	return true;
}

static void PkSendData(void)
{
	String o;
	o.reserve(900);
	time_t t = now();
	bool ok = (timeStatus() == timeSet) && p1Valid && pkReadT != 0 && (t - pkReadT) < 240;
	time_t q = t - t % 900;
	int el = (int)(t - q);
	int ym = PkYm(t), n12 = 0, nb = 0;
	PkMonth* m = PkGet(ym, false);
	/* the quarter value: the meter's when it was read in this quarter, else our own integration */
	double avg = 0;
	const char* src = "none";
	if (pkMeterAvg >= 0 && pkMeterAvgT >= q) { avg = pkMeterAvg; src = "meter"; }
	else if (pkQ == q) { avg = pkQWs / 900.0; src = "clock"; }
	double proj = avg + pkNowW * (900 - el) / 900.0;
	o += F("{\"ok\":"); o += ok ? "true" : "false";
	o += F(",\"age_s\":"); o += (pkReadT && t >= pkReadT) ? String((long)(t - pkReadT)) : String(-1);
	o += F(",\"q_start\":"); o += String((unsigned long)q);
	o += F(",\"q_elapsed_s\":"); o += String(el);
	o += F(",\"avg_w\":"); o += String(avg, 0);
	o += F(",\"avg_src\":\""); o += src; o += '"';
	o += F(",\"proj_w\":"); o += String(proj, 0);
	o += F(",\"now_w\":"); o += String(pkNowW, 0);
	o += F(",\"month\":"); o += String(ym);
	o += F(",\"month_w\":"); o += String(m ? m->w : 0);
	o += F(",\"month_at\":\""); o += (m && m->at[0]) ? m->at : ""; o += '"';
	o += F(",\"avg12_w\":"); o += String(PkAvg12(ym, &n12));
	o += F(",\"avg12_n\":"); o += String(n12);
	o += F(",\"bill_w\":"); o += String(PkBill(ym, &nb));
	o += F(",\"bill_n\":"); o += String(nb);
	o += F(",\"rate\":"); o += String(EEP.caprate, 2);
	o += F(",\"vat\":"); o += String(EEP.capvat, 1);
	o += F(",\"floor_w\":"); o += String(PK_FLOOR_W);
	o += F(",\"months\":[");
	int start = PkYearStart(ym);
	int y = start / 100, mo = start % 100;
	for (int k = 0; k < 12; k++) {							// the billing year, its first month first
		PkMonth* x = PkGet(y * 100 + mo, false);
		if (k) o += ',';
		o += '['; o += String(y * 100 + mo); o += ','; o += String(x ? x->w : -1); o += ']';
		if (++mo == 13) { mo = 1; y++; }
	}
	o += F("],\"year_start\":"); o += String(start);
	o += '}';
	server.sendHeader(F("Cache-Control"), F("no-store"));
	server.send(200, "application/json", o);
}

/* POST /peakset: adds or corrects one month (mo = month 1-12, y = year, kw = the month peak). */
static void PkSetMonth(void)
{
	String k = server.arg("kw");
	k.replace(',', '.');
	int y = server.arg("y").toInt(), mo = server.arg("mo").toInt();
	float kw = k.toFloat();
	if (y >= 2019 && y <= 2100 && mo >= 1 && mo <= 12 && kw >= 0 && kw <= 100) {
		PkMonth* x = PkGet(y * 100 + mo, true);
		if (x) {
			x->w = (int)lround(kw * 1000.0);
			x->at[0] = '\0';
			PkSave();
		}
	}
	if (server.hasArg("ajax")) { server.send(200, "text/plain", "Saved"); return; }
	server.sendHeader(F("Location"), F("/peak"));
	server.send(303, "text/plain", "");
}

/* POST /peakimport: d = "yyyymm=kW,yyyymm=kW,..." (the page reads the Fluvius CSV and sends this). Replaces those months. */
static void PkImport(void)
{
	String d = server.arg("d");
	int n = 0, p = 0;
	while (p < (int)d.length()) {
		int e = d.indexOf(',', p);
		if (e < 0) e = d.length();
		String it = d.substring(p, e);
		int q = it.indexOf('=');
		p = e + 1;
		if (q != 6) continue;
		int ym = it.substring(0, 6).toInt();
		float kw = it.substring(7).toFloat();
		if (ym / 100 < 2019 || ym / 100 > 2100 || ym % 100 < 1 || ym % 100 > 12 || kw < 0 || kw > 100) continue;
		PkMonth* x = PkGet(ym, true);
		if (!x) continue;
		x->w = (int)lround(kw * 1000.0);
		x->at[0] = '\0';
		n++;
	}
	if (n) PkSave();
	if (Debug(D_PEAK)) TELNET.printf("%d month(s) imported\r\n", n);
	server.send(200, "text/plain", String(n));
}

static const char PK_CSS[] PROGMEM = R"PKCSS(<style>
.pk{margin-top:18px}
.pk .pkw{display:flex;align-items:center;gap:18px;flex-wrap:wrap}
.pk svg.pkg{width:230px;max-width:100%;height:auto;flex:none;margin:0 auto}
.pk .pkg .tr{fill:none;stroke:var(--line);stroke-width:16}
.pk .pkg .fa{fill:none;stroke-width:16;opacity:.35}
.pk .pkg .fs{fill:none;stroke-width:16}
.pk .ok{stroke:var(--pick);color:var(--pick)}.pk .wa{stroke:var(--amb);color:var(--amb)}.pk .ov{stroke:var(--on);color:var(--on)}
.pk .pkg .tk{stroke:var(--mut);stroke-width:2}.pk .pkg .tp{stroke:var(--on);stroke-width:3}
.pk .pkg text{fill:var(--mut);font-size:11px;font-weight:600;stroke:none}
.pk .pkg .big{fill:var(--ink);font-size:30px;font-weight:800}.pk .pkg .unit{font-size:14px;font-weight:500}
.pk .pki{flex:1;min-width:220px}
.pk .pks{font-size:15px;font-weight:700;margin:0 0 8px;stroke:none}
.pk .l{color:var(--mut);font-size:12px}
.pk .pkm{display:flex;align-items:flex-end;gap:3px;height:60px;margin-top:14px;position:relative;border-bottom:1px solid var(--line)}
.pk .pkm i{flex:1;background:var(--mut);opacity:.45;border-radius:2px 2px 0 0;min-height:1px}
.pk .pkm i.cur{background:var(--amb);opacity:1}.pk .pkm i.no{background:none}
.pk .pkm .fl{position:absolute;left:0;right:0;border-top:1px dashed var(--mut);opacity:.7}
.pk .pkl{display:flex;gap:3px;font-size:10px;color:var(--mut);margin-top:3px}.pk .pkl span{flex:1;text-align:center}
.pk .pkn{font-size:12px;color:var(--mut);margin-top:10px}
</style>)PKCSS";

static const char PK_JS[] PROGMEM = R"PKJS(<script>
(function(){
var box=document.getElementById('pk'),MON=['Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'];
function f(v,d){return v.toLocaleString(undefined,{minimumFractionDigits:d,maximumFractionDigits:d})}
function kw(w){return w==null||w<0?'–':f(w/1000,2)}
function p2(n){return n<10?'0'+n:''+n}
function hm(s){var d=new Date(s*1000);return p2(d.getUTCHours())+':'+p2(d.getUTCMinutes())}
function draw(k){
if(!k.ok)return '<p class="l">Waiting for the P1 meter…'+(k.age_s>=0?' Last reading '+Math.round(k.age_s/60)+' min ago.':'')+'</p>';
var fl=k.floor_w,lim=Math.max(fl,k.month_w),pr=k.proj_w,av=k.avg_w,el=k.q_elapsed_s,rem=Math.max(0,900-el);
var st=pr>lim?'ov':pr>0.85*lim?'wa':'ok';
var top=Math.max(5000,lim*1.3,pr*1.1,av*1.1);top=Math.ceil(top/1000)*1000;
var cx=120,cy=118,R=92;
function pt(w,r){var a=Math.PI*(1-Math.min(Math.max(w/top,0),1));return [(cx+r*Math.cos(a)).toFixed(1),(cy-r*Math.sin(a)).toFixed(1)]}
function arc(w0,w1,c){if(w1<=w0)return '';var a=pt(w0,R),b=pt(w1,R);return '<path class="'+c+'" d="M'+a[0]+' '+a[1]+' A'+R+' '+R+' 0 0 1 '+b[0]+' '+b[1]+'"/>'}
function tick(w,c,lab){var a=pt(w,R-12),b=pt(w,R+12),t=pt(w,R+22);return '<line class="'+c+'" x1="'+a[0]+'" y1="'+a[1]+'" x2="'+b[0]+'" y2="'+b[1]+'"/>'+(lab?'<text x="'+t[0]+'" y="'+t[1]+'" text-anchor="middle">'+lab+'</text>':'')}
var g='<svg class="pkg" viewBox="0 -12 240 160" role="img" aria-label="Expected quarter hour '+kw(pr)+' kW, month peak '+kw(k.month_w)+' kW">'+
arc(0,top,'tr')+arc(0,Math.min(pr,top),'fa '+st)+arc(0,Math.min(av,top),'fs '+st)+
tick(fl,'tk',f(fl/1000,1))+(k.month_w>fl?tick(k.month_w,'tp','peak'):'')+
'<text x="'+(cx-R)+'" y="'+(cy+16)+'" text-anchor="middle">0</text><text x="'+(cx+R)+'" y="'+(cy+16)+'" text-anchor="middle">'+(top/1000)+'</text>'+
'<text class="big" x="'+cx+'" y="'+(cy-14)+'" text-anchor="middle">'+kw(pr)+'<tspan class="unit"> kW</tspan></text>'+
'<text x="'+cx+'" y="'+(cy+6)+'" text-anchor="middle">'+hm(k.q_start)+' – '+hm(k.q_start+900)+' · '+Math.floor(rem/60)+':'+p2(rem%60)+' left</text></svg>';
var qwh=av*0.25,ex=rem>0?(lim*900-qwh*3600)/rem:0,vt=1+(k.vat||0)/100,msg;
if(pr>lim){var dw=pr-lim;msg='New month peak coming: +'+kw(dw)+' kW'+(k.rate>0?' (about € '+f(dw/1000*k.rate*vt/12,2)+' extra)':'')+'. Switch something off.'}
else if(rem>0&&ex>0){var lw=Math.max(0,lim*0.25-qwh);msg='No new peak if you take less than '+f(lw/1000,2)+' kWh from the grid until '+hm(k.q_start+900)+(ex<20000?' (on average '+kw(ex)+' kW)':'')}
else msg=k.month_w>fl?'Under the month peak':'Under the 2.5 kW minimum';
var mAt=k.month_at?k.month_at.slice(8,10)+'/'+k.month_at.slice(5,7)+' '+k.month_at.slice(11,16):'';
function row(a,b,c){return '<div class="kv"><span>'+a+(c?' <span class="l">'+c+'</span>':'')+'</span><b>'+b+'</b></div>'}
var t=row('From the grid now',kw(k.now_w)+' kW')+row('This quarter so far',kw(av)+' kW',k.avg_src=='clock'?'(own count)':'')+
row(MON[k.month%100-1]+' peak',kw(k.month_w)+' kW',mAt)+
row('12-month average',kw(k.avg12_w)+' kW',k.avg12_n<12?'('+k.avg12_n+' months)':'')+
(k.bill_n?row('Billing year since '+MON[k.year_start%100-1]+' (peak, '+k.bill_n+(k.bill_n==1?' month)':' months)'),kw(k.bill_w)+' kW'+(k.rate>0?'  € '+Math.round(Math.max(k.bill_w,fl)/1000*k.rate*vt):'')):'');
var mx=Math.max(fl*1.2,1),b='',lb='';
k.months.forEach(function(m){if(m[1]>mx)mx=m[1]});
k.months.forEach(function(m,i){var cur=m[0]===k.month;
b+='<i class="'+(m[1]<0?'no':cur?'cur':'')+'" style="height:'+(m[1]<0?0:Math.max(2,100*m[1]/mx)).toFixed(1)+'%" title="'+MON[m[0]%100-1]+' '+(m[0]/100|0)+': '+kw(m[1])+' kW"></i>';
lb+='<span>'+MON[m[0]%100-1].charAt(0)+'</span>'});
b+='<div class="fl" style="bottom:'+(100*fl/mx).toFixed(1)+'%" title="2.5 kW minimum"></div>';
var note='';
if(k.rate>0&&k.bill_n)note='Billing peak: the monthly peaks of the billing year, which starts in '+MON[k.year_start%100-1]+', weighted by their days; € '+f(k.rate,2)+'/kW/year'+(k.vat?' + '+f(k.vat,0)+'% VAT':'')+'.';
if(k.avg_src=='clock')note='The meter does not report its quarter average, so the clock counts it itself (one reading a minute). '+note;
if(note)note='<div class="pkn">'+note+'</div>';
return '<div class="pkw">'+g+'<div class="pki"><div class="pks '+st+'">'+msg+'</div>'+t+'</div></div><div class="pkm">'+b+'</div><div class="pkl">'+lb+'</div>'+note}
function poll(){fetch('/peakdata',{cache:'no-store'}).then(function(r){return r.json()}).then(function(k){box.innerHTML=draw(k)}).catch(function(){})}
poll();setInterval(poll,10000);
})();
</script>)PKJS";

static void SendPeakPage(void)
{
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "Month peak", "<a class=\"ghost\" href=\"/\">Back</a>", true);
	webString += FPSTR(PK_CSS);
	webString += F("<div class=\"panel pk\"><div id=\"pk\"><p class=\"l\">Loading\xE2\x80\xA6</p></div></div>");
	webString += FPSTR(PK_JS);
	UiPageEnd();
}

/* Call once in setup(), after History's HistBegin() (it mounts LittleFS) and before server.begin(). */
static void PeakBegin(void)
{
	PkLoad();
	pkLoaded = true;
	server.on("/peak", HTTP_GET, SendPeakPage);
	server.on("/peakdata", HTTP_GET, PkSendData);
	server.on("/peakset", HTTP_POST, PkSetMonth);
	server.on("/peakimport", HTTP_POST, PkImport);
}

#endif
