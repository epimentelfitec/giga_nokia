"""FW2.0.6: a conexão com a fonte/carga cai (RST) e o próximo comando reabre sozinho.
Precisa do vxi11_falso.py rodando (porta 111: administrador) e do servidor (placa ou PC) em BANCADA_URL."""
import time, testes.roda as roda
R = roda.req
c = R('POST', '/api/connect', dict(dp='127.0.0.2', dl='127.0.0.3', sim=False, usebox=True))
print('conectar:', c.get('conn') or c)
time.sleep(1.5)
open('/tmp/vxi11_derruba', 'w').close(); time.sleep(0.5)
b = R('POST', '/api/bancada', {})
linhas = {r[0]: r[3] for r in b['rows']}
print('Fonte :', linhas.get('Fonte DP2031')); print('Carga :', linhas.get('Carga DL3031'))
time.sleep(1.5)
j = R('GET', '/api/poll?since=0&run=0&oscv=0'); print('ao vivo:', j.get('live'), j.get('live_err'))
ok = 'reaberta 1' in (linhas.get('Fonte DP2031') or '') and 'reaberta 1' in (linhas.get('Carga DL3031') or '') and j.get('live')
print('QUEDA E RECONEXÃO:', 'OK' if ok else 'FALHOU')
