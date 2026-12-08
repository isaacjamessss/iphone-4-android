// SPDX-License-Identifier: GPL-2.0-only
/*
 * t4yaftl -- the n72-linux VSVFL + YAFTL core (nand/n72-ref, GPL-2.0) on the
 * iPhone 4 (A4, iOS 6), READ-ONLY, from Android/Linux userspace over the probe
 * kernel's debugfs t4nand/raw (physical pages, default NAND AES applied by the
 * kernel).  Partition logic as on the 4S (SlateOS sftl_lwvm.c / lwvm.py):
 * LwVM at logical byte 0, partitions through the chunk map, and the encrypted
 * Data partition (attr bit 48: EMF key, IV = logical page) is never decoded --
 * Linux gets its own unencrypted partition instead.
 *
 *   t4yaftl info                    VFL contexts, geometry
 *   t4yaftl vcheck [N]              our VFL vs the kernel's (debugfs vpage), N pages
 *   t4yaftl open [-r]               YAFTL open (-r: rebuild by scan if no clean ctx)
 *   t4yaftl read LPN COUNT FILE     logical pages (8 KiB) to FILE
 *   t4yaftl lwvm                    LwVM table + each partition's HFS header
 *   t4yaftl verify DIR              compare with iOS dumps (ref-ios/)
 *   t4yaftl pread PART OFF LEN FILE partition-relative bytes (unencrypted only)
 *
 * Nothing is ever written: nand_ops has no write_page / erase_block, and the
 * probe kernel cannot program or erase anyway.  Run in the FOREGROUND over adb.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "n72-yaftl-core.h"
#include "aes.h"

#define DBG "/sys/kernel/debug/t4nand/"
#define PAGE 8192
#define AES_PARAM_DEFAULT "/sys/module/blk_dev_apple/parameters/apple_flash_aes"

/* kernel errnos the probe returns */
#define K_ENOENT 2
#define K_EUCLEAN 117

static struct nand_geom geom = {
	.page_size = PAGE, .pages_per_block = 128, .ce_blocks = 4152, .chip_enables = 2,
};
static uint32_t first_block = 16;	/* blocks 0-15: boot area (IMG2), as openiBoot's A4 */
static unsigned long n_reads, n_blank, n_ecc_fixed, n_err, n_unstable;
static int verify_reads;
static int kernel_aes;	/* T4_KERNEL_AES=1: old behaviour (kernel key 2 on every page) */
static int verbose;
static unsigned delay_us;

/* ---- debugfs backend ---------------------------------------------------- */

static void set_aes(int on)
{
	const char *p = getenv("AES_PARAM");
	FILE *f;

	if (!p)
		p = AES_PARAM_DEFAULT;
	if (!*p || !(f = fopen(p, "w")))
		return;
	fputs(on ? "1\n" : "0\n", f);
	fclose(f);
}

static void set_aes_on(void)
{
	const char *p = getenv("AES_PARAM");
	FILE *f;

	if (!p)
		p = AES_PARAM_DEFAULT;
	if (!*p)
		return;
	f = fopen(p, "w");
	if (!f) {
		fprintf(stderr, "warning: cannot set %s (%s)\n", p, strerror(errno));
		return;
	}
	fputs(kernel_aes ? "1\n" : "0\n", f);
	fclose(f);
}

/* One debugfs page file: select with pwrite, read with pread at 0. */
struct dbgf { const char *name; int fw, fr; };
static struct dbgf f_raw = { "raw", -1, -1 }, f_vpage = { "vpage", -1, -1 };

static int dbg_page(struct dbgf *f, const char *sel, uint8_t *data, uint8_t meta[NAND_META_BYTES])
{
	static uint8_t buf[4 + PAGE + 256];
	char path[96];
	int32_t ret;
	int n;

	if (f->fw < 0) {
		snprintf(path, sizeof path, DBG "%s", f->name);
		f->fw = open(path, O_WRONLY);
		f->fr = open(path, O_RDONLY);
		if (f->fw < 0 || f->fr < 0) {
			perror(path);
			fprintf(stderr, "probe kernel? mount -t debugfs none /sys/kernel/debug; "
				"echo 1 > " DBG "start; echo 1 > " DBG "rescan\n");
			exit(1);
		}
	}
	n = strlen(sel);
	if (pwrite(f->fw, sel, n, 0) != n) {
		perror("select");
		exit(1);
	}
	n = pread(f->fr, buf, sizeof buf, 0);
	if (n < 4 + PAGE + NAND_META_BYTES) {
		fprintf(stderr, "%s: read %d bytes (%s)\n", f->name, n, n < 0 ? strerror(errno) : "short");
		exit(1);
	}
	memcpy(&ret, buf, 4);
	if (data)
		memcpy(data, buf + 4, PAGE);
	if (meta)
		memcpy(meta, buf + 4 + PAGE, NAND_META_BYTES);
	return ret;
}

/*
 * Metadata whitening.  The flash stores the 12 metadata bytes XORed with
 * table[(j + page) % 256] for words j = 0..2 (openiBoot h2fmi.c; page = the
 * physical page on its CE).  The probe kernel (iDroid h2fmi.c before
 * 2026-12-06) instead XORs word 0 with table[page..page+3] -- wrong.
 * T4_WHITEN = kbug (default: undo the kernel's XOR, then do the right one),
 * ok (kernel fixed: nothing to do), raw (kernel left it whitened: do it).
 */
static uint32_t wtab[256];
static int whiten_mode = 1;	/* 0 kbug, 1 ok (kernel fixed 2026-12-06), 2 raw */

static void wtab_init(void)
{
	uint32_t val = 0x50F4546A;
	int i, j;

	for (i = 0; i < 256; i++) {
		val = 0x19660D * val + 0x3C6EF35F;
		for (j = 1; j < 763; j++)
			val = 0x19660D * val + 0x3C6EF35F;
		wtab[i] = val;
	}
}

static void unwhiten(uint32_t page, uint8_t meta[NAND_META_BYTES])
{
	uint32_t w[3];
	int j;

	if (whiten_mode == 1)
		return;
	memcpy(w, meta, 12);
	if (whiten_mode == 0)
		for (j = 0; j < 4; j++)
			w[0] ^= wtab[(j + page) % 256];
	for (j = 0; j < 3; j++)
		w[j] ^= wtab[(j + page) % 256];
	memcpy(meta, w, 10);		/* bytes 10-11: the kernel sets 0xff */
}

