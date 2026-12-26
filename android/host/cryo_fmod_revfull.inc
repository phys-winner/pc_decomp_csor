static inline double revfull_widen(float f) { double d=f;
#if defined(__aarch64__)
 __asm__("" : "+w"(d));
#else
 __asm__("" : "+x"(d));
#endif
return d; }
static void revfull_kernel(uint32_t r[12]) {
uint32_t n_eax=r[0];
uint32_t n_ecx=r[1];
uint32_t n_edx=r[2];
uint32_t n_ebx=r[3];
uint32_t n_esp=r[4];
uint32_t n_esi=r[5];
uint32_t n_edi=r[6];
uint32_t n_ebp=r[7];
uint32_t _cf=0,_flag_k=0,_flag_a=0,_flag_b=0; int n_cmp=void_fpu_cmp;
int revfull_unlock = n_edi >= 256u;
if (revfull_unlock) void_machine_unlocked_begin();

 
    double _x87s0 = 0, _x87s1 = 0, _x87s2 = 0, _x87s3 = 0, _x87s4 = 0, _x87s5 = 0, _x87s6 = 0, _x87s7 = 0; int64_t _x87i0 = 0, _x87i1 = 0, _x87i2 = 0, _x87i3 = 0, _x87i4 = 0, _x87i5 = 0, _x87i6 = 0, _x87i7 = 0;
 
     
L_0A02104F:
    n_eax = MEM32(n_ebp + 0xC); /* 0x0A02104F: mov n_eax, dword ptr [n_ebp + 0xc] */
    X87_SET(_x87s0, _x87i0, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x20))))); /* 0x0A021052: fld dword ptr [n_ebp - 0x20] */
    X87_SET(_x87s1, _x87i1, (revfull_widen(*(float*)&MEM32(0xA092328)))); /* 0x0A021055: fld dword ptr [0xa092328] */
    MEM32(n_ebp + (-0x1C)) = n_eax; /* 0x0A02105B: mov dword ptr [n_ebp - 0x1c], n_eax */
    goto L_0A021065; /* 0x0A02105E: jmp 0xa021065 */
L_0A021060:
    n_ecx = MEM32(n_ebp + 0x18); /* 0x0A021060: mov n_ecx, dword ptr [n_ebp + 0x18] */
    _flag_a = (uint32_t)(0); _flag_b = (uint32_t)(0);
    n_edx = 0; /* 0x0A021063: xor n_edx, n_edx */
    _cf = 0;
    _flag_k = FK_TEST;
L_0A021065:
    n_eax = MEM32(n_esi + 0x4); /* 0x0A021065: mov n_eax, dword ptr [n_esi + 4] */
    _flag_a = (uint32_t)(n_edi); _flag_b = (uint32_t)(n_ecx);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    n_edi = n_edi - n_ecx; /* 0x0A021068: sub n_edi, n_ecx */
    _flag_k = FK_CMP;
    /* cmp MEM8(n_esi + 0x10), 0 */ /* 0x0A02106A: cmp byte ptr [n_esi + 0x10], 0 */
    _flag_a = (uint32_t)(MEM8(n_esi + 0x10)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + n_ecx * 4)))); /* 0x0A02106E: fld dword ptr [n_eax + n_ecx*4] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_ebp + (-0x20)) = _v; } /* 0x0A021071: fstp dword ptr [n_ebp - 0x20] */
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A0210A0; /* 0x0A021074: je 0xa0210a0 */
L_0A021076:
    MEM32(n_ebp + (-0x58)) = n_edi; /* 0x0A021076: mov dword ptr [n_ebp - 0x58], n_edi */
    MEM32(n_ebp + (-0x54)) = n_edx; /* 0x0A021079: mov dword ptr [n_ebp - 0x54], n_edx */
    X87_SET_I64(_x87s2, _x87i2, ((int64_t)MEM64(n_ebp + (-0x58)))); /* 0x0A02107C: fild qword ptr [n_ebp - 0x58] */
    MEM32(n_ebp + (-0xB8)) = n_ecx; /* 0x0A02107F: mov dword ptr [n_ebp - 0xb8], n_ecx */
    MEM32(n_ebp + (-0xB4)) = n_edx; /* 0x0A021085: mov dword ptr [n_ebp - 0xb4], n_edx */
    _x87s2 *= (double)*(float*)ADDR(n_esi + 0x18); /* 0x0A02108B: fmul dword ptr [n_esi + 0x18] */
    X87_SET_I64(_x87s3, _x87i3, ((int64_t)MEM64(n_ebp + (-0xB8)))); /* 0x0A02108E: fild qword ptr [n_ebp - 0xb8] */
    _x87s3 *= (double)*(float*)ADDR(n_esi + 0x14); /* 0x0A021094: fmul dword ptr [n_esi + 0x14] */
    { double _v = _x87s3; _x87s2 += _v; } /* 0x0A021097: faddp st(1) */
    _x87s2 *= _x87s0; /* 0x0A021099: fmul st(2) */
    { float _v = (float)_x87s2; *(float*)ADDR(n_ebp + (-0x14)) = _v; } /* 0x0A02109B: fstp dword ptr [n_ebp - 0x14] */
    goto L_0A0210A6; /* 0x0A02109E: jmp 0xa0210a6 */
L_0A0210A0:
    n_eax = MEM32(n_esi + 0x14); /* 0x0A0210A0: mov n_eax, dword ptr [n_esi + 0x14] */
    MEM32(n_ebp + (-0x14)) = n_eax; /* 0x0A0210A3: mov dword ptr [n_ebp - 0x14], n_eax */
L_0A0210A6:
    /* cmp MEM8(n_esi + 0x27C), 0 */ /* 0x0A0210A6: cmp byte ptr [n_esi + 0x27c], 0 */
    _flag_a = (uint32_t)(MEM8(n_esi + 0x27C)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A0210DC; /* 0x0A0210AD: je 0xa0210dc */
L_0A0210AF:
    MEM32(n_ebp + (-0x48)) = n_edi; /* 0x0A0210AF: mov dword ptr [n_ebp - 0x48], n_edi */
    MEM32(n_ebp + (-0x44)) = n_edx; /* 0x0A0210B2: mov dword ptr [n_ebp - 0x44], n_edx */
    X87_SET_I64(_x87s2, _x87i2, ((int64_t)MEM64(n_ebp + (-0x48)))); /* 0x0A0210B5: fild qword ptr [n_ebp - 0x48] */
    MEM32(n_ebp + (-0x88)) = n_ecx; /* 0x0A0210B8: mov dword ptr [n_ebp - 0x88], n_ecx */
    MEM32(n_ebp + (-0x84)) = n_edx; /* 0x0A0210BE: mov dword ptr [n_ebp - 0x84], n_edx */
    _x87s2 *= (double)*(float*)ADDR(n_esi + 0x284); /* 0x0A0210C4: fmul dword ptr [n_esi + 0x284] */
    X87_SET_I64(_x87s3, _x87i3, ((int64_t)MEM64(n_ebp + (-0x88)))); /* 0x0A0210CA: fild qword ptr [n_ebp - 0x88] */
    _x87s3 *= (double)*(float*)ADDR(n_esi + 0x280); /* 0x0A0210D0: fmul dword ptr [n_esi + 0x280] */
    { double _v = _x87s3; _x87s2 += _v; } /* 0x0A0210D6: faddp st(1) */
    _x87s2 *= _x87s0; /* 0x0A0210D8: fmul st(2) */
    goto L_0A0210E2; /* 0x0A0210DA: jmp 0xa0210e2 */
L_0A0210DC:
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_esi + 0x280)))); /* 0x0A0210DC: fld dword ptr [n_esi + 0x280] */
L_0A0210E2:
    /* cmp MEM8(n_esi + 0x2B8), 0 */ /* 0x0A0210E2: cmp byte ptr [n_esi + 0x2b8], 0 */
    _flag_a = (uint32_t)(MEM8(n_esi + 0x2B8)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A021118; /* 0x0A0210E9: je 0xa021118 */
L_0A0210EB:
    MEM32(n_ebp + (-0x30)) = n_edi; /* 0x0A0210EB: mov dword ptr [n_ebp - 0x30], n_edi */
    MEM32(n_ebp + (-0x2C)) = n_edx; /* 0x0A0210EE: mov dword ptr [n_ebp - 0x2c], n_edx */
    X87_SET_I64(_x87s3, _x87i3, ((int64_t)MEM64(n_ebp + (-0x30)))); /* 0x0A0210F1: fild qword ptr [n_ebp - 0x30] */
    MEM32(n_ebp + (-0xA8)) = n_ecx; /* 0x0A0210F4: mov dword ptr [n_ebp - 0xa8], n_ecx */
    MEM32(n_ebp + (-0xA4)) = n_edx; /* 0x0A0210FA: mov dword ptr [n_ebp - 0xa4], n_edx */
    _x87s3 *= (double)*(float*)ADDR(n_esi + 0x2C0); /* 0x0A021100: fmul dword ptr [n_esi + 0x2c0] */
    X87_SET_I64(_x87s4, _x87i4, ((int64_t)MEM64(n_ebp + (-0xA8)))); /* 0x0A021106: fild qword ptr [n_ebp - 0xa8] */
    _x87s4 *= (double)*(float*)ADDR(n_esi + 0x2BC); /* 0x0A02110C: fmul dword ptr [n_esi + 0x2bc] */
    { double _v = _x87s4; _x87s3 += _v; } /* 0x0A021112: faddp st(1) */
    _x87s3 *= _x87s0; /* 0x0A021114: fmul st(3) */
    goto L_0A02111E; /* 0x0A021116: jmp 0xa02111e */
L_0A021118:
    X87_SET(_x87s3, _x87i3, (revfull_widen(*(float*)&MEM32(n_esi + 0x2BC)))); /* 0x0A021118: fld dword ptr [n_esi + 0x2bc] */
L_0A02111E:
    X87_SET(_x87s4, _x87i4, (1.0)); /* 0x0A02111E: fld1  */
    _x87s4 -= (double)*(float*)ADDR(n_ebp + (-0x14)); /* 0x0A021120: fsub dword ptr [n_ebp - 0x14] */
    X87_SET(_x87s5, _x87i5, (_x87s4)); /* 0x0A021123: fld st(0) */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x20); /* 0x0A021125: fmul dword ptr [n_esi + 0x20] */
    X87_SET(_x87s6, _x87i6, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x14))))); /* 0x0A021128: fld dword ptr [n_ebp - 0x14] */
    _x87s6 *= (double)*(float*)ADDR(n_ebp + (-0x20)); /* 0x0A02112B: fmul dword ptr [n_ebp - 0x20] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A02112E: faddp st(1) */
    { float _v = (float)_x87s5; *(float*)ADDR(n_esi + 0x20) = _v; } /* 0x0A021130: fst dword ptr [n_esi + 0x20] */
    _x87s5 *= (double)*(float*)ADDR(n_ebp + (-0x14)); /* 0x0A021133: fmul dword ptr [n_ebp - 0x14] */
    X87_SET(_x87s6, _x87i6, (_x87s4)); /* 0x0A021136: fld st(1) */
    _x87s6 *= (double)*(float*)ADDR(n_esi + 0x24); /* 0x0A021138: fmul dword ptr [n_esi + 0x24] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A02113B: faddp st(1) */
    { float _v = (float)_x87s5; *(float*)ADDR(n_ebp + (-0x10)) = _v; } /* 0x0A02113D: fst dword ptr [n_ebp - 0x10] */
    { _x87s4 = _x87s5; _x87i4 = _x87i5; _x87s5; } /* 0x0A021140: fstp st(1) */
    { float _v = (float)_x87s4; *(float*)ADDR(n_esi + 0x24) = _v; } /* 0x0A021142: fst dword ptr [n_esi + 0x24] */
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_esi + 0x3C)))); /* 0x0A021145: fld dword ptr [n_esi + 0x3c] */
    n_cmp = FPU_CMP(_x87s5, _x87s1); /* 0x0A021148: fcomp st(4) */
    _x87s5;
    n_eax = (n_eax & 0xFFFF0000u) | lift32_merge_c1(((n_cmp >= 0x10000) ? (uint32_t)(n_cmp & 0x4700) : n_cmp == 2 ? 0x4500u : n_cmp < 0 ? 0x0100u : n_cmp == 0 ? 0x4000u : 0x0000u)); /* 0x0A02114A: fnstsw ax */
    /* test HI8(n_eax), 0x44u */ /* 0x0A02114C: test ah, 0x44 */
    _flag_a = (uint32_t)(HI8(n_eax)) << 24; _flag_b = (uint32_t)(0x44u) << 24;
    _cf = 0;
    _flag_k = FK_NARROW(FK_TEST, 24);
    if ((!RECOMP_PF((_flag_a & _flag_b), 24))) goto L_0A02117A; /* 0x0A02114F: jnp 0xa02117a */
