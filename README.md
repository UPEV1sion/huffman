# Huffman Coding in C

This repository contains a Huffman Coding implementation in pure C.
It uses three of my own header-only-libraries.

## Quick Start

To build simply run:
```console
$ ./build.sh
```

which produces the `huffman` executable.

## Usage

```console
    -e/--encode     encode a given file
    -d/--decode     decode a given file
    -r/--raw        store metadata and encoded data seperatly
    -o/--output     specify an output name
```

```console
$ ./huffman -e <file> -o <output>
```

```console
$ ./huffman -d <file> -o <output>
```

## `.huf` file structure explained

```text
[Header]
  "HUF1"                            (4 bytes)
  version                           (1 byte)
  flags                             (1 byte)
  symbol_count                      (2 bytes)
  original_size                     (4 bytes)
  compressed_size                   (4 bytes)
  checksum (CRC32, bitstream only)  (4 bytes)

[Code Table]
  repeat symbol_count times:
     symbol                         (1 byte)
     code_length                    (1 byte)
     code                           (4 bytes)

[Bitstream]
  compressed data                   (variable)
```
