#!/usr/bin/env sh

set -xe

gcc -Wall -Wextra -pedantic -ggdb -o huffman src/main.c