L_0A021151:
    _x87s4 *= (double)*(float*)ADDR(n_esi + 0x28); /* 0x0A021151: fmul dword ptr [n_esi + 0x28] */
    _x87s4 += (double)*(float*)ADDR(n_esi + 0x40); /* 0x0A021154: fadd dword ptr [n_esi + 0x40] */
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x10))))); /* 0x0A021157: fld dword ptr [n_ebp - 0x10] */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x2C); /* 0x0A02115A: fmul dword ptr [n_esi + 0x2c] */
    X87_SET(_x87s6, _x87i6, (_x87s4)); /* 0x0A02115D: fld st(1) */
    _x87s6 *= (double)*(float*)ADDR(n_esi + 0x34); /* 0x0A02115F: fmul dword ptr [n_esi + 0x34] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A021162: faddp st(1) */
    _x87s5 += (double)*(float*)ADDR(n_esi + 0x44); /* 0x0A021164: fadd dword ptr [n_esi + 0x44] */
    { float _v = (float)_x87s5; *(float*)ADDR(n_esi + 0x40) = _v; } /* 0x0A021167: fstp dword ptr [n_esi + 0x40] */
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x10))))); /* 0x0A02116A: fld dword ptr [n_ebp - 0x10] */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x30); /* 0x0A02116D: fmul dword ptr [n_esi + 0x30] */
    X87_SET(_x87s6, _x87i6, (_x87s4)); /* 0x0A021170: fld st(1) */
    _x87s6 *= (double)*(float*)ADDR(n_esi + 0x38); /* 0x0A021172: fmul dword ptr [n_esi + 0x38] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A021175: faddp st(1) */
    { float _v = (float)_x87s5; *(float*)ADDR(n_esi + 0x44) = _v; } /* 0x0A021177: fstp dword ptr [n_esi + 0x44] */
L_0A02117A:
    n_eax = MEM32(n_esi + 0x4C0); /* 0x0A02117A: mov n_eax, dword ptr [n_esi + 0x4c0] */
    n_ebx = MEM32(n_esi + 0x438); /* 0x0A021180: mov n_ebx, dword ptr [n_esi + 0x438] */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(1);
    n_eax = n_eax - 1; /* 0x0A021186: dec n_eax */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(MEM32(n_esi + 0x4BC));
    n_eax = n_eax & MEM32(n_esi + 0x4BC); /* 0x0A021187: and n_eax, dword ptr [n_esi + 0x4bc] */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_esi + 0x4C0) = n_eax; /* 0x0A02118D: mov dword ptr [n_esi + 0x4c0], n_eax */
    { float _v = (float)_x87s4; *(float*)ADDR(n_ebx + n_eax * 4) = _v; } /* 0x0A021193: fstp dword ptr [n_ebx + n_eax*4] */
    n_eax = MEM32(n_esi + 0x4C4); /* 0x0A021196: mov n_eax, dword ptr [n_esi + 0x4c4] */
    n_ebx = MEM32(n_esi + 0x4BC); /* 0x0A02119C: mov n_ebx, dword ptr [n_esi + 0x4bc] */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(1);
    n_eax = n_eax - 1; /* 0x0A0211A2: dec n_eax */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(n_ebx);
    n_eax = n_eax & n_ebx; /* 0x0A0211A3: and n_eax, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    /* cmp MEM8(n_esi + 0x2A4), 0 */ /* 0x0A0211A5: cmp byte ptr [n_esi + 0x2a4], 0 */
    _flag_a = (uint32_t)(MEM8(n_esi + 0x2A4)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    MEM32(n_esi + 0x4C4) = n_eax; /* 0x0A0211AC: mov dword ptr [n_esi + 0x4c4], n_eax */
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A0211E4; /* 0x0A0211B2: je 0xa0211e4 */
L_0A0211B4:
    MEM32(n_ebp + (-0x68)) = n_edi; /* 0x0A0211B4: mov dword ptr [n_ebp - 0x68], n_edi */
    MEM32(n_ebp + (-0x64)) = n_edx; /* 0x0A0211B7: mov dword ptr [n_ebp - 0x64], n_edx */
    X87_SET_I64(_x87s4, _x87i4, ((int64_t)MEM64(n_ebp + (-0x68)))); /* 0x0A0211BA: fild qword ptr [n_ebp - 0x68] */
    MEM32(n_ebp + (-0x98)) = n_ecx; /* 0x0A0211BD: mov dword ptr [n_ebp - 0x98], n_ecx */
    MEM32(n_ebp + (-0x94)) = n_edx; /* 0x0A0211C3: mov dword ptr [n_ebp - 0x94], n_edx */
    _x87s4 *= (double)*(float*)ADDR(n_esi + 0x2AC); /* 0x0A0211C9: fmul dword ptr [n_esi + 0x2ac] */
    X87_SET_I64(_x87s5, _x87i5, ((int64_t)MEM64(n_ebp + (-0x98)))); /* 0x0A0211CF: fild qword ptr [n_ebp - 0x98] */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x2A8); /* 0x0A0211D5: fmul dword ptr [n_esi + 0x2a8] */
    { double _v = _x87s5; _x87s4 += _v; } /* 0x0A0211DB: faddp st(1) */
    _x87s4 *= _x87s0; /* 0x0A0211DD: fmul st(4) */
    { float _v = (float)_x87s4; *(float*)ADDR(n_ebp + (-0x28)) = _v; } /* 0x0A0211DF: fstp dword ptr [n_ebp - 0x28] */
    goto L_0A0211ED; /* 0x0A0211E2: jmp 0xa0211ed */
L_0A0211E4:
    n_edx = MEM32(n_esi + 0x2A8); /* 0x0A0211E4: mov n_edx, dword ptr [n_esi + 0x2a8] */
    MEM32(n_ebp + (-0x28)) = n_edx; /* 0x0A0211EA: mov dword ptr [n_ebp - 0x28], n_edx */
