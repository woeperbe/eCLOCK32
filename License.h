/*
 * License.h
 * A license key activates the P1 meter code of one clock.
 * The key belongs to the clock ID (the host name, for example eCLOCK32_0DAFF8): the first 8 bytes of
 * HMAC-SHA256(LICENSE_SECRET, "eClock32-P1:" + clock ID), shown as XXXX-XXXX-XXXX-XXXX.
 * make_license.py makes the same key from the same secret. Keep the secret and that script private.
 * Note: the secret sits in the firmware, so this keeps honest users honest; it is not copy protection against
 * someone who takes the firmware apart.
 */
#ifndef LICENSE_H
#define LICENSE_H

#include <mbedtls/md.h>

#define LICENSE_SECRET	"CHANGE-THIS-SECRET"		/* put your own secret here; the same one goes into your license script */

static void LicenseKeyFor(const char* id, char* out)	// out: at least 20 bytes
{
	unsigned char h[32];
	String msg = String("eClock32-P1:") + id;
	mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const unsigned char*)LICENSE_SECRET, strlen(LICENSE_SECRET),
		(const unsigned char*)msg.c_str(), msg.length(), h);
	static const char hx[] = "0123456789ABCDEF";
	int p = 0;
	for (int i = 0; i < 8; i++) {
		out[p++] = hx[h[i] >> 4];
		out[p++] = hx[h[i] & 15];
		if ((i & 1) && i < 7) out[p++] = '-';
	}
	out[p] = '\0';
}

/* true when the key in the settings is the right one for this clock (dashes and spaces do not matter) */
static bool LicenseP1Valid(void)
{
	char want[20], a[17], b[17];
	int na = 0, nb = 0;
	LicenseKeyFor(Hostname, want);
	for (const char* c = want; *c && na < 16; c++) if (*c != '-') a[na++] = *c;
	for (const char* c = EEP.license; *c && nb < 16; c++) {
		if (*c == '-' || *c == ' ') continue;
		b[nb++] = (*c >= 'a' && *c <= 'z') ? (*c - 32) : *c;
	}
	a[na] = '\0'; b[nb] = '\0';
	return nb == 16 && na == 16 && strcmp(a, b) == 0;
}

#endif
