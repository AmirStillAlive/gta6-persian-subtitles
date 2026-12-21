#include "win_minimal.h"

void *ps_memcpy(void *dst, const void *src, size_t n) {
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const volatile uint8_t *s = (const volatile uint8_t *)src;
    for (size_t i = 0; i < n; i++) {
        d[i] = s[i];
    }
    return dst;
}

void *ps_memset(void *dst, int c, size_t n) {
    volatile uint8_t *d = (volatile uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; i++) {
        d[i] = v;
    }
    return dst;
}

int ps_memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) {
            return (int)pa[i] - (int)pb[i];
        }
    }
    return 0;
}

static char to_lower_ascii(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

size_t ps_strlen(const char *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n] != '\0') n++;
    return n;
}

int ps_strcmp(const char *a, const char *b) {
    while (*a && (*a == *b)) {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int ps_stricmp(const char *a, const char *b) {
    while (*a && to_lower_ascii(*a) == to_lower_ascii(*b)) {
        a++;
        b++;
    }
    return (int)(uint8_t)to_lower_ascii(*a) - (int)(uint8_t)to_lower_ascii(*b);
}

int ps_strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return (int)(uint8_t)a[i] - (int)(uint8_t)b[i];
        }
        if (a[i] == '\0') {
            return 0;
        }
    }
    return 0;
}

int ps_strnicmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        char ca = to_lower_ascii(a[i]);
        char cb = to_lower_ascii(b[i]);
        if (ca != cb) {
            return (int)(uint8_t)ca - (int)(uint8_t)cb;
        }
        if (ca == '\0') {
            return 0;
        }
    }
    return 0;
}

int ps_str_contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle) return 0;
    size_t nlen = ps_strlen(needle);
    if (nlen == 0) return 1;
    for (size_t i = 0; hay[i] != '\0'; i++) {
        if (ps_strnicmp(hay + i, needle, nlen) == 0) {
            return 1;
        }
    }
    return 0;
}

#ifdef _WIN32
int _fltused = 1;

void *memcpy(void *dst, const void *src, size_t n) {
    return ps_memcpy(dst, src, n);
}

void *memset(void *dst, int c, size_t n) {
    return ps_memset(dst, c, n);
}

int memcmp(const void *a, const void *b, size_t n) {
    return ps_memcmp(a, b, n);
}
#endif