L_0A0211ED:
    n_edx = MEM32(n_esi + 0x438); /* 0x0A0211ED: mov n_edx, dword ptr [n_esi + 0x438] */
    /* cmp MEM8(n_esi + 0x4AC), 0 */ /* 0x0A0211F3: cmp byte ptr [n_esi + 0x4ac], 0 */
    _flag_a = (uint32_t)(MEM8(n_esi + 0x4AC)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x28))))); /* 0x0A0211FA: fld dword ptr [n_ebp - 0x28] */
    _x87s4 *= (double)*(float*)ADDR(n_edx + n_eax * 4); /* 0x0A0211FD: fmul dword ptr [n_edx + n_eax*4] */
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A021237; /* 0x0A021200: je 0xa021237 */
L_0A021202:
    n_edx = n_esi + 0x4E8; /* 0x0A021202: lea n_edx, [n_esi + 0x4e8] */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x74))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x74)) = MEM32(n_ebp + (-0x74)) & 0; /* 0x0A021208: and dword ptr [n_ebp - 0x74], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x28))))); /* 0x0A02120C: fld dword ptr [n_ebp - 0x28] */
    n_eax = MEM32(n_edx); /* 0x0A02120F: mov n_eax, dword ptr [n_edx] */
    MEM32(n_ebp + (-0x78)) = n_edi; /* 0x0A021211: mov dword ptr [n_ebp - 0x78], n_edi */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(1);
    n_eax = n_eax - 1; /* 0x0A021214: dec n_eax */
    _flag_k = FK_DEC;
    MEM32(n_ebp + (-0x38)) = n_ecx; /* 0x0A021215: mov dword ptr [n_ebp - 0x38], n_ecx */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(n_ebx);
    n_eax = n_eax & n_ebx; /* 0x0A021218: and n_eax, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x34))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x34)) = MEM32(n_ebp + (-0x34)) & 0; /* 0x0A02121A: and dword ptr [n_ebp - 0x34], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_edx) = n_eax; /* 0x0A02121E: mov dword ptr [n_edx], n_eax */
    n_edx = MEM32(n_esi + 0x438); /* 0x0A021220: mov n_edx, dword ptr [n_esi + 0x438] */
    _x87s5 *= (double)*(float*)ADDR(n_edx + n_eax * 4); /* 0x0A021226: fmul dword ptr [n_edx + n_eax*4] */
    _x87s5 = _x87s5 * (double)(int32_t)MEM32(n_ebp + (-0x78)); /* 0x0A021229: fimul dword ptr [n_ebp - 0x78] */
    X87_SET_I64(_x87s6, _x87i6, ((int64_t)MEM64(n_ebp + (-0x38)))); /* 0x0A02122C: fild qword ptr [n_ebp - 0x38] */
    _x87s6 *= _x87s4; /* 0x0A02122F: fmul st(2) */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A021231: faddp st(1) */
    _x87s5 *= _x87s0; /* 0x0A021233: fmul st(5) */
    { _x87s4 = _x87s5; _x87i4 = _x87i5; _x87s5; } /* 0x0A021235: fstp st(1) */
L_0A021237:
    n_eax = n_esi + 0x590; /* 0x0A021237: lea n_eax, [n_esi + 0x590] */
    MEM32(n_ebp + (-0x10)) = 2; /* 0x0A02123D: mov dword ptr [n_ebp - 0x10], 2 */
L_0A021244:
    n_ecx = MEM32(n_eax + 0x8); /* 0x0A021244: mov n_ecx, dword ptr [n_eax + 8] */
    n_ebx = MEM32(n_eax); /* 0x0A021247: mov n_ebx, dword ptr [n_eax] */
    n_edx = MEM32(n_eax + 0x10); /* 0x0A021249: mov n_edx, dword ptr [n_eax + 0x10] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(1);
    n_ecx = n_ecx - 1; /* 0x0A02124C: dec n_ecx */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_ebx);
    n_ecx = n_ecx & n_ebx; /* 0x0A02124D: and n_ecx, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(1);
    n_edx = n_edx - 1; /* 0x0A02124F: dec n_edx */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(n_ebx);
    n_edx = n_edx & n_ebx; /* 0x0A021250: and n_edx, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    n_ebx = MEM32(n_eax + (-0x20)); /* 0x0A021252: mov n_ebx, dword ptr [n_eax - 0x20] */
    X87_SET(_x87s5, _x87i5, (_x87s4)); /* 0x0A021255: fld st(0) */
    MEM32(n_eax + 0x8) = n_ecx; /* 0x0A021257: mov dword ptr [n_eax + 8], n_ecx */
    MEM32(n_eax + 0x10) = n_edx; /* 0x0A02125A: mov dword ptr [n_eax + 0x10], n_edx */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x2C8); /* 0x0A02125D: fmul dword ptr [n_esi + 0x2c8] */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(4);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_eax = n_eax + 4; /* 0x0A021263: add n_eax, 4 */
    _flag_k = FK_ADD;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x10))); _flag_b = (uint32_t)(1);
    MEM32(n_ebp + (-0x10)) = MEM32(n_ebp + (-0x10)) - 1; /* 0x0A021266: dec dword ptr [n_ebp - 0x10] */
    _flag_k = FK_DEC;
    _x87s5 = (double)*(float*)ADDR(n_ebx + n_edx * 4) - _x87s5; /* 0x0A021269: fsubr dword ptr [n_ebx + n_edx*4] */
    { float _v = (float)_x87s5; *(float*)ADDR(n_ebp + (-0x4)) = _v; } /* 0x0A02126C: fst dword ptr [n_ebp - 4] */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x2C8); /* 0x0A02126F: fmul dword ptr [n_esi + 0x2c8] */
    _x87s5 += _x87s4; /* 0x0A021275: fadd st(1) */
    { float _v = (float)_x87s5; *(float*)ADDR(n_ebx + n_ecx * 4) = _v; } /* 0x0A021277: fstp dword ptr [n_ebx + n_ecx*4] */
    { _x87s4 = _x87s4; _x87i4 = _x87i4; _x87s4; } /* 0x0A02127A: fstp st(0) */
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x4))))); /* 0x0A02127C: fld dword ptr [n_ebp - 4] */
    
    if (/* dec result */ CMP_NE(_flag_a, _flag_b)) goto L_0A021244; /* 0x0A02127F: jne 0xa021244 */
L_0A021281:
    n_eax = MEM32(n_esi + 0x550); /* 0x0A021281: mov n_eax, dword ptr [n_esi + 0x550] */
    n_ecx = MEM32(n_esi + 0x50C); /* 0x0A021287: mov n_ecx, dword ptr [n_esi + 0x50c] */
    { _x87s4 = _x87s4; _x87i4 = _x87i4; _x87s4; } /* 0x0A02128D: fstp st(0) */
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_ebp + (-0x4))))); /* 0x0A02128F: fld dword ptr [n_ebp - 4] */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(1);
    n_eax = n_eax - 1; /* 0x0A021292: dec n_eax */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(MEM32(n_esi + 0x54C));
    n_eax = n_eax & MEM32(n_esi + 0x54C); /* 0x0A021293: and n_eax, dword ptr [n_esi + 0x54c] */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(0); _flag_b = (uint32_t)(0);
    n_edx = 0; /* 0x0A021299: xor n_edx, n_edx */
    _cf = 0;
    _flag_k = FK_TEST;
    { float _v = (float)_x87s4; *(float*)ADDR(n_ebp + (-0xD8)) = _v; } /* 0x0A02129B: fst dword ptr [n_ebp - 0xd8] */
    MEM32(n_esi + 0x550) = n_eax; /* 0x0A0212A1: mov dword ptr [n_esi + 0x550], n_eax */
    { float _v = (float)_x87s4; *(float*)ADDR(n_ecx + n_eax * 4) = _v; } /* 0x0A0212A7: fstp dword ptr [n_ecx + n_eax*4] */
    n_eax = n_esi + 0x554; /* 0x0A0212AA: lea n_eax, [n_esi + 0x554] */
L_0A0212B0:
    _flag_a = (uint32_t)(MEM32(n_eax)); _flag_b = (uint32_t)(1);
    MEM32(n_eax) = MEM32(n_eax) - 1; /* 0x0A0212B0: dec dword ptr [n_eax] */
    _flag_k = FK_DEC;
    n_ebx = MEM32(n_eax); /* 0x0A0212B2: mov n_ebx, dword ptr [n_eax] */
    n_ecx = MEM32(n_esi + 0x54C); /* 0x0A0212B4: mov n_ecx, dword ptr [n_esi + 0x54c] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_ebx);
    n_ecx = n_ecx & n_ebx; /* 0x0A0212BA: and n_ecx, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(1);
    n_edx = n_edx + 1; /* 0x0A0212BC: inc n_edx */
    _flag_k = FK_INC;
    MEM32(n_eax) = n_ecx; /* 0x0A0212BD: mov dword ptr [n_eax], n_ecx */
    n_ebx = MEM32(n_esi + 0x50C); /* 0x0A0212BF: mov n_ebx, dword ptr [n_esi + 0x50c] */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(4);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_eax = n_eax + 4; /* 0x0A0212C5: add n_eax, 4 */
    _flag_k = FK_ADD;
    /* cmp n_edx, 7 */ /* 0x0A0212C8: cmp n_edx, 7 */
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(7);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_ebx + n_ecx * 4)))); /* 0x0A0212CB: fld dword ptr [n_ebx + n_ecx*4] */
    { float _v = (float)_x87s4; *(float*)ADDR(n_ebp + n_edx * 4 + (-0xD8)) = _v; } /* 0x0A0212CE: fstp dword ptr [n_ebp + n_edx*4 - 0xd8] */
    
    if (CMP_L(_flag_a, _flag_b)) goto L_0A0212B0; /* 0x0A0212D5: jl 0xa0212b0 */
L_0A0212D7:
    /* cmp MEM32(n_esi + 0x2CC), 0 */ /* 0x0A0212D7: cmp dword ptr [n_esi + 0x2cc], 0 */
    _flag_a = (uint32_t)(MEM32(n_esi + 0x2CC)); _flag_b = (uint32_t)(0);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    if (CMP_LE(_flag_a, _flag_b)) goto L_0A0214C9; /* 0x0A0212DE: jle 0xa0214c9 */
