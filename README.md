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
    -o/--output     specify an output name
```

```console
$ ./huffman -e <file> -o <output>
```

```console
$ ./huffman -d <file> -o <output>
```