/*
 * NAND AES, all of it in userspace (2026-12-06): the kernel reads/writes raw
 * (apple_flash_aes=0).  USER pages (meta type 0x10): key 1, IV = LFSR(logical
 * page).  Every other page (VFL ctx 0x80, FTL ctx 0x20, BTOC 0x08, index
 * 0x04): key 2, IV = LFSR(physical page on its CE).  LFSR poly 0x80000061,
 * IV words little-endian, one CBC chain per 8 KiB page.  (iDroid's kernel used
 * 0x80000001: the first 16 bytes of odd pages -- every BTOC -- came out wrong.)
 */
static const uint32_t nand_key1[4] = { 0x95AE5DF6, 0x426C900E, 0x58CC54B2, 0xCEEE78FC };
static const uint32_t nand_key2[4] = { 0xAB42A792, 0xBF69C908, 0x12946C00, 0xA579CCD3 };
static struct aes128 aes_k1, aes_k2;
static int aes_up;

static void nand_iv(uint32_t v, uint8_t iv[16])
{
	uint32_t w[4];
	int i;

	for (i = 0; i < 4; i++) {
		v = (v & 1) ? (v >> 1) ^ 0x80000061 : v >> 1;
		w[i] = v;
	}
	memcpy(iv, w, 16);
}

static int page_is_user(const uint8_t meta[NAND_META_BYTES])
{
	return (meta[9] & (0x10 | 0x80 | 0x20 | 0x08 | 0x04)) == 0x10;
}

/* encrypt (enc=1) or decrypt one page by its metadata */
static void nand_crypt(uint32_t page, const uint8_t meta[NAND_META_BYTES], uint8_t *data, int enc)
{
	const struct aes128 *k;
	uint8_t iv[16];

	if (!aes_up) {
		aes128_init(&aes_k1, (const uint8_t *)nand_key1);
		aes128_init(&aes_k2, (const uint8_t *)nand_key2);
		aes_up = 1;
	}
	if (page_is_user(meta)) {
		uint32_t lpn;

		memcpy(&lpn, meta, 4);
		nand_iv(lpn, iv);
		k = &aes_k1;
	} else {
		nand_iv(page, iv);
		k = &aes_k2;
	}
	if (enc)
		aes128_cbc_encrypt(k, iv, data, PAGE);
	else
		aes128_cbc_decrypt(k, iv, data, PAGE);
}

static int to_nand(int32_t kret)
{
	if (kret == 0)
		return NAND_OK;
	if (kret == -K_EUCLEAN) {		/* corrected; the data is good */
		n_ecc_fixed++;
		return NAND_OK;
	}
	if (kret == -K_ENOENT) {
		n_blank++;
		return NAND_BLANK;
	}
	n_err++;
	return NAND_EIO;
}

static int raw_read_page(void *ctx, uint32_t ce, uint32_t page, void *data, uint8_t meta[NAND_META_BYTES])
{
	char sel[32];
	int r;

	snprintf(sel, sizeof sel, "%u %u", ce, page);
	if (delay_us)
		usleep(delay_us);
	r = to_nand(dbg_page(&f_raw, sel, data, meta));
	if (r == NAND_OK)
		unwhiten(page, meta);
	if (verify_reads) {
		/* read again until two reads in a row agree (DMA/cache diagnostics) */
		static uint8_t d2[PAGE];
		uint8_t m2[NAND_META_BYTES];
		int k, r2;

		for (k = 0; k < 5; k++) {
			r2 = to_nand(dbg_page(&f_raw, sel, d2, m2));
			if (r2 == NAND_OK)
				unwhiten(page, m2);
			if (r2 == r && (r != NAND_OK || (!memcmp(d2, data, PAGE) && !memcmp(m2, meta, NAND_META_BYTES))))
				break;
			n_unstable++;
			fprintf(stderr, "UNSTABLE read ce %u page %u (try %d: %d vs %d)\n", ce, page, k, r, r2);
			memcpy(data, d2, PAGE);
			memcpy(meta, m2, NAND_META_BYTES);
			r = r2;
		}
	}
	if (r == NAND_BLANK)
		memset(meta, 0xff, NAND_META_BYTES);
	if (++n_reads % 2000 == 0) {
		fprintf(stderr, "[%lu reads: %lu blank %lu ecc-fixed %lu err]\n", n_reads, n_blank,
			n_ecc_fixed, n_err);
	}
	if (r == NAND_OK && !kernel_aes)
		nand_crypt(page, meta, data, 0);
	if (getenv("T4_DUMP_PAGE") && page == strtoul(getenv("T4_DUMP_PAGE"), 0, 0)) {
		FILE *f = fopen("dump-page.bin", "wb");
		if (f) { fwrite(data, PAGE, 1, f); fwrite(meta, NAND_META_BYTES, 1, f); fclose(f); }
	}
	if (verbose > 1) {
		const uint8_t *d = data;
		fprintf(stderr, "raw ce %u page %u -> %d  %02x%02x%02x%02x %02x%02x%02x%02x  meta %02x%02x%02x%02x..%02x%02x\n",
			ce, page, r, d[0], d[1], d[2], d[3], d[0x7f8], d[0x7f9], d[0x7fa], d[0x7fb],
			meta[0], meta[1], meta[2], meta[3], meta[8], meta[9]);
	}
	return r;
}

static void *h_alloc(size_t n) { return calloc(1, n); }
static void h_free(void *p) { free(p); }
static void h_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vfprintf(stdout, fmt, ap);
	va_end(ap);
	fflush(stdout);
}

/* ---- writes (T4_WRITE=1 only) ----------------------------------------- */
static int write_enabled;
static unsigned long n_writes, n_erases;

static int dbg_put(const char *name, const char *text)
{
	FILE *f = fopen(name, "w");

	if (!f)
		return -1;
	fputs(text, f);
	return fclose(f) ? -1 : 0;
}

static int allow_block(uint32_t ce, uint32_t block)
{
	char t[32];

	/* never the boot area (0-15) or the VFL context blocks (18-21) */
	if (block < 32) {
		fprintf(stderr, "REFUSED: CE%u block %u is below 32\n", ce, block);
		return -1;
	}
	snprintf(t, sizeof t, "%u %u\n", ce, block);
	return dbg_put(DBG "allow", t);
}