L_0A0212E4:
    n_eax = n_esi + 0x68; /* 0x0A0212E4: lea n_eax, [n_esi + 0x68] */
    MEM32(n_ebp + (-0xC)) = 0xFFFFFB14u; /* 0x0A0212E7: mov dword ptr [n_ebp - 0xc], 0xfffffb14 */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0xC))); _flag_b = (uint32_t)(n_esi);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    MEM32(n_ebp + (-0xC)) = MEM32(n_ebp + (-0xC)) - n_esi; /* 0x0A0212EE: sub dword ptr [n_ebp - 0xc], n_esi */
    _flag_k = FK_CMP;
    MEM32(n_ebp + (-0x8)) = n_eax; /* 0x0A0212F1: mov dword ptr [n_ebp - 8], n_eax */
    n_eax = n_esi + 0x4AD; /* 0x0A0212F4: lea n_eax, [n_esi + 0x4ad] */
    MEM32(n_ebp + (-0x18)) = 0xFFFFFF98u; /* 0x0A0212FA: mov dword ptr [n_ebp - 0x18], 0xffffff98 */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x18))); _flag_b = (uint32_t)(n_esi);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    MEM32(n_ebp + (-0x18)) = MEM32(n_ebp + (-0x18)) - n_esi; /* 0x0A021301: sub dword ptr [n_ebp - 0x18], n_esi */
    _flag_k = FK_CMP;
    MEM32(n_ebp + (-0x4)) = n_eax; /* 0x0A021304: mov dword ptr [n_ebp - 4], n_eax */
    n_eax = n_esi + 0x4EC; /* 0x0A021307: lea n_eax, [n_esi + 0x4ec] */
L_0A02130D:
    _flag_a = (uint32_t)(MEM32(n_eax + (-0x24))); _flag_b = (uint32_t)(1);
    MEM32(n_eax + (-0x24)) = MEM32(n_eax + (-0x24)) - 1; /* 0x0A02130D: dec dword ptr [n_eax - 0x24] */
    _flag_k = FK_DEC;
    n_edx = MEM32(n_eax + (-0x24)); /* 0x0A021310: mov n_edx, dword ptr [n_eax - 0x24] */
    n_ecx = MEM32(n_esi + 0x4BC); /* 0x0A021313: mov n_ecx, dword ptr [n_esi + 0x4bc] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_edx);
    n_ecx = n_ecx & n_edx; /* 0x0A021319: and n_ecx, n_edx */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_eax + (-0x24)) = n_ecx; /* 0x0A02131B: mov dword ptr [n_eax - 0x24], n_ecx */
    n_edx = MEM32(n_esi + 0x438); /* 0x0A02131E: mov n_edx, dword ptr [n_esi + 0x438] */
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_edx + n_ecx * 4)))); /* 0x0A021324: fld dword ptr [n_edx + n_ecx*4] */
    n_ecx = MEM32(n_ebp + (-0x4)); /* 0x0A021327: mov n_ecx, dword ptr [n_ebp - 4] */
    /* cmp MEM8(n_ecx), 0 */ /* 0x0A02132A: cmp byte ptr [n_ecx], 0 */
    _flag_a = (uint32_t)(MEM8(n_ecx)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A021365; /* 0x0A02132D: je 0xa021365 */
L_0A02132F:
    _flag_a = (uint32_t)(MEM32(n_eax)); _flag_b = (uint32_t)(1);
    MEM32(n_eax) = MEM32(n_eax) - 1; /* 0x0A02132F: dec dword ptr [n_eax] */
    _flag_k = FK_DEC;
    n_edx = MEM32(n_eax); /* 0x0A021331: mov n_edx, dword ptr [n_eax] */
    n_ecx = MEM32(n_esi + 0x4BC); /* 0x0A021333: mov n_ecx, dword ptr [n_esi + 0x4bc] */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x3C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x3C)) = MEM32(n_ebp + (-0x3C)) & 0; /* 0x0A021339: and dword ptr [n_ebp - 0x3c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_edx);
    n_ecx = n_ecx & n_edx; /* 0x0A02133D: and n_ecx, n_edx */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x4C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x4C)) = MEM32(n_ebp + (-0x4C)) & 0; /* 0x0A02133F: and dword ptr [n_ebp - 0x4c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_eax) = n_ecx; /* 0x0A021343: mov dword ptr [n_eax], n_ecx */
    n_edx = MEM32(n_esi + 0x438); /* 0x0A021345: mov n_edx, dword ptr [n_esi + 0x438] */
    MEM32(n_ebp + (-0x40)) = n_edi; /* 0x0A02134B: mov dword ptr [n_ebp - 0x40], n_edi */
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_edx + n_ecx * 4)))); /* 0x0A02134E: fld dword ptr [n_edx + n_ecx*4] */
    n_ecx = MEM32(n_ebp + 0x18); /* 0x0A021351: mov n_ecx, dword ptr [n_ebp + 0x18] */
    _x87s5 = _x87s5 * (double)(int32_t)MEM32(n_ebp + (-0x40)); /* 0x0A021354: fimul dword ptr [n_ebp - 0x40] */
    MEM32(n_ebp + (-0x50)) = n_ecx; /* 0x0A021357: mov dword ptr [n_ebp - 0x50], n_ecx */
    X87_SET_I64(_x87s6, _x87i6, ((int64_t)MEM64(n_ebp + (-0x50)))); /* 0x0A02135A: fild qword ptr [n_ebp - 0x50] */
    _x87s6 *= _x87s4; /* 0x0A02135D: fmul st(2) */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A02135F: faddp st(1) */
    _x87s5 *= _x87s0; /* 0x0A021361: fmul st(5) */
    { _x87s4 = _x87s5; _x87i4 = _x87i5; _x87s5; } /* 0x0A021363: fstp st(1) */
L_0A021365:
    /* cmp MEM8(n_esi + 0x294), 0 */ /* 0x0A021365: cmp byte ptr [n_esi + 0x294], 0 */
    _flag_a = (uint32_t)(MEM8(n_esi + 0x294)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A021399; /* 0x0A02136C: je 0xa021399 */
L_0A02136E:
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x5C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x5C)) = MEM32(n_ebp + (-0x5C)) & 0; /* 0x0A02136E: and dword ptr [n_ebp - 0x5c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    n_ecx = MEM32(n_ebp + 0x18); /* 0x0A021372: mov n_ecx, dword ptr [n_ebp + 0x18] */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x6C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x6C)) = MEM32(n_ebp + (-0x6C)) & 0; /* 0x0A021375: and dword ptr [n_ebp - 0x6c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_ebp + (-0x60)) = n_edi; /* 0x0A021379: mov dword ptr [n_ebp - 0x60], n_edi */
    X87_SET_I64(_x87s5, _x87i5, ((int64_t)MEM64(n_ebp + (-0x60)))); /* 0x0A02137C: fild qword ptr [n_ebp - 0x60] */
    MEM32(n_ebp + (-0x70)) = n_ecx; /* 0x0A02137F: mov dword ptr [n_ebp - 0x70], n_ecx */
    _x87s5 *= (double)*(float*)ADDR(n_esi + 0x29C); /* 0x0A021382: fmul dword ptr [n_esi + 0x29c] */
    X87_SET_I64(_x87s6, _x87i6, ((int64_t)MEM64(n_ebp + (-0x70)))); /* 0x0A021388: fild qword ptr [n_ebp - 0x70] */
    _x87s6 *= (double)*(float*)ADDR(n_esi + 0x298); /* 0x0A02138B: fmul dword ptr [n_esi + 0x298] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A021391: faddp st(1) */
    _x87s5 *= _x87s0; /* 0x0A021393: fmul st(5) */
    { double _v = _x87s5; _x87s4 *= _v; } /* 0x0A021395: fmulp st(1) */
    goto L_0A02139F; /* 0x0A021397: jmp 0xa02139f */
L_0A021399:
    _x87s4 *= (double)*(float*)ADDR(n_esi + 0x298); /* 0x0A021399: fmul dword ptr [n_esi + 0x298] */
L_0A02139F:
    n_ebx = MEM32(n_eax + (-0x154)); /* 0x0A02139F: mov n_ebx, dword ptr [n_eax - 0x154] */
    n_ecx = n_eax + (-0x114); /* 0x0A0213A5: lea n_ecx, [n_eax - 0x114] */
    n_edx = MEM32(n_ecx); /* 0x0A0213AB: mov n_edx, dword ptr [n_ecx] */
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(1);
    n_edx = n_edx - 1; /* 0x0A0213AD: dec n_edx */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(n_ebx);
    n_edx = n_edx & n_ebx; /* 0x0A0213AE: and n_edx, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_ecx) = n_edx; /* 0x0A0213B0: mov dword ptr [n_ecx], n_edx */
    n_ecx = MEM32(n_ebp + (-0x8)); /* 0x0A0213B2: mov n_ecx, dword ptr [n_ebp - 8] */
    /* cmp MEM8(n_ecx + 0x328), 0 */ /* 0x0A0213B5: cmp byte ptr [n_ecx + 0x328], 0 */
    _flag_a = (uint32_t)(MEM8(n_ecx + 0x328)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A02140B; /* 0x0A0213BC: je 0xa02140b */
L_0A0213BE:
    n_ecx = MEM32(n_eax + (-0xF4)); /* 0x0A0213BE: mov n_ecx, dword ptr [n_eax - 0xf4] */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x7C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x7C)) = MEM32(n_ebp + (-0x7C)) & 0; /* 0x0A0213C4: and dword ptr [n_ebp - 0x7c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(1);
    n_ecx = n_ecx - 1; /* 0x0A0213C8: dec n_ecx */
    _flag_k = FK_DEC;
    MEM32(n_ebp + (-0x90)) = n_edi; /* 0x0A0213C9: mov dword ptr [n_ebp - 0x90], n_edi */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_ebx);
    n_ecx = n_ecx & n_ebx; /* 0x0A0213CF: and n_ecx, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    n_ebx = MEM32(n_eax + (-0x21C)); /* 0x0A0213D1: mov n_ebx, dword ptr [n_eax - 0x21c] */
    MEM32(n_eax + (-0xF4)) = n_ecx; /* 0x0A0213D7: mov dword ptr [n_eax - 0xf4], n_ecx */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x8C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x8C)) = MEM32(n_ebp + (-0x8C)) & 0; /* 0x0A0213DD: and dword ptr [n_ebp - 0x8c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_ebx + n_edx * 4)))); /* 0x0A0213E4: fld dword ptr [n_ebx + n_edx*4] */
    n_edx = MEM32(n_ebp + 0x18); /* 0x0A0213E7: mov n_edx, dword ptr [n_ebp + 0x18] */
    _x87s5 *= (double)*(float*)ADDR(n_eax + (-0x2D4)); /* 0x0A0213EA: fmul dword ptr [n_eax - 0x2d4] */
    MEM32(n_ebp + (-0x80)) = n_edx; /* 0x0A0213F0: mov dword ptr [n_ebp - 0x80], n_edx */
    _x87s5 = _x87s5 * (double)(int32_t)MEM32(n_ebp + (-0x80)); /* 0x0A0213F3: fimul dword ptr [n_ebp - 0x80] */
    X87_SET(_x87s6, _x87i6, (revfull_widen(*(float*)&MEM32(n_ebx + n_ecx * 4)))); /* 0x0A0213F6: fld dword ptr [n_ebx + n_ecx*4] */
    _x87s6 *= (double)*(float*)ADDR(n_eax + (-0x294)); /* 0x0A0213F9: fmul dword ptr [n_eax - 0x294] */
    _x87s6 = _x87s6 * (double)(int32_t)MEM32(n_ebp + (-0x90)); /* 0x0A0213FF: fimul dword ptr [n_ebp - 0x90] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A021405: faddp st(1) */
    _x87s5 *= _x87s0; /* 0x0A021407: fmul st(5) */
    goto L_0A02141A; /* 0x0A021409: jmp 0xa02141a */
