#!/bin/sh
# Onion OS runs this from Apps. The records and the last run's log stay in this folder.
cd "$(dirname "$0")" || exit 1

# If the picture shows upside down, add --no-rotate to the line below.
./zentris > zentris.log 2>&1
