#!/bin/bash

if [ "$#" -lt 1 ]; then
    echo "Error: missing port parameter."
    echo "Usage: $0 <port>"
    exit 1
fi

cmake .
make 
./server $1