L_0A02140B:
    n_ecx = MEM32(n_eax + (-0x21C)); /* 0x0A02140B: mov n_ecx, dword ptr [n_eax - 0x21c] */
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_ecx + n_edx * 4)))); /* 0x0A021411: fld dword ptr [n_ecx + n_edx*4] */
    _x87s5 *= (double)*(float*)ADDR(n_eax + (-0x2D4)); /* 0x0A021414: fmul dword ptr [n_eax - 0x2d4] */
L_0A02141A:
    n_ecx = MEM32(n_ebp + (-0x8)); /* 0x0A02141A: mov n_ecx, dword ptr [n_ebp - 8] */
    n_edx = MEM32(n_esi + 0x1F0); /* 0x0A02141D: mov n_edx, dword ptr [n_esi + 0x1f0] */
    /* cmp MEM8(n_ecx), 0 */ /* 0x0A021423: cmp byte ptr [n_ecx], 0 */
    _flag_a = (uint32_t)(MEM8(n_ecx)) << 24; _flag_b = (uint32_t)(0) << 24;
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_NARROW(FK_CMP, 24);
    { double _v = _x87s5; _x87s4 += _v; } /* 0x0A021426: faddp st(1) */
    X87_SET(_x87s5, _x87i5, (_x87s3)); /* 0x0A021428: fld st(1) */
    { double _v = _x87s5; _x87s4 *= _v; } /* 0x0A02142A: fmulp st(1) */
    if (CMP_EQ(_flag_a, _flag_b)) goto L_0A021482; /* 0x0A02142C: je 0xa021482 */
L_0A02142E:
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x9C))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x9C)) = MEM32(n_ebp + (-0x9C)) & 0; /* 0x0A02142E: and dword ptr [n_ebp - 0x9c], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    n_ecx = MEM32(n_ebp + 0x18); /* 0x0A021435: mov n_ecx, dword ptr [n_ebp + 0x18] */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0xAC))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0xAC)) = MEM32(n_ebp + (-0xAC)) & 0; /* 0x0A021438: and dword ptr [n_ebp - 0xac], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    MEM32(n_ebp + (-0xA0)) = n_edi; /* 0x0A02143F: mov dword ptr [n_ebp - 0xa0], n_edi */
    X87_SET_I64(_x87s5, _x87i5, ((int64_t)MEM64(n_ebp + (-0xA0)))); /* 0x0A021445: fild qword ptr [n_ebp - 0xa0] */
    MEM32(n_ebp + (-0xB0)) = n_ecx; /* 0x0A02144B: mov dword ptr [n_ebp - 0xb0], n_ecx */
    n_ecx = MEM32(n_ebp + (-0xC)); /* 0x0A021451: mov n_ecx, dword ptr [n_ebp - 0xc] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_eax);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_ecx = n_ecx + n_eax; /* 0x0A021454: add n_ecx, n_eax */
    _flag_k = FK_ADD;
    _x87s5 *= (double)*(float*)ADDR(n_eax + (-0x43C)); /* 0x0A021456: fmul dword ptr [n_eax - 0x43c] */
    X87_SET_I64(_x87s6, _x87i6, ((int64_t)MEM64(n_ebp + (-0xB0)))); /* 0x0A02145C: fild qword ptr [n_ebp - 0xb0] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_edx);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_ecx = n_ecx + n_edx; /* 0x0A021462: add n_ecx, n_edx */
    _flag_k = FK_ADD;
    _x87s6 *= (double)*(float*)ADDR(n_eax + (-0x47C)); /* 0x0A021464: fmul dword ptr [n_eax - 0x47c] */
    { double _v = _x87s6; _x87s5 += _v; } /* 0x0A02146A: faddp st(1) */
    _x87s5 *= _x87s0; /* 0x0A02146C: fmul st(5) */
    X87_SET(_x87s6, _x87i6, (1.0)); /* 0x0A02146E: fld1  */
    _x87s6 -= _x87s5; /* 0x0A021470: fsub st(1) */
    _x87s6 *= (double)*(float*)ADDR(n_ecx); /* 0x0A021472: fmul dword ptr [n_ecx] */
    X87_SET(_x87s7, _x87i7, (_x87s5)); /* 0x0A021474: fld st(1) */
    _x87s7 *= _x87s4; /* 0x0A021476: fmul st(3) */
    { double _v = _x87s7; _x87s6 += _v; } /* 0x0A021478: faddp st(1) */
    { float _v = (float)_x87s6; *(float*)ADDR(n_ecx) = _v; } /* 0x0A02147A: fstp dword ptr [n_ecx] */
    { _x87s5 = _x87s5; _x87i5 = _x87i5; _x87s5; } /* 0x0A02147C: fstp st(0) */
    { _x87s4 = _x87s4; _x87i4 = _x87i4; _x87s4; } /* 0x0A02147E: fstp st(0) */
    goto L_0A02149B; /* 0x0A021480: jmp 0xa02149b */
L_0A021482:
    n_ecx = MEM32(n_ebp + (-0xC)); /* 0x0A021482: mov n_ecx, dword ptr [n_ebp - 0xc] */
    _x87s4 *= (double)*(float*)ADDR(n_eax + (-0x47C)); /* 0x0A021485: fmul dword ptr [n_eax - 0x47c] */
    X87_SET(_x87s5, _x87i5, (revfull_widen(*(float*)&MEM32(n_eax + (-0x45C))))); /* 0x0A02148B: fld dword ptr [n_eax - 0x45c] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_eax);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_ecx = n_ecx + n_eax; /* 0x0A021491: add n_ecx, n_eax */
    _flag_k = FK_ADD;
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_edx);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_ecx = n_ecx + n_edx; /* 0x0A021493: add n_ecx, n_edx */
    _flag_k = FK_ADD;
    _x87s5 *= (double)*(float*)ADDR(n_ecx); /* 0x0A021495: fmul dword ptr [n_ecx] */
    { double _v = _x87s5; _x87s4 += _v; } /* 0x0A021497: faddp st(1) */
    { float _v = (float)_x87s4; *(float*)ADDR(n_ecx) = _v; } /* 0x0A021499: fstp dword ptr [n_ecx] */
L_0A02149B:
    n_ecx = n_eax + (-0x134); /* 0x0A02149B: lea n_ecx, [n_eax - 0x134] */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(4);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_eax = n_eax + 4; /* 0x0A0214A1: add n_eax, 4 */
    _flag_k = FK_ADD;
    n_edx = MEM32(n_ecx); /* 0x0A0214A4: mov n_edx, dword ptr [n_ecx] */
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(1);
    n_edx = n_edx - 1; /* 0x0A0214A6: dec n_edx */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(MEM32(n_eax + (-0x158)));
    n_edx = n_edx & MEM32(n_eax + (-0x158)); /* 0x0A0214A7: and n_edx, dword ptr [n_eax - 0x158] */
    _cf = 0;
    _flag_k = FK_TEST;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x4))); _flag_b = (uint32_t)(1);
    MEM32(n_ebp + (-0x4)) = MEM32(n_ebp + (-0x4)) + 1; /* 0x0A0214AD: inc dword ptr [n_ebp - 4] */
    _flag_k = FK_INC;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x8))); _flag_b = (uint32_t)(1);
    MEM32(n_ebp + (-0x8)) = MEM32(n_ebp + (-0x8)) + 1; /* 0x0A0214B0: inc dword ptr [n_ebp - 8] */
    _flag_k = FK_INC;
    MEM32(n_ecx) = n_edx; /* 0x0A0214B3: mov dword ptr [n_ecx], n_edx */
    n_ecx = MEM32(n_ebp + (-0x18)); /* 0x0A0214B5: mov n_ecx, dword ptr [n_ebp - 0x18] */
    n_edx = MEM32(n_ebp + (-0x8)); /* 0x0A0214B8: mov n_edx, dword ptr [n_ebp - 8] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_edx);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_ecx = n_ecx + n_edx; /* 0x0A0214BB: add n_ecx, n_edx */
    _flag_k = FK_ADD;
    /* cmp n_ecx, MEM32(n_esi + 0x2CC) */ /* 0x0A0214BD: cmp n_ecx, dword ptr [n_esi + 0x2cc] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(MEM32(n_esi + 0x2CC));
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    
    if (CMP_L(_flag_a, _flag_b)) goto L_0A02130D; /* 0x0A0214C3: jl 0xa02130d */
