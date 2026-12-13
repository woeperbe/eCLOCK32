/*
 * FsBackup.h
 * Export and import everything stored in LittleFS, through the web server.
 * Made to keep the LittleFS files when the partition table is changed (LittleFS is formatted then).
 *
 *   /fs          list of all files with their size, how full LittleFS is, export link and import form
 *   /fs/export   downloads every file (subfolders included, binary files too) as one .lfsx file
 *   /fs/import   (POST, file upload) writes the files from an .lfsx file back, then restarts the device
 *
 * Use:
 *   #include "FsBackup.h"                 after the line that creates the WebServer
 *   FsBackupBegin(server);                 in setup(), after LittleFS.begin() and before server.begin()
 *   FsBackupBegin(server, HistSave);       optional: a function that is called before an export,
 *                                          for example to save the chart history that is still in RAM
 *
 * Look and feel: by default the pages are plain, stand-alone HTML. Define FSB_UITHEME before the #include to build
 * them with the sketch's own UiTheme functions instead (UiPageStart, UiTopBar, UiGroup, UiKV, UiAction, UiPageEnd,
 * SendResultPage, webString, SEsc, SFlush, EEP.description), as in eSensorDual32: then include it after InfoPages.h.
 *
 * The .lfsx file:  "LFSX1\n", then per file "F <size> <path>\n" + <size> bytes + "\n", and "E\n" at the end.
 * Existing files with the same name are overwritten on import, other files are left alone.
 * After an import the device restarts at once, so the sketch reads the restored files and does not
 * overwrite them with what it still had in RAM.
 */
#ifndef FSBACKUP_H
#define FSBACKUP_H

#include <LittleFS.h>
#include <WebServer.h>

#define FSB_MAGIC		"LFSX1"
#define FSB_BLOCK		4096					// LittleFS block size on the ESP32

static WebServer*	fsbWeb = nullptr;
static void			(*fsbBeforeExport)(void) = nullptr;
static uint8_t		fsbBuf[1024];				// static: not on the task stack

/* Import state: the upload arrives in pieces of about 1.4 KB, a file or a header line can be split over two pieces. */
static struct {
	uint8_t		st;							// 0 header line, 1 file data, 2 newline after the data, 3 done, 4 error
	char		line[300];
	uint16_t	ll;
	File		f;
	uint32_t	left;
	uint16_t	files;
	uint32_t	bytes;
	bool		magic;
	char		err[96];
} fsbIn;

/* Text for HTML: escapes & < > " */
static String FsbEsc(const String& s)
{
	String o;
	o.reserve(s.length() + 8);
	for (size_t i = 0; i < s.length(); i++) {
		char c = s[i];
		if (c == '&') o += F("&amp;");
		else if (c == '<') o += F("&lt;");
		else if (c == '>') o += F("&gt;");
		else if (c == '"') o += F("&quot;");
		else o += c;
	}
	return o;
}

/******************************************************************************************************
** LIST ***********************************************************************************************
*/
/* Adds one table row per file to o, and counts files, bytes, folders and the 4 KB blocks they need. */
static void FsbList(const char* dir, String& o, uint32_t& files, uint32_t& bytes, uint32_t& dirs, uint32_t& blocks, bool kv = false)
{
	File d = LittleFS.open(dir);
	if (!d || !d.isDirectory()) return;
	dirs++;
	for (File f = d.openNextFile(); f; f = d.openNextFile()) {
		String p = f.path();
		if (f.isDirectory()) {
			f.close();
			FsbList(p.c_str(), o, files, bytes, dirs, blocks, kv);
			continue;
		}
		uint32_t sz = f.size();
		files++;
		bytes += sz;
		blocks += (sz + FSB_BLOCK - 1) / FSB_BLOCK ? (sz + FSB_BLOCK - 1) / FSB_BLOCK : 1;
		if (kv) {									// rows in the UiTheme style
			o += F("<div class=\"kv\"><span>");
			o += FsbEsc(p);
			o += F("</span><b>");
			o += sz;
			o += F(" bytes</b></div>");
		}
		else {
			o += F("<tr><td>");
			o += FsbEsc(p);
			o += F("</td><td class=r>");
			o += sz;
			o += F("</td></tr>");
		}
		f.close();
	}
	d.close();
}

