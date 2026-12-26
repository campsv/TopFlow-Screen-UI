#!/usr/bin/env python3
"""Stands in for curl in the simulation: answers the outside sites that the 检测 pages ask. No network."""
import json, sys, time, random, hashlib
a = sys.argv[1:]
url = a[a.index('--url') + 1]
way = int(a[a.index('--way') + 1])
post = a[a.index('--data-raw') + 1] if '--data-raw' in a else ''
keep = '/dev/null' not in a
host = url.split('/')[2]
fmt = a[a.index('-w') + 1]
if way == 4: way = 1 if any(x in host for x in ('claude', 'openai', 'chatgpt', 'anthropic')) else 0
IPS = ['203.0.113.61', '198.51.100.27', '192.0.2.88', '203.0.113.24']
LOC = [('HK', 'HKG'), ('US', 'SEA'), ('CN', 'HKG'), ('JP', 'NRT')]
ip, (cc, colo) = IPS[way], LOC[way]
time.sleep(random.uniform(.05, .25))
code, body, err = 200, '<html>ok</html>', 0
J = lambda o: json.dumps(o, ensure_ascii=False)
def ipin(d='198.51.100.27'):
    for x in url.replace('?', '/').replace('=', '/').replace('&', '/').split('/'):
        if x.count('.') == 3 and x.replace('.', '').isdigit(): return x
    return d
G = {'203.0.113.61': ('HK', 'Hong Kong', 'CMHK', 64501, 'Asia/Hong_Kong', 1), '198.51.100.27': ('US', 'Seattle', 'T-Mobile USA <b>x</b>', 64502, 'America/Los_Angeles', 1), '192.0.2.88': ('CN', 'Guangzhou', 'China Mobile', 64503, 'Asia/Shanghai', 1), '203.0.113.24': ('JP', 'Tokyo', 'Example Hosting', 64504, 'Asia/Tokyo', 0)}
if 'cdn-cgi/trace' in url:
    body = f'fl=1\nh={host}\nip={ip}\nts=1\ncolo={colo}\nsliver=none\nhttp=http/2\nloc={cc}\ntls=TLSv1.3\nsni=plaintext\nwarp=off\ngateway=off\nkex=X25519MLKEM768\n'
elif host == 'api.ipapi.is':
    q = ipin(); c, t, o, n, z, m = G.get(q, G['198.51.100.27'])
    body = J({'ip': q, 'is_mobile': bool(m), 'is_datacenter': not m, 'is_vpn': not m, 'is_proxy': False, 'is_tor': False, 'is_abuser': False, 'is_crawler': False, 'company': {'name': o, 'type': 'isp' if m else 'hosting', 'abuser_score': '0.0012 (Low)', 'network': '1.0.0.0 - 1.0.0.255'}, 'abuse': {'email': 'abuse@example.com'}, 'asn': {'asn': n, 'org': o, 'route': q.rsplit('.', 1)[0] + '.0/24', 'country': c.lower()}, 'location': {'country': c, 'country_code': c, 'state': 'S', 'city': t, 'latitude': 47.6, 'longitude': -122.3, 'timezone': z}})
elif host == 'ip-api.com':
    q = ipin(); c, t, o, n, z, m = G.get(q, G['198.51.100.27'])
    body = J({'status': 'success', 'countryCode': c, 'city': t, 'regionName': 'R', 'lat': 47.6, 'lon': -122.3, 'timezone': z, 'isp': o, 'as': f'AS{n} x', 'mobile': bool(m), 'proxy': False, 'hosting': not m, 'reverse': ''})
elif host == 'ipwho.is':
    q = ipin(); c, t, o, n, z, m = G.get(q, G['198.51.100.27']); body = J({'success': True, 'country_code': c, 'city': t, 'connection': {'asn': n, 'isp': o}, 'timezone': {'id': z}})
elif host == 'proxycheck.io':
    q = ipin(); c, t, o, n, z, m = G.get(q, G['198.51.100.27']); body = J({'status': 'ok', q: {'type': 'Wireless' if m else 'VPN', 'proxy': 'no' if m else 'yes', 'vpn': 'no' if m else 'yes', 'risk': 0 if m else 66}})
