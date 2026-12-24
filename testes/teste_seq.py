import testes.roda as roda, time
R = roda.req
print(R('POST', '/api/connect', dict(sim=True, usebox=True))['conn'])
R('POST', '/api/jiga/painel', dict(acao='adapt', on=True))
print(R('POST', '/api/seq/start', dict(ids=['CAL_00', 'BT_00', 'BT_12b', 'BT_17'], serie='SN-42', jira='PROJ-9', operador='Eduardo', sem_placa=False, arb_auto=True, report=True, osc={'on': False})))
def espera(cond, t=120):
    t0 = time.time()
    while time.time() - t0 < t:
        j = R('GET', '/api/poll?since=99999&run=0'); q = j['seq']
        if cond(q, j): return q, j
        time.sleep(0.5)
    return q, j
q, j = espera(lambda q, j: q['state'] == 'pausa'); print('1)', q['state'], '|', q['msg'][:160], '| resultados', [(r['id'], r['res']) for r in q['results']])
R('POST', '/api/seq/go', {})
q, j = espera(lambda q, j: q['state'] == 'pausa' and q['idx'] == 2); print('2)', q['state'], q['idx'], '|', q['msg'][:200])
R('POST', '/api/seq/go', {}); time.sleep(1.5)
q, j = espera(lambda q, j: True, 2); print('3) sem tirar as pontes:', q['state'], '|', q['msg'][:120])
print('  desmarcar pontes:', R('POST', '/api/jiga/painel', dict(acao='adapt', on=False))); R('POST', '/api/seq/go', {})
q, j = espera(lambda q, j: q['state'] not in ('rodando', 'pausa'), 200)
print('4)', q['state'], '|', q['msg'], '| doc', q['doc'])
for r in q['results']: print('    ', r['id'], r['res'], '·', r['status'][:70])
import urllib.request
h = urllib.request.urlopen(roda.U + '/dl/' + q['doc']).read().decode()
print('relatório da sequência:', 'RESULTADO PRELIMINAR DA SEQUÊNCIA' in h, len(h))
print(R('POST', '/api/hist', dict(serie='sn-42'))['rows'][-1])
