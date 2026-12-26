"""Fail-closed seam tests and proof that disabled native retains whole locals."""
import copy,json,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import gen_fmod_loopnat as g,x87_locals as x,fmod_seams as fs
from fmod_loopnat_regions import localized_decode_seam
info=json.loads((ROOT/'build/x87/x87.json').read_text())
for name,filename,prefix in [('sub_0A02352E','functions_0010.c','whole-loop gain'),
                             ('sub_0A0506B0','functions_0016.c','whole-loop decode'),
                             ('sub_0A0287C8','functions_0010.c','whole-loop route')]:
    plain=g.function(name,filename);body=plain[plain.index('{')+1:].encode()
    wanted=x.transform_function(name,body,info[name])
    seams=[s for s in fs.SEAMS if s.name.startswith(prefix)]
    seamed=body
    for seam in seams:
        assert seamed.count(seam.original.encode())==1
        seamed=seamed.replace(seam.original.encode(),seam.replacement.encode())
    translated=x.transform_function(name,seamed,info[name])
    assert b'X87_SET(' in translated
    normalized=translated
    for seam in seams:
        replacement=localized_decode_seam() if prefix=='whole-loop decode' else seam.replacement
        assert normalized.count(replacement.encode())==1
        normalized=normalized.replace(replacement.encode(),seam.original.encode())
    assert normalized==wanted, 'fallback localization changed: '+name
    mutated=seamed.replace(b'uint32_t r[12]',b'uint32_t r[13]',1)
    try:x.transform_function(name,mutated,info[name])
    except x.Unsupported:pass
    else:raise AssertionError('seam drift accepted: '+name)
    changed=copy.deepcopy(info[name])
    entry=seams[0].original.split(':')[0][2:]
    changed['depth'][entry]=3
    try:x.transform_function(name,seamed,changed)
    except x.Unsupported:pass
    else:raise AssertionError('depth drift accepted: '+name)
    print(name+' PASS canonical seam, original locals identity, seam/depth drift rejection')
assert (ROOT/'android/host/cryo_fmod_gainloop.inc').read_text()==g.production()
assert (ROOT/'android/host/cryo_fmod_decodeloop.inc').read_text()==g.production_decode()
assert (ROOT/'android/host/cryo_fmod_routeloop.inc').read_text()==g.production_route()
