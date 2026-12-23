#!/bin/sh
# usage: ab.sh FILE.vvp ROUNDS PREFIX...   (user time of vvp for each install prefix)
file=$1; rounds=$2; shift 2
i=0
while [ $i -lt $rounds ]; do
  for prefix in "$@"; do
    /usr/bin/env bash -c "TIMEFORMAT='$prefix %U'; time $prefix/bin/vvp -n $file >/dev/null 2>&1"
  done
  i=$((i+1))
done 2>&1 | sort | awk '{ if (!($1 in m) || $2 < m[$1]) m[$1] = $2 } END { for (p in m) print p, m[p] }'
