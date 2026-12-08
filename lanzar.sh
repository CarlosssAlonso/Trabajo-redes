#!/bin/bash

./servidor

./cliente localhost TCP ordenes.txt
./cliente localhost UDP ordenes.txt
