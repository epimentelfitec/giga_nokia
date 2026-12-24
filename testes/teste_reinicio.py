"""FW2.1.1: a placa reinicia (aqui: o programa do PC é morto com kill -9) com a bancada conectada, várias vezes seguidas.
A fonte falsa só libera o link com destroy_link (VXI_PRENDE=1) e tem 2 vagas (VXI_MAX_LINKS=2): sem a correção, o 3º
Conectar já dá "sem recursos". Roda sozinho: sobe o vxi11_falso.py e o bancada_pc (precisa de administrador: porta 111)."""
import os, signal, subprocess, sys, time
sys.path.insert(0, os.path.dirname(__file__)); import testes.roda as roda
AQUI = os.path.dirname(os.path.abspath(__file__)); PC = os.path.join(AQUI, '..', 'bancada_pc')
env = dict(os.environ, VXI_PRENDE='1', VXI_MAX_LINKS='2')
try: os.remove('/tmp/bancada_pc_links')
except OSError: pass
fake = subprocess.Popen([sys.executable, os.path.join(AQUI, 'vxi11_falso.py')], env=env, stdout=subprocess.DEVNULL); time.sleep(1)
ok = True
try:
    for volta in range(5):
        pc = subprocess.Popen([PC], env=dict(os.environ, PORTA='8780'), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True); time.sleep(0.8)
        c = roda.req('POST', '/api/connect', dict(dp='127.0.0.2', dl='127.0.0.3', sim=False, usebox=True))
        print(f'reinício {volta}:', c.get('conn') or ('ERRO: ' + c.get('erro', '')[:140]))
        if 'erro' in c: ok = False
        pc.send_signal(signal.SIGKILL); out = pc.communicate()[0]
        for l in out.splitlines():
            if 'link VXI-11' in l: print('   ', l)
finally:
    fake.kill()
print('REINÍCIOS:', 'OK' if ok else 'FALHOU')