elif host == 'myip.ipip.net': body = J({'ret': 'ok', 'data': {'ip': IPS[2], 'location': ['中国', '广东', '广州', '', '移动']}})
elif url.endswith('/v1/models'): code = 401; body = '{"error":{"message":"Missing bearer"}}'
elif url == 'https://claude.ai/login': code = 403; body = '<title>Just a moment...</title>'
elif host == 'bash.ws': body = J([{'ip': IPS[0], 'country': 'HK', 'type': 'ip', 'asn': 'AS1'}, {'ip': '203.0.113.140', 'country': 'HK', 'type': 'dns', 'asn': 'AS13335 Cloudflare'}, {'ip': '192.0.2.53', 'country': 'CN', 'type': 'dns', 'asn': 'China Mobile'}, {'type': 'conclusion', 'ip': 'x'}]) if 'json' in url else 'abc123def'
elif host == 'api.globalping.io':
    C = [('Hong Kong', 'AS'), ('Tokyo', 'AS'), ('Los Angeles', 'NA'), ('London', 'EU'), ('Sydney', 'OC')]
    body = J({'id': 'm1', 'probesCount': 5}) if post else J({'id': 'm1', 'status': 'finished', 'results': [{'probe': {'city': c, 'continent': k, 'country': 'X', 'network': 'Net & Co'}, 'result': {'status': 'finished', 'stats': {'min': 2.1, 'avg': 3.3 + i * 9, 'max': 60, 'loss': 0}} if i != 3 else {'status': 'failed', 'rawOutput': 'x'}} for i, (c, k) in enumerate(C)]})
elif url.endswith('/api/v2/summary.json'):
    if 'replicate' in host: code = 404; body = 'no'
    elif 'sendgrid' in host: body = J({'status': {'indicator': 'minor', 'description': 'Minor'}, 'components': [{'name': 'Mail', 'status': 'degraded_performance'}], 'incidents': [{'name': 'Mail send delays', 'started_at': '2026-12-22T05:52:00Z', 'incident_updates': [{'body': 'We are <b>looking</b>'}]}]})
    else: body = J({'status': {'indicator': 'none', 'description': 'All Systems Operational'}, 'components': []})
elif url.endswith('incidents.json'): body = J({'incidents': [{'name': 'Elevated errors', 'started_at': '2026-12-20T05:52:00Z', 'resolved_at': '2026-12-20T06:40:00Z', 'impact': 'minor'}]})
elif host == 'rdap.org':
    if '/domain/' in url: body = J({'ldhName': 'EXAMPLE.COM', 'status': ['client transfer prohibited', 'client hold'], 'events': [{'eventAction': 'registration', 'eventDate': '1995-08-14T04:00:00Z'}, {'eventAction': 'expiration', 'eventDate': '2027-08-13T04:00:00Z'}], 'nameservers': [{'ldhName': 'A.IANA-SERVERS.NET'}], 'secureDNS': {'delegationSigned': True}, 'entities': [{'roles': ['registrar'], 'vcardArray': ['vcard', [['version', {}, 'text', '4.0'], ['fn', {}, 'text', 'RESERVED-IANA']]]}]})
    else: body = J({'name': 'NET-1', 'startAddress': '1.1.1.0', 'endAddress': '1.1.1.255', 'startAutnum': 15169, 'endAutnum': 15169, 'port43': 'whois.arin.net', 'cidr0_cidrs': [{'v4prefix': '1.1.1.0', 'length': 24}], 'country': 'AU', 'events': [], 'entities': []})
elif 'dns-query' in url: body = 'x'
elif way == 2 and any(x in host for x in ('google', 'youtube', 'x.com', 'facebook', 'telegram')): code = 0; err = 28; body = ''
c = random.uniform(.02, .2)
sys.stdout.write((body if keep else '') + fmt.replace('%{http_code}', '%03d' % code).replace('%{time_connect}', '%.4f' % c).replace('%{time_appconnect}', '%.4f' % (c * 2)).replace('%{time_starttransfer}', '%.4f' % (c * 4)).replace('%{time_total}', '%.4f' % (c * 5)).replace('%{exitcode}', str(err)).replace('%{local_port}', '0').replace('%{size_download}', str(len(body))).replace('%{http_version}', '2').replace('%{remote_ip}', '192.0.2.1').replace('\\n', '\n'))
