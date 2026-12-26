#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../android/host/cryo_weapon_slots.h"

static void put(char *names,float *values,unsigned at,const char *name,float value)
{
    memset(names+at*32,0,32);strncpy(names+at*32,name,31);values[at]=value;
}
int main(void)
{
    char names[3*32]={0};float values[3]={0};
    put(names,values,0,"WeaponUsedAmmoType6",2);
    put(names,values,1,"PlayerCurrentAmmo2",100);
    put(names,values,2,"PlayerChargerAmmo6",71);
    uint32_t selection=(6u<<10);
    uint32_t state=cryo_weapon_ammo_decode(names,values,3,selection);
    assert(state==(1u<<18|71u|(29u<<9)));
    put(names,values,0,"weaponusedammotype6",0);
    assert(cryo_weapon_ammo_decode(names,values,3,selection)==0); /* fists */
    put(names,values,0,"weaponusedammotype6",2);
    put(names,values,1,"playercurrentammo2",71);
    assert(cryo_weapon_ammo_decode(names,values,3,selection)==(1u<<18|71u)); /* full clip, empty reserve */
    put(names,values,1,"playercurrentammo2",7);
    put(names,values,2,"playerchargerammo6",0);
    assert(cryo_weapon_ammo_decode(names,values,3,selection)==(1u<<18|(7u<<9))); /* empty clip, reserve remains */
    assert(cryo_weapon_ammo_decode(names,values,3,(63u<<10))==0); /* no weapon */
    put(names,values,1,"playercurrentammo2",0.5f);
    assert(cryo_weapon_ammo_decode(names,values,3,selection)==0); /* reject transient non-integer values */
    puts("PASS script ammo decoding, magazine subtraction, melee/no-weapon suppression, and validation");
    return 0;
}