#ifdef FSB_UITHEME
/* The list page in the sketch's own look (UiTheme). */
static void FsbPage(void)
{
	String rows;
	uint32_t files = 0, bytes = 0, dirs = 0, blocks = 0;
	char b[96];

	FsbList("/", rows, files, bytes, dirs, blocks, true);
	blocks += 2 * dirs;								// every folder (the root too) keeps two metadata blocks
	UiPageStart(EEP.description, 0);
	UiTopBar(EEP.description, "LittleFS files", "<a class=\"ghost\" href=\"/maintenance\">Back</a>", true);
	UiGroup("Storage");
	snprintf(b, sizeof(b), "%lu %s, %lu bytes", (unsigned long)files, files == 1 ? "file" : "files", (unsigned long)bytes);
	UiKV("In LittleFS", b);
	snprintf(b, sizeof(b), "%lu of %lu bytes", (unsigned long)LittleFS.usedBytes(), (unsigned long)LittleFS.totalBytes());
	UiKV("Used", b);
	snprintf(b, sizeof(b), "at most %lu of the 32 in Minimal SPIFFS", (unsigned long)blocks);
	UiKV("4 KB blocks needed", b);
	UiGroup("Files");
	if (files) webString += rows;
	else webString += F("<p class=\"lead\" style=\"margin-top:12px\">No files.</p>");
	SFlush();
	UiGroup("Export");
	UiAction("Download export", "Every file in one .lfsx file. Keep it until an import is done.", "/fs/export");
	UiGroup("Import");
	webString += F("<div class=\"panel\" style=\"margin-top:0;border-top:0\"><p>Choose an .lfsx file made with Download export. "
		"Files with the same name are replaced, then the clock restarts and reads them.</p>"
		"<form method=\"post\" action=\"/fs/import\" enctype=\"multipart/form-data\">"
		"<input type=\"file\" name=\"f\" accept=\".lfsx\" aria-label=\"Export file\" required>"
		"<input type=\"submit\" value=\"Upload and import\" class=\"btn pri\"></form></div>");
	UiPageEnd();
}
#else
static void FsbPage(void)
{
	String o;
	uint32_t files = 0, bytes = 0, dirs = 0, blocks = 0;

	o.reserve(3000);
	o = F("<!doctype html><html lang=en><head><meta charset=utf-8><meta name=viewport content=\"width=device-width,initial-scale=1\">"
		"<meta name=color-scheme content=\"light dark\"><title>LittleFS files</title><style>"
		"body{font:16px/1.45 system-ui,sans-serif;max-width:680px;margin:0 auto;padding:20px}"
		"table{border-collapse:collapse;width:100%;margin:12px 0}td{padding:6px 12px 6px 0;border-bottom:1px solid #8884;overflow-wrap:anywhere}"
		"td.r{text-align:right;font-variant-numeric:tabular-nums;white-space:nowrap}.m{opacity:.7;font-size:14px}"
		"a.b,input[type=submit]{display:inline-block;font:inherit;font-weight:600;padding:8px 14px;border-radius:6px;border:1px solid #888;"
		"background:none;color:inherit;text-decoration:none;cursor:pointer}form{margin-top:10px;display:flex;gap:10px;flex-wrap:wrap}"
		"</style></head><body><h2>LittleFS files</h2>");
	String rows;
	FsbList("/", rows, files, bytes, dirs, blocks);
	blocks += 2 * dirs;								// every folder (the root too) keeps two metadata blocks
	o += F("<p class=m>");
	o += files;
	o += (files == 1) ? F(" file, ") : F(" files, ");
	o += bytes;
	o += F(" bytes. LittleFS: ");
	o += (uint32_t)LittleFS.usedBytes();
	o += F(" of ");
	o += (uint32_t)LittleFS.totalBytes();
	o += F(" bytes used.<br>These files need at most ");
	o += blocks;
	o += F(" blocks of 4 KB. The Minimal SPIFFS layout has 32 blocks (128 KB), so keep this well under 32.</p>");
	if (files) {
		o += F("<table>");
		o += rows;
		o += F("</table>");
	}
	else o += F("<p>No files.</p>");
	o += F("<h3>Export</h3><p class=m>Downloads every file as one .lfsx file. Keep it until the import is done.</p>"
		"<a class=b href=\"/fs/export\">Download export</a>"
		"<h3>Import</h3><p class=m>Writes the files from an .lfsx export back. Files with the same name are replaced. "
		"The device restarts afterwards.</p>"
		"<form method=post action=\"/fs/import\" enctype=\"multipart/form-data\">"
		"<input type=file name=f accept=\".lfsx\" required><input type=submit value=\"Upload and import\"></form>"
		"<p class=m><a href=\"/\">Back</a></p></body></html>");
	fsbWeb->send(200, "text/html", o);
}
#endif

