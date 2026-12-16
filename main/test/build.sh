#!/bin/zsh
# Run this script to build and run the tests in /main/test.c
# Image outputs of these test will be in /test_output

mkdir -p build
cd build
cmake -DRUN_MY_TESTS=ON ../.. || exit 1
make || exit 1
./tests