package org.cryostasis.port;

/** Cryostasis character type identifiers used by the touch weapon picker. */
final class WeaponNames {
    private static final String[] RU_FALLBACK=new String[64],EN_FALLBACK=new String[64];
    static {
        for(int i=0;i<64;++i) { RU_FALLBACK[i]="Оружие "+i;EN_FALLBACK[i]="Weapon "+i; }
    }
    private WeaponNames() {}

    static String name(int type, boolean russian) {
        switch (type) {
        case 0: return russian ? "Винтовка Мосина" : "Mosin rifle";
        case 1: return russian ? "Мосина с прицелом" : "Mosin with scope";
        case 3: return russian ? "СВТ-40" : "SVT-40";
        case 4: return russian ? "Вальтер AC-1940" : "Walther AC-1940";
        case 5: return russian ? "Сигнальный пистолет" : "Flare pistol";
        case 6: return russian ? "ППШ-41" : "PPSh-41";
        case 7: return russian ? "ДП-27" : "DP-27";
        case 8: return russian ? "Вентиль" : "Valve";
        case 10: return russian ? "Кулаки" : "Fists";
        case 11: return russian ? "Большой вентиль" : "Big valve";
        case 12: return russian ? "Кулаки M3" : "M3 fists";
        case 21: return russian ? "Пожарный топор" : "Fire axe";
        case 22: return russian ? "Руки" : "Hands";
        case 24: return russian ? "Зажигалка" : "Lighter";
        case 29: return russian ? "Цепь с замком" : "Lock and chain";
        case 40: return russian ? "Обогреватель" : "Heater";
        default: return russian ? RU_FALLBACK[type&63] : EN_FALLBACK[type&63];
        }
    }

    static int typeForSlot(long packedTypes, int slot) {
        return slot<0||slot>=10?63:(int)(packedTypes>>>(slot*6)&63);
    }

    /** kfZoom enters the defensive stance only for these fist-style weapons. */
    static boolean supportsBlock(int type) {
        return type==10||type==11||type==12;
    }
}
