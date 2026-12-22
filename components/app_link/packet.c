#include "packet.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "psa/crypto.h"
#else
#include <openssl/hmac.h>
#include <openssl/crypto.h>
#endif

static uint64_t be64(const uint8_t *p)
{
    uint64_t value = 0;
    for (int i = 0; i < 8; i++) {
        value = value << 8 | p[i];
    }
    return value;
}

static bool authentic(const uint8_t *key, const uint8_t *raw)
{
#ifdef ESP_PLATFORM
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_algorithm_t alg = PSA_ALG_TRUNCATED_MAC(PSA_ALG_HMAC(PSA_ALG_SHA_256), 16);
    psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&attr, alg);
    psa_key_id_t id;
    if (psa_import_key(&attr, key, 32, &id) != PSA_SUCCESS) {
        return false;
    }
    psa_status_t result = psa_mac_verify(id, alg, raw, 58, raw + 58, 16);
    psa_destroy_key(id);
    return result == PSA_SUCCESS;
#else
    uint8_t tag[32];
    return HMAC(EVP_sha256(), key, 32, raw, 58, tag, NULL) &&
           !CRYPTO_memcmp(tag, raw + 58, 16);
#endif
}

bool packet_read(audio_session_t *s, const uint8_t *raw, size_t len, uint8_t *levels)
{
    if (len != 74 || raw[0] != 1 || be64(raw + 1) != s->session) {
        return false;
    }
    uint64_t seq = be64(raw + 9);
    if ((s->received && seq <= s->last) || !authentic(s->key, raw)) {
        return false;
    }
    s->last = seq;
    s->received = true;
    memcpy(levels, raw + 25, 33);
    return true;
}

bool cover_accept(cover_t *c, uint64_t generation, const char *track,
                  size_t offset, size_t total, size_t chunk)
{
    if (generation != c->generation || strcmp(track, c->track) ||
            !chunk || chunk > 8192 || total > 131072 || offset >= total ||
            chunk > total - offset || (offset && (total != c->total || offset != c->used))) {
        return false;
    }
    c->used = offset + chunk;
    c->total = total;
    return true;
}
