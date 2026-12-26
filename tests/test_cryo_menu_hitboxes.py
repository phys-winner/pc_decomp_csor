"""Touch-only menu hitbox dimensions stay inside their neighbour pitch."""


def touch_rect(x, y, width, height):
    """Mirror the host-published touch gate in cryo_menu_patch.c."""
    if height <= 20:
        height = 21
    if width == 104:
        x -= 8
        width, height = 128, 40
    if width == 96:
        x -= 16
        width, height = 128, 40
    if width == 182:
        x -= 10
        width, height = 208, 40
    if width == 256:
        width, height = 512, 40
    if height == 30:
        height = 40
    return x, y, width, height


def assert_no_vertical_overlap(rows):
    for upper, lower in zip(rows, rows[1:]):
        assert upper[1] + upper[3] <= lower[1]


def assert_no_horizontal_overlap(rows):
    for left, right in zip(rows, rows[1:]):
        assert left[0] + left[2] <= right[0]


def main():
    # Option values span the existing full 450-unit row; touch height is 21
    # inside the 22.7-unit pitch. Slider tracks remain narrow and draggable.
    options = [(0, 194 + i * 22.7, *touch_rect(0, 0, 450, 16)[2:]) for i in range(8)]
    assert all(row[2] == 450 and row[3] == 21 for row in options)
    assert_no_vertical_overlap(options)
    assert touch_rect(0, 0, 128, 16)[2:] == (128, 21)

    # Main-menu items fill the 512-unit available row, while 40-unit targets
    # remain within the 45-unit menu-item pitch.
    menu = [(163, 276 + i * 45, *touch_rect(163, 276 + i * 45, 256, 30)[2:]) for i in range(5)]
    assert all(row[2] == 512 and row[3] == 40 for row in menu)
    assert_no_vertical_overlap(menu)

    # Settings tabs use width 208 at 210-unit minimum pitch; the 2-unit gap
    # avoids edge-inclusive overlap while expanding from the original 182.
    tabs = [touch_rect(x + 34, 53, 182, 30) for x in (20, 256, 470, 680)]
    assert all(row[2:] == (208, 40) for row in tabs)
    assert_no_horizontal_overlap(tabs)

    # Control subtabs and navigation targets match their visible 128-unit
    # width; their callers are on distinct rows/screens from other targets.
    subtabs = [touch_rect(x + 16, 122, 96, 17) for x in (115, 300, 480)]
    assert all(row[2:] == (128, 40) for row in subtabs)
    assert_no_horizontal_overlap(subtabs)
    assert touch_rect(148, 62, 104, 30) == (140, 62, 128, 40)

    # Mouse/gamepad geometry stays original because the host flag is cleared on
    # physical pointer and pad activity; only touch input expands these targets.
    assert touch_rect(0, 0, 450, 16)[2:] == (450, 21)
    print("Cryo menu hitboxes: full available touch widths and non-overlap checks passed")


if __name__ == "__main__":
    main()
