"""Instrumentos falsos (fonte DP2031, carga DL3031 e osciloscópio MSO22) por VXI-11 (portmapper 111 + canal core), para testar o
cliente da placa no PC. Fonte em 127.0.0.2, carga em 127.0.0.3, osciloscópio em 127.0.0.4 (FW2.1.0: CURVe? em RIBinary). Modelo: carga ligada na fonte por 150 mΩ (jiga), fonte em Parallel (CH1 e CH2 dividem a corrente)."""
import socket, struct, threading, sys, random, time, os
R_FIO = 0.150
EST = dict(v=0.0, i=1.0, on=False, ovp=33.0, ocp=6.5, v3=0.0, on3=False, dl_f='CURR', dl_i=0.0, dl_p=0.0, dl_ilim=6.0, dl_on=False)
ERR = {'dp': [], 'dl': []}
def eletrico():
    vf = EST['v'] if EST['on'] else 0.0
    if not (EST['dl_on'] and vf > 0.5): return vf, 0.0, vf
    if EST['dl_f'] == 'CURR': i = EST['dl_i']
    else: i = min(EST['dl_p'] / max(vf - R_FIO * 1, 0.5), EST['dl_ilim'])
    i = min(i, 2 * EST['i'])                    # Parallel: limite por canal × 2
    return vf, i, vf - i * R_FIO
HIST = [(0.0, 0.0, 0.0)]                     # (t, tensão na fonte, tensão na carga) a cada mudança: o osciloscópio falso "vê" isso
def hist():
    vf, _, vl = eletrico(); HIST.append((time.time(), vf, vl)); del HIST[:-400]
def val(ch, t):
    v = HIST[0]
    for x in HIST:
        if x[0] <= t: v = x
        else: break
    return v[1] if ch == 1 else v[2]
OS = dict(hs=0.02, pos=20.0, src='CH1', slope='FALL', mode='AUTO', lvl={1: 0.0, 2: 0.0}, ac={1: False, 2: False}, off={1: 0.0, 2: 0.0},
          dsrc=1, armed=False, done=False, t_arm=None, t_trig=None, ref=0.0)
REC = int(os.environ.get('VXI_REC', '20000')); YM, YO, YZ = 0.002, 100.0, 0.5     # escala com offset: confere a conta da placa
def osc_win(): h = OS['hs'] * 10; pre = h * OS['pos'] / 100; return h, pre, h - pre
def osc_acha():
    if not OS['armed'] or OS['done']: return
    now = time.time(); h, pre, post = osc_win()
    if OS['t_trig'] is None and not OS['src'].upper().startswith('AUX'):      # AUX: este osciloscópio falso não recebe o TRIG da caixa
        ch = 2 if OS['src'].endswith('2') else 1; lvl = OS['lvl'][ch]; rise = OS['slope'].upper().startswith('RIS')
        ref = OS['ref'] if OS['ac'][ch] else 0.0
        for t, *_ in HIST:
            if t <= OS['t_arm'] or t > now: continue
            a, b = val(ch, t - 1e-6) - ref, val(ch, t) - ref
            if (rise and a < lvl <= b) or (not rise and a > lvl >= b): OS['t_trig'] = t; break
    if OS['t_trig'] is None and OS['mode'].upper().startswith('AUTO') and now - OS['t_arm'] > max(0.15, pre + 0.05):
        OS['t_trig'] = now - post if now - OS['t_arm'] > h else OS['t_arm'] + pre
    if OS['t_trig'] is not None and now >= OS['t_trig'] + post: OS['done'] = True
def curva():
    ch = OS['dsrc']; h, pre, _ = osc_win(); t0 = (OS['t_trig'] or time.time()) - pre
    y = [val(ch, t0 + j * h / REC) for j in range(REC)]
    if OS['ac'][ch]:
        npre = max(1, int(REC * pre / h)); m = sum(y[:npre]) / npre; y = [v - m for v in y]
    raw = [max(-32768, min(32767, int(round((v + random.gauss(0, 0.002) - YZ) / YM + YO)))) for v in y]
    d = struct.pack(f'>{REC}h', *raw); n = str(len(d)).encode()
    return b'#' + str(len(n)).encode() + n + d + b'\n'