static int raw_write_page(void *ctx, uint32_t ce, uint32_t page, const void *data,
			  const uint8_t meta[NAND_META_BYTES])
{
	static uint8_t rec[8 + PAGE + NAND_META_BYTES];
	int fd, n;

	if (!write_enabled || allow_block(ce, page / geom.pages_per_block))
		return -1;
	memcpy(rec, &ce, 4);
	memcpy(rec + 4, &page, 4);
	memcpy(rec + 8, data, PAGE);
	memcpy(rec + 8 + PAGE, meta, NAND_META_BYTES);
	if (!kernel_aes)
		nand_crypt(page, meta, rec + 8, 1);
	fd = open(DBG "wraw", O_WRONLY);
	n = fd < 0 ? -1 : (int)write(fd, rec, sizeof rec);
	if (fd >= 0)
		close(fd);
	n_writes++;
	printf("  wrote CE%u page %u (block %u) type %#x lpn %u: %s\n", ce, page, page / geom.pages_per_block,
	       meta[9], meta[0] | meta[1] << 8 | meta[2] << 16 | (uint32_t)meta[3] << 24,
	       n == (int)sizeof rec ? "ok" : strerror(errno));
	return n == (int)sizeof rec ? 0 : -1;
}

static int raw_erase_block(void *ctx, uint32_t ce, uint32_t block)
{
	char t[32];
	int r;

	if (!write_enabled || allow_block(ce, block))
		return -1;
	snprintf(t, sizeof t, "%u %u\n", ce, block);
	r = dbg_put(DBG "erase", t);
	n_erases++;
	printf("  erased CE%u block %u: %s\n", ce, block, r ? strerror(errno) : "ok");
	return r;
}

static void writes_off(void)
{
	dbg_put(DBG "allow", "none\n");
	dbg_put("/sys/module/blk_dev_apple/parameters/apple_flash_allow_write", "0\n");
}

static struct nand_ops ops = {
	.read_page = raw_read_page, .write_page = NULL, .erase_block = NULL,
	.alloc = h_alloc, .free = h_free, .log = h_log,
};

/* ---- layers ------------------------------------------------------------- */

static struct vfl vfl;
static struct yaftl ftl;
static int ftl_up;
static int force_scan;

static void env_u32(const char *name, uint32_t *v)
{
	const char *s = getenv(name);

	if (s && *s)
		*v = strtoul(s, NULL, 0);
}

static void need_vfl(void)
{
	uint16_t c[3];

	env_u32("T4_CE_BLOCKS", &geom.ce_blocks);
	env_u32("T4_FIRST_BLOCK", &first_block);
	set_aes_on();
	if (vfl_open(&vfl, &ops, &geom, first_block)) {
		printf("VFL open FAILED\n");
		exit(1);
	}
	vfl_ctrl_blocks(&vfl, c);
	printf("VFL OK: newest ctx on CE%d, ftl_blocks %u pool_start %u reserved/bank %u, "
	       "ctrl %u %u %u, banks %u stripe %u bank_blocks %u\n",
	       vfl.latest, vfl.ftl_blocks, vfl.pool_start, vfl.reserved_per_bank, c[0], c[1], c[2],
	       vfl.g.banks, vfl.g.stripe_pages, vfl.g.bank_blocks);
}

/*
 * Map cache: the scan (~3 min) rebuilds l2v; save it so later runs load it in
 * seconds.  Only valid while nothing else writes the flash (iOS boots, a write
 * from Linux): every read still checks the page's own metadata (lpn + kind)
 * and fails on a stale map.  T4_MAP=path (default t4map.bin), T4_RESCAN=1.
 */
#define MAP_MAGIC 0x3250414du	/* "MAP2": built with userspace AES (MAP1 maps had bad BTOC heads) */
struct map_hdr { uint32_t magic, total, avail, ftl_blocks, ctrl0, ctrl1, ctrl2, latest; };

static const char *map_path(void)
{
	const char *p = getenv("T4_MAP");
	return p && *p ? p : "t4map.bin";
}

static int map_load(void)
{
	struct map_hdr h;
	uint16_t c[3];
	FILE *f;

	if (getenv("T4_RESCAN") || !(f = fopen(map_path(), "rb")))
		return -1;
	vfl_ctrl_blocks(&vfl, c);
	if (fread(&h, sizeof h, 1, f) != 1 || h.magic != MAP_MAGIC || h.ftl_blocks != vfl.ftl_blocks ||
	    h.ctrl0 != c[0] || h.ctrl1 != c[1] || h.ctrl2 != c[2] || h.latest != (uint32_t)vfl.latest) {
		printf("map cache %s does not match this VFL: rescanning\n", map_path());
		fclose(f);
		return -1;
	}
	memset(&ftl, 0, sizeof ftl);
	ftl.vfl = &vfl;
	ftl.ops = &ops;
	ftl.num_blocks = vfl.ftl_blocks;
	ftl.stripe_pages = vfl.g.stripe_pages;
	ftl.page_size = vfl.g.page_size;
	ftl.total_pages = h.total;
	ftl.pages_available = h.avail;
	ftl.toc_entries_per_page = ftl.page_size / 4;
	ftl.l2v = malloc((size_t)h.total * 4);
	if (!ftl.l2v || fread(ftl.l2v, 4, h.total, f) != h.total) {
		fclose(f);
		return -1;
	}
	fclose(f);
	ftl_up = 1;
	printf("YAFTL map loaded from %s: %u logical pages (%u offered to iOS) -- valid until iOS boots "
	       "or the flash is written\n", map_path(), h.total, h.avail);
	return 0;
}

static void map_save(void)
{
	struct map_hdr h = { MAP_MAGIC, ftl.total_pages, ftl.pages_available, vfl.ftl_blocks, 0, 0, 0,
			     (uint32_t)vfl.latest };
	uint16_t c[3];
	FILE *f;

	if (!ftl.l2v || !(f = fopen(map_path(), "wb")))
		return;
	vfl_ctrl_blocks(&vfl, c);
	h.ctrl0 = c[0]; h.ctrl1 = c[1]; h.ctrl2 = c[2];
	fwrite(&h, sizeof h, 1, f);
	fwrite(ftl.l2v, 4, ftl.total_pages, f);
	fclose(f);
	printf("map saved to %s\n", map_path());
}

