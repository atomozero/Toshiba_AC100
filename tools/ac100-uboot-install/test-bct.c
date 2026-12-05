/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: GPL-2.0+
 *
 * test-bct <boot0> <boot1> <user-area start> <u-boot.bin> <out-bct> <out-boot1>
 * runs the BCT logic of the "ac100_uboot" U-Boot command on dumps of an
 * AC100 eMMC (see run-tests.sh).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ac100_bct.h"
#include "uboot_aes.h"

static u8 expkey[AES256_EXPAND_KEY_LENGTH];
static void enc(void *c, const uint8_t *in, uint8_t *out)
{ uint8_t t[16]; memcpy(t, in, 16); aes_encrypt(128, t, expkey, out); }

static uint8_t *b0, *b1, *user; static uint32_t bs, ul;
static int rd(const struct ac100_space *s, uint32_t off, uint32_t len, uint8_t *to)
{
	for (uint32_t i = 0; i < len; i++) {
		uint32_t a = off + i;
		if (a < bs) to[i] = b0[a];
		else if (a < 2 * bs) to[i] = b1[a - bs];
		else if (a - 2 * bs < ul) to[i] = user[a - 2 * bs];
		else return 0;
	}
	return 1;
}
static uint8_t *load(const char *f, uint32_t *n)
{ FILE *fp = fopen(f, "rb"); if (!fp) { perror(f); exit(2); } fseek(fp, 0, SEEK_END); *n = ftell(fp); rewind(fp);
  uint8_t *b = malloc(*n + 16); fread(b, 1, *n, fp); fclose(fp); return b; }
int main(int argc, char **argv)
{
	uint32_t n, ublen; u8 key[16] = {0};
	aes_expand_key(key, 128, expkey);
	struct ac100_aes aes = { enc, NULL };
	struct ac100_space sp = { rd };
	b0 = load(argv[1], &bs); b1 = load(argv[2], &n); user = load(argv[3], &ul);
	uint8_t *ub = load(argv[4], &ublen);
	uint8_t bct[4096], *bl = malloc(AC100_BL_MAX + 16), *buf = malloc(AC100_BL_MAX + 16);
	uint32_t bllen; const char *msg;
	int r = ac100_bct_plan(&aes, &sp, bs, ub, ublen, bct, bl, &bllen, buf, &msg);
	printf("plan: %d %s\n", r, msg ? msg : "");
	if (r != 0) return r < 0 ? 1 : 0;
	msg = ac100_bct_verify(&aes, &sp, bs, bct, bl, bllen, buf);
	printf("verify: %s\n", msg ? msg : "ok");
	FILE *o = fopen(argv[5], "wb"); fwrite(bct, 1, 4096, o); fclose(o);
	o = fopen(argv[6], "wb"); fwrite(bl, 1, bllen, o); fclose(o);
	return msg ? 1 : 0;
}