def scpi_osc(c):
    k, _, a = c.strip().partition(' '); u = k.upper(); osc_acha()
    if u == '*IDN?': return 'TEKTRONIX,MSO22,FALSO01,CF:91.1CT FV:2.0.0'
    if u == '*OPC?': return '1'
    if u == '*ESR?': return '0'
    if u == 'ALLEV?': return '0,"No events to report - queue empty"'
    if u == 'HORIZONTAL:SCALE': OS['hs'] = float(a)
    elif u == 'HORIZONTAL:POSITION': OS['pos'] = float(a)
    elif u == 'HORIZONTAL:POSITION?': return f'{OS["pos"]:g}'
    elif u == 'HORIZONTAL:RECORDLENGTH?': return str(REC)
    elif u == 'TRIGGER:A:EDGE:SOURCE': OS['src'] = a
    elif u == 'TRIGGER:A:EDGE:SLOPE': OS['slope'] = a
    elif u == 'TRIGGER:A:MODE': OS['mode'] = a
    elif u.startswith('TRIGGER:A:LEVEL:CH'): OS['lvl'][2 if u.endswith('2') else 1] = float(a)
    elif u.startswith('CH') and u.endswith(':COUPLING'): OS['ac'][2 if u[2] == '2' else 1] = a.upper().startswith('AC')
    elif u.startswith('CH') and u.endswith(':OFFSET'): OS['off'][2 if u[2] == '2' else 1] = float(a)
    elif u.startswith('CH') and u.endswith(':OFFSET?'): return f'{OS["off"][2 if u[2] == "2" else 1]:g}'
    elif u == 'DATA:SOURCE': OS['dsrc'] = 2 if a.endswith('2') else 1
    elif u == 'ACQUIRE:STATE':
        if a.upper() in ('RUN', 'ON', '1'): OS.update(armed=True, done=False, t_arm=time.time(), t_trig=None, ref=val(2, time.time()))
        elif OS['armed'] and not OS['done']: OS['armed'] = False
    elif u == 'TRIGGER' and a.upper().startswith('FORC') and OS['armed'] and OS['t_trig'] is None: OS['t_trig'] = time.time()
    elif u == 'ACQUIRE:STATE?': return '0' if OS['done'] or not OS['armed'] else '1'
    elif u == 'TRIGGER:STATE?': return 'SAVE' if OS['done'] else ('TRIGGER' if OS['t_trig'] else 'READY')
    elif u == 'ACQUIRE:NUMACQ?': return '1' if OS['done'] else '0'
    elif u == 'WFMOUTPRE:XINCR?': return f'{osc_win()[0] / REC:.6e}'
    elif u == 'WFMOUTPRE:XZERO?': return '0'
    elif u == 'WFMOUTPRE:YMULT?': return f'{YM:g}'
    elif u == 'WFMOUTPRE:YOFF?': return f'{YO:g}'
    elif u == 'WFMOUTPRE:YZERO?': return f'{YZ:g}'
    elif u == 'CURVE?': return curva()
    elif u.endswith('?'): return '0'
    return None
def scpi(dev, cmd):
    if dev == 'osc': return scpi_osc(cmd)
    r = scpi_(dev, cmd); hist(); return r