L_0A0214C9:
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A0214C9: mov n_eax, dword ptr [n_esi + 0x1f0] */
    { _x87s3 = _x87s3; _x87i3 = _x87i3; _x87s3; } /* 0x0A0214CF: fstp st(0) */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0214D1: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x4); /* 0x0A0214D3: fmul dword ptr [n_eax + 4] */
    _x87s3 += (double)*(float*)ADDR(n_eax); /* 0x0A0214D6: fadd dword ptr [n_eax] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0214D8: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax) = _v; } /* 0x0A0214DE: fstp dword ptr [n_eax] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A0214E0: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0214E6: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax); /* 0x0A0214E8: fmul dword ptr [n_eax] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x4) - _x87s3; /* 0x0A0214EA: fsubr dword ptr [n_eax + 4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0214ED: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x4) = _v; } /* 0x0A0214F3: fstp dword ptr [n_eax + 4] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A0214F6: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0214FC: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0xC); /* 0x0A0214FE: fmul dword ptr [n_eax + 0xc] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x8); /* 0x0A021501: fadd dword ptr [n_eax + 8] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021504: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x8) = _v; } /* 0x0A02150A: fstp dword ptr [n_eax + 8] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A02150D: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021513: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x8); /* 0x0A021515: fmul dword ptr [n_eax + 8] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0xC) - _x87s3; /* 0x0A021518: fsubr dword ptr [n_eax + 0xc] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02151B: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0xC) = _v; } /* 0x0A021521: fstp dword ptr [n_eax + 0xc] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A021524: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A02152A: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x14); /* 0x0A02152C: fmul dword ptr [n_eax + 0x14] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x10); /* 0x0A02152F: fadd dword ptr [n_eax + 0x10] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021532: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x10) = _v; } /* 0x0A021538: fstp dword ptr [n_eax + 0x10] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A02153B: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021541: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x10); /* 0x0A021543: fmul dword ptr [n_eax + 0x10] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x14) - _x87s3; /* 0x0A021546: fsubr dword ptr [n_eax + 0x14] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021549: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x14) = _v; } /* 0x0A02154F: fstp dword ptr [n_eax + 0x14] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A021552: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021558: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x1C); /* 0x0A02155A: fmul dword ptr [n_eax + 0x1c] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x18); /* 0x0A02155D: fadd dword ptr [n_eax + 0x18] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021560: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x18) = _v; } /* 0x0A021566: fstp dword ptr [n_eax + 0x18] */
    n_eax = MEM32(n_esi + 0x1F0); /* 0x0A021569: mov n_eax, dword ptr [n_esi + 0x1f0] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A02156F: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x18); /* 0x0A021571: fmul dword ptr [n_eax + 0x18] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x1C) - _x87s3; /* 0x0A021574: fsubr dword ptr [n_eax + 0x1c] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021577: mov n_eax, dword ptr [n_esi + 0x1f4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x1C) = _v; } /* 0x0A02157D: fstp dword ptr [n_eax + 0x1c] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021580: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021586: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x8); /* 0x0A021588: fmul dword ptr [n_eax + 8] */
    _x87s3 += (double)*(float*)ADDR(n_eax); /* 0x0A02158B: fadd dword ptr [n_eax] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x20) = _v; } /* 0x0A02158D: fstp dword ptr [n_eax + 0x20] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021590: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021596: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0xC); /* 0x0A021598: fmul dword ptr [n_eax + 0xc] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x4); /* 0x0A02159B: fadd dword ptr [n_eax + 4] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x24) = _v; } /* 0x0A02159E: fstp dword ptr [n_eax + 0x24] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0215A1: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0215A7: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax); /* 0x0A0215A9: fmul dword ptr [n_eax] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x8) - _x87s3; /* 0x0A0215AB: fsubr dword ptr [n_eax + 8] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x28) = _v; } /* 0x0A0215AE: fstp dword ptr [n_eax + 0x28] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0215B1: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0215B7: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x4); /* 0x0A0215B9: fmul dword ptr [n_eax + 4] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0xC) - _x87s3; /* 0x0A0215BC: fsubr dword ptr [n_eax + 0xc] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x2C) = _v; } /* 0x0A0215BF: fstp dword ptr [n_eax + 0x2c] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0215C2: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0215C8: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x18); /* 0x0A0215CA: fmul dword ptr [n_eax + 0x18] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x10); /* 0x0A0215CD: fadd dword ptr [n_eax + 0x10] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x30) = _v; } /* 0x0A0215D0: fstp dword ptr [n_eax + 0x30] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0215D3: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0215D9: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x1C); /* 0x0A0215DB: fmul dword ptr [n_eax + 0x1c] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x14); /* 0x0A0215DE: fadd dword ptr [n_eax + 0x14] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x34) = _v; } /* 0x0A0215E1: fstp dword ptr [n_eax + 0x34] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0215E4: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0215EA: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x10); /* 0x0A0215EC: fmul dword ptr [n_eax + 0x10] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x18) - _x87s3; /* 0x0A0215EF: fsubr dword ptr [n_eax + 0x18] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x38) = _v; } /* 0x0A0215F2: fstp dword ptr [n_eax + 0x38] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0215F5: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A0215FB: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x14); /* 0x0A0215FD: fmul dword ptr [n_eax + 0x14] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x1C) - _x87s3; /* 0x0A021600: fsubr dword ptr [n_eax + 0x1c] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x3C) = _v; } /* 0x0A021603: fstp dword ptr [n_eax + 0x3c] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021606: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A02160C: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x30); /* 0x0A02160E: fmul dword ptr [n_eax + 0x30] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x20); /* 0x0A021611: fadd dword ptr [n_eax + 0x20] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x40) = _v; } /* 0x0A021614: fstp dword ptr [n_eax + 0x40] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021617: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A02161D: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x34); /* 0x0A02161F: fmul dword ptr [n_eax + 0x34] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x24); /* 0x0A021622: fadd dword ptr [n_eax + 0x24] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x44) = _v; } /* 0x0A021625: fstp dword ptr [n_eax + 0x44] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021628: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A02162E: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x38); /* 0x0A021630: fmul dword ptr [n_eax + 0x38] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x28); /* 0x0A021633: fadd dword ptr [n_eax + 0x28] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x48) = _v; } /* 0x0A021636: fstp dword ptr [n_eax + 0x48] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021639: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A02163F: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x3C); /* 0x0A021641: fmul dword ptr [n_eax + 0x3c] */
    _x87s3 += (double)*(float*)ADDR(n_eax + 0x2C); /* 0x0A021644: fadd dword ptr [n_eax + 0x2c] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x4C) = _v; } /* 0x0A021647: fstp dword ptr [n_eax + 0x4c] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02164A: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021650: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x20); /* 0x0A021652: fmul dword ptr [n_eax + 0x20] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x30) - _x87s3; /* 0x0A021655: fsubr dword ptr [n_eax + 0x30] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x50) = _v; } /* 0x0A021658: fstp dword ptr [n_eax + 0x50] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02165B: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021661: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x24); /* 0x0A021663: fmul dword ptr [n_eax + 0x24] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x34) - _x87s3; /* 0x0A021666: fsubr dword ptr [n_eax + 0x34] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x54) = _v; } /* 0x0A021669: fstp dword ptr [n_eax + 0x54] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02166C: mov n_eax, dword ptr [n_esi + 0x1f4] */
    X87_SET(_x87s3, _x87i3, (_x87s2)); /* 0x0A021672: fld st(0) */
    _x87s3 *= (double)*(float*)ADDR(n_eax + 0x28); /* 0x0A021674: fmul dword ptr [n_eax + 0x28] */
    _x87s3 = (double)*(float*)ADDR(n_eax + 0x38) - _x87s3; /* 0x0A021677: fsubr dword ptr [n_eax + 0x38] */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax + 0x58) = _v; } /* 0x0A02167A: fstp dword ptr [n_eax + 0x58] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02167D: mov n_eax, dword ptr [n_esi + 0x1f4] */
    _x87s2 *= (double)*(float*)ADDR(n_eax + 0x2C); /* 0x0A021683: fmul dword ptr [n_eax + 0x2c] */
    _x87s2 = (double)*(float*)ADDR(n_eax + 0x3C) - _x87s2; /* 0x0A021686: fsubr dword ptr [n_eax + 0x3c] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_eax + 0x5C) = _v; } /* 0x0A021689: fstp dword ptr [n_eax + 0x5c] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02168C: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3B8); /* 0x0A021692: mov n_ecx, dword ptr [n_esi + 0x3b8] */
    n_edx = MEM32(n_esi + 0x2D0); /* 0x0A021698: mov n_edx, dword ptr [n_esi + 0x2d0] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x44)))); /* 0x0A02169E: fld dword ptr [n_eax + 0x44] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A0216A1: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0216A4: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3BC); /* 0x0A0216AA: mov n_ecx, dword ptr [n_esi + 0x3bc] */
    n_edx = MEM32(n_esi + 0x2D4); /* 0x0A0216B0: mov n_edx, dword ptr [n_esi + 0x2d4] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x48)))); /* 0x0A0216B6: fld dword ptr [n_eax + 0x48] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A0216B9: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0216BC: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3C0); /* 0x0A0216C2: mov n_ecx, dword ptr [n_esi + 0x3c0] */
    n_edx = MEM32(n_esi + 0x2D8); /* 0x0A0216C8: mov n_edx, dword ptr [n_esi + 0x2d8] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x4C)))); /* 0x0A0216CE: fld dword ptr [n_eax + 0x4c] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A0216D1: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0216D4: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3C4); /* 0x0A0216DA: mov n_ecx, dword ptr [n_esi + 0x3c4] */
    n_edx = MEM32(n_esi + 0x2DC); /* 0x0A0216E0: mov n_edx, dword ptr [n_esi + 0x2dc] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x50)))); /* 0x0A0216E6: fld dword ptr [n_eax + 0x50] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A0216E9: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A0216EC: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3C8); /* 0x0A0216F2: mov n_ecx, dword ptr [n_esi + 0x3c8] */
    n_edx = MEM32(n_esi + 0x2E0); /* 0x0A0216F8: mov n_edx, dword ptr [n_esi + 0x2e0] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x54)))); /* 0x0A0216FE: fld dword ptr [n_eax + 0x54] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A021701: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021704: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3CC); /* 0x0A02170A: mov n_ecx, dword ptr [n_esi + 0x3cc] */
    n_edx = MEM32(n_esi + 0x2E4); /* 0x0A021710: mov n_edx, dword ptr [n_esi + 0x2e4] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x58)))); /* 0x0A021716: fld dword ptr [n_eax + 0x58] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A021719: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A02171C: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3D0); /* 0x0A021722: mov n_ecx, dword ptr [n_esi + 0x3d0] */
    n_edx = MEM32(n_esi + 0x2E8); /* 0x0A021728: mov n_edx, dword ptr [n_esi + 0x2e8] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x5C)))); /* 0x0A02172E: fld dword ptr [n_eax + 0x5c] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A021731: fstp dword ptr [n_edx + n_ecx*4] */
    n_eax = MEM32(n_esi + 0x1F4); /* 0x0A021734: mov n_eax, dword ptr [n_esi + 0x1f4] */
    n_ecx = MEM32(n_esi + 0x3D4); /* 0x0A02173A: mov n_ecx, dword ptr [n_esi + 0x3d4] */
    n_edx = MEM32(n_esi + 0x2EC); /* 0x0A021740: mov n_edx, dword ptr [n_esi + 0x2ec] */
    n_edi = MEM32(n_ebp + 0x10); /* 0x0A021746: mov n_edi, dword ptr [n_ebp + 0x10] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_eax + 0x40)))); /* 0x0A021749: fld dword ptr [n_eax + 0x40] */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x4))); _flag_b = (uint32_t)(0);
    MEM32(n_ebp + (-0x4)) = MEM32(n_ebp + (-0x4)) & 0; /* 0x0A02174C: and dword ptr [n_ebp - 4], 0 */
    _cf = 0;
    _flag_k = FK_TEST;
    { float _v = (float)_x87s2; *(float*)ADDR(n_edx + n_ecx * 4) = _v; } /* 0x0A021750: fstp dword ptr [n_edx + n_ecx*4] */
    /* test n_edi, n_edi */ /* 0x0A021753: test n_edi, n_edi */
    _flag_a = (uint32_t)(n_edi); _flag_b = (uint32_t)(n_edi);
    _cf = 0;
    _flag_k = FK_TEST;
    if ((((uint32_t)(_flag_a) & (uint32_t)(_flag_b)) == 0u || (((uint32_t)(_flag_a) & (uint32_t)(_flag_b)) & 0x80000000u) != 0u)) goto L_0A021818; /* 0x0A021755: jle 0xa021818 */
