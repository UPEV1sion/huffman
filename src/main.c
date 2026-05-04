#define HEAP_IMPLEMENTATION
#include "heap.h"

#define ARENA_IMPLEMENTATION
#include "arena.h"

#define CRC32_IMPLEMENTATION
#include "crc32.h"

#include "da.h"

#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>

#define ALPH_SIZE 256
#define ARRAY_LEN(a)(sizeof(a)/sizeof(a[0]))
#define shift_args(argc, argv) ((argc)--, *(argv)++)

typedef struct {
    char *input;
    char *output;
    enum {
        DECODE,
        ENCODE,
    } mode;
} ProgramOpts;

typedef struct Node Node;
struct Node {
    int count;
    char c;
    Node *l, *r;
};

typedef struct __attribute__((packed)) {
    char magic[4];
    uint8_t version;
    uint8_t flags;
    uint16_t symbol_count;
    uint32_t orignal_size;
    uint32_t compressed_size;
    uint32_t checksum;
} Header;

typedef struct __attribute__((packed)) {
    uint8_t symbol, code_len;
} TableEntry;

typedef struct {
    size_t count;
    size_t capacity;
    TableEntry *items;
} CodeTable;

typedef struct {
    size_t count;
    size_t capacity;
    uint8_t *items;
} BitBuilder;

int cmp_node(const void *a, const void *b)
{
    const Node * const *ca = a;
    const Node * const *cb = b;

    if((*ca)->count != (*cb)->count)
        return (*cb)->count - (*ca)->count;

    return (*cb)->c - (*ca)->c;
}

void huffman_build_lookup(const Node *root, StringBuilder *sb, Arena *arena, char **lookup)
{
    if(!root) return; 

    if(!root->l && !root->r)
    {
        da_reserve(sb, sb->count + 1);
        sb->items[sb->count] = '\0';
        lookup[(int) root->c] = arena_strdup(arena, sb->items);
        return;
    }

    da_append(sb, '0');
    huffman_build_lookup(root->l, sb, arena, lookup);
    sb->count--;

    da_append(sb, '1');
    huffman_build_lookup(root->r, sb, arena, lookup);
    sb->count--;
}

Node* build_huffman_tree(FILE *f, Arena *arena)
{
    Heap(Node*) heap = {
        .cmp = cmp_node
    };

    int freq[ALPH_SIZE] = {0};
    int c;
    while((c = fgetc(f)) != EOF)
    {
        freq[c]++;
    }

    for(size_t i = 0; i < ARRAY_LEN(freq); ++i)
    {
        if(freq[i] > 0) 
        {
            Node *n = arena_alloc(arena, sizeof(Node));
            *n = (Node) {
                .count = freq[i],
                .c = (unsigned char) i,
                .l = NULL,
                .r = NULL,
            };
            heap_insert(&heap, n);   
        }
    }

    while(heap.count > 1)
    {
        Node *out1, *out2;
        heap_pop(&heap, &out1);
        heap_pop(&heap, &out2);

        Node *parent = arena_alloc(arena, sizeof(Node));
        *parent = (Node) {
            .c = 0, 
            .count = (out1->count + out2->count),
            .l = out1,
            .r = out2,
        };
        heap_insert(&heap, parent); 
    }

    Node *out;
    heap_pop(&heap, &out);
    heap_free(&heap);
    fseek(f, 0, SEEK_SET);

    return out;
}


void huffman_encode(FILE *fin, BitBuilder *encoded, char **lookup)
{
    uint8_t byte = 0;
    int bc = 0;

    int c;
    while ((c = fgetc(fin)) != EOF)
    {
        const char *bits = lookup[c];
        while (*bits)
        {
            byte = (byte << 1) | (*bits == '1');
            bc++;

            if (bc == 8)
            {
                da_append(encoded, byte);
                byte = 0;
                bc = 0;
            }
            bits++;
        }
    }

    if (bc > 0)
    {
        byte <<= (8 - bc);
        da_append(encoded, byte);
    }
}

Header header_stub(void)
{
    return (Header) {
        .magic = {'H','U','F','1'},
        .version = 0x01,
        .flags = 0,
    };
}

void parse_args(int argc, char **argv, ProgramOpts *opts)
{
    while(argc > 0)
    {
        const char *flag = shift_args(argc, argv);
        if(0 == strcmp("-d", flag) || 0 == strcmp("--decode", flag))
        {
            if(argc <= 0)
            {
                fprintf(stderr, "ERROR: expected decode argument\n");
                exit(1);
            }

            opts->mode = DECODE;
            opts->input = shift_args(argc, argv);
        }
        else if(0 == strcmp("-e", flag) || 0 == strcmp("--encode", flag))
        {
            if(argc <= 0)
            {
                fprintf(stderr, "ERROR: expected encode argument\n");
                exit(1);
            }

            opts->mode = ENCODE;
            opts->input = shift_args(argc, argv);
        }
        else if(0 == strcmp("-o", flag) || 0 == strcmp("--output", flag))
        {
            if(argc <= 0)
            {
                fprintf(stderr, "ERROR: expected output argument\n");
                exit(1);
            }

            opts->output = shift_args(argc, argv);
        }
    }
}

int main(int argc, char **argv)
{
    const char *program = shift_args(argc, argv);
    if(argc <= 0)
    {
        fprintf(stderr, "USAGE: %s <file>\n", program);
        return 1;
    }

    ProgramOpts opts = {0};
    parse_args(argc, argv, &opts);

    FILE *fin  = fopen(opts.input, "rb");
    const char *output = opts.output ? opts.output : "out.huf";
    FILE *fout = fopen(output, "wb");
    Arena *arena = arena_new();

    Node *root = build_huffman_tree(fin, arena);

    if(opts.mode == ENCODE)
    {
        char *lookup[ALPH_SIZE] = {0};
        StringBuilder sb = {0};
        huffman_build_lookup(root, &sb, arena, lookup);
        sb_free(&sb);

        Header header = header_stub();
        CodeTable table = {0};
        for(size_t i = 0; i < ARRAY_LEN(lookup); ++i)
        {
            if(lookup[i])
            {
                TableEntry entry = {
                    .symbol = (uint8_t) i, 
                    .code_len = strlen(lookup[i]),
                };
                da_append(&table, entry);
                header.symbol_count++;
            }             
        }
        da_free(&table);

        header.checksum = crc32((uint8_t*) &header, sizeof(Header) - 4, 0);
        fwrite(&header, 1, sizeof(Header), fout);

        BitBuilder encoded = {0};
        huffman_encode(fin, &encoded, lookup);
        printf("encoded.count = %zu\n", encoded.count);
        header.checksum = crc32((uint8_t *) encoded.items, encoded.count, header.checksum);
        printf("%x\n", header.checksum);
        fwrite(encoded.items, 1, encoded.count, fout);
    }

    arena_free(arena);
    fclose(fin);
    fclose(fout);

    return 0;
}