static void need_ftl(int allow_restore)
{
	time_t t0;
	int r;

	if (ftl_up)
		return;
	need_vfl();
	if (!force_scan && !map_load())
		return;
	if (force_scan)
		allow_restore = 1;
	t0 = time(NULL);
	r = yaftl_open(&ftl, &vfl, allow_restore);
	if (r) {
		printf("YAFTL open FAILED (%d)%s\n", r,
		       allow_restore ? "" : " -- no clean context? try `open -r` (scan)");
		exit(1);
	}
	ftl_up = 1;
	if (!ftl.clean)
		map_save();
	printf("YAFTL open OK in %lds: %s, %u logical pages (%u offered to iOS = %.2f GiB), "
	       "ctx usn %u page %u, %u blocks, %u index blocks\n",
	       (long)(time(NULL) - t0), ftl.clean ? "clean context" : "REBUILT by scan",
	       ftl.total_pages, ftl.pages_available, ftl.pages_available * (double)PAGE / (1 << 30),
	       ftl.cxt_usn, ftl.cxt_page, ftl.num_blocks, ftl.index_blocks);
}

/*
 * FTL user pages: AES-128-CBC, h2fmi "key 1" (openiBoot h2fmi_aes_key_1, words
 * little-endian), IV = 4 LFSR steps (poly 0x80000061) from the LOGICAL page,
 * words little-endian, one chain per 8 KiB page (verified 2026-12-06 against
 * iOS's own /dev/rdisk0 reads: LwVM page, System's first page).  The kernel's
 * AES (key 2, IV from the physical page) is right only for VFL/FTL-internal
 * pages, so user pages are read with it off.  Data (encrypted LwVM partition)
 * uses the EMF key instead: not decoded here.
 */
static const uint32_t ftl_key1[4] = { 0x95AE5DF6, 0x426C900E, 0x58CC54B2, 0xCEEE78FC };

static void ftl_iv(uint32_t lpn, uint8_t iv[16])
{
	uint32_t v = lpn, w[4];
	int i;

	for (i = 0; i < 4; i++) {
		v = (v & 1) ? (v >> 1) ^ 0x80000061 : v >> 1;
		w[i] = v;
	}
	memcpy(iv, w, 16);		/* little-endian host */
}

/* 0, 1 = blank (zeroed), <0 */
static int lpn_read(uint32_t lpn, uint8_t *buf)
{
	static struct aes128 k1;
	static int k1_up;
	uint8_t iv[16];
	int r;

	if (!k1_up) {
		aes128_init(&k1, (const uint8_t *)ftl_key1);
		k1_up = 1;
	}
	if (kernel_aes) {	/* old path: the kernel decrypted with key 2 */
		set_aes(0);
		r = yaftl_read(&ftl, lpn, buf);
		set_aes(1);
		if (r == NAND_OK) {
			ftl_iv(lpn, iv);
			aes128_cbc_decrypt(&k1, iv, buf, PAGE);
		}
	} else {
		r = yaftl_read(&ftl, lpn, buf);	/* raw_read_page decrypts by type */
	}
	return r == NAND_OK ? 0 : r == NAND_BLANK ? 1 : -1;
}

/* ---- LwVM (as the 4S: SlateOS sftl_lwvm.c, lwvm.py) ---------------------- */

#define LWVM_HDR	4096
#define LWVM_ENTRY	0x200
#define LWVM_MAP	0x800
#define LWVM_CHUNKS	1024
#define M_HEADER	0xf000
#define M_FREE		0xf111
#define M_PAST		0xf3ff
#define LWVM_ENCRYPTED	(1ull << 48)
#define MAX_PARTS	8
static const uint8_t lwvm_magic[16] = {
	0x6a, 0x90, 0x88, 0xcf, 0x8a, 0xfd, 0x63, 0x0a, 0xe3, 0x51, 0xe2, 0x48, 0x87, 0xe0, 0xb9, 0x8b,
};

struct part {
	char name[40];
	uint64_t start, end, attr;
	uint32_t nchunks;
	uint16_t chunk[LWVM_CHUNKS];	/* index -> physical chunk */
};
struct lwvm {
	uint64_t media, chunk_bytes;
	uint32_t nparts, nfree, npast;
	struct part p[MAX_PARTS];
};