L_0A02175B:
    n_ebx = MEM32(n_ebp + 0x8); /* 0x0A02175B: mov n_ebx, dword ptr [n_ebp + 8] */
    n_eax = n_ebp + (-0xD8); /* 0x0A02175E: lea n_eax, [n_ebp - 0xd8] */
    _flag_a = (uint32_t)(n_ebx); _flag_b = (uint32_t)(MEM32(n_ebp + 0xC));
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    n_ebx = n_ebx - MEM32(n_ebp + 0xC); /* 0x0A021764: sub n_ebx, dword ptr [n_ebp + 0xc] */
    _flag_k = FK_CMP;
    MEM32(n_ebp + (-0x18)) = n_eax; /* 0x0A021767: mov dword ptr [n_ebp - 0x18], n_eax */
    n_eax = MEM32(n_ebp + (-0x1C)); /* 0x0A02176A: mov n_eax, dword ptr [n_ebp - 0x1c] */
    MEM32(n_ebp + (-0xC)) = n_eax; /* 0x0A02176D: mov dword ptr [n_ebp - 0xc], n_eax */
    n_eax = n_esi + 0x418; /* 0x0A021770: lea n_eax, [n_esi + 0x418] */
    MEM32(n_ebp + (-0x10)) = n_eax; /* 0x0A021776: mov dword ptr [n_ebp - 0x10], n_eax */
    MEM32(n_ebp + (-0x8)) = n_ebx; /* 0x0A021779: mov dword ptr [n_ebp - 8], n_ebx */
L_0A02177C:
    n_ecx = MEM32(n_ebp + (-0x4)); /* 0x0A02177C: mov n_ecx, dword ptr [n_ebp - 4] */
    _flag_a = (uint32_t)(0); _flag_b = (uint32_t)(0);
    n_edx = 0; /* 0x0A02177F: xor n_edx, n_edx */
    _cf = 0;
    _flag_k = FK_TEST;
    n_eax = (uint32_t)MEM16(n_ebp + 0x20); /* 0x0A021781: movzx n_eax, word ptr [n_ebp + 0x20] */
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(1);
    n_edx = n_edx + 1; /* 0x0A021785: inc n_edx */
    _flag_k = FK_INC;
    if (((LO8(n_ecx)) & 31)) _cf = ((((LO8(n_ecx)) & 31)) <= 32 ? (((n_edx) >> (32 - (((LO8(n_ecx)) & 31)))) & 1u) : 0u); /* 0x0A021786: shl n_edx, cl */
    if (((LO8(n_ecx)) & 31)) { _flag_a = recomp_flags_pack((n_edx << ((LO8(n_ecx)) & 31)), _cf, 0, 0); _flag_b = 0; _flag_k = FK_EFLAGS; }
    n_edx = n_edx << ((LO8(n_ecx)) & 31); /* 0x0A021786: shl n_edx, cl */
    /* test n_eax, n_edx */ /* 0x0A021788: test n_eax, n_edx */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(n_edx);
    _cf = 0;
    _flag_k = FK_TEST;
    if (TEST_NZ(_flag_a, _flag_b)) goto L_0A021796; /* 0x0A02178A: jne 0xa021796 */
L_0A02178C:
    n_eax = MEM32(n_ebp + (-0xC)); /* 0x0A02178C: mov n_eax, dword ptr [n_ebp - 0xc] */
    X87_SET(_x87s2, _x87i2, (revfull_widen(*(float*)&MEM32(n_ebx + n_eax)))); /* 0x0A02178F: fld dword ptr [n_ebx + n_eax] */
    { float _v = (float)_x87s2; *(float*)ADDR(n_eax) = _v; } /* 0x0A021792: fstp dword ptr [n_eax] */
    goto L_0A021800; /* 0x0A021794: jmp 0xa021800 */
L_0A021796:
    PUSH32(n_esp, 8); /* 0x0A021796: push 8 */
    n_eax = POP32_VAL(n_esp); /* 0x0A021798: pop n_eax */
    n_edx = ((int32_t)n_eax < 0) ? 0xFFFFFFFFu : 0; /* 0x0A021799: cdq  */
    X87_SET(_x87s2, _x87i2, (0.0)); /* 0x0A02179A: fldz  */
    { int64_t _dividend = ((int64_t)(int32_t)n_edx << 32) | n_eax; int32_t _dv = (int32_t)n_edi; /* 0x0A02179C: idiv n_edi */
      if (_dv && !(_dv == -1 && _dividend == INT64_MIN)) { n_eax = (uint32_t)((int32_t)(_dividend / _dv)); n_edx = (uint32_t)((int32_t)(_dividend % _dv)); }
      else { n_eax = 0; n_edx = 0; } }
    X87_SET(_x87s3, _x87i3, (0.0)); /* 0x0A02179E: fldz  */
    /* test n_eax, n_eax */ /* 0x0A0217A0: test n_eax, n_eax */
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(n_eax);
    _cf = 0;
    _flag_k = FK_TEST;
    if ((((uint32_t)(_flag_a) & (uint32_t)(_flag_b)) == 0u || (((uint32_t)(_flag_a) & (uint32_t)(_flag_b)) & 0x80000000u) != 0u)) goto L_0A0217DB; /* 0x0A0217A2: jle 0xa0217db */
L_0A0217A4:
    n_ecx = MEM32(n_ebp + (-0x18)); /* 0x0A0217A4: mov n_ecx, dword ptr [n_ebp - 0x18] */
    n_edx = MEM32(n_ebp + (-0x10)); /* 0x0A0217A7: mov n_edx, dword ptr [n_ebp - 0x10] */
    MEM32(n_ebp + (-0x20)) = n_eax; /* 0x0A0217AA: mov dword ptr [n_ebp - 0x20], n_eax */
