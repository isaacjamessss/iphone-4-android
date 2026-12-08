// SPDX-License-Identifier: GPL-2.0-only
/* Compact AES-128 (encrypt + decrypt, CBC) for t4yaftl: FTL user pages on the
 * iPhone 4 are AES-128-CBC with h2fmi key 1 and IV = LFSR(logical page). */
#include <stdint.h>
#include <string.h>
#include "aes.h"

static uint8_t sbox[256], isbox[256];

static uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }
static uint8_t mul(uint8_t a, uint8_t b)
{
	uint8_t r = 0;

	while (b) {
		if (b & 1)
			r ^= a;
		a = xt(a);
		b >>= 1;
	}
	return r;
}

static void tables(void)
{
	uint8_t p = 1, q = 1;

	if (sbox[0])
		return;
	do {	/* p walks GF(2^8)* by 3, q by 3^-1 */
		uint8_t x;

		p = p ^ xt(p);
		q ^= q << 1;
		q ^= q << 2;
		q ^= q << 4;
		if (q & 0x80)
			q ^= 0x09;
		x = q ^ (uint8_t)((q << 1) | (q >> 7)) ^ (uint8_t)((q << 2) | (q >> 6)) ^
		    (uint8_t)((q << 3) | (q >> 5)) ^ (uint8_t)((q << 4) | (q >> 4));
		sbox[p] = x ^ 0x63;
	} while (p != 1);
	sbox[0] = 0x63;
	for (int i = 0; i < 256; i++)
		isbox[sbox[i]] = (uint8_t)i;
}

void aes128_init(struct aes128 *c, const uint8_t key[16])
{
	uint8_t rc = 1;

	tables();
	memcpy(c->rk, key, 16);
	for (int i = 16; i < 176; i += 4) {
		uint8_t t[4];

		memcpy(t, c->rk + i - 4, 4);
		if (i % 16 == 0) {
			uint8_t u = t[0];

			t[0] = sbox[t[1]] ^ rc;
			t[1] = sbox[t[2]];
			t[2] = sbox[t[3]];
			t[3] = sbox[u];
			rc = xt(rc);
		}
		for (int j = 0; j < 4; j++)
			c->rk[i + j] = c->rk[i - 16 + j] ^ t[j];
	}
}

static void add(uint8_t *s, const uint8_t *k) { for (int i = 0; i < 16; i++) s[i] ^= k[i]; }

static void enc_block(const struct aes128 *c, uint8_t s[16])
{
	add(s, c->rk);
	for (int r = 1; r <= 10; r++) {
		uint8_t t[16];

		for (int i = 0; i < 16; i++)		/* SubBytes + ShiftRows */
			t[i] = sbox[s[(i + 4 * (i % 4)) % 16]];
		if (r < 10)
			for (int col = 0; col < 4; col++) {	/* MixColumns */
				uint8_t *a = t + 4 * col, b0 = a[0], b1 = a[1], b2 = a[2], b3 = a[3];

				a[0] = xt(b0) ^ xt(b1) ^ b1 ^ b2 ^ b3;
				a[1] = b0 ^ xt(b1) ^ xt(b2) ^ b2 ^ b3;
				a[2] = b0 ^ b1 ^ xt(b2) ^ xt(b3) ^ b3;
				a[3] = xt(b0) ^ b0 ^ b1 ^ b2 ^ xt(b3);
			}
		memcpy(s, t, 16);
		add(s, c->rk + 16 * r);
	}
}

static void dec_block(const struct aes128 *c, uint8_t s[16])
{
	add(s, c->rk + 160);
	for (int r = 9; r >= 0; r--) {
		uint8_t t[16];

		for (int i = 0; i < 16; i++)		/* InvShiftRows + InvSubBytes */
			t[(i + 4 * (i % 4)) % 16] = isbox[s[i]];
		memcpy(s, t, 16);
		add(s, c->rk + 16 * r);
		if (r > 0)
			for (int col = 0; col < 4; col++) {	/* InvMixColumns */
				uint8_t *a = s + 4 * col, b0 = a[0], b1 = a[1], b2 = a[2], b3 = a[3];

				a[0] = mul(b0, 14) ^ mul(b1, 11) ^ mul(b2, 13) ^ mul(b3, 9);
				a[1] = mul(b0, 9) ^ mul(b1, 14) ^ mul(b2, 11) ^ mul(b3, 13);
				a[2] = mul(b0, 13) ^ mul(b1, 9) ^ mul(b2, 14) ^ mul(b3, 11);
				a[3] = mul(b0, 11) ^ mul(b1, 13) ^ mul(b2, 9) ^ mul(b3, 14);
			}
	}
}

void aes128_cbc_decrypt(const struct aes128 *c, const uint8_t iv[16], uint8_t *buf, size_t n)
{
	uint8_t prev[16], cur[16];

	memcpy(prev, iv, 16);
	for (size_t o = 0; o + 16 <= n; o += 16) {
		memcpy(cur, buf + o, 16);
		dec_block(c, buf + o);
		add(buf + o, prev);
		memcpy(prev, cur, 16);
	}
}

void aes128_cbc_encrypt(const struct aes128 *c, const uint8_t iv[16], uint8_t *buf, size_t n)
{
	const uint8_t *prev = iv;

	for (size_t o = 0; o + 16 <= n; o += 16) {
		add(buf + o, prev);
		enc_block(c, buf + o);
		prev = buf + o;
	}
}