def scpi_(dev, cmd):
    c = cmd.strip(); u = c.upper()
    if dev == 'dp':
        if u == '*IDN?': return 'RIGOL TECHNOLOGIES,DP2031,DP2A000FALSO,00.01.05'
        if u == '*CLS': ERR['dp'].clear(); return None
        if u.startswith(':SYST') and u.endswith('ERR?') or u.startswith(':SYSTEM:ERROR?'): return ERR['dp'].pop(0) if ERR['dp'] else '0,"No error"'
        if u.startswith(':APPLY CH1,'): _, v, i = c.split(',');  EST['v'], EST['i'] = float(v), float(i); return None if float(i) <= 3.2 else ERR['dp'].append('-222,"Data out of range"')
        if u.startswith(':APPLY CH3,'): EST['v3'] = float(c.split(',')[1]); return None
        if u.startswith(':OUTPUT:STATE CH1,'): EST['on'] = u.endswith('ON'); return None
        if u.startswith(':OUTPUT:STATE CH3,'): EST['on3'] = u.endswith('ON'); return None
        if u.startswith(':OUTPUT:OVP:VALUE CH1,'): EST['ovp'] = float(c.split(',')[1]); return None
        if u.startswith(':OUTPUT:OCP:VALUE CH1,'):
            x = float(c.split(',')[1])
            if x > 6.2: ERR['dp'].append('-222,"Data out of range"')
            else: EST['ocp'] = x
            return None
        if u.startswith(':OUTPUT:OVP:STATE') or u.startswith(':OUTPUT:OCP:STATE'): return None
        vf, i, _ = eletrico()
        if u == ':MEASURE:VOLTAGE? CH1': return f'{vf + random.gauss(0, 0.001):.4f}'
        if u in (':MEASURE:CURRENT? CH1', ':MEASURE:CURRENT? CH2'): return f'{i / 2:.4f}'
        if u in (':MEASURE:ALL? CH1', ':MEASURE:ALL? CH2'):
            ic = i / 2; vv = vf if u.endswith('CH1') else vf; return f'{vv:.4f},{ic:.4f},{vv * ic:.4f}'
        if u == ':OUTPUT:PAIR?': return 'PAR'
        ERR['dp'].append('-113,"Undefined header"'); return '' if u.endswith('?') else None
    else:
        if u == '*IDN?': return 'RIGOL TECHNOLOGIES,DL3031,DL3A000FALSO,00.01.02'
        if u == '*CLS': ERR['dl'].clear(); return None
        if u.startswith(':SYST') and 'ERR' in u: return ERR['dl'].pop(0) if ERR['dl'] else '0,"No error"'
        if u.startswith(':SOURCE:FUNCTION'): EST['dl_f'] = 'CURR' if 'CURR' in u.split()[-1] else 'POW'; return None
        if u.startswith(':SOURCE:CURRENT:LEVEL:IMMEDIATE'): EST['dl_i'] = float(c.split()[-1]); return None
        if u.startswith(':SOURCE:POWER:LEVEL:IMMEDIATE'): EST['dl_p'] = float(c.split()[-1]); return None
        if u.startswith(':SOURCE:POWER:ILIM'): EST['dl_ilim'] = float(c.split()[-1]); return None
        if u.startswith(':SOURCE:INPUT:STATE'): EST['dl_on'] = u.endswith('ON'); return None
        _, i, vl = eletrico()
        if u == ':MEASURE:VOLTAGE?': return f'{vl + random.gauss(0, 0.0008):.4f}'
        if u == ':MEASURE:CURRENT?': return f'{i:.4f}'
        if u == ':MEASURE:VOLTAGE?;:MEASURE:CURRENT?': return f'{vl:.4f};{i:.4f}'
        ERR['dl'].append('-113,"Undefined header"'); return '' if u.endswith('?') else None

def recv_rec(s):
    dados = b''
    while True:
        h = b''
        while len(h) < 4:
            x = s.recv(4 - len(h))
            if not x: return None
            h += x
        n = struct.unpack('>I', h)[0]; ult = n & 0x80000000; n &= 0x7FFFFFFF
        while n:
            x = s.recv(n)
            if not x: return None
            dados += x; n -= len(x)
        if ult: return dados
def resp(s, xid, corpo):
    m = struct.pack('>IIIIII', xid, 1, 0, 0, 0, 0) + corpo
    s.sendall(struct.pack('>I', 0x80000000 | len(m)) + m)
