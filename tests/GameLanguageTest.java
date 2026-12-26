package org.cryostasis.port;

import java.io.File;
import java.nio.file.Files;
import java.util.Map;

/** javac -d <out> android/app/src/org/cryostasis/port/GameLanguage.java tests/GameLanguageTest.java */
final class GameLanguageTest {
    private static void put(File root, String path) throws Exception {
        File file = new File(root, path);
        file.getParentFile().mkdirs();
        Files.write(file.toPath(), new byte[]{1});
    }

    private static void check(Map<String, String> got, String text, String voice, String what) {
        if (!java.util.Objects.equals(got.get("option.text_language"), text) || !java.util.Objects.equals(got.get("option.voice_language"), voice))
            throw new AssertionError(what + ": " + got);
        System.out.println("PASS " + what + ": " + got);
    }

    public static void main(String[] args) throws Exception {
        File root = Files.createTempDirectory("cryo-language").toFile();
        check(GameLanguage.firstChoices(null, "ru"), null, null, "no folder yet");
        put(root, "Data/Scripts/text/EN/interface/menu.cfg");
        check(GameLanguage.firstChoices(root, "ru"), null, null, "English files only");
        put(root, "Data/Scripts/text/RU/interface/menu.cfg");
        check(GameLanguage.firstChoices(root, "ru"), null, null, "Russian text without its font");
        put(root, "data/textures/interface/text/ru/newfont.tga");
        check(GameLanguage.firstChoices(root, "ru"), "ru", null, "Russian text, no voices");
        put(root, "Data/Sounds/voiceover/RU/voiceover_levels.fev");
        put(root, "Data/Sounds/voiceover/RU/voiceover_levels.fsb");
        check(GameLanguage.firstChoices(root, "ru"), "ru", "ru", "Russian text and voices");
        check(GameLanguage.firstChoices(root, "en"), null, null, "English launcher");
    }
}
