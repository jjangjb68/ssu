#ifndef IITM_SHA256_H
#define IITM_SHA256_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHA256_HEX_LENGTH 64

typedef struct {
    unsigned char data[64];
    unsigned int datalen;
    unsigned long long bitlen;
    unsigned int state[8];
} Sha256Context;

void sha256_init(Sha256Context *ctx);
void sha256_update(Sha256Context *ctx, const unsigned char *data, size_t len);
void sha256_final(Sha256Context *ctx, unsigned char hash[32]);
int sha256_file_hex(const char *path, char out_hex[SHA256_HEX_LENGTH + 1]);

#ifdef __cplusplus
}
#endif

#endif