/******************************************************************************************************
** EXPORT *********************************************************************************************
*/
static void FsbSendDir(const char* dir)
{
	File d = LittleFS.open(dir);
	if (!d || !d.isDirectory()) return;
	for (File f = d.openNextFile(); f; f = d.openNextFile()) {
		String p = f.path();
		if (f.isDirectory()) {
			f.close();
			FsbSendDir(p.c_str());
			continue;
		}
		char h[320];
		int n = snprintf(h, sizeof(h), "F %lu %s\n", (unsigned long)f.size(), p.c_str());
		fsbWeb->sendContent(h, n);
		size_t r;
		while ((r = f.read(fsbBuf, sizeof(fsbBuf))) > 0) fsbWeb->sendContent((const char*)fsbBuf, r);
		fsbWeb->sendContent("\n", 1);
		f.close();
	}
	d.close();
}

static void FsbExport(void)
{
	char cd[96];

	if (fsbBeforeExport) fsbBeforeExport();			// for example HistSave(), so the export has the latest data
	snprintf(cd, sizeof(cd), "attachment; filename=littlefs-%s.lfsx", WiFi.getHostname());
	fsbWeb->sendHeader("Content-Disposition", cd);
	fsbWeb->setContentLength(CONTENT_LENGTH_UNKNOWN);
	fsbWeb->send(200, "application/octet-stream", "");
	fsbWeb->sendContent(FSB_MAGIC "\n");
	FsbSendDir("/");
	fsbWeb->sendContent("E\n");
	fsbWeb->sendContent("");
}

/******************************************************************************************************
** IMPORT *********************************************************************************************
*/
static void FsbFail(const char* m)
{
	if (fsbIn.f) fsbIn.f.close();
	if (fsbIn.st != 4) strlcpy(fsbIn.err, m, sizeof(fsbIn.err));		// keep the first error
	fsbIn.st = 4;
}

/* Creates the folders of a path such as /a/b/file.bin */
static void FsbMkdirs(const char* path)
{
	char p[300];
	strlcpy(p, path, sizeof(p));
	for (char* s = p + 1; *s; s++) {
		if (*s != '/') continue;
		*s = 0;
		if (!LittleFS.exists(p)) LittleFS.mkdir(p);
		*s = '/';
	}
}

/* One complete header line. */
static void FsbLine(void)
{
	char* line = fsbIn.line;
	line[fsbIn.ll] = 0;
	fsbIn.ll = 0;
	if (!fsbIn.magic) {
		if (strcmp(line, FSB_MAGIC) != 0) FsbFail("This is not a LittleFS export file.");
		else fsbIn.magic = true;
		return;
	}
	if (line[0] == 'E' && line[1] == 0) {
		fsbIn.st = 3;
		return;
	}
	unsigned long sz = 0;
	int off = 0;
	if (sscanf(line, "F %lu %n", &sz, &off) < 1 || off == 0 || line[off] != '/') {
		FsbFail("The export file is damaged.");
		return;
	}
	const char* path = line + off;
	uint32_t freeb = LittleFS.totalBytes() - LittleFS.usedBytes();
	if (LittleFS.exists(path)) {
		File old = LittleFS.open(path, "r");
		if (old) {
			freeb += old.size();						// that space comes free when the file is replaced
			old.close();
		}
	}
	if (sz + FSB_BLOCK > freeb) {
		snprintf(fsbIn.err, sizeof(fsbIn.err), "Not enough space in LittleFS for %s (%lu bytes).", path, sz);
		fsbIn.st = 4;
		return;
	}
	FsbMkdirs(path);
	fsbIn.f = LittleFS.open(path, "w");
	if (!fsbIn.f) {
		snprintf(fsbIn.err, sizeof(fsbIn.err), "Cannot create %s.", path);
		fsbIn.st = 4;
		return;
	}
	fsbIn.left = sz;
	if (sz == 0) {
		fsbIn.f.close();
		fsbIn.files++;
		fsbIn.st = 2;
	}
	else fsbIn.st = 1;
}

