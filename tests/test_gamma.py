"""Cryostasis DXGI ramp recovery on NDK aarch64 + Unicorn, no WSL."""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r"""
#include <stdio.h>
#include <string.h>
#include "r10_gamma.h"
static float x[1025], rgb[3075];
static float table(float x, int g, int b) {
    /* The lifted code stores pow to FLOAT before converting to int. */
    float v = (float)pow(255.0*x, 1.0+g/1024.0);
    return r10_gamma_clamp(((int)v+128*b)/255.f);
}
static int check(int g, int b) {
    for (unsigned i=0;i<1025;++i) {
        x[i]=i/1024.f;
        for (int c=0;c<3;++c) rgb[3*i+c]=table(x[i],g,b);
    }
    r10_gamma c=r10_gamma_recover(x,rgb,1025);
    if (!c.exact || c.g!=g || c.b!=b) {
        printf("recovery g=%d b=%d -> %d %d exact=%d err=%g\n",g,b,c.g,c.b,c.exact,c.error); return 1;
    }
    for (unsigned i=0;i<=4096;++i) {
        float at=i/4096.f, v=r10_gamma_value(c,at);
        if (!isfinite(v) || fabsf(v-table(at,g,b))>1.5f/255.f) {
            printf("curve g=%d b=%d x=%g value=%g table=%g\n",g,b,at,v,table(at,g,b)); return 1;
        }
    }
    if (!g && !b && (c.scale!=1 || c.power!=1 || c.offset!=0)) return 1;
    if (r10_gamma_value(c,0)!=r10_gamma_clamp(c.offset)) return 1;
    return 0;
}
int main(void) {
    for (int g=-254;g<=254;++g) if(check(g,0)) return 1;
    int gs[]={-254,-128,0,32,128,254};
    for (unsigned i=0;i<sizeof(gs)/sizeof(gs[0]);++i)
        for (int b=-1;b<=1;b+=2) {
            /* Negative brightness with low g clips the entire ramp: not identifiable. */
            if (b<0 && gs[i]<0) continue;
            if(check(gs[i],b)) return 1;
        }
    if(check(254,-2) || check(254,-3)) return 1;
    /* Recovery uses the advertised abscissae, including nonuniform points. */
    for (unsigned i=0;i<257;++i) {
        x[i]=(i/256.f)*(i/256.f);
        for(int j=0;j<3;++j) rgb[3*i+j]=table(x[i],32,0);
    }
    r10_gamma c=r10_gamma_recover(x,rgb,257);
    if(!c.exact || c.g!=32 || c.b!=0) return 1;
    for (int value=0;value<=1;++value) {
        for(unsigned i=0;i<257*3;++i) rgb[i]=(float)value;
        c=r10_gamma_recover(x,rgb,257);
        if(c.exact || r10_gamma_value(c,0)!=(float)value || r10_gamma_value(c,1)!=(float)value) return 1;
    }
    for (unsigned i=0;i<1025;++i) x[i]=i/1024.f;
    /* A non-game curve exercises the least-squares fallback. */
    for (unsigned i=0;i<1025;++i) for(int j=0;j<3;++j) rgb[3*i+j]=.8f*powf(x[i],1.5f)+.05f;
    c=r10_gamma_recover(x,rgb,1025);
    if(c.exact || c.error>0.0001f) { printf("fit error %g\n",c.error); return 1; }
    if(r10_gamma_recover(NULL,rgb,1025).scale!=1 || r10_gamma_recover(x,rgb,1026).scale!=1) return 1;
    float bad[]={NAN,INFINITY,-INFINITY,-1,1e30f};
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        float save=rgb[13]; rgb[13]=bad[i]; c=r10_gamma_recover(x,rgb,1025); rgb[13]=save;
        if(c.scale!=1 || c.power!=1 || c.offset!=0) return 1;
        save=x[3]; x[3]=bad[i]; c=r10_gamma_recover(x,rgb,1025); x[3]=save;
        if(c.scale!=1 || c.power!=1 || c.offset!=0) return 1;
    }
    x[3]=x[2]; c=r10_gamma_recover(x,rgb,1025);
    if(c.scale!=1 || !isfinite(c.error)) return 1;
    puts("PASS all 509 gamma values, brightness, dense curve, identity, least squares and garbage");
    return 0;
}
"""


def main():
    start = time.monotonic()
    scratch = ROOT / "build/gamma"
    scratch.mkdir(parents=True, exist_ok=True)
    (scratch / "test.c").write_text(SOURCE, encoding="utf-8")
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("LOCALAPPDATA", "") + "/Android/Sdk")
    clang = sdk / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    subprocess.run([str(clang), "--target=aarch64-linux-android29", "-static", "-O2", "-Wall", "-Wextra",
                    "-I" + str(ROOT / "android/render10"), str(scratch / "test.c"), "-lm", "-o", str(scratch / "test")], check=True)
    subprocess.run([sys.executable, str(ROOT / "tests/arm64_user.py"), str(scratch / "test")], check=True, timeout=55)
    elapsed = time.monotonic() - start
    print(f"gamma test: {elapsed:.2f}s")
    assert elapsed < 60


if __name__ == "__main__":
    main()
