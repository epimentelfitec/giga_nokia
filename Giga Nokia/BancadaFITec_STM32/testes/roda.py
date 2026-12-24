import json, urllib.request, time, sys, os
U = os.environ.get("BANCADA_URL", "http://127.0.0.1:8780")
H = {'X-Bancada': '1', 'Content-Type': 'application/json', 'X-Hora': str(int(time.time() * 1000)), 'X-Fuso': '-180'}
def req(m, u, body=None):
    r = urllib.request.Request(U + u, data=json.dumps(body).encode() if body is not None else None, headers=H, method=m)
    try: return json.load(urllib.request.urlopen(r))
    except urllib.error.HTTPError as e: return {'HTTP': e.code, **json.load(e)}
def roda(id_, extra=None, tmax=600):
    st = req('POST', '/api/start', dict(dict(id=id_, params={}, serie='SN-TESTE', operador='Eduardo', jira='PROJ-1'), **(extra or {})))
    print('start', st)
    if 'erro' in st: return None, []
    run, nx, pts = st['run'], 0, []
    t0 = time.time()
    while time.time() - t0 < tmax:
        j = req('GET', f'/api/poll?since={nx}&run={run}&oscv=0')
        if j['run'] != run: print('run mudou'); break
        pts += j['pts']; nx = j['nx']
        if not j['running'] and j['end']: return j, pts
        time.sleep(0.25)
    return j, pts
if __name__ == '__main__':
    print(req('POST', '/api/connect', dict(sim=True, usebox=True, dp='10.0.0.5', dl='10.0.0.6')))
    print(req('POST', '/api/jiga/painel', dict(acao='adapt', on=True)))
    j, pts = roda('BT_00')
    print('pts', len(pts), 'n', j['n'], 'msg', j['msg'])
    print(json.dumps(j['end'], ensure_ascii=False, indent=1))
