import roda, time, json, threading, urllib.request
R = roda.req
def ok(c, m): print(('  OK  ' if c else '  FALHA ') + m)
# 1) erros antes de conectar
e = R('POST', '/api/start', dict(id='BT_00')); ok(e.get('erro', '').startswith('Clique em Conectar'), 'start sem conexão → ' + e.get('erro', ''))
e = R('POST', '/api/jiga/painel', dict(acao='sw', on=True)); ok('Conectar' in e.get('erro', ''), 'painel sem conexão → ' + e.get('erro', ''))
e = R('POST', '/api/start', dict(id='XX')); ok(e.get('erro') == 'Ensaio não encontrado.', 'ensaio inexistente')
r = urllib.request.Request(roda.U + '/api/init'); 
try: urllib.request.urlopen(r); ok(False, 'sem X-Bancada devia dar 403')
except urllib.error.HTTPError as x: ok(x.code == 403, 'sem X-Bancada → 403')
r = urllib.request.Request(roda.U + '/', headers={'Host': 'evil.example.com'})
try: urllib.request.urlopen(r); ok(False, 'Host estranho devia dar 403')
except urllib.error.HTTPError as x: ok(x.code == 403, 'Host estranho (DNS rebinding) → 403')
# 2) conectar (sim + caixa) e painel
print(R('POST', '/api/connect', dict(sim=True, usebox=True))['conn'])
e = R('POST', '/api/jiga/painel', dict(acao='rel', mask=0x0C)); ok('proibido' in e.get('erro', ''), 'K3+K4 → ' + e.get('erro', ''))
e = R('POST', '/api/jiga/painel', dict(acao='rel', mask=0x21)); ok('proibido' in e.get('erro', ''), 'K1+K6 → ' + e.get('erro', ''))
print('  ', R('POST', '/api/jiga/painel', dict(acao='rel', mask=0x41))['msg'])
print('  ', R('POST', '/api/jiga/painel', dict(acao='sw', on=True))['msg'])
print('  ', R('POST', '/api/jiga/painel', dict(acao='fonte', on=True, v=12, i=0.5))['msg'])
print('  ', R('POST', '/api/jiga/painel', dict(acao='carga', on=True, i=0.3))['msg'])
J = R('GET', '/api/jiga'); ok(J['painel']['mask'] == 0x41 and J['box']['sw'], f"estado jiga mask={J['painel']['mask']:02X} sw={J['box']['sw']} live={J['live']}")
e = R('POST', '/api/jiga/painel', dict(acao='adapt', on=True)); print('  ', e['msg'])
J = R('GET', '/api/jiga'); ok(not (J['painel']['mask'] & 1), 'pontes soltaram o -QA1')
e = R('POST', '/api/jiga/painel', dict(acao='rel', mask=0x01)); ok('pontes' in e.get('erro', ''), 'pontes bloqueiam K1 → ' + e.get('erro', '')[:60])
print('  ', R('POST', '/api/jiga/painel', dict(acao='safe'))['msg'])
e = R('POST', '/api/jiga/painel', dict(acao='trigteste')); ok('Osciloscópio' in e.get('erro', ''), 'trigteste sem osc → ' + e.get('erro', '')[:60])
e = R('POST', '/api/jiga/start', dict(modo='sem')); ok('etapa 3' in e.get('erro', ''), 'roteiro → etapa 3')
e = R('POST', '/api/jiga/caluso', dict(uso='leituras')); ok('Ainda não há calibração' in e.get('erro', ''), 'caluso sem calibração')
# 3) diagnóstico, bancada, histórico
d = R('POST', '/api/diag', {}); ok(len(d['rows']) > 20 and d['sim'], f"diag {sum(1 for x in d['rows'] if x[0])}/{len(d['rows'])}")
bq = R('POST', '/api/bancada', {}); print('   bancada:', [r[0] for r in bq['rows']], '·', bq['cal'])
# 4) parar no meio → Interrompido · PARCIAL
st = R('POST', '/api/start', dict(id='BT_00', params={})); time.sleep(4)
e = R('POST', '/api/connect', dict(sim=True)); ok(e.get('erro') == 'Aguarde o fim do ensaio.', 'connect durante ensaio → ' + str(e.get('erro')))
e = R('POST', '/api/jiga/painel', dict(acao='sw', on=True)); ok('ensaio' in e.get('erro', ''), 'painel durante ensaio → ' + str(e.get('erro')))
R('POST', '/api/stop', {}); time.sleep(2.5)
j = R('GET', '/api/poll?since=0&run=0'); ok(not j['running'] and j['end']['status'].startswith('Interrompido') and 'PARCIAL' in j['end']['status'], 'parar → ' + j['end']['status'][:90])
# 5) watchdog: sem sondar por 15 s → PARADO
st = R('POST', '/api/start', dict(id='BT_00', params={})); time.sleep(17.5)
j = R('GET', '/api/poll?since=0&run=0'); time.sleep(2); j = R('GET', '/api/poll?since=0&run=0')
ok(not j['running'] and 'Interrompido' in j['end']['status'], 'página parada 15 s → ' + j['end']['status'][:60])
h = R('POST', '/api/hist', dict(serie='')); ok(len(h['rows']) >= 2, f"histórico {len(h['rows'])} linhas: " + ', '.join(r['resultado'] for r in h['rows']))
