#!/bin/sh

echo `ls ../../build/apps/temporal*-*` | xargs -n 1 basename
