/// @file qtlite_posix.h
/// @brief Функции Windows, на которых стоит qtlite.h, для Linux: текст UTF-8, `wchar_t` — 32 бита, пути — `std::filesystem`.
#pragma once

#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "tmc_mfc.h"

enum { CP_UTF8 = 65001, CP_ACP = 0, MB_ERR_INVALID_CHARS = 8, CSTR_EQUAL = 2, _SH_DENYNO = 0 };
#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#endif
#ifndef FILE_ATTRIBUTE_DIRECTORY
#define FILE_ATTRIBUTE_DIRECTORY 0x10u
#endif

/// @brief UTF-8 (или Latin-1, `cp` = 28591) → символы. Испорченная последовательность даёт U+FFFD, при
///        `MB_ERR_INVALID_CHARS` — ноль. Без буфера возвращает длину.
inline int MultiByteToWideChar(unsigned cp, unsigned flags, const char *s, int n, wchar_t *to, int)
{
    int k = 0;
    const auto put = [&](wchar_t c) { if (to) to[k] = c; ++k; };
    for (int i = 0; i < n; ) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const int more = c < 0x80 || cp == 28591 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        bool good = more >= 0 && i + more < n;
        uint32_t v = more <= 0 ? c : c & (0x3F >> more);
        for (int j = 1; good && j <= more; ++j) {
            const unsigned char d = static_cast<unsigned char>(s[i + j]);
            good = (d & 0xC0) == 0x80;
            v = (v << 6) | (d & 0x3F);
        }
        if (!good && (flags & MB_ERR_INVALID_CHARS)) return 0;
        put(good ? wchar_t(v) : wchar_t(0xFFFD));
        i += good ? more + 1 : 1;
    }
    return k;
}

/// @brief Символы → UTF-8 (или Latin-1, `cp` = 28591).
inline int WideCharToMultiByte(unsigned cp, unsigned, const wchar_t *s, int n, char *to, int, const char *, int *)
{
    int k = 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t c = uint32_t(s[i]);
        if (cp == 28591) to[k++] = c < 256 ? char(c) : '?';
        else if (c < 0x80) to[k++] = char(c);
        else if (c < 0x800) { to[k++] = char(0xC0 | (c >> 6)); to[k++] = char(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { to[k++] = char(0xE0 | (c >> 12)); to[k++] = char(0x80 | ((c >> 6) & 0x3F)); to[k++] = char(0x80 | (c & 0x3F)); }
        else { to[k++] = char(0xF0 | (c >> 18)); to[k++] = char(0x80 | ((c >> 12) & 0x3F)); to[k++] = char(0x80 | ((c >> 6) & 0x3F)); to[k++] = char(0x80 | (c & 0x3F)); }
    }
    return k;
}

/// @brief Строчная буква: латиница и кириллица, от языка системы не зависит.
inline wchar_t TmcLower(wchar_t c)
{
    return (c >= L'A' && c <= L'Z') || (c >= 0x410 && c <= 0x42F) ? wchar_t(c + 32) : c >= 0x400 && c <= 0x40F ? wchar_t(c + 80) : c;
}
inline int IsCharAlphaW(wchar_t c) { const wchar_t l = TmcLower(c); return (l >= L'a' && l <= L'z') || (l >= 0xC0 && l < 0x530 && l != 0xD7 && l != 0xF7); }
inline void CharLowerBuffW(wchar_t *s, unsigned n) { for (unsigned i = 0; i < n; ++i) s[i] = TmcLower(s[i]); }
inline int CompareStringOrdinal(const wchar_t *a, int na, const wchar_t *b, int nb, int)
{
    for (int i = 0; i < na && i < nb; ++i) {
        const wchar_t x = TmcLower(a[i]), y = TmcLower(b[i]);
        if (x != y) return x < y ? 1 : 3;
    }
    return na < nb ? 1 : na > nb ? 3 : 2;
}

/// @brief Имя файла в UTF-8 для системных вызовов.
inline std::string TmcNarrow(const wchar_t *s)
{
    const int n = int(std::wcslen(s));
    std::string r(size_t(n) * 4, '\0');
    if (n) r.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, s, n, &r[0], 0, nullptr, nullptr)));
    return r;
}
inline DWORD GetFullPathNameW(const wchar_t *s, DWORD max, wchar_t *to, void *)
{
    std::error_code e;
    const std::string p = std::filesystem::absolute(TmcNarrow(s), e).lexically_normal().string();
    if (e || p.size() >= max) return 0;
    return DWORD(MultiByteToWideChar(CP_UTF8, 0, p.data(), int(p.size()), to, 0));
}
inline DWORD GetFileAttributesW(const wchar_t *s)
{
    struct stat d;
    return ::stat(TmcNarrow(s).c_str(), &d) != 0 ? INVALID_FILE_ATTRIBUTES : S_ISDIR(d.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0;
}
inline FILE *_wfsopen(const wchar_t *s, const wchar_t *mode, int) { return std::fopen(TmcNarrow(s).c_str(), TmcNarrow(mode).c_str()); }
inline int DeleteFileW(const wchar_t *s) { return ::unlink(TmcNarrow(s).c_str()) == 0; }
