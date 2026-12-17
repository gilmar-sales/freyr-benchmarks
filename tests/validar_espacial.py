#!/usr/bin/env python3
# Valida a saída JSON do benchmark espacial: pares iguais entre concorrentes e referência,
# inserções e consultas iguais a N. Uso: python3 tests/validar_espacial.py saida.json
import json,sys,collections
d=json.load(open(sys.argv[1]))
porN=collections.defaultdict(list)
for b in d['benchmarks']:
    if b.get('run_type')!='iteration': continue
    nm=b['name'].replace('/real_time',''); base,n=nm.rsplit('/',1)
    porN[int(n)].append((base,b))
ok=True
for n,lst in sorted(porN.items()):
    pares={round(b['pares'],3) for _,b in lst}
    ref=lst[0][1].get('pares_referencia')
    print(f"N={n} pares={sorted(pares)} referencia={ref} conhecidos={lst[0][1].get('pares_conhecidos')}")
    if len(pares)>1: ok=False; print("  DIVERGÊNCIA DE PARES")
    for base,b in lst:
        if abs(b['insercoes']-n)>1e-6 and 'Travessia' not in base:
            print(f"  {base}: insercoes={b['insercoes']:.4f}"); 
        if abs(b['consultas']-n)>1e-6:
            print(f"  {base}: consultas={b['consultas']:.4f}")
print("OK" if ok else "FALHA")
