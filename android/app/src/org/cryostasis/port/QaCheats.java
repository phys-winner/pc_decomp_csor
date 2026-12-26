package org.cryostasis.port;

import android.app.Activity;
import android.app.AlertDialog;
import android.widget.ArrayAdapter;
import android.widget.ListView;
import java.util.ArrayList;

/** QA menu: console statements and host-generated argument-bearing script wrappers. */
final class QaCheats {
    interface Sink { void run(String... lines); }

    private static final class Item {
        final String category;
        final String en, ru;
        final String[] lines;
        Item(String category, String en, String ru, String... lines) {
            this.category = category;
            this.en = en;
            this.ru = ru;
            this.lines = lines;
        }
    }

    /* GiveOneWeaponNow types: Data/Scripts/description/characters.cfg. Ammo counts match player.s. */
    private static final Item[] ITEMS = {
        item("weapons", "Mosin rifle + 5", "Винтовка Мосина + 5", "r.weapon 1", "@script call GiveOneWeaponNow(192,5)"),
        item("weapons", "Scoped Mosin + 5", "Мосин с оптикой + 5", "r.weapon 1", "@script call GiveOneWeaponNow(193,5)"),
        item("weapons", "SVT-40 + 10", "СВТ-40 + 10", "r.weapon 1", "@script call GiveOneWeaponNow(195,10)"),
        item("weapons", "Flare pistol + 2", "Ракетница + 2", "r.weapon 1", "@script call GiveOneWeaponNow(197,2)"),
        item("weapons", "PPSh-41 + 71", "ППШ-41 + 71", "r.weapon 1", "@script call GiveOneWeaponNow(198,71)"),
        item("weapons", "Fire axe", "Пожарный топор", "r.weapon 1", "@script call GiveOneWeaponNow(213,1)"),
        item("weapons", "Valve wheel", "Вентиль", "r.weapon 1", "@script call GiveOneWeaponNow(200,1)"),
        item("weapons", "Heater + 21", "Обогреватель + 21", "r.weapon 1", "@script call GiveOneWeaponNow(232,21)"),
        item("weapons", "Unlimited ammo on", "Бесконечные патроны", "unlimited_ammo 1"),
        item("weapons", "Unlimited ammo off", "Обычные патроны", "unlimited_ammo 0"),

        /* Names: Data/Scripts/text/EN/interface/levels.cfg. The shipped scripts have no Russian level file. */
        level("bios20", "1. Dream", "1. Сон"),
        level("bios31", "2. Forest", "2. Лес"),
        level("bios32", "3. Swamp", "3. Болото"),
        level("bios41", "4. Storm", "4. Буря"),
        level("bios41a", "5. Glacier", "5. Ледник"),
        level("bios42", "6. Ties", "6. Узы"),
        level("bios43", "7. Darkness", "7. Тьма"),
        level("bios51", "8. Heart", "8. Сердце"),
        level("bios51a", "9. Stress", "9. Напряжение"),
        level("bios52", "10. Cold", "10. Холод"),
        level("bios60", "11. Fear", "11. Страх"),
        level("bios71", "12. Escape", "12. Побег"),
        level("bios72", "13. Beasts", "13. Звери"),
        level("bios81", "14. Poison", "14. Яд"),
        level("bios82", "15. Choice", "15. Выбор"),
        level("bios83", "16. Heat", "16. Жар"),
        level("bios90", "17. Chronos", "17. Хронос"),
        level("bios91", "18. Light", "18. Свет"),

        item("player", "God mode on", "Бессмертие", "@god 1"),
        item("player", "God mode off", "Обычный режим", "@god 0"),
        item("player", "Full health", "Полное здоровье", "@script call SetPlayerHealth(100)"),
        item("player", "Noclip and fly on", "Сквозь стены и полёт", "d.noclip 1", "d.fly 1"),
        item("player", "Noclip and fly off", "Обычное движение", "d.noclip 0", "d.fly 0"),

        item("misc", "Default weapon kit", "Стандартный набор", "exec data\\scripts\\commands\\give.s")
    };

    private QaCheats() { }

    private static Item item(String category, String en, String ru, String... lines) {
        return new Item(category, en, ru, lines);
    }

    private static Item level(String map, String en, String ru) {
        return new Item("locations", en, ru, "map " + map);
    }

    static void show(Activity activity, boolean russian, Sink sink) {
        String[] categories = {
            russian ? "Оружие и патроны" : "Weapons and ammo",
            russian ? "Локации" : "Locations",
            russian ? "Игрок" : "Player",
            russian ? "Прочее" : "Misc"
        };
        String[] keys = {"weapons", "locations", "player", "misc"};
        new AlertDialog.Builder(activity)
            .setTitle(russian ? "QA-читы" : "QA cheats")
            .setItems(categories, (dialog, which) -> showCategory(activity, russian, keys[which], categories[which], sink))
            .show();
    }

    private static void showCategory(Activity activity, boolean russian, String key, String title, Sink sink) {
        ArrayList<Item> items = new ArrayList<>();
        ArrayList<String> labels = new ArrayList<>();
        for (Item item : ITEMS) if (item.category.equals(key)) {
            items.add(item);
            labels.add(russian ? item.ru : item.en);
        }
        ListView list = new ListView(activity);
        list.setAdapter(new ArrayAdapter<>(activity, android.R.layout.simple_list_item_1, labels));
        AlertDialog dialog = new AlertDialog.Builder(activity).setTitle(title).setView(list).show();
        list.setOnItemClickListener((parent, view, position, id) -> {
            dialog.dismiss();
            sink.run(items.get(position).lines);
        });
    }
}
