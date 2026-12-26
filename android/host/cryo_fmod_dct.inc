/* Produced by tools/fmod_native_dct.py; operation order is intentional. */
static void native_dct(void)
{
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx;
    uint32_t _flag_a = 0, _flag_b = 0, _flag_k = FK_NONE, _cf = 0;
    union { float f; uint32_t u; } temp[64];
    double x0, x1, x2, x3, x4, x5, x6, x7;
    _flag_a = (uint32_t)((g_esp - 4u)); _flag_b = (uint32_t)(0x100u);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    eax = ARG(2);
    ecx = MEM32(0xA0A4A10);
    x0 = (double)(*(float*)&MEM32(eax));
    x0 += (double)*(float*)ADDR(eax + 0x7C);
    x1 = (double)(*(float*)&MEM32(eax));
    x1 -= (double)*(float*)ADDR(eax + 0x7C);
    x1 *= (double)*(float*)ADDR(ecx);
    x2 = (double)(*(float*)&MEM32(eax + 0x78));
    x2 += (double)*(float*)ADDR(eax + 0x4);
    x3 = (double)(*(float*)&MEM32(eax + 0x4));
    x3 -= (double)*(float*)ADDR(eax + 0x78);
    x3 *= (double)*(float*)ADDR(ecx + 0x4);
    { float _v = (float)x3; temp[1].f = _v; }
    x3 = (double)(*(float*)&MEM32(eax + 0x8));
    x3 += (double)*(float*)ADDR(eax + 0x74);
    x4 = (double)(*(float*)&MEM32(eax + 0x8));
    x4 -= (double)*(float*)ADDR(eax + 0x74);
    x4 *= (double)*(float*)ADDR(ecx + 0x8);
    { float _v = (float)x4; temp[2].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0xC));
    x4 += (double)*(float*)ADDR(eax + 0x70);
    { float _v = (float)x4; temp[28].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0xC));
    x4 -= (double)*(float*)ADDR(eax + 0x70);
    x4 *= (double)*(float*)ADDR(ecx + 0xC);
    { float _v = (float)x4; temp[3].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x10));
    x4 += (double)*(float*)ADDR(eax + 0x6C);
    { float _v = (float)x4; temp[27].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x10));
    x4 -= (double)*(float*)ADDR(eax + 0x6C);
    x4 *= (double)*(float*)ADDR(ecx + 0x10);
    { float _v = (float)x4; temp[4].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x68));
    x4 += (double)*(float*)ADDR(eax + 0x14);
    { float _v = (float)x4; temp[26].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x14));
    x4 -= (double)*(float*)ADDR(eax + 0x68);
    x4 *= (double)*(float*)ADDR(ecx + 0x14);
    { float _v = (float)x4; temp[5].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x18));
    x4 += (double)*(float*)ADDR(eax + 0x64);
    { float _v = (float)x4; temp[25].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x18));
    x4 -= (double)*(float*)ADDR(eax + 0x64);
    x4 *= (double)*(float*)ADDR(ecx + 0x18);
    { float _v = (float)x4; temp[6].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x1C));
    x4 += (double)*(float*)ADDR(eax + 0x60);
    { float _v = (float)x4; temp[24].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x1C));
    x4 -= (double)*(float*)ADDR(eax + 0x60);
    x4 *= (double)*(float*)ADDR(ecx + 0x1C);
    { float _v = (float)x4; temp[7].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x20));
    x4 += (double)*(float*)ADDR(eax + 0x5C);
    { float _v = (float)x4; temp[23].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x20));
    x4 -= (double)*(float*)ADDR(eax + 0x5C);
    x4 *= (double)*(float*)ADDR(ecx + 0x20);
    { float _v = (float)x4; temp[8].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x58));
    x4 += (double)*(float*)ADDR(eax + 0x24);
    { float _v = (float)x4; temp[22].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x24));
    x4 -= (double)*(float*)ADDR(eax + 0x58);
    x4 *= (double)*(float*)ADDR(ecx + 0x24);
    { float _v = (float)x4; temp[9].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x28));
    x4 += (double)*(float*)ADDR(eax + 0x54);
    { float _v = (float)x4; temp[21].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x28));
    x4 -= (double)*(float*)ADDR(eax + 0x54);
    x4 *= (double)*(float*)ADDR(ecx + 0x28);
    { float _v = (float)x4; temp[10].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x2C));
    x4 += (double)*(float*)ADDR(eax + 0x50);
    { float _v = (float)x4; temp[20].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x2C));
    x4 -= (double)*(float*)ADDR(eax + 0x50);
    x4 *= (double)*(float*)ADDR(ecx + 0x2C);
    { float _v = (float)x4; temp[11].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x30));
    x4 += (double)*(float*)ADDR(eax + 0x4C);
    { float _v = (float)x4; temp[19].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x30));
    x4 -= (double)*(float*)ADDR(eax + 0x4C);
    x4 *= (double)*(float*)ADDR(ecx + 0x30);
    { float _v = (float)x4; temp[12].f = _v; }
    x4 = (double)(*(float*)&MEM32(eax + 0x48));
    x4 += (double)*(float*)ADDR(eax + 0x34);
    x5 = (double)(*(float*)&MEM32(eax + 0x34));
    x5 -= (double)*(float*)ADDR(eax + 0x48);
    x5 *= (double)*(float*)ADDR(ecx + 0x34);
    { float _v = (float)x5; temp[13].f = _v; }
    x5 = (double)(*(float*)&MEM32(eax + 0x38));
    x5 += (double)*(float*)ADDR(eax + 0x44);
    x6 = (double)(*(float*)&MEM32(eax + 0x38));
    x6 -= (double)*(float*)ADDR(eax + 0x44);
    x6 *= (double)*(float*)ADDR(ecx + 0x38);
    { float _v = (float)x6; temp[14].f = _v; }
    x6 = (double)(*(float*)&MEM32(eax + 0x3C));
    x6 += (double)*(float*)ADDR(eax + 0x40);
    x7 = (double)(*(float*)&MEM32(eax + 0x3C));
    x7 -= (double)*(float*)ADDR(eax + 0x40);
    eax = MEM32(0xA0A4A14);
    x7 *= (double)*(float*)ADDR(ecx + 0x3C);
    { float _v = (float)x7; temp[15].f = _v; }
    x7 = (double)(x6);
    x7 += x0;
    { float _v = (float)x7; temp[63].f = _v; }
    x7 = (double)(x0);
    x7 -= x6;
    x7 *= (double)*(float*)ADDR(eax);
    { float _v = (float)x7; temp[48].f = _v; }
    x6 = (double)(x5);
    x6 += x2;
    { float _v = (float)x6; temp[62].f = _v; }
    x6 = (double)(x2);
    x6 -= x5;
    x6 *= (double)*(float*)ADDR(eax + 0x4);
    { float _v = (float)x6; temp[49].f = _v; }
    x5 = (double)(x4);
    x5 += x3;
    { float _v = (float)x5; temp[61].f = _v; }
    x5 = (double)(x3);
    x5 -= x4;
    x5 *= (double)*(float*)ADDR(eax + 0x8);
    { float _v = (float)x5; temp[50].f = _v; }
    x2 = (double)(temp[19].f);
    x2 += (double)temp[28].f;
    { float _v = (float)x2; temp[60].f = _v; }
    x2 = (double)(temp[28].f);
    x2 -= (double)temp[19].f;
    x2 *= (double)*(float*)ADDR(eax + 0xC);
    { float _v = (float)x2; temp[51].f = _v; }
    x2 = (double)(temp[20].f);
    x2 += (double)temp[27].f;
    { float _v = (float)x2; temp[59].f = _v; }
    x2 = (double)(temp[27].f);
    x2 -= (double)temp[20].f;
    x2 *= (double)*(float*)ADDR(eax + 0x10);
    { float _v = (float)x2; temp[52].f = _v; }
    x2 = (double)(temp[21].f);
    x2 += (double)temp[26].f;
    { float _v = (float)x2; temp[58].f = _v; }
    x2 = (double)(temp[26].f);
    x2 -= (double)temp[21].f;
    x2 *= (double)*(float*)ADDR(eax + 0x14);
    { float _v = (float)x2; temp[53].f = _v; }
    x2 = (double)(temp[22].f);
    x2 += (double)temp[25].f;
    { float _v = (float)x2; temp[57].f = _v; }
    x2 = (double)(temp[25].f);
    x2 -= (double)temp[22].f;
    x2 *= (double)*(float*)ADDR(eax + 0x18);
    { float _v = (float)x2; temp[54].f = _v; }
    x2 = (double)(temp[23].f);
    x2 += (double)temp[24].f;
    { float _v = (float)x2; temp[56].f = _v; }
    x2 = (double)(temp[24].f);
    x2 -= (double)temp[23].f;
    x2 *= (double)*(float*)ADDR(eax + 0x1C);
    { float _v = (float)x2; temp[55].f = _v; }
    x2 = (double)(temp[15].f);
    x2 += x1;
    { float _v = (float)x2; temp[47].f = _v; }
    x1 -= (double)temp[15].f;
    x1 *= (double)*(float*)ADDR(eax);
    x0 = x1;
    x1 = (double)(temp[14].f);
    x1 += (double)temp[1].f;
    x2 = (double)(temp[1].f);
    x2 -= (double)temp[14].f;
    x2 *= (double)*(float*)ADDR(eax + 0x4);
    { float _v = (float)x2; temp[33].f = _v; }
    x2 = (double)(temp[13].f);
    x2 += (double)temp[2].f;
    x3 = (double)(temp[2].f);
    x3 -= (double)temp[13].f;
    x3 *= (double)*(float*)ADDR(eax + 0x8);
    { float _v = (float)x3; temp[34].f = _v; }
    x3 = (double)(temp[12].f);
    x3 += (double)temp[3].f;
    { float _v = (float)x3; temp[44].f = _v; }
    x3 = (double)(temp[3].f);
    x3 -= (double)temp[12].f;
    x3 *= (double)*(float*)ADDR(eax + 0xC);
    { float _v = (float)x3; temp[35].f = _v; }
    x3 = (double)(temp[11].f);
    x3 += (double)temp[4].f;
    { float _v = (float)x3; temp[43].f = _v; }
    x3 = (double)(temp[4].f);
    x3 -= (double)temp[11].f;
    x3 *= (double)*(float*)ADDR(eax + 0x10);
    { float _v = (float)x3; temp[36].f = _v; }
    x3 = (double)(temp[10].f);
    x3 += (double)temp[5].f;
    x4 = (double)(temp[5].f);
    x4 -= (double)temp[10].f;
    x4 *= (double)*(float*)ADDR(eax + 0x14);
    { float _v = (float)x4; temp[37].f = _v; }
    x4 = (double)(temp[9].f);
    x4 += (double)temp[6].f;
    x5 = (double)(temp[6].f);
    x5 -= (double)temp[9].f;
    x5 *= (double)*(float*)ADDR(eax + 0x18);
    { float _v = (float)x5; temp[38].f = _v; }
    x5 = (double)(temp[8].f);
    x5 += (double)temp[7].f;
    x6 = (double)(temp[7].f);
    x6 -= (double)temp[8].f;
    x6 *= (double)*(float*)ADDR(eax + 0x1C);
    eax = MEM32(0xA0A4A18);
    { float _v = (float)x6; temp[39].f = _v; }
    x6 = (double)(temp[56].f);
    x6 += (double)temp[63].f;
    { float _v = (float)x6; temp[31].f = _v; }
    x6 = (double)(temp[63].f);
    x6 -= (double)temp[56].f;
    x6 *= (double)*(float*)ADDR(eax);
    { float _v = (float)x6; temp[24].f = _v; }
    x6 = (double)(temp[57].f);
    x6 += (double)temp[62].f;
    { float _v = (float)x6; temp[30].f = _v; }
    x6 = (double)(temp[62].f);
    x6 -= (double)temp[57].f;
    x6 *= (double)*(float*)ADDR(eax + 0x4);
    { float _v = (float)x6; temp[25].f = _v; }
    x6 = (double)(temp[58].f);
    x6 += (double)temp[61].f;
    { float _v = (float)x6; temp[29].f = _v; }
    x6 = (double)(temp[61].f);
    x6 -= (double)temp[58].f;
    x6 *= (double)*(float*)ADDR(eax + 0x8);
    { float _v = (float)x6; temp[26].f = _v; }
    x6 = (double)(temp[59].f);
    x6 += (double)temp[60].f;
    { float _v = (float)x6; temp[28].f = _v; }
    x6 = (double)(temp[60].f);
    x6 -= (double)temp[59].f;
    x6 *= (double)*(float*)ADDR(eax + 0xC);
    { float _v = (float)x6; temp[27].f = _v; }
    x6 = (double)(temp[55].f);
    x6 += (double)temp[48].f;
    { float _v = (float)x6; temp[23].f = _v; }
    x6 = (double)(temp[48].f);
    x6 -= (double)temp[55].f;
    x6 *= (double)*(float*)ADDR(eax);
    { float _v = (float)x6; temp[16].f = _v; }
    x6 = (double)(temp[54].f);
    x6 += (double)temp[49].f;
    { float _v = (float)x6; temp[22].f = _v; }
    x6 = (double)(temp[49].f);
    x6 -= (double)temp[54].f;
    x6 *= (double)*(float*)ADDR(eax + 0x4);
    { float _v = (float)x6; temp[17].f = _v; }
    x6 = (double)(temp[53].f);
    x6 += (double)temp[50].f;
    { float _v = (float)x6; temp[21].f = _v; }
    x6 = (double)(temp[50].f);
    x6 -= (double)temp[53].f;
    x6 *= (double)*(float*)ADDR(eax + 0x8);
    { float _v = (float)x6; temp[18].f = _v; }
    x6 = (double)(temp[52].f);
    x6 += (double)temp[51].f;
    { float _v = (float)x6; temp[20].f = _v; }
    x6 = (double)(temp[51].f);
    x6 -= (double)temp[52].f;
    x6 *= (double)*(float*)ADDR(eax + 0xC);
    { float _v = (float)x6; temp[19].f = _v; }
    x6 = (double)(temp[47].f);
    x6 += x5;
    { float _v = (float)x6; temp[15].f = _v; }
    x6 = (double)(temp[47].f);
    x6 -= x5;
    x6 *= (double)*(float*)ADDR(eax);
    { float _v = (float)x6; temp[8].f = _v; }
    x5 = (double)(x4);
    x5 += x1;
    { float _v = (float)x5; temp[14].f = _v; }
    x5 = (double)(x1);
    x5 -= x4;
    x5 *= (double)*(float*)ADDR(eax + 0x4);
    { float _v = (float)x5; temp[9].f = _v; }
    x4 = (double)(x3);
    x4 += x2;
    { float _v = (float)x4; temp[13].f = _v; }
    x4 = (double)(x2);
    x4 -= x3;
    x4 *= (double)*(float*)ADDR(eax + 0x8);
    { float _v = (float)x4; temp[10].f = _v; }
    x1 = (double)(temp[43].f);
    x1 += (double)temp[44].f;
    { float _v = (float)x1; temp[12].f = _v; }
    x1 = (double)(temp[44].f);
    x1 -= (double)temp[43].f;
    x1 *= (double)*(float*)ADDR(eax + 0xC);
    { float _v = (float)x1; temp[11].f = _v; }
    x1 = (double)(temp[39].f);
    x1 += x0;
    { float _v = (float)x1; temp[7].f = _v; }
    x0 -= (double)temp[39].f;
    x0 *= (double)*(float*)ADDR(eax);
    { float _v = (float)x0; temp[0].f = _v; }
    x0 = (double)(temp[38].f);
    x0 += (double)temp[33].f;
    { float _v = (float)x0; temp[6].f = _v; }
    x0 = (double)(temp[33].f);
    x0 -= (double)temp[38].f;
    x0 *= (double)*(float*)ADDR(eax + 0x4);
    x1 = (double)(temp[37].f);
    x1 += (double)temp[34].f;
    { float _v = (float)x1; temp[5].f = _v; }
    x1 = (double)(temp[34].f);
    x1 -= (double)temp[37].f;
    x1 *= (double)*(float*)ADDR(eax + 0x8);
    x2 = (double)(temp[36].f);
    x2 += (double)temp[35].f;
    { float _v = (float)x2; temp[4].f = _v; }
    x2 = (double)(temp[35].f);
    x2 -= (double)temp[36].f;
    x2 *= (double)*(float*)ADDR(eax + 0xC);
    eax = MEM32(0xA0A4A1C);
    { float _v = (float)x2; temp[3].f = _v; }
    x2 = (double)(*(float*)&MEM32(eax));
    x3 = (double)(*(float*)&MEM32(eax + 0x4));
    x4 = (double)(temp[28].f);
    x4 += (double)temp[31].f;
    { float _v = (float)x4; temp[63].f = _v; }
    x4 = (double)(temp[31].f);
    x4 -= (double)temp[28].f;
    x4 *= x2;
    { float _v = (float)x4; temp[60].f = _v; }
    x4 = (double)(temp[29].f);
    x4 += (double)temp[30].f;
    { float _v = (float)x4; temp[62].f = _v; }
    x4 = (double)(temp[30].f);
    x4 -= (double)temp[29].f;
    x4 *= x3;
    { float _v = (float)x4; temp[61].f = _v; }
    x4 = (double)(temp[24].f);
    x4 += (double)temp[27].f;
    { float _v = (float)x4; temp[59].f = _v; }
    x4 = (double)(temp[24].f);
    x4 -= (double)temp[27].f;
    x4 *= x2;
    { float _v = (float)x4; temp[56].f = _v; }
    x4 = (double)(temp[25].f);
    x4 += (double)temp[26].f;
    { float _v = (float)x4; temp[58].f = _v; }
    x4 = (double)(temp[25].f);
    x4 -= (double)temp[26].f;
    x4 *= x3;
    { float _v = (float)x4; temp[57].f = _v; }
    x4 = (double)(temp[20].f);
    x4 += (double)temp[23].f;
    { float _v = (float)x4; temp[55].f = _v; }
    x4 = (double)(temp[23].f);
    x4 -= (double)temp[20].f;
    x4 *= x2;
    { float _v = (float)x4; temp[52].f = _v; }
    x4 = (double)(temp[21].f);
    x4 += (double)temp[22].f;
    { float _v = (float)x4; temp[54].f = _v; }
    x4 = (double)(temp[22].f);
    x4 -= (double)temp[21].f;
    x4 *= x3;
    { float _v = (float)x4; temp[53].f = _v; }
    x4 = (double)(temp[16].f);
    x4 += (double)temp[19].f;
    { float _v = (float)x4; temp[51].f = _v; }
    x4 = (double)(temp[16].f);
    x4 -= (double)temp[19].f;
    x4 *= x2;
    { float _v = (float)x4; temp[48].f = _v; }
    x4 = (double)(temp[17].f);
    x4 += (double)temp[18].f;
    { float _v = (float)x4; temp[50].f = _v; }
    x4 = (double)(temp[17].f);
    x4 -= (double)temp[18].f;
    x4 *= x3;
    { float _v = (float)x4; temp[49].f = _v; }
    x4 = (double)(temp[15].f);
    x4 += (double)temp[12].f;
    { float _v = (float)x4; temp[47].f = _v; }
    x4 = (double)(temp[15].f);
    x4 -= (double)temp[12].f;
    x4 *= x2;
    { float _v = (float)x4; temp[44].f = _v; }
    x4 = (double)(temp[14].f);
    x4 += (double)temp[13].f;
    { float _v = (float)x4; temp[46].f = _v; }
    x4 = (double)(temp[14].f);
    x4 -= (double)temp[13].f;
    x4 *= x3;
    { float _v = (float)x4; temp[45].f = _v; }
    x4 = (double)(temp[11].f);
    x4 += (double)temp[8].f;
    { float _v = (float)x4; temp[43].f = _v; }
    x4 = (double)(temp[8].f);
    x4 -= (double)temp[11].f;
    x4 *= x2;
    { float _v = (float)x4; temp[40].f = _v; }
    x4 = (double)(temp[10].f);
    x4 += (double)temp[9].f;
    { float _v = (float)x4; temp[42].f = _v; }
    x4 = (double)(temp[9].f);
    x4 -= (double)temp[10].f;
    x4 *= x3;
    { float _v = (float)x4; temp[41].f = _v; }
    x4 = (double)(temp[7].f);
    x4 += (double)temp[4].f;
    { float _v = (float)x4; temp[39].f = _v; }
    x4 = (double)(temp[7].f);
    x4 -= (double)temp[4].f;
    x4 *= x2;
    eax = MEM32(0xA0A4A20);
    { float _v = (float)x4; temp[36].f = _v; }
    x4 = (double)(temp[6].f);
    x4 += (double)temp[5].f;
    { float _v = (float)x4; temp[38].f = _v; }
    x4 = (double)(temp[6].f);
    x4 -= (double)temp[5].f;
    x4 *= x3;
    { float _v = (float)x4; temp[37].f = _v; }
    x4 = (double)(temp[3].f);
    x4 += (double)temp[0].f;
    { float _v = (float)x4; temp[35].f = _v; }
    x4 = (double)(temp[0].f);
    x4 -= (double)temp[3].f;
    x4 *= x2;
    { float _v = (float)x4; temp[32].f = _v; }
    x4 = (double)(x1);
    x4 += x0;
    { float _v = (float)x4; temp[34].f = _v; }
    x4 = (double)(x0);
    x4 -= x1;
    x4 *= x3;
    x0 = x4;
    x1 = (double)(*(float*)&MEM32(eax));
    x2 = (double)(temp[62].f);
    x2 += (double)temp[63].f;
    { float _v = (float)x2; temp[31].f = _v; }
    x2 = (double)(temp[63].f);
    x2 -= (double)temp[62].f;
    x2 *= x1;
    { float _v = (float)x2; temp[30].f = _v; }
    x2 = (double)(temp[60].f);
    x2 += (double)temp[61].f;
    x3 = (double)(temp[60].f);
    x3 -= (double)temp[61].f;
    x3 *= x1;
    { float _v = (float)x3; temp[28].f = _v; }
    x3 += x2;
    { float _v = (float)x3; temp[29].f = _v; }
    x2 = (double)(temp[58].f);
    x2 += (double)temp[59].f;
    x3 = (double)(temp[59].f);
    x3 -= (double)temp[58].f;
    x3 *= x1;
    x4 = (double)(temp[56].f);
    x4 += (double)temp[57].f;
    x5 = (double)(temp[56].f);
    x5 -= (double)temp[57].f;
    x5 *= x1;
    { float _v = (float)x5; temp[24].f = _v; }
    { double _v = x5; x4 += _v; }
    x5 = (double)(x4);
    x5 += x2;
    { float _v = (float)x5; temp[27].f = _v; }
    x4 += x3;
    { float _v = (float)x4; temp[25].f = _v; }
    x4 = (double)(temp[24].f);
    x4 += x3;
    { float _v = (float)x4; temp[26].f = _v; }
    x2 = (double)(temp[55].f);
    x2 += (double)temp[54].f;
    { float _v = (float)x2; temp[23].f = _v; }
    x2 = (double)(temp[55].f);
    x2 -= (double)temp[54].f;
    x2 *= x1;
    { float _v = (float)x2; temp[22].f = _v; }
    x2 = (double)(temp[53].f);
    x2 += (double)temp[52].f;
    x3 = (double)(temp[52].f);
    x3 -= (double)temp[53].f;
    x3 *= x1;
    { float _v = (float)x3; temp[20].f = _v; }
    x3 += x2;
    { float _v = (float)x3; temp[21].f = _v; }
    x2 = (double)(temp[51].f);
    x2 += (double)temp[50].f;
    { float _v = (float)x2; temp[19].f = _v; }
    x2 = (double)(temp[51].f);
    x2 -= (double)temp[50].f;
    x2 *= x1;
    x3 = (double)(temp[49].f);
    x3 += (double)temp[48].f;
    x4 = (double)(temp[48].f);
    x4 -= (double)temp[49].f;
    x4 *= x1;
    { float _v = (float)x4; temp[16].f = _v; }
    { double _v = x4; x3 += _v; }
    x4 = (double)(temp[19].f);
    x4 += x3;
    { float _v = (float)x4; temp[19].f = _v; }
    x3 += x2;
    { float _v = (float)x3; temp[17].f = _v; }
    x3 = (double)(temp[16].f);
    x3 += x2;
    { float _v = (float)x3; temp[18].f = _v; }
    x2 = (double)(temp[46].f);
    x2 += (double)temp[47].f;
    { float _v = (float)x2; temp[15].f = _v; }
    x2 = (double)(temp[47].f);
    x2 -= (double)temp[46].f;
    x2 *= x1;
    { float _v = (float)x2; temp[14].f = _v; }
    x2 = (double)(temp[44].f);
    x2 += (double)temp[45].f;
    x3 = (double)(temp[44].f);
    x3 -= (double)temp[45].f;
    x3 *= x1;
    { float _v = (float)x3; temp[12].f = _v; }
    x4 = (double)(x2);
    x4 += x3;
    { float _v = (float)x4; temp[13].f = _v; }
    x2 = (double)(temp[42].f);
    x2 += (double)temp[43].f;
    { float _v = (float)x2; temp[11].f = _v; }
    x2 = (double)(temp[43].f);
    x2 -= (double)temp[42].f;
    x2 *= x1;
    x3 = (double)(temp[40].f);
    x3 += (double)temp[41].f;
    x4 = (double)(temp[40].f);
    x4 -= (double)temp[41].f;
    x4 *= x1;
    { float _v = (float)x4; temp[8].f = _v; }
    x3 += (double)temp[8].f;
    x4 = (double)(temp[11].f);
    x4 += x3;
    { float _v = (float)x4; temp[11].f = _v; }
    x4 = (double)(x2);
    x4 += x3;
    { float _v = (float)x4; temp[9].f = _v; }
    x2 += (double)temp[8].f;
    { float _v = (float)x2; temp[10].f = _v; }
    x2 = (double)(temp[39].f);
    x2 += (double)temp[38].f;
    { float _v = (float)x2; temp[7].f = _v; }
    x2 = (double)(temp[39].f);
    x2 -= (double)temp[38].f;
    eax = ARG(0);
    ecx = temp[27].u;
    edx = temp[26].u;
    x2 *= x1;
    MEM32(eax + 0x300) = ecx;
    ecx = temp[29].u;
    MEM32(eax + 0x200) = ecx;
    ecx = temp[25].u;
    MEM32(eax + 0x100) = ecx;
    ecx = temp[30].u;
    { float _v = (float)x2; temp[6].f = _v; }
    x2 = (double)(temp[37].f);
    x2 += (double)temp[36].f;
    x3 = (double)(temp[36].f);
    x3 -= (double)temp[37].f;
    MEM32(eax) = ecx;
    ecx = ARG(1);
    x3 *= x1;
    { float _v = (float)x3; temp[4].f = _v; }
    x4 = (double)(x2);
    x4 += x3;
    { float _v = (float)x4; temp[5].f = _v; }
    x2 = (double)(temp[35].f);
    x2 += (double)temp[34].f;
    { float _v = (float)x2; temp[3].f = _v; }
    x2 = (double)(temp[35].f);
    x2 -= (double)temp[34].f;
    x2 *= x1;
    { float _v = (float)x2; temp[2].f = _v; }
    x2 = (double)(x0);
    x2 += (double)temp[32].f;
    { float _v = (float)x2; temp[1].f = _v; }
    x2 = (double)(temp[32].f);
    x2 -= x0;
    x2 *= x1;
    x0 = x2;
    x1 = (double)(temp[1].f);
    x1 += x0;
    x2 = (double)(temp[3].f);
    x2 += x1;
    { float _v = (float)x2; temp[3].f = _v; }
    x1 += (double)temp[2].f;
    x2 = (double)(temp[2].f);
    x2 += x0;
    x3 = (double)(temp[31].f);
    { float _v = (float)x3; *(float*)ADDR(eax + 0x400) = _v; }
    x3 = (double)(temp[30].f);
    MEM32(ecx + 0x100) = edx;
    edx = temp[28].u;
    { float _v = (float)x3; *(float*)ADDR(ecx) = _v; }
    x3 = (double)(temp[19].f);
    x3 += (double)temp[23].f;
    MEM32(ecx + 0x200) = edx;
    edx = temp[24].u;
    MEM32(ecx + 0x300) = edx;
    { float _v = (float)x3; *(float*)ADDR(eax + 0x380) = _v; }
    x3 = (double)(temp[19].f);
    x3 += (double)temp[21].f;
    { float _v = (float)x3; *(float*)ADDR(eax + 0x280) = _v; }
    x3 = (double)(temp[17].f);
    x3 += (double)temp[21].f;
    { float _v = (float)x3; *(float*)ADDR(eax + 0x180) = _v; }
    x3 = (double)(temp[17].f);
    x3 += (double)temp[22].f;
    { float _v = (float)x3; *(float*)ADDR(eax + 0x80) = _v; }
    x3 = (double)(temp[18].f);
    x3 += (double)temp[22].f;
    { float _v = (float)x3; *(float*)ADDR(ecx + 0x80) = _v; }
    x3 = (double)(temp[18].f);
    x3 += (double)temp[20].f;
    { float _v = (float)x3; *(float*)ADDR(ecx + 0x180) = _v; }
    x3 = (double)(temp[16].f);
    x4 = (double)(temp[20].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(ecx + 0x280) = _v; }
    { float _v = (float)x3; *(float*)ADDR(ecx + 0x380) = _v; }
    x3 = (double)(temp[7].f);
    x3 += (double)temp[3].f;
    x4 = (double)(temp[15].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x3C0) = _v; }
    x4 = (double)(temp[11].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x340) = _v; }
    x3 = (double)(temp[5].f);
    x3 += (double)temp[3].f;
    x4 = (double)(temp[11].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x2C0) = _v; }
    x4 = (double)(temp[13].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x240) = _v; }
    x3 = (double)(temp[5].f);
    x3 += x1;
    x4 = (double)(temp[13].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x1C0) = _v; }
    x4 = (double)(temp[9].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x140) = _v; }
    x3 = (double)(temp[6].f);
    x3 += x1;
    x4 = (double)(temp[9].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0xC0) = _v; }
    x4 = (double)(temp[14].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(eax + 0x40) = _v; }
    x3 = (double)(temp[6].f);
    x3 += x2;
    x4 = (double)(temp[14].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(ecx + 0x40) = _v; }
    x4 = (double)(temp[10].f);
    x4 += x3;
    { float _v = (float)x4; *(float*)ADDR(ecx + 0xC0) = _v; }
    x3 = (double)(temp[4].f);
    x3 += x2;
    x1 = x3;
    x2 = (double)(temp[10].f);
    x2 += x1;
    { float _v = (float)x2; *(float*)ADDR(ecx + 0x140) = _v; }
    x2 = (double)(temp[12].f);
    x2 += x1;
    { float _v = (float)x2; *(float*)ADDR(ecx + 0x1C0) = _v; }
    x1 = (double)(temp[4].f);
    x1 += x0;
    x2 = (double)(temp[12].f);
    x2 += x1;
    { float _v = (float)x2; *(float*)ADDR(ecx + 0x240) = _v; }
    x2 = (double)(temp[8].f);
    x2 += x1;
    { float _v = (float)x2; *(float*)ADDR(ecx + 0x2C0) = _v; }
    x1 = (double)(temp[8].f);
    x1 += x0;
    { float _v = (float)x1; *(float*)ADDR(ecx + 0x340) = _v; }
    { float _v = (float)x0; *(float*)ADDR(ecx + 0x3C0) = _v; }
    g_eax = eax; g_ecx = ecx; g_edx = edx;
    g_flag_a = _flag_a; g_flag_b = _flag_b; g_flag_k = _flag_k; g_flag_cf = _cf;
    g_esp += 4;
}