L_0A0217AD:
    n_ebx = MEM32(n_edx); /* 0x0A0217AD: mov n_ebx, dword ptr [n_edx] */
    n_eax = MEM32(n_edx + (-0x80)); /* 0x0A0217AF: mov n_eax, dword ptr [n_edx - 0x80] */
    _flag_a = (uint32_t)(n_ebx); _flag_b = (uint32_t)(1);
    n_ebx = n_ebx - 1; /* 0x0A0217B2: dec n_ebx */
    _flag_k = FK_DEC;
    _flag_a = (uint32_t)(n_eax); _flag_b = (uint32_t)(n_ebx);
    n_eax = n_eax & n_ebx; /* 0x0A0217B3: and n_eax, n_ebx */
    _cf = 0;
    _flag_k = FK_TEST;
    n_ebx = MEM32(n_edx + (-0x148)); /* 0x0A0217B5: mov n_ebx, dword ptr [n_edx - 0x148] */
    X87_SET(_x87s4, _x87i4, (_x87s2)); /* 0x0A0217BB: fld st(1) */
    MEM32(n_edx) = n_eax; /* 0x0A0217BD: mov dword ptr [n_edx], n_eax */
    _x87s4 += (double)*(float*)ADDR(n_ebx + n_eax * 4); /* 0x0A0217BF: fadd dword ptr [n_ebx + n_eax*4] */
    n_eax = n_edi; /* 0x0A0217C2: mov n_eax, n_edi */
    if (2u) _cf = (((n_eax) >> 30) & 1u); /* 0x0A0217C4: shl n_eax, 2 */
    if (2u) { _flag_a = recomp_flags_pack((n_eax << 2u), _cf, 0, 0); _flag_b = 0; _flag_k = FK_EFLAGS; }
    n_eax = n_eax << 2u; /* 0x0A0217C4: shl n_eax, 2 */
    _flag_a = (uint32_t)(n_edx); _flag_b = (uint32_t)(n_eax);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_edx = n_edx + n_eax; /* 0x0A0217C7: add n_edx, n_eax */
    _flag_k = FK_ADD;
    { _x87s2 = _x87s4; _x87i2 = _x87i4; _x87s4; } /* 0x0A0217C9: fstp st(2) */
    X87_SET(_x87s4, _x87i4, (_x87s3)); /* 0x0A0217CB: fld st(0) */
    _x87s4 += (double)*(float*)ADDR(n_ecx); /* 0x0A0217CD: fadd dword ptr [n_ecx] */
    _flag_a = (uint32_t)(n_ecx); _flag_b = (uint32_t)(n_eax);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    n_ecx = n_ecx + n_eax; /* 0x0A0217CF: add n_ecx, n_eax */
    _flag_k = FK_ADD;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x20))); _flag_b = (uint32_t)(1);
    MEM32(n_ebp + (-0x20)) = MEM32(n_ebp + (-0x20)) - 1; /* 0x0A0217D1: dec dword ptr [n_ebp - 0x20] */
    _flag_k = FK_DEC;
    { _x87s3 = _x87s4; _x87i3 = _x87i4; _x87s4; } /* 0x0A0217D4: fstp st(1) */
    
    if (/* dec result */ CMP_NE(_flag_a, _flag_b)) goto L_0A0217AD; /* 0x0A0217D6: jne 0xa0217ad */
L_0A0217D8:
    n_ebx = MEM32(n_ebp + (-0x8)); /* 0x0A0217D8: mov n_ebx, dword ptr [n_ebp - 8] */
L_0A0217DB:
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_ebp + 0x1C)))); /* 0x0A0217DB: fld dword ptr [n_ebp + 0x1c] */
    n_cmp = FPU_CMP(_x87s4, _x87s1); /* 0x0A0217DE: fcomp st(3) */
    _x87s4;
    n_eax = (n_eax & 0xFFFF0000u) | lift32_merge_c1(((n_cmp >= 0x10000) ? (uint32_t)(n_cmp & 0x4700) : n_cmp == 2 ? 0x4500u : n_cmp < 0 ? 0x0100u : n_cmp == 0 ? 0x4000u : 0x0000u)); /* 0x0A0217E0: fnstsw ax */
    /* test HI8(n_eax), 0x44u */ /* 0x0A0217E2: test ah, 0x44 */
    _flag_a = (uint32_t)(HI8(n_eax)) << 24; _flag_b = (uint32_t)(0x44u) << 24;
    _cf = 0;
    _flag_k = FK_NARROW(FK_TEST, 24);
    n_eax = MEM32(n_ebp + (-0xC)); /* 0x0A0217E5: mov n_eax, dword ptr [n_ebp - 0xc] */
    if (RECOMP_PF((_flag_a & _flag_b), 24)) goto L_0A0217F0; /* 0x0A0217E8: jp 0xa0217f0 */
L_0A0217EA:
    _x87s3 += _x87s2; /* 0x0A0217EA: fadd st(1) */
    { float _v = (float)_x87s3; *(float*)ADDR(n_eax) = _v; } /* 0x0A0217EC: fstp dword ptr [n_eax] */
    goto L_0A0217FE; /* 0x0A0217EE: jmp 0xa0217fe */
L_0A0217F0:
    X87_SET(_x87s4, _x87i4, (revfull_widen(*(float*)&MEM32(n_ebp + 0x1C)))); /* 0x0A0217F0: fld dword ptr [n_ebp + 0x1c] */
    _x87s4 *= (double)*(float*)ADDR(n_ebx + n_eax); /* 0x0A0217F3: fmul dword ptr [n_ebx + n_eax] */
    _x87s4 += _x87s3; /* 0x0A0217F6: fadd st(1) */
    _x87s4 += _x87s2; /* 0x0A0217F8: fadd st(2) */
    { float _v = (float)_x87s4; *(float*)ADDR(n_eax) = _v; } /* 0x0A0217FA: fstp dword ptr [n_eax] */
    { _x87s3 = _x87s3; _x87i3 = _x87i3; _x87s3; } /* 0x0A0217FC: fstp st(0) */
L_0A0217FE:
    { _x87s2 = _x87s2; _x87i2 = _x87i2; _x87s2; } /* 0x0A0217FE: fstp st(0) */
L_0A021800:
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x4))); _flag_b = (uint32_t)(1);
    MEM32(n_ebp + (-0x4)) = MEM32(n_ebp + (-0x4)) + 1; /* 0x0A021800: inc dword ptr [n_ebp - 4] */
    _flag_k = FK_INC;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x18))); _flag_b = (uint32_t)(4);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    MEM32(n_ebp + (-0x18)) = MEM32(n_ebp + (-0x18)) + 4; /* 0x0A021803: add dword ptr [n_ebp - 0x18], 4 */
    _flag_k = FK_ADD;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x10))); _flag_b = (uint32_t)(4);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    MEM32(n_ebp + (-0x10)) = MEM32(n_ebp + (-0x10)) + 4; /* 0x0A021807: add dword ptr [n_ebp - 0x10], 4 */
    _flag_k = FK_ADD;
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0xC))); _flag_b = (uint32_t)(4);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    MEM32(n_ebp + (-0xC)) = MEM32(n_ebp + (-0xC)) + 4; /* 0x0A02180B: add dword ptr [n_ebp - 0xc], 4 */
    _flag_k = FK_ADD;
    /* cmp MEM32(n_ebp + (-0x4)), n_edi */ /* 0x0A02180F: cmp dword ptr [n_ebp - 4], n_edi */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x4))); _flag_b = (uint32_t)(n_edi);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    
    if (CMP_L(_flag_a, _flag_b)) goto L_0A02177C; /* 0x0A021812: jl 0xa02177c */
L_0A021818:
    _flag_a = (uint32_t)(MEM32(n_ebp + 0x18)); _flag_b = (uint32_t)(1);
    MEM32(n_ebp + 0x18) = MEM32(n_ebp + 0x18) + 1; /* 0x0A021818: inc dword ptr [n_ebp + 0x18] */
    _flag_k = FK_INC;
    if (2u) _cf = (((n_edi) >> 30) & 1u); /* 0x0A02181B: shl n_edi, 2 */
    if (2u) { _flag_a = recomp_flags_pack((n_edi << 2u), _cf, 0, 0); _flag_b = 0; _flag_k = FK_EFLAGS; }
    n_edi = n_edi << 2u; /* 0x0A02181B: shl n_edi, 2 */
    _flag_a = (uint32_t)(MEM32(n_ebp + (-0x1C))); _flag_b = (uint32_t)(n_edi);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    MEM32(n_ebp + (-0x1C)) = MEM32(n_ebp + (-0x1C)) + n_edi; /* 0x0A02181E: add dword ptr [n_ebp - 0x1c], n_edi */
    _flag_k = FK_ADD;
    n_edi = MEM32(n_ebp + 0x14); /* 0x0A021821: mov n_edi, dword ptr [n_ebp + 0x14] */
    /* cmp MEM32(n_ebp + 0x18), n_edi */ /* 0x0A021824: cmp dword ptr [n_ebp + 0x18], n_edi */
    _flag_a = (uint32_t)(MEM32(n_ebp + 0x18)); _flag_b = (uint32_t)(n_edi);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    
    if (CMP_B(_flag_a, _flag_b)) goto L_0A021060; /* 0x0A021827: jb 0xa021060 */
L_0A02182D:
    { _x87s1 = _x87s1; _x87i1 = _x87i1; _x87s1; } /* 0x0A02182D: fstp st(0) */
    { _x87s0 = _x87s0; _x87i0 = _x87i0; _x87s0; } /* 0x0A02182F: fstp st(0) */

 if (revfull_unlock) void_machine_unlocked_end();
 r[0]=n_eax; r[1]=n_ecx; r[2]=n_edx; r[3]=n_ebx; r[4]=n_esp; r[5]=n_esi; r[6]=n_edi; r[7]=n_ebp; r[8]=_flag_k; r[9]=_flag_a; r[10]=_flag_b; r[11]=_cf; void_fpu_cmp=n_cmp; return;
}

 /* Whole-loop takes precedence; rejection leaves all lifted seams available.
  * Inf/NaN state may propagate different NaN payloads (accepted contract).
  * edi>=256 drops the machine around the body (CRYO_FMOD_UNLOCK). */
 static int revfull_mode=-1;
 int void_cryo_fmod_revfull(uint32_t r[12]) {
  if(revfull_mode<0) { const char *s=getenv("CRYO_FMOD_REVERB_FULL_NATIVE");revfull_mode=!(s&&!strcmp(s,"0")); }
  if(!revfull_mode || g_fp_top!=0 || g_fp_sp<16 || g_fp_sp>RECOMP_X87_SLOTS-16 || !r[6] || r[6]>4096) return 0;
  revfull_kernel(r);return 1;
 }
 