#define HEAP_IMPLEMENTATION
#include "heap.h"

#define ARENA_IMPLEMENTATION
#include "arena.h"

#define CRC32_IMPLEMENTATION
#include "crc32.h"

#define DA_IMPLEMENTATION
#include "da.h"

#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <ctype.h>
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
    uint32_t original_size;
    uint32_t compressed_size;
    uint32_t checksum;
} Header;

typedef struct __attribute__((packed)) {
    uint8_t symbol;
    uint8_t code_len;
    uint32_t code;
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

Node* build_huffman_tree(const StringView sv, Arena *arena)
{
    Heap(Node*) heap = {
        .cmp = cmp_node
    };

    int freq[ALPH_SIZE] = {0};
    for(size_t i = 0; i < sv.len; ++i)
    {
        freq[(unsigned char) sv.str[i]]++;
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

    return out;
}

void dump_tree_dot_impl(const Node *root)
{
    if (!root) return;

    printf("  \"%p\" [label=\"%c:%d\"];\n",
           (void*)root,
           isprint((unsigned char)root->c) && root->c != '"' ? root->c : '.',
           root->count);

    if (root->l)
    {
        printf("  \"%p\" -> \"%p\" [label=\"0\"];\n",
               (void*)root,
               (void*)root->l);
        dump_tree_dot_impl(root->l);
    }

    if (root->r)
    {
        printf("  \"%p\" -> \"%p\" [label=\"1\"];\n",
               (void*)root,
               (void*)root->r);
        dump_tree_dot_impl(root->r);
    }
}

void dump_tree_dot(const Node *root)
{
    printf("digraph Tree {\n");
    dump_tree_dot_impl(root);
    printf("}\n");
}

uint32_t bits_to_u32(const char *bits)
{
    uint32_t ret = 0;
    while (*bits)
    {
        ret = (ret << 1) | (*bits == '1');
        bits++;
    }

    return ret;
}

CodeTable serialize_huffman_codes(char **lookup, const size_t lookup_len)
{
    CodeTable table = {0};
    for(size_t i = 0; i < lookup_len; ++i)
    {
        if(lookup[i])
        {
            TableEntry entry = {
                .symbol = (uint8_t) i, 
                .code_len = strlen(lookup[i]),
                .code = bits_to_u32(lookup[i]),
            };
            da_append(&table, entry);
        }             
    }

    return table;
}

BitBuilder huffman_encode(const StringView input, char **lookup)
{
    BitBuilder encoded = {0};
    uint8_t byte = 0;
    int bc = 0;

    for(size_t i = 0; i < input.len; ++i)
    {
        const int c = (unsigned char) input.str[i];
        const char *bits = lookup[c];
        while (*bits)
        {
            byte = (byte << 1) | (*bits == '1');
            bc++;

            if (bc == 8)
            {
                da_append(&encoded, byte);
                byte = 0;
                bc = 0;
            }
            bits++;
        }
    }

    if (bc > 0)
    {
        byte <<= (8 - bc);
        da_append(&encoded, byte);
    }

    return encoded;
}

Header make_header(const size_t original_size,
                   const size_t compressed_size,
                   const size_t symbol_count,
                   const uint32_t checksum)
{
    return (Header) {
        .magic = {'H','U','F','1'},
        .version = 0x01,
        .flags = 0,
        .symbol_count = (uint16_t)symbol_count,
        .original_size = (uint32_t)original_size,
        .compressed_size = (uint32_t)compressed_size,
        .checksum = checksum,
    };
}

void encode(const StringView input, Arena *arena, FILE *fout)
{
    const Node *root = build_huffman_tree(input, arena);

    char *lookup[ALPH_SIZE] = {0};
    StringBuilder sb = {0};
    huffman_build_lookup(root, &sb, arena, lookup);
    sb_free(&sb);

    const CodeTable table = serialize_huffman_codes(lookup, ARRAY_LEN(lookup));
    const BitBuilder encoded = huffman_encode(input, lookup);

    const Header header = make_header(
        input.len,
        encoded.count,
        table.count,
        crc32((uint8_t *)encoded.items, encoded.count, 0)
    );

    fwrite(&header, 1, sizeof(Header), fout);
    fwrite(table.items, sizeof(*table.items), table.count, fout);
    fwrite(encoded.items, 1, encoded.count, fout);

    da_free(&table);
    da_free(&encoded);
}

int cmp_entry(const void *a, const void *b)
{
    const TableEntry *ea = a;
    const TableEntry *eb = b;

    if (ea->code_len != eb->code_len)
        return ea->code_len - eb->code_len;

    return ea->symbol - eb->symbol;
}

Node* build_decoding_tree(const TableEntry *entries, const size_t entry_len, Arena *arena)
{
    Node *root = arena_alloc(arena, sizeof(Node)); 
    memset(root, 0, sizeof(Node));

    for(size_t i = 0; i < entry_len; ++i)
    {
        const TableEntry entry = entries[i];
        Node *cur = root;

        for(int j = (int) entry.code_len - 1; j >= 0; --j)
        {
            const uint32_t bit = (entry.code >> j) & 1;
            if(bit == 0)
            {
                if(!cur->l)
                {
                    cur->l = arena_alloc(arena, sizeof(Node));
                    memset(cur->l, 0, sizeof(Node));
                }

                cur = cur->l;
            }
            else
            {
                if(!cur->r)
                {
                    cur->r = arena_alloc(arena, sizeof(Node));
                    memset(cur->r, 0, sizeof(Node));
                }

                cur = cur->r;
            }
        }

        cur->c = entry.symbol;
    }

    return root;
}

void huffman_decode(
        const uint8_t *data, 
        const size_t data_len, 
        const size_t original_size, 
        const Node *root,
        StringBuilder *sb)
{
    const Node *c = root;
    for(size_t i = 0; i < data_len; ++i)
    {
        const uint8_t byte = data[i];
        for(int b = 7; b >= 0; --b)
        {
            const uint8_t bit = (byte >> b) & 1; 

            c = bit ? c->r : c->l;

            if (!c->l && !c->r)
            {
                da_append(sb, (char)c->c);

                if (sb->count == original_size)
                    return;

                c = root;
            }
        } 
    }

    if (!c->l && !c->r)
    {
        da_append(sb, (char)c->c);
    }
}

void decode(const StringView input, Arena *arena, FILE *fout)
{
    const Header *header = (Header *) input.str;
    const uint8_t *data = (uint8_t *) (input.str + sizeof(Header) + (sizeof(TableEntry) * header->symbol_count));
    const uint32_t crc = crc32(data, header->compressed_size, 0);
    if(crc != header->checksum)
    {
        fprintf(stderr, "ERROR: data has been altered!");    
        exit(1);
    }

    TableEntry *entries = (TableEntry *) (input.str + sizeof(Header));
    qsort(entries, header->symbol_count, sizeof(TableEntry), cmp_entry);
    Node *root = build_decoding_tree(entries, header->symbol_count, arena);
    StringBuilder sb = {0};
    huffman_decode(data, header->compressed_size, header->original_size, root, &sb);
    
    fwrite(sb.items, 1, sb.count, fout);

    da_free(&sb);    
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

    Arena *arena = arena_new();

    ProgramOpts opts = {0};
    parse_args(argc, argv, &opts);

    const char *output = opts.output ? opts.output : "out.huf";
    FILE *fout = fopen(output, "wb");

    const StringBuilder input = sb_from_file(opts.input);

    if(opts.mode == ENCODE)
    {
        encode(sv_from_sb(input), arena, fout);
    }
    else if(opts.mode == DECODE)
    {
        decode(sv_from_sb(input), arena, fout);        
    }

    sb_free(&input);
    fclose(fout);

    arena_free(arena);

    return 0;
}
