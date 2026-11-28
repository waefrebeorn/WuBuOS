/* wubu_account_test.c -- OOBE account-record gate. */
#include "wubu_account.h"
#include <stdio.h>
#include <string.h>

static int fails = 0, checks = 0;
#define OK(cond, msg) do { checks++; if (!(cond)) { printf("FAIL %s\n", msg); fails++; } } while (0)

int main(void)
{
    wubu_account_t rec;
    char line[WUBU_ACCOUNT_RECORD_MAX];

    /* Deterministic (pinned salt): build, serialise, verify. */
    OK(wubu_account_build(&rec, "wubu", "omar-x1", "us", "hunter2", "fixedsalt") == 0,
       "build with pinned salt");
    int n = wubu_account_record_str(&rec, line, sizeof(line));
    OK(n > 0 && strstr(line, "user=wubu") && strstr(line, "host=omar-x1")
       && strstr(line, "kbd=us") && strstr(line, "pw=$6$"),
       "record serialises all fields and the $6$ hash");
    /* The identity is pinned (SteamOS enforce-UID-GID parity). */
    OK(strstr(line, "uid=1000") && strstr(line, "gid=1000"),
       "record carries the fixed uid/gid identity");
    OK(rec.uid == WUBU_ACCOUNT_UID && rec.gid == WUBU_ACCOUNT_GID,
       "struct identity is the pinned 1000/1000");

    /* The hash is the real thing: verify() accepts the password, rejects wrong. */
    OK(wubu_account_verify(&rec, "hunter2"), "correct password verifies");
    OK(!wubu_account_verify(&rec, "hunt3r2"), "wrong password rejected");
    OK(!wubu_account_verify(&rec, ""), "empty password rejected");

    /* Two boots with the same password must NOT reuse the same salt (shadow req),
     * so the hashes differ even with an unpinned build. Pin instead for exactly. */
    wubu_account_t r2;
    OK(wubu_account_build(&r2, "wubu", "omar-x1", "us", "hunter2", "fixedsalt") == 0,
       "rebuild with same pinned salt");
    OK(strcmp(rec.hash, r2.hash) == 0,
       "pinned salt yields the identical hash (deterministic)");
    OK(wubu_account_verify(&r2, "hunter2"), "rebuilt record verifies");

    /* Unpinned salts differ. */
    wubu_account_t r3;
    OK(wubu_account_build(&r3, "wubu", "omar-x1", "us", "hunter2", NULL) == 0,
       "build with generated salt");
    OK(strcmp(rec.hash, r3.hash) != 0,
       "generated salt differs from pinned (fresh salt per boot)");
    OK(wubu_account_verify(&r3, "hunter2"), "generated-salt record verifies");

    /* Fail-closed on names that would corrupt a shadow file. */
    OK(wubu_account_build(&r3, "wu:bu", "h", "us", "pw", "fixed") == -1, "colon refused");
    OK(wubu_account_build(&r3, "wu bu", "h", "us", "pw", "fixed") == -1, "space refused");
    OK(wubu_account_build(&r3, "a/b", "h", "us", "pw", "fixed") == -1, "slash refused");
    OK(wubu_account_build(&r3, "", "h", "us", "pw", "fixed") == -1, "empty user refused");
    OK(wubu_account_build(&r3, "wu", "h", "us", "", "fixed") == -1, "empty password refused");

    /* A record with a bad stored hash never verifies, it does not crash. */
    wubu_account_t bad = rec;
    bad.hash[0] = 'x';
    OK(!wubu_account_verify(&bad, "hunter2"), "corrupt stored hash never verifies");

    /* ---- SLERM-2014: reset requires re-authentication ------------------------------------
     * The refusal path is asserted FIRST and on its own, because an implementation that skips it is
     * exactly the pre-fix behaviour: the password changes for anyone who asks. */
    {
        wubu_account_t a;
        char before[WUBU_ACCOUNT_RECORD_MAX];
        OK(wubu_account_build(&a, "wubu", "omar-x1", "us", "hunter2", "fixedsalt") == 0, "reset: base account");
        wubu_account_record_str(&a, before, sizeof before);

        const char *strong = "Correct-Horse-9";
        OK(wubu_account_reset_password(&a, "wrong-current", strong, "salt2") == WUBU_ACCOUNT_ERR_REAUTH,
           "a wrong current password is REFUSED");
        OK(wubu_account_verify(&a, "hunter2"), "after a refused reset the old password still works");
        OK(!wubu_account_verify(&a, strong), "after a refused reset the new password does not work");
        {
            char after[WUBU_ACCOUNT_RECORD_MAX];
            wubu_account_record_str(&a, after, sizeof after);
            OK(strcmp(before, after) == 0, "a refused reset leaves the record byte-identical");
        }

        OK(wubu_account_reset_password(&a, "hunter2", "short", "salt2") == WUBU_ACCOUNT_ERR_POLICY,
           "a weak new password is refused by policy");
        OK(wubu_account_verify(&a, "hunter2"), "after a policy refusal the old password still works");

        OK(wubu_account_reset_password(&a, "hunter2", "hunter2", "salt2") == WUBU_ACCOUNT_ERR_SAME,
           "reusing the current password is refused");

        OK(wubu_account_reset_password(&a, "hunter2", strong, "salt2") == WUBU_ACCOUNT_OK,
           "reset succeeds after re-authentication");
        OK(wubu_account_verify(&a, strong), "the new password works");
        OK(!wubu_account_verify(&a, "hunter2"), "the old password is dead");

        OK(wubu_account_reset_password(NULL, "x", "y", NULL) == WUBU_ACCOUNT_ERR_ARGS, "null record refused");
        OK(wubu_account_reset_password(&a, "", strong, NULL) == WUBU_ACCOUNT_ERR_ARGS, "empty current refused");
        OK(wubu_account_reset_password(&a, strong, NULL, NULL) == WUBU_ACCOUNT_ERR_ARGS, "null new refused");
    }

    printf(fails ? "FAIL %d\n" : "PASS %d checks\n", fails ? fails : checks);
    return fails ? 1 : 0;
}
