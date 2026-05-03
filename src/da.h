#ifndef DA_H_
#define DA_H_

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <ctype.h>
#include <stdio.h>

// #################### DYNAMIC ARRAYS #################### 

#define DA_INIT_CAP 1024
#define DA_GROW_RATE 1.5

#define DA(T) \
    struct { \
        size_t count; \
        size_t capacity; \
        T *items; \
    }

#define da_free(da) \
    do { \
        free((da)->items); \
    } while(0)

#define da_reserve(da, expected) \
    do { \
        if((expected) > (da)->capacity) \
        { \
            if((da)->capacity == 0) (da)->capacity = DA_INIT_CAP; \
            while((expected) > (da)->capacity) (da)->capacity *= DA_GROW_RATE; \
            (da)->items = realloc((da)->items, sizeof(*(da)->items) * (da)->capacity); \
            assert((da)->items); \
        } \
    } while(0)

#define da_append(da, item) \
    do { \
        da_reserve(da, (da)->count + 1); \
        (da)->items[(da)->count++] = (item); \
    } while(0)

#define da_append_many(da, arr, n) \
    do { \
        da_reserve(da, (da)->count + (n)); \
        memcpy((da)->items + (da)->count, arr, sizeof(*(da)->items) * (n)); \
        (da)->count += n; \
    } while(0)

#define da_insert(da, item, i) \
    do { \
        assert((i) < (da)->count); \
        da_reserve(da, (da)->count + 1); \
        memmove((da)->items + (i) + 1, (da)->items + (i), sizeof(*(da)->items) * ((da)->count - (i))); \
        (da)->items[i] = (item); \
        (da)->count++; \
    } while(0)

#define da_first(da) (assert((da)->count > 0), (da)->items[0])

#define da_last(da) (assert((da)->count > 0), (da)->items[(da)->count - 1])

#define da_get(da, i) (assert((i) < (da)->count), (da)->items[i])

#define da_swap(da, i, j) \
    do { \
        typeof(*(da)->items) tmp = (da)->items[i]; \
        (da)->items[i] = (da)->items[j]; \
        (da)->items[j] = tmp; \
    } while(0)

#define da_remove_swap(da, i) \
    do { \
        assert((i) < (da)->count); \
        (da)->count--; \
        da_swap(da, i, (da)->count); \
    } while(0)

#define da_remove_del(da, i) \
    do { \
        assert((i) < (da)->count); \
        (da)->count--; \
        (da)->items[i] = (da)->items[(da)->count]; \
    } while(0)

#define da_sort(da, cmp) qsort((da)->items, (da)->count, sizeof(*(da)->items), cmp)

#define da_foreach(name, da) \
    for(typeof((da)->items) name = (da)->items; \
            name < (da)->items + (da)->count; \
            ++name)

#define da_foreach_reverse(name, da) \
    for(typeof((da)->items) name = (da)->count ? ((da)->items + (da)->count - 1) : NULL; \
            (da)->count && name >= (da)->items; \
            --name)

// #################### STRING BUILDERS #################### 

typedef struct {
    size_t count;
    size_t capacity;
    char *items;
} StringBuilder;

typedef struct {
    const char *str;
    size_t len;
} StringView;

#define SV_FMT "%.*s"
#define SV_ARG(sv) (int) sv.len, sv.str

StringBuilder sb_from_cstr(const char *str);
StringBuilder sb_from_sv(const StringView sv);
StringBuilder sb_from_file(const char *path);
int sb_append_file(StringBuilder *sb, const char *path);
void sb_append(StringBuilder *sb, const char *str);
#define sb_free da_free

StringView sv_from_sb(const StringBuilder sb);
StringView sv_chop_by_char(StringView *sv, const char delim);
StringView sv_chop_by_set(StringView *sv, const char *set);
StringView sv_trim(StringView sv);
StringView sv_take_while(StringView *sv, int (*p)(int));
void sv_drop_while(StringView *sv, int (*p)(int));

#endif // DA_H_

#ifdef DA_IMPLEMENTATION

#define DA__ALPH_SIZE 256

StringBuilder sb_from_cstr(const char *str)
{
    const size_t len = strlen(str);
    StringBuilder sb = {0};
    da_append_many(&sb, str, len);
    return sb;
}

StringBuilder sb_from_sv(const StringView sv)
{
    StringBuilder sb = {0};
    da_append_many(&sb, sv.str, sv.len);
    return sb;
}

StringBuilder sb_from_file(const char *path)
{
    StringBuilder sb = {0};
    if(sb_append_file(&sb, path) < 0)
    {
        sb_free(&sb);
        memset(&sb, 0, sizeof(StringBuilder));
        return sb;
    }
    return sb; 
}

int sb_append_file(StringBuilder *sb, const char *path)
{
    FILE *f = fopen(path, "rb");
    if(!f) return -1;

    if(fseek(f, 0, SEEK_END) != 0) goto err;
    off_t n;
    if((n = ftello(f)) < 0) goto err;
    if(fseek(f, 0, SEEK_SET) != 0) goto err;

    da_reserve(sb, sb->count + (size_t) n);
    if(fread(sb->items + sb->count, 1, n, f) != (size_t) n) goto err;
    sb->count += (size_t) n;

    if(ferror(f)) goto err;

    fclose(f);
    return 0; 

err:
    fclose(f);
    return -1;
}

void sb_append(StringBuilder *sb, const char *str)
{
    const size_t len = strlen(str);
    da_append_many(sb, str, len);
}

StringView sv_from_sb(const StringBuilder sb)
{
    return (StringView) {
        .len = sb.count,
        .str = sb.items,
    };
}

StringView sv_chop_by_char(StringView *sv, const char delim)
{
    size_t offset = 0;
    while(offset < sv->len && sv->str[offset] != delim)
    {
        offset++;
    }

    const StringView ret = {sv->str, offset};

    if(offset < sv->len)
    {
        sv->str += offset + 1;
        sv->len -= offset + 1;
    }
    else
    {
        sv->str += offset;
        sv->len -= offset;
    }
    
    return ret;
}

StringView sv_chop_by_set(StringView *sv, const char *set)
{
    bool lookup[DA__ALPH_SIZE] = {0};
    while(*set) lookup[assert(*set < DA__ALPH_SIZE), (unsigned char) *set++] = true;

    size_t offset = 0;
    while(offset < sv->len && !lookup[(unsigned char) sv->str[offset]])
    {
        offset++;
    }

    const StringView ret = {sv->str, offset};

    if(offset < sv->len)
    {
        sv->str += offset + 1;
        sv->len -= offset + 1;
    }
    else
    {
        sv->str += offset;
        sv->len -= offset;
    }
    
    return ret;
}

StringView sv_trim(StringView sv)
{
    size_t left = 0;
    size_t right = sv.len;

    while (left < right && isspace((unsigned char)sv.str[left]))
    {
        left++;
    }

    while (right > left && isspace((unsigned char)sv.str[right - 1]))
    {
        right--;
    }

    return (StringView){
        .str = sv.str + left,
        .len = right - left
    };
}

StringView sv_take_while(StringView *sv, int (*p)(int))
{
    size_t offset = 0;
    while(offset < sv->len && p((unsigned char) sv->str[offset]))
    {
        offset++;
    }

    const StringView ret = {sv->str, offset};

    if(offset < sv->len)
    {
        sv->str += offset + 1;
        sv->len -= offset + 1;
    }
    else
    {
        sv->str += offset;
        sv->len -= offset;
    }
    
    return ret;
}

void sv_drop_while(StringView *sv, int (*p)(int))
{
    size_t offset = 0;
    while(offset < sv->len && p((unsigned char) sv->str[offset]))
    {
        offset++;
    }

    if(offset < sv->len)
    {
        sv->str += offset + 1;
        sv->len -= offset + 1;
    }
    else
    {
        sv->str += offset;
        sv->len -= offset;
    }
}

#endif // DA_IMPLEMENTATION

/*
    Revision history:

        1.0.0 (2026-05-1) First release
*/

/*

MIT License

Copyright (c) 2026 Emanuel Schäffer

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/
