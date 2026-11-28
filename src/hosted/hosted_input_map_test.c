/* hosted_input_map_test.c -- the button-number contract, checked where it broke.
 *
 * Host mask 2 is the RIGHT button; guest button 2 is the MIDDLE one. That single confusion is why
 * right-click did nothing in the file list while every existing menu worked.
 */
#include "hosted_input_map.h"

#include <stdio.h>

static int checks, failures;

static void expect(int mask, int want, const char *what)
{
    checks++;
    int got = hosted_held_button(mask);
    if (got != want) {
        failures++;
        printf("FAIL: %s (mask %d -> %d, wanted %d)\n", what, mask, got, want);
    }
}

int main(void)
{
    expect(1, 1, "left held is button 1");
    expect(2, 3, "RIGHT held (mask bit 2) is button 3 -- the context menu case");
    expect(4, 2, "middle held (mask bit 4) is button 2");
    expect(3, 3, "left+right held resolves to right");
    expect(5, 2, "left+middle (1|4) is middle, not right: right is bit 2");
    expect(7, 3, "left+middle+right (1|2|4) resolves to right");
    expect(0, 0, "nothing held is 0");

    printf("=== hosted_input_map: %d passed, %d failed ===\n", checks - failures, failures);
    return failures ? 1 : 0;
}
