#!/bin/bash
# Copy common/messages.h into both sketch folders (Arduino only compiles files inside a sketch folder)
cd "$(dirname "$0")/.."
cp common/messages.h node/messages.h
cp common/messages.h gateway/messages.h
echo "messages.h synced to node/ and gateway/"