def pad(b): return b + b'\0' * ((4 - len(b) % 4) % 4)
MAX_LINKS = int(__import__('os').environ.get('VXI_MAX_LINKS', '4'))   # como um instrumento real: poucas vagas
PRENDE = __import__('os').environ.get('VXI_PRENDE') == '1'                # o link só sai com destroy_link (comportamento visto na DP2031)
LINKS = {'dp': set(), 'dl': set()}
def atende(s, dev, porta_core):
    fila = []; meus = set()
    try:
        while True:
            r = recv_rec(s)
            if r is None: return
            xid, mt, rv, prog, vers, proc = struct.unpack('>IIIIII', r[:24])
            cl = struct.unpack('>I', r[28:32])[0]; off = 32 + ((cl + 3) & ~3)
            vl = struct.unpack('>I', r[off + 4:off + 8])[0]; off += 8 + ((vl + 3) & ~3); a = r[off:]
            if prog == 100000 and proc == 3: resp(s, xid, struct.pack('>I', porta_core)); continue
            if proc == 10:
                if len(LINKS[dev]) >= MAX_LINKS: resp(s, xid, struct.pack('>IIII', 9, 0, 0, 0)); continue   # sem recursos
                lid = max(LINKS[dev] | {6}) + 1; LINKS[dev].add(lid); meus.add(lid)
                resp(s, xid, struct.pack('>IIII', 0, lid, 0, 1024)); continue
            if proc == 23:
                lid = struct.unpack('>I', a[:4])[0]; LINKS[dev].discard(lid); meus.discard(lid)
                resp(s, xid, struct.pack('>I', 0)); continue
            if proc == 11:
                lid, tmo, lk, fl, n = struct.unpack('>IIIII', a[:20]); txt = a[20:20 + n].decode()
                for cmd in txt.strip().split('\n'):
                    rr = scpi(dev, cmd)
                    if rr is not None: fila.append(rr)
                resp(s, xid, struct.pack('>II', 0, n)); continue
            if proc == 12:
                if not fila: resp(s, xid, struct.pack('>III', 15, 0, 0)); continue   # tempo esgotado: nada a ler
                pedido = struct.unpack('>I', a[4:8])[0]                               # requestSize: respostas grandes vão em pedaços
                d = fila[0] if isinstance(fila[0], bytes) else (fila[0] + '\n').encode()
                parte, resto = d[:pedido], d[pedido:]
                if resto: fila[0] = resto
                else: fila.pop(0)
                resp(s, xid, struct.pack('>III', 0, 0 if resto else 4, len(parte)) + pad(parte)); continue
            if proc == 15: fila.clear(); resp(s, xid, struct.pack('>I', 0)); continue
            resp(s, xid, struct.pack('>I', 8))
    except (ConnectionResetError, BrokenPipeError, OSError): pass
    finally:
        if not PRENDE: LINKS[dev].difference_update(meus)   # conexão fechada: libera os links dela (VXI_PRENDE=1: como a DP2031, não libera)
ABERTAS = []                          # conexões do canal core (para o teste de queda)
def servidor(ip, porta, dev, porta_core):
    ls = socket.socket(); ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); ls.bind((ip, porta)); ls.listen(8)
    while True:
        s, _ = ls.accept()
        if porta == porta_core: ABERTAS.append(s)
        threading.Thread(target=atende, args=(s, dev, porta_core), daemon=True).start()
def derruba():
    """Teste de queda (FW2.0.6): criar o arquivo /tmp/vxi11_derruba derruba (RST) todas as conexões abertas."""
    import os, time
    while True:
        time.sleep(0.1)
        if os.path.exists('/tmp/vxi11_derruba'):
            os.remove('/tmp/vxi11_derruba')
            for s in list(ABERTAS):
                try: s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0)); s.close()
                except OSError: pass
            ABERTAS.clear(); print('conexões derrubadas', flush=True)
threading.Thread(target=derruba, daemon=True).start()
LINKS['osc'] = set()
for ip, dev, core in (('127.0.0.2', 'dp', 9101), ('127.0.0.3', 'dl', 9102), ('127.0.0.4', 'osc', 9103)):
    threading.Thread(target=servidor, args=(ip, 111, dev, core), daemon=True).start()
    threading.Thread(target=servidor, args=(ip, core, dev, core), daemon=True).start()
print('instrumentos falsos no ar', flush=True)
threading.Event().wait()
