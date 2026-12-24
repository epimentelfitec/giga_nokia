import testes.roda as roda, testes.compara_crit as compara_crit, sys, time
print(roda.req('POST', '/api/connect', dict(sim=True, usebox=True, dp='10.0.0.5', dl='10.0.0.6')))
casos = [('BT_07', {}), ('BT_12b', {}), ('BT_14', {}), ('BT_19', {}), ('BT_15', dict(params={'min': 0.1})), ('BT_11', {}),
         ('BT_12b', dict(sem_placa=True)), ('BT_06', dict(params={'usmin': 9.5}))]
for tid, ex in casos:
    if ex.get('sem_placa'): roda.req('POST', '/api/jiga/painel', dict(acao='adapt', on=True))
    else: roda.req('POST', '/api/jiga/painel', dict(acao='adapt', on=False))
    t0 = time.time(); j, p = roda.roda(tid, ex, tmax=900)
    if not j or not j.get('end'): print(tid, 'sem fim', j); continue
    print(f'  {time.time()-t0:.0f} s ·', j['end']['status'][:230]); print('  avisos:', [w[:120] for w in j['warns']])
    compara_crit.compara(j['end'], tid, sem_placa=bool(ex.get('sem_placa')))
