/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef T4_AES_H
#define T4_AES_H
#include <stddef.h>
#include <stdint.h>
struct aes128 { uint8_t rk[176]; };
void aes128_init(struct aes128 *c, const uint8_t key[16]);
void aes128_cbc_decrypt(const struct aes128 *c, const uint8_t iv[16], uint8_t *buf, size_t n);
void aes128_cbc_encrypt(const struct aes128 *c, const uint8_t iv[16], uint8_t *buf, size_t n);
#endif
