"""Canonical production whole-loop gain seams. Shared without generator imports."""
SHIPPED_GAIN = ((0,0x0A0236B2,0x0A02372F),(1,0x0A023802,0x0A023880))

def gain_seam(path,start,end):
    original=f'L_{start:08X}:\n'
    replacement=f'''    {{ extern int void_cryo_fmod_gainloop(uint32_t*, unsigned);
      uint32_t r[12]={{eax,ecx,edx,ebx,esp,esi,edi,ebp,_flag_k,_flag_a,_flag_b,_cf}};
      if (void_cryo_fmod_gainloop(r,{path})) {{
        eax=r[0]; ecx=r[1]; edx=r[2]; ebx=r[3]; esp=r[4]; esi=r[5]; edi=r[6]; ebp=r[7];
        _flag_k=r[8]; _flag_a=r[9]; _flag_b=r[10]; _cf=r[11];
        goto L_{end:08X};
      }} }}
L_{start:08X}:
'''
    return original,replacement

DECODE_START,DECODE_END=0x0A0507CB,0x0A050A83

def decode_seam():
    original=f'L_{DECODE_START:08X}:\n'
    replacement=f'''    {{ extern int void_cryo_fmod_decodeloop(uint32_t*);
      uint32_t r[12]={{eax,ecx,edx,ebx,esp,esi,edi,ebp,_flag_k,_flag_a,_flag_b,_cf}};
      int accepted=void_cryo_fmod_decodeloop(r);
      if (accepted) {{
        eax=r[0]; ecx=r[1]; edx=r[2]; ebx=r[3]; esp=r[4]; esi=r[5]; edi=r[6]; ebp=r[7];
        _flag_k=r[8]; _flag_a=r[9]; _flag_b=r[10]; _cf=r[11];
        goto L_{DECODE_END:08X};
      }} }}
L_{DECODE_START:08X}:
'''
    return original,replacement

def localized_decode_seam():
    return decode_seam()[1].replace('int accepted=void_cryo_fmod_decodeloop(r);',
        'X87_GPUSH(_x87s0,_x87i0);\n      int accepted=void_cryo_fmod_decodeloop(r);\n      X87_GPOP(_x87s0,_x87i0);')

ROUTE_START,ROUTE_END=0x0A028AEF,0x0A028B31

def route_seam():
    original,replacement=gain_seam(0,ROUTE_START,ROUTE_END)
    return original,replacement.replace('void_cryo_fmod_gainloop(uint32_t*, unsigned)',
        'void_cryo_fmod_routeloop(uint32_t*)').replace('void_cryo_fmod_gainloop(r,0)',
        'void_cryo_fmod_routeloop(r)')
