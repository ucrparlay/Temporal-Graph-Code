#!/bin/sh

ls run_bench-* | sed 's/run_bench//g' | cut -d- -f2- | cut -d. -f1