/* Feeds one piece of the upload. */
static void FsbFeed(const uint8_t* b, size_t n)
{
	size_t i = 0;
	while (i < n && fsbIn.st < 3) {
		if (fsbIn.st == 0) {
			char c = (char)b[i++];
			if (c == '\n') FsbLine();
			else if (c != '\r') {
				if (fsbIn.ll < sizeof(fsbIn.line) - 1) fsbIn.line[fsbIn.ll++] = c;
				else FsbFail("The export file is damaged (line too long).");
			}
		}
		else if (fsbIn.st == 1) {
			size_t k = n - i;
			if (k > fsbIn.left) k = fsbIn.left;
			if (fsbIn.f.write(b + i, k) != k) {
				FsbFail("Writing failed (LittleFS full?).");
				return;
			}
			i += k;
			fsbIn.left -= k;
			fsbIn.bytes += k;
			if (fsbIn.left == 0) {
				fsbIn.f.close();
				fsbIn.files++;
				fsbIn.st = 2;
			}
		}
		else if (fsbIn.st == 2) {
			if (b[i++] != '\n') FsbFail("The export file is damaged.");
			else fsbIn.st = 0;
		}
	}
}

static void FsbUpload(void)
{
	HTTPUpload& up = fsbWeb->upload();
	if (up.status == UPLOAD_FILE_START) {
		if (fsbIn.f) fsbIn.f.close();
		fsbIn.st = 0;
		fsbIn.ll = 0;
		fsbIn.files = 0;
		fsbIn.bytes = 0;
		fsbIn.magic = false;
		fsbIn.err[0] = 0;
	}
	else if (up.status == UPLOAD_FILE_WRITE) FsbFeed(up.buf, up.currentSize);
	else if (up.status == UPLOAD_FILE_END) {
		if (fsbIn.st != 3 && fsbIn.st != 4) FsbFail(fsbIn.magic ? "The export file ends too early." : "This is not a LittleFS export file.");
	}
	else if (up.status == UPLOAD_FILE_ABORTED) FsbFail("The upload was interrupted.");
}

#ifdef FSB_UITHEME
static void FsbImportDone(void)
{
	bool ok = (fsbIn.st == 3);
	char d[200];
	if (ok)
		snprintf(d, sizeof(d), "%u %s, %lu bytes written. The clock restarts now and is back in about 15 seconds.",
			fsbIn.files, fsbIn.files == 1 ? "file" : "files", (unsigned long)fsbIn.bytes);
	else
		snprintf(d, sizeof(d), "%s %u %s written before the problem stay. You can import again.",
			fsbIn.err, fsbIn.files, fsbIn.files == 1 ? "file" : "files");
	SendResultPage("LittleFS files", ok ? "Import done" : "Import did not work", SEsc(d).c_str(), ok, "/maintenance");
	if (ok) {
		delay(500);									// let the reply go out
		ESP.restart();								// so the sketch reads the restored files, not what it had in RAM
	}
}
#else
static void FsbImportDone(void)
{
	bool ok = (fsbIn.st == 3);
	String o;
	o.reserve(700);
	o = F("<!doctype html><html lang=en><head><meta charset=utf-8><meta name=viewport content=\"width=device-width,initial-scale=1\">"
		"<meta name=color-scheme content=\"light dark\"><title>Import</title>");
	if (ok) o += F("<meta http-equiv=refresh content=\"20;url=/fs\">");
	o += F("<style>body{font:16px/1.45 system-ui,sans-serif;max-width:680px;margin:0 auto;padding:20px}</style></head><body><h2>");
	o += ok ? F("Import done") : F("Import did not work");
	o += F("</h2><p>");
	o += fsbIn.files;
	o += (fsbIn.files == 1) ? F(" file, ") : F(" files, ");
	o += fsbIn.bytes;
	o += F(" bytes written.</p>");
	if (ok) o += F("<p>The device restarts now. This page opens the file list again in 20 seconds.</p>");
	else {
		o += F("<p>");
		o += FsbEsc(String(fsbIn.err));
		o += F("</p><p>Files written before the problem stay. You can import again.</p><p><a href=\"/fs\">Back to the file list</a></p>");
	}
	o += F("</body></html>");
	fsbWeb->send(ok ? 200 : 400, "text/html", o);
	if (ok) {
		delay(500);									// let the reply go out
		ESP.restart();								// so the sketch reads the restored files, not what it had in RAM
	}
}
#endif

/******************************************************************************************************
** START **********************************************************************************************
*/
static void FsBackupBegin(WebServer& web, void (*beforeExport)(void) = nullptr)
{
	fsbWeb = &web;
	fsbBeforeExport = beforeExport;
	if (!LittleFS.begin(false)) {					// already mounted by the sketch: returns true; never formats here
		web.on("/fs", HTTP_GET, []() { fsbWeb->send(503, "text/plain", "LittleFS is not mounted."); });
		return;
	}
	web.on("/fs", HTTP_GET, FsbPage);
	web.on("/fs/export", HTTP_GET, FsbExport);
	web.on("/fs/import", HTTP_POST, FsbImportDone, FsbUpload);
}

#endif
