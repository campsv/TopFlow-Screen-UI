#!/usr/bin/env python3
"""Stands in for "iw dev X station dump": counters grow by 1.5 MB/s down and 100 kB/s up."""
import sys, time
assert sys.argv[1:] == ['dev', 'wlan0', 'station', 'dump'], sys.argv
t = time.time() % 100000
for k, m in enumerate(('02:00:00:00:00:01', 'a4:83:e7:11:22:33')):
    print(f"""Station {m} (on wlan0)
\tinactive time:\t25800 ms
\trx bytes:\t{int(1000 + t * 100000 * (k == 0))}
\trx packets:\t228916
\ttx bytes:\t{int(5000 + t * 1500000 * (k == 0))}
\ttx packets:\t206201
\tsignal:  \t-51 dBm
\tsignal avg:\t-50 [-50, -50, 0, 0] dBm
\ttx bitrate:\t1080.6 MBit/s 80MHz EHT-MCS 10 EHT-NSS 2 EHT-GI 0
\trx bitrate:\t1080.6 MBit/s 80MHz EHT-MCS 10 EHT-NSS 2 EHT-GI 0
\tconnected time:\t6675 seconds""")