static uint16_t g16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t g32(const uint8_t *p) { return g16(p) | (uint32_t)g16(p + 2) << 16; }
static uint64_t g64(const uint8_t *p) { return g32(p) | (uint64_t)g32(p + 4) << 32; }
static uint32_t b32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static uint32_t crc32_lwvm(const uint8_t *h)
{
	uint32_t crc = 0xffffffffu, i, b;

	for (i = 0; i < LWVM_HDR; i++) {
		crc ^= (i >= 0x2c && i < 0x30) ? 0 : h[i];
		for (b = 0; b < 8; b++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

static int lwvm_parse(const uint8_t *h, struct lwvm *L)
{
	uint32_t i, j, used = 0;

	memset(L, 0, sizeof(*L));
	if (memcmp(h, lwvm_magic, 16)) {
		printf("lwvm: no magic\n");
		return -1;
	}
	if (crc32_lwvm(h) != g32(h + 0x2c)) {
		printf("lwvm: CRC mismatch\n");
		return -1;
	}
	L->media = g64(h + 0x20);
	L->nparts = g32(h + 0x28);
	if (L->nparts > MAX_PARTS)
		return -1;
	for (i = 0; i < L->nparts; i++) {
		const uint8_t *e = h + LWVM_ENTRY + 128 * i;
		struct part *p = &L->p[i];

		p->start = g64(e + 32);
		p->end = g64(e + 40);
		p->attr = g64(e + 48);
		for (j = 0; j + 1 < sizeof(p->name) && g16(e + 56 + 2 * j); j++)
			p->name[j] = g16(e + 56 + 2 * j) < 0x80 ? g16(e + 56 + 2 * j) : '?';
		memset(p->chunk, 0xff, sizeof(p->chunk));
	}
	for (j = 0; j < LWVM_CHUNKS; j++) {
		uint16_t v = g16(h + LWVM_MAP + 2 * j);

		if (v == M_PAST) {
			L->npast++;
			continue;
		}
		used++;
		if (v == M_HEADER)
			continue;
		if (v == M_FREE) {
			L->nfree++;
			continue;
		}
		if ((v >> 12) >= L->nparts)
			return -1;
		L->p[v >> 12].chunk[v & 0xfff] = j;
		if ((v & 0xfff) + 1u > L->p[v >> 12].nchunks)
			L->p[v >> 12].nchunks = (v & 0xfff) + 1;
	}
	/* chunk size: the largest power of two with media / chunk >= chunks on the media
	 * (iPhone 4 8 GB: 8 MiB; iPad mini / 4S 16 GB: 16 MiB) */
	for (L->chunk_bytes = 1 << 20; L->media / (L->chunk_bytes * 2) >= used; L->chunk_bytes *= 2)
		;
	for (i = 0; i < L->nparts; i++) {
		struct part *p = &L->p[i];
		uint64_t want = (p->end - p->start + L->chunk_bytes - 1) / L->chunk_bytes;

		if (want != p->nchunks) {
			printf("lwvm: part %u has %u chunks, size wants %llu (chunk %llu MiB?)\n", i,
			       p->nchunks, (unsigned long long)want, (unsigned long long)(L->chunk_bytes >> 20));
			return -1;
		}
		for (j = 0; j < p->nchunks; j++)
			if (p->chunk[j] == 0xffff) {
				printf("lwvm: part %u index %u has no chunk\n", i, j);
				return -1;
			}
	}
	return 0;
}

static struct lwvm L;
static int lwvm_up;

static void need_lwvm(void)
{
	static uint8_t pg[PAGE];

	if (lwvm_up)
		return;
	need_ftl(getenv("T4_RESTORE") != NULL);
	if (lpn_read(0, pg)) {
		printf("LPN 0 does not read\n");
		exit(1);
	}
	if (lwvm_parse(pg, &L))
		exit(1);
	lwvm_up = 1;
}

/* partition byte offset -> logical page; 0 or -1 */
static int part_lpn(const struct part *p, uint64_t off, uint32_t *lpn)
{
	uint64_t idx = off / L.chunk_bytes;

	if (off >= p->end - p->start || idx >= p->nchunks)
		return -1;
	*lpn = (uint32_t)(((uint64_t)p->chunk[idx] * L.chunk_bytes + off % L.chunk_bytes) / PAGE);
	return 0;
}

static int part_pread(const struct part *p, uint64_t off, uint64_t len, uint8_t *out)
{
	static uint8_t pg[PAGE];
	uint32_t lpn;

	while (len) {
		uint64_t in = off % PAGE, n = PAGE - in < len ? PAGE - in : len;

		if (part_lpn(p, off - in, &lpn) || lpn_read(lpn, pg) < 0)
			return -1;
		memcpy(out, pg + in, n);
		out += n;
		off += n;
		len -= n;
	}
	return 0;
}

static void show_hfs(const uint8_t *vh)
{
	if ((vh[0] == 'H' && vh[1] == '+') || (vh[0] == 'H' && vh[1] == 'X')) {
		uint32_t bs = b32(vh + 0x28), tot = b32(vh + 0x2c), fr = b32(vh + 0x30);

		printf("    %c%c version %u, block %u, %u blocks (%.1f MiB), free %u (%.1f MiB), files %u\n",
		       vh[0], vh[1], vh[2] << 8 | vh[3], bs, tot, tot * (double)bs / (1 << 20), fr,
		       fr * (double)bs / (1 << 20), b32(vh + 0x20));
	} else {
		printf("    no HFS signature at +1024 (%02x %02x %02x %02x)\n", vh[0], vh[1], vh[2], vh[3]);
	}
}

static int cmd_lwvm(void)
{
	uint8_t vh[512];
	uint32_t i, lpn;

	need_lwvm();
	printf("LwVM: media %llu bytes, chunk %llu MiB, %u partitions, %u free chunks, %u past media\n",
	       (unsigned long long)L.media, (unsigned long long)(L.chunk_bytes >> 20), L.nparts, L.nfree,
	       L.npast);
	for (i = 0; i < L.nparts; i++) {
		struct part *p = &L.p[i];

		part_lpn(p, 0, &lpn);
		printf("  %u %-16s %9.2f MiB  chunks %4u (first at phys chunk %u = LPN %u)  attr %#llx%s\n",
		       i, p->name, (p->end - p->start) / 1048576.0, p->nchunks, p->chunk[0], lpn,
		       (unsigned long long)p->attr, p->attr & LWVM_ENCRYPTED ? " ENCRYPTED" : "");
		if (p->attr & LWVM_ENCRYPTED) {
			printf("    EMF-encrypted at the FTL (key from effaceable storage): not decoded "
			       "here, Linux uses its own partition\n");
			continue;
		}
		if (part_pread(p, 1024, sizeof vh, vh))
			printf("    header read FAILED\n");
		else
			show_hfs(vh);
	}
	return 0;
}

/* ---- commands ----------------------------------------------------------- */

static int cmd_vcheck(uint32_t n)
{
	static uint8_t a[PAGE], b[PAGE];
	uint8_t ma[NAND_META_BYTES], mb[NAND_META_BYTES];
	uint32_t i, vpn, total, bad = 0, blank = 0;
	char sel[16];
	int ra, rb;

	need_vfl();
	total = vfl.ftl_blocks * vfl.g.stripe_pages;
	srand(1);
	for (i = 0; i < n; i++) {
		/* the first pages of the FTL area, then spread out */
		vpn = i < 64 ? i : (uint32_t)(((uint64_t)rand() << 16 ^ rand()) % total);
		ra = vfl_read(&vfl, vpn, a, (struct yaftl_spare *)ma);
		snprintf(sel, sizeof sel, "%u", vpn);
		rb = to_nand(dbg_page(&f_vpage, sel, b, mb));
		if (ra == NAND_BLANK && rb == NAND_BLANK) {
			blank++;
			continue;
		}
		if (ra != rb || (ra == NAND_OK && (memcmp(a, b, PAGE) || memcmp(ma, mb, NAND_META_BYTES)))) {
			uint32_t ce, pp, pb;

			vfl_translate(&vfl, vpn, &ce, &pp, &pb);
			printf("MISMATCH vpn %u: ours %d (CE%u page %u, block before remap %u) kernel %d%s\n",
			       vpn, ra, ce, pp, pb, rb, ra == rb ? " (data differs)" : "");
			if (!bad) {
				FILE *f = fopen("mm-ours.bin", "wb");

				if (f) { fwrite(a, PAGE, 1, f); fwrite(ma, NAND_META_BYTES, 1, f); fclose(f); }
				f = fopen("mm-kern.bin", "wb");
				if (f) { fwrite(b, PAGE, 1, f); fwrite(mb, NAND_META_BYTES, 1, f); fclose(f); }
			}
			if (++bad >= 20)
				break;
		}
	}
	printf("vcheck: %u pages, %u mismatches, %u blank on both\n", i, bad, blank);
	return bad ? 1 : 0;
}

static int cmd_read(uint32_t lpn, uint32_t cnt, const char *out)
{
	static uint8_t pg[PAGE];
	FILE *f = fopen(out, "wb");
	uint32_t i, blank = 0;
	int r;

	if (!f) {
		perror(out);
		return 1;
	}
	need_ftl(getenv("T4_RESTORE") != NULL);
	for (i = 0; i < cnt; i++) {
		r = lpn_read(lpn + i, pg);
		if (r < 0) {
			printf("LPN %u: read error\n", lpn + i);
			fclose(f);
			return 1;
		}
		blank += r;
		fwrite(pg, PAGE, 1, f);
	}
	fclose(f);
	printf("read LPN %u x %u -> %s (%u never written)\n", lpn, cnt, out, blank);
	return 0;
}

static int cmp_file(const char *what, const char *path, const uint8_t *got, size_t n)
{
	static uint8_t want[65536];
	FILE *f = fopen(path, "rb");
	size_t m, i;

	if (!f) {
		printf("  %-28s SKIP (%s missing)\n", what, path);
		return 0;
	}
	m = fread(want, 1, n < sizeof want ? n : sizeof want, f);
	fclose(f);
	for (i = 0; i < m && got[i] == want[i]; i++)
		;
	printf("  %-28s %s", what, i == m ? "IDENTICAL" : "DIFFERS");
	if (i < m)
		printf(" from byte %zu", i);
	printf(" (%zu bytes)\n", m);
	return i == m ? 0 : 1;
}

static int cmd_verify(const char *dir)
{
	static uint8_t buf[65536];
	char path[512];
	uint32_t i;
	int bad = 0;

	need_lwvm();
	printf("verify against iOS's own reads of /dev/rdisk0* (%s):\n", dir);
	for (i = 0; i < 8; i++)
		if (lpn_read(i, buf + i * PAGE) < 0)
			return 1;
	snprintf(path, sizeof path, "%s/rdisk0-64k.bin", dir);
	bad |= cmp_file("disk0 LPN 0-7", path, buf, sizeof buf);
	for (i = 0; i < L.nparts && i < 3; i++) {
		snprintf(path, sizeof path, "%s/s%u-8k.bin", dir, i + 1);
		if (L.p[i].attr & LWVM_ENCRYPTED) {
			printf("  %-28s SKIP: encrypted (EMF), expected to differ\n", L.p[i].name);
			continue;
		}
		if (part_pread(&L.p[i], 0, PAGE, buf)) {
			printf("  %s: read error\n", L.p[i].name);
			bad = 1;
			continue;
		}
		bad |= cmp_file(L.p[i].name, path, buf, PAGE);
	}
	printf("verify: %s\n", bad ? "FAILED" : "all compared pages identical");
	return bad;
}

static int cmd_pread(const char *name, uint64_t off, uint64_t len, const char *out)
{
	uint8_t *b;
	FILE *f;
	uint32_t i;

	need_lwvm();
	for (i = 0; i < L.nparts; i++)
		if (!strcmp(L.p[i].name, name) || (name[0] >= '0' && name[0] <= '9' && i == strtoul(name, 0, 0)))
			break;
	if (i == L.nparts) {
		printf("no partition %s\n", name);
		return 1;
	}
	if (L.p[i].attr & LWVM_ENCRYPTED && !getenv("T4_ALLOW_CIPHERTEXT")) {
		printf("%s is EMF-encrypted: refusing (T4_ALLOW_CIPHERTEXT=1 dumps ciphertext)\n", L.p[i].name);
		return 1;
	}
	b = malloc(len);
	if (!b || part_pread(&L.p[i], off, len, b)) {
		printf("read failed\n");
		return 1;
	}
	f = fopen(out, "wb");
	if (!f || fwrite(b, 1, len, f) != len) {
		perror(out);
		return 1;
	}
	fclose(f);
	printf("%s +%llu x %llu -> %s\n", L.p[i].name, (unsigned long long)off, (unsigned long long)len, out);
	return 0;
}

int main(int argc, char **argv)
{
	int r = 2;

	setvbuf(stdout, NULL, _IOLBF, 0);
	wtab_init();
	kernel_aes = getenv("T4_KERNEL_AES") != NULL;
	if (getenv("T4_WHITEN"))
		whiten_mode = !strcmp(getenv("T4_WHITEN"), "kbug") ? 0 : !strcmp(getenv("T4_WHITEN"), "raw") ? 2 : 1;
	if (getenv("T4_VERIFY_READS"))
		verify_reads = 1;
	if (getenv("T4_DELAY_US"))
		delay_us = atoi(getenv("T4_DELAY_US"));
	if (getenv("T4_VERBOSE"))
		verbose = atoi(getenv("T4_VERBOSE"));
	if (argc < 2)
		goto usage;
	if (!strcmp(argv[1], "info")) {
		need_vfl();
		r = 0;
	} else if (!strcmp(argv[1], "wtest") && argc == 4) {	/* WRITE TEST on one free reserve block */
		uint32_t ce = strtoul(argv[2], 0, 0), blk = strtoul(argv[3], 0, 0), k, bad = 0;
		static uint8_t rec[8 + PAGE + 12], rb[PAGE];
		uint8_t rm[NAND_META_BYTES];
		char sel[32];
		FILE *f;
		int fd, rr;

		need_vfl();
		/* only a reserve-pool block that no bad block stands in with */
		if (blk < 2 * vfl.pool_start || blk >= vfl.g.ce_blocks) {
			printf("block %u is not in the reserve pool: refused\n", blk);
			return 1;
		}
		for (k = 0; k < vfl.g.ce_blocks; k++)
			if (vfl.stand_in[ce][k] == blk) {
				printf("block %u stands in for %u: refused\n", blk, k);
				return 1;
			}
		f = fopen("/sys/module/blk_dev_apple/parameters/apple_flash_allow_write", "w");
		if (!f) { perror("allow_write"); return 1; }
		fputs("1\n", f); fclose(f);
		f = fopen(DBG "allow", "w"); fprintf(f, "%u %u\n", ce, blk); fclose(f);
		f = fopen(DBG "erase", "w"); fprintf(f, "%u %u\n", ce, blk); rr = fclose(f);
		printf("erase CE%u block %u: %s\n", ce, blk, rr ? strerror(errno) : "ok");
		for (k = 0; k < 2; k++) {		/* page 0: kernel AES on, page 1: off */
			uint32_t page = blk * vfl.g.pages_per_block + k, i;
			struct yaftl_spare sp = { 0x12340000u + k, 0x55aa0000u + k, 0, 0x10, 0xffff };

			set_aes(k == 0);
			snprintf(sel, sizeof sel, "%u %u", ce, page);
			rr = dbg_page(&f_raw, sel, rb, rm);
			printf("page %u before: %d (want -2 blank)\n", page, rr);
			memcpy(rec, &ce, 4);
			memcpy(rec + 4, &page, 4);
			for (i = 0; i < PAGE; i++)
				rec[8 + i] = (uint8_t)(i * 7 + k * 13 + (i >> 8));
			memcpy(rec + 8 + PAGE, &sp, 12);
			fd = open(DBG "wraw", O_WRONLY);
			rr = fd < 0 ? -1 : (int)write(fd, rec, sizeof rec);
			printf("page %u write: %d%s%s\n", page, rr, rr < 0 ? " " : "", rr < 0 ? strerror(errno) : "");
			if (fd >= 0) close(fd);
			rr = dbg_page(&f_raw, sel, rb, rm);
			unwhiten(page, rm);
			printf("page %u read back: ret %d, data %s, meta %s (%02x%02x%02x%02x %02x %02x)\n", page, rr,
			       memcmp(rb, rec + 8, PAGE) ? "DIFFERS" : "IDENTICAL",
			       memcmp(rm, rec + 8 + PAGE, 10) ? "DIFFERS" : "IDENTICAL", rm[0], rm[1], rm[2], rm[3], rm[8], rm[9]);
			bad |= rr != 0 || memcmp(rb, rec + 8, PAGE) || memcmp(rm, rec + 8 + PAGE, 10);
		}
		set_aes(1);
		f = fopen(DBG "allow", "w"); fputs("none\n", f); fclose(f);
		f = fopen("/sys/module/blk_dev_apple/parameters/apple_flash_allow_write", "w");
		fputs("0\n", f); fclose(f);
		printf("wtest: %s (writes locked again)\n", bad ? "FAILED" : "PASS");
		r = bad;
	} else if (!strcmp(argv[1], "lwvm-write") && argc >= 3) {	/* LwVM edit: LPN 1023 then 0 */
		static uint8_t cur0[PAGE], cur1[PAGE], plan[LWVM_HDR], np[PAGE], chk[PAGE];
		int yes = argc > 3 && !strcmp(argv[3], "--yes");
		struct lwvm Lp;
		FILE *f = fopen(argv[2], "rb");
		uint32_t i;

		if (!f || fread(plan, 1, LWVM_HDR, f) != LWVM_HDR) {
			printf("cannot read plan %s\n", argv[2]);
			return 1;
		}
		fclose(f);
		if (lwvm_parse(plan, &Lp)) {
			printf("the plan does not parse: refused\n");
			return 1;
		}
		if (yes) {
			if (!getenv("T4_WRITE")) {
				printf("--yes needs T4_WRITE=1\n");
				return 1;
			}
			if (dbg_put("/sys/module/blk_dev_apple/parameters/apple_flash_allow_write", "1\n")) {
				printf("cannot enable kernel writes\n");
				return 1;
			}
			write_enabled = 1;
			ops.write_page = raw_write_page;
			ops.erase_block = raw_erase_block;
			atexit(writes_off);
		}
		force_scan = 1;
		need_lwvm();			/* full scan + the current table must parse */
		if (lpn_read(0, cur0) || lpn_read(1023, cur1) || memcmp(cur0, cur1, LWVM_HDR)) {
			printf("LPN 0 and 1023 do not hold the same readable header: refused\n");
			return 1;
		}
		printf("current table: %u partitions; plan: %u partitions\n", L.nparts, Lp.nparts);
		for (i = 0; i < Lp.nparts; i++)
			printf("  plan %u %-14s %9.2f MiB chunks %u attr %#llx\n", i, Lp.p[i].name,
			       (Lp.p[i].end - Lp.p[i].start) / 1048576.0, Lp.p[i].nchunks,
			       (unsigned long long)Lp.p[i].attr);
		/* System, Data, Apple HFS keep every chunk they still have */
		for (i = 0; i < L.nparts && i < Lp.nparts; i++) {
			uint32_t j;

			for (j = 0; j < Lp.p[i].nchunks; j++)
				if (Lp.p[i].chunk[j] != L.p[i].chunk[j]) {
					printf("plan moves partition %u chunk %u: refused\n", i, j);
					return 1;
				}
		}
		memcpy(np, cur0, PAGE);
		memcpy(np, plan, LWVM_HDR);
		if (!yes) {
			printf("dry run OK (add --yes with T4_WRITE=1 to write LPN 1023, then LPN 0)\n");
			return 0;
		}
		printf("writing LPN 1023 (backup) ...\n");
		r = yaftl_write(&ftl, 1023, np);
		if (!r) {
			printf("writing LPN 0 (primary) ...\n");
			r = yaftl_write(&ftl, 0, np);
		}
		if (!r)
			r = yaftl_sync(&ftl);
		printf("write result %d (writes %lu, erases %lu)\n", r, n_writes, n_erases);
		writes_off();
		write_enabled = 0;
		if (!r && (lpn_read(1023, chk) || memcmp(chk, np, PAGE)))
			r = -1, printf("READ-BACK of LPN 1023 DIFFERS\n");
		if (!r && (lpn_read(0, chk) || memcmp(chk, np, PAGE)))
			r = -1, printf("READ-BACK of LPN 0 DIFFERS\n");
		printf("lwvm-write: %s\n", r ? "FAILED" : "PASS (both copies written and read back)");
		map_save();
		r = r ? 1 : 0;
	} else if (!strcmp(argv[1], "freepool")) {	/* reserve-pool blocks no one stands in with */
		uint32_t ce, i, n = vfl.reserved_per_bank * vfl.g.ce_banks;

		need_vfl();
		n = vfl.reserved_per_bank * vfl.g.ce_banks;
		for (ce = 0; ce < vfl.g.chip_enables; ce++) {
			uint32_t nfree = 0, last = 0, x, used;

			for (i = 0; i < n; i++) {
				uint32_t blk = 2 * (vfl.pool_start + i % vfl.reserved_per_bank) +
					       (i / vfl.reserved_per_bank) % 2;

				if (vfl.stand_in[ce][blk] != VFL_GOOD)	/* itself bad */
					continue;
				for (used = 0, x = 0; x < vfl.g.ce_blocks; x++)
					if (vfl.stand_in[ce][x] == blk)
						used = 1;
				if (!used) {
					nfree++;
					last = blk;
					if (getenv("T4_LIST"))
						printf(" %u", blk);
				}
			}
			printf("CE%u: %u free reserve blocks, highest %u\n", ce, nfree, last);
		}
		r = 0;
	} else if (!strcmp(argv[1], "vcheck")) {
		r = cmd_vcheck(argc > 2 ? strtoul(argv[2], 0, 0) : 256);
	} else if (!strcmp(argv[1], "open")) {
		need_ftl(argc > 2 && !strcmp(argv[2], "-r"));
		r = 0;
	} else if (!strcmp(argv[1], "read") && argc == 5) {
		r = cmd_read(strtoul(argv[2], 0, 0), strtoul(argv[3], 0, 0), argv[4]);
	} else if (!strcmp(argv[1], "lwvm")) {
		r = cmd_lwvm();
	} else if (!strcmp(argv[1], "lwvm-file") && argc == 3) {	/* offline: a header file */
		static uint8_t h[LWVM_HDR];
		FILE *f = fopen(argv[2], "rb");
		uint32_t i, lpn;

		if (!f || fread(h, 1, sizeof h, f) != sizeof h || lwvm_parse(h, &L))
			return 1;
		printf("LwVM: media %llu, chunk %llu MiB, %u parts, %u free, %u past\n",
		       (unsigned long long)L.media, (unsigned long long)(L.chunk_bytes >> 20), L.nparts,
		       L.nfree, L.npast);
		for (i = 0; i < L.nparts; i++) {
			part_lpn(&L.p[i], 0, &lpn);
			printf("  %u %-16s chunks %u first LPN %u attr %#llx\n", i, L.p[i].name,
			       L.p[i].nchunks, lpn, (unsigned long long)L.p[i].attr);
		}
		r = 0;
	} else if (!strcmp(argv[1], "shell")) {	/* one scan, then commands on stdin */
		char line[256];

		FILE *in = getenv("T4_CMDFILE") ? fopen(getenv("T4_CMDFILE"), "r") : stdin;

		if (!in)
			return 1;
		need_ftl(1);
		printf("ready> \n");
		for (;;) {
			if (!fgets(line, sizeof line, in)) {
				if (in == stdin)
					break;
				clearerr(in);
				usleep(200000);
				continue;
			}
			char c[32] = "", f[200] = "";
			unsigned a1 = 0, a2 = 1;

			if (sscanf(line, "%31s %u %u %199s", c, &a1, &a2, f) < 1)
				continue;
			if (!strcmp(c, "vpn")) {	/* LPN -> VPN */
				uint32_t v = YAFTL_VPN_NONE;
				int rr = yaftl_map(&ftl, a1, &v);
				printf("lpn %u -> vpn %u (%d)\n", a1, v, rr);
			} else if (!strcmp(c, "head")) {	/* first 32 bytes of LPNs a1..a1+a2-1 */
				static uint8_t pg[PAGE];
				unsigned i, k;
				for (i = 0; i < a2; i++) {
					uint32_t v = YAFTL_VPN_NONE;
					int rr = lpn_read(a1 + i, pg);
					yaftl_map(&ftl, a1 + i, &v);
					printf("lpn %u vpn %u r %d:", a1 + i, v, rr);
					for (k = 0; k < 32; k++)
						printf("%s%02x", k % 4 ? "" : " ", pg[k]);
					printf("  @1024: %02x%02x\n", pg[1024], pg[1025]);
				}
			} else if (!strcmp(c, "rawlpn")) {	/* LPN's page with kernel AES OFF -> file */
				static uint8_t pg[PAGE];
				struct yaftl_spare sp;
				uint32_t v = YAFTL_VPN_NONE;
				FILE *o;
				int rr;

				yaftl_map(&ftl, a1, &v);
				set_aes(0);
				rr = vfl_read(&vfl, v, pg, &sp);
				set_aes(1);
				o = fopen(f, "wb");
				if (o) { fwrite(pg, PAGE, 1, o); fwrite(&sp, 12, 1, o); fclose(o); }
				printf("rawlpn %u vpn %u r %d meta lpn %u usn %u type %#x -> %s\n", a1, v, rr, sp.lpn,
				       sp.usn, sp.type, f);
			} else if (!strcmp(c, "read")) {
				cmd_read(a1, a2, f);
			} else if (!strcmp(c, "find")) {	/* LPNs (scan a1..a2) whose page starts with the LwVM magic */
				static uint8_t pg[PAGE];
				unsigned i;
				for (i = a1; i < a2; i++)
					if (lpn_read(i, pg) == 0 && !memcmp(pg, lwvm_magic, 16))
						printf("LwVM magic at lpn %u\n", i);
				printf("find done\n");
			} else if (!strcmp(c, "lwvm")) {
				cmd_lwvm();
			} else if (!strcmp(c, "verify")) {
				cmd_verify(f[0] ? f : "ref-ios");
			} else if (!strcmp(c, "quit")) {
				break;
			}
			printf("ready> \n");
		}
		r = 0;
	} else if (!strcmp(argv[1], "check")) {		/* lwvm + verify, one scan */
		r = cmd_lwvm() | cmd_verify(argc > 2 ? argv[2] : "ref-ios");
	} else if (!strcmp(argv[1], "verify")) {
		r = cmd_verify(argc > 2 ? argv[2] : "ref-ios");
	} else if (!strcmp(argv[1], "pread") && argc == 6) {
		r = cmd_pread(argv[2], strtoull(argv[3], 0, 0), strtoull(argv[4], 0, 0), argv[5]);
	} else {
		goto usage;
	}
	fprintf(stderr, "[%lu page reads: %lu blank, %lu ecc-fixed, %lu errors, %lu UNSTABLE]\n", n_reads,
		n_blank, n_ecc_fixed, n_err, n_unstable);
	return r;
usage:
	fprintf(stderr, "usage: t4yaftl info | vcheck [N] | open [-r] | read LPN COUNT FILE | lwvm |\n"
			"               verify [DIR] | pread PART OFF LEN FILE\n"
			"env: T4_RESTORE=1 (scan if no clean ctx) T4_CE_BLOCKS T4_FIRST_BLOCK AES_PARAM T4_VERBOSE\n");
	return 2;
}
