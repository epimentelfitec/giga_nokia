import testes.roda as roda, time
roda.U = 'http://127.0.0.1:8781'
print(roda.req('POST', '/api/connect', dict(sim=True, usebox=True))['conn'])
j, pts = roda.roda('BT_19', dict(serie='SN-1'))
ts = [p[0] for p in pts]
print('pontos recebidos pela página:', len(pts), '· leituras (n):', j['n'], '· tempo em ordem:', all(a < b for a, b in zip(ts, ts[1:])))
import urllib.request
csv = urllib.request.urlopen(roda.U + '/dl/' + j['end']['csv']).read().decode('utf-8-sig').splitlines()
print('linhas do CSV:', len(csv) - 1, '· status:', j['end']['status'][:80])
print('critério Comunicação:', j['end']['crit'][0] if j['end']['crit'] else None)
rel = urllib.request.urlopen(roda.U + '/dl/' + j['end']['doc']).read().decode()
import re; m = re.search(r'1 a cada (\d+) leituras', rel); print('nota no relatório:', m.group(0) if m else 'NÃO ACHOU', '· tamanho do relatório', len(rel))
