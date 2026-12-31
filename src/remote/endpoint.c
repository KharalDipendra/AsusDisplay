// The file daemon.addr, "127.0.0.1:43210 token", and the token that proves who may ask.
#include "connection.h"
#include "socket.h"
#include "base/config.h"
#include "base/file.h"
#include "base/random.h"
#include "base/text.h"
#include <stdio.h>
#include <string.h>

// ---- the address

static bool parse_port(const char *text, u16 *out) {
    u32 port = 0;
    const char *c = text;
    for (; is_digit((u8)*c); c++) {
        port = port * 10 + (u32)(*c - '0');
        if (port > UINT16_MAX) return false;
    }
    *out = (u16)port;
    return c > text && !*c;
}

static bool parse_ipv4(const char *host, Endpoint *out) {
    struct in_addr address;
    if (inet_pton(AF_INET, host, &address) != 1) return false;
    out->ipv4 = ntohl(address.s_addr);
    return out->ipv4 >> 24 == 127;
}
static bool parse_ipv6(const char *host, Endpoint *out) {
    struct in6_addr address;
    out->is_v6 = true;
    return inet_pton(AF_INET6, host, &address) == 1 && IN6_IS_ADDR_LOOPBACK(&address);
}

// "127.0.0.1:43210" or "[::1]:43210".
static bool parse_address(const char *text, size_t len, Endpoint *out) {
    char host[64];
    if (len >= sizeof host) return false;
    memcpy(host, text, len);
    host[len] = 0;
    char *colon = strrchr(host, ':');
    if (!colon || !parse_port(colon + 1, &out->port)) return false;
    *colon = 0;
    if (host[0] != '[') return parse_ipv4(host, out);
    if (colon[-1] != ']') return false;
    colon[-1] = 0;
    return parse_ipv6(host + 1, out);
}

static size_t word_length(const char *s) {
    size_t n = 0;
    while (s[n] && !is_space((u8)s[n]))
        n++;
    return n;
}
static const char *skip_spaces(const char *s) {
    while (is_space((u8)*s))
        s++;
    return s;
}

bool endpoint_parse(const char *text, Endpoint *out) {
    *out = (Endpoint){0};
    const char *address = skip_spaces(text);
    size_t address_len = word_length(address);
    const char *token = skip_spaces(address + address_len);
    size_t token_len = word_length(token);
    if (!address_len || token_len >= sizeof out->token) return false;
    if (!parse_address(address, address_len, out)) return false;
    memcpy(out->token, token, token_len);
    return true;
}

// ---- the file

static const char *file_path(Arena *a) {
    return config_path(a, "daemon.addr");
}

bool endpoint_read(Endpoint *out) {
    Arena t = {0};
    char *text = read_text(&t, file_path(&t));
    bool ok = text && endpoint_parse(text, out);
    arena_release(&t);
    return ok;
}

bool endpoint_write(u16 port, const char *token, Err *err) {
    if (str_empty(token)) return fail(err, "no token to protect the local connection");
    Arena t = {0};
    const char *path = file_path(&t);
    const char *text = str_fmt(&t, "127.0.0.1:%u %s\n", port, token);
    bool ok = write_atomic(path, text, strlen(text), true, err) || fail_context(err, "%s", path);
    arena_release(&t);
    return ok;
}

void endpoint_remove(void) {
    Arena t = {0};
    remove_file(file_path(&t));
    arena_release(&t);
}

// ---- the token

bool token_make(char out[TOKEN_TEXT]) {
    u8 random[TOKEN_TEXT / 2];
    out[0] = 0;
    if (!random_bytes(random, sizeof random)) return false;
    for (size_t i = 0; i < sizeof random; i++)
        snprintf(out + 2 * i, 3, "%02x", random[i]);
    return true;
}

// Takes the same time wherever the first wrong character is, so the token cannot be guessed piece
// by piece.
static bool is_same_token(const char *given, size_t given_len, const char *expected) {
    if (given_len != strlen(expected)) return false;
    u8 difference = 0;
    for (size_t i = 0; i < given_len; i++)
        difference |= (u8)(given[i] ^ expected[i]);
    return difference == 0;
}

const char *auth_strip(const char *line, const char *token) {
    line = skip_spaces(line);
    if (!token) return line;
    if (!str_starts(line, "AUTH ")) return NULL;
    const char *given = line + strlen("AUTH ");
    const char *space = strchr(given, ' ');
    if (!space || is_blank(space)) return NULL;
    if (!is_same_token(given, (size_t)(space - given), token)) return NULL;
    return skip_spaces(space);
}
