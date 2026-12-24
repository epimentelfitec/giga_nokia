"""FW2.1.0: captura do osciloscópio MSO22 (simulado ou o MSO22 falso do vxi11_falso.py).
Uso: python3 teste_osc.py [sim|real] [ensaio …]   (real: precisa do vxi11_falso.py, com o MSO22 falso em 127.0.0.4)"""
import json, sys, time, urllib.request, testes.roda as roda
R = roda.req
modo = sys.argv[1] if len(sys.argv) > 1 else 'sim'
ids = sys.argv[2:] or ['BT_00']
con = dict(sim=True, usebox=True, useosc=True) if modo == 'sim' else dict(dp='127.0.0.2', dl='127.0.0.3', osc='127.0.0.4', useosc=True, sim=False, usebox=True)
import os
if os.environ.get('SEM_CAIXA'): con['usebox'] = False
c = R('POST', '/api/connect', con); print('conectar:', c.get('conn') or c)
falhas = 0
for tid in ids:
    if con['usebox']: R('POST', '/api/jiga/painel', dict(acao='adapt', on=tid == 'BT_00'))   # pontes só no BT_00 pela jiga
    st = R('POST', '/api/start', dict(id=tid, params={}, serie='SN-OSC', operador='Eduardo', jira='PROJ-1', osc=dict(on=True, src='AUTO', level='', hdiv=0.02)))
    if 'erro' in st: print(tid, 'start recusado:', st['erro']); falhas += 1; continue
    run, oscv, progs, oscw, t0 = st['run'], 0, [], None, time.time()
    while time.time() - t0 < 400:
        j = R('GET', f'/api/poll?since=0&run={run}&oscv={oscv}')
        if j.get('oscprog') and (not progs or progs[-1] != j['oscprog'][1]): progs.append(j['oscprog'][1])
        if j.get('oscw'): oscw = j['oscw']; oscv = oscw['v']
        if not j['running'] and j['end']: break
        time.sleep(0.4)
    end = j['end']; crit = [c for c in end['crit'] if 'scilosc' in c[0] or 'Degrau' in c[0] or 'Borda' in c[0] or 'disparo' in c[0].lower()]
    print(f'\n== {tid}: {end["status"][:150]}')
    print('   andamento:', ' → '.join(progs))
    for c in crit: print('   ', c[0], '|', c[1], '|', (c[2] or '')[:70], '|', c[3])
    if oscw: print(f'   gráfico: {len(oscw["ch1"])} + {len(oscw["ch2"])} pontos, t {oscw["ch1"][0][0]:.2f} … {oscw["ch1"][-1][0]:.2f} ms, src {oscw["src"]!r}, v {oscw["v"]}')
    else: print('   gráfico: NENHUMA captura chegou'); falhas += 1
    base = end['csv'][:-4] if end.get('csv') else ''
    try:
        r = urllib.request.urlopen(urllib.request.Request(roda.U + f'/dl/{base}_osc.csv', headers=roda.H)).read().decode('utf-8-sig').splitlines()
        print(f'   {base}_osc.csv: {len(r) - 1} linhas · {r[0]} · {r[1]}')
    except Exception as e: print('   _osc.csv:', e); falhas += 1
    try:
        h = urllib.request.urlopen(urllib.request.Request(roda.U + f'/dl/{base}.html', headers=roda.H)).read().decode()
        print('   relatório com a figura do osciloscópio:', 'Captura do oscilosc' in h)
        if 'Captura do oscilosc' not in h: falhas += 1
    except Exception as e: print('   relatório:', e); falhas += 1
    if not any('scilosc' in c[0] for c in crit): falhas += 1
print('\nOSCILOSCÓPIO:', 'OK' if not falhas else f'{falhas} falha(s)')
