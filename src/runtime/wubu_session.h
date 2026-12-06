/*
 * wubu_session.h -- the session manager (SteamOS desktop-space steal).
 */
#ifndef WUBU_RT_SESSION_H   /* was WUBU_SESSION_H: collided with gui/wubu_session.h */
#define WUBU_RT_SESSION_H

#include <stdint.h>
#include <stddef.h>

/* the sessions (mirrors SteamOS's Game Mode / Desktop Mode) */
enum {
    WUBU_SESSION_GAME    = 0,   /* the gamescope compositor session */
    WUBU_SESSION_DESKTOP = 1,   /* the dosgui/Plasma desktop session */
};

/* the session launch commands (what the switch produces) */
#define WUBU_SESSION_GAME_CMD     "steam -steamos3 -steampal"
#define WUBU_SESSION_DESKTOP_CMD  "wubu-desktop"

/* SS1: init — start in the given session (desktop by default). */
/* Named wubu_rt_session_init: the GUI desktop session manager
 * (src/gui/wubu_session.c) owns wubu_session_init(void). One owner per
 * concern -- the VSL desktop/game session switch lives here. */
void wubu_rt_session_init(int session);

/* SS2: the current session. */
int wubu_session_current(void);

/* SS3: set to a specific session. Returns 0 on success. */
int wubu_session_set(int session);

/* SS4: switch to the OTHER session. */
int wubu_session_switch(void);

/* SS5: the launch command of the last switch. */
const char *wubu_session_last_cmd(void);

/* SS6: the test hooks. */
typedef struct {
    int  current;
    int  initialized;
    char last_cmd[1024];
} wubu_session_view_t;
int wubu_session_get(wubu_session_view_t *out);

/* SS7: parse a session name ("game" / "desktop"), -1 on error. */
int wubu_session_from_name(const char *name);

/* SS7b: a host mode (HMODE_* from hosted.h) to a human label, e.g.
 * HMODE_GUI -> "GUI", HMODE_GAME -> "Game". */
const char *wubu_session_mode_name(int mode);

/* SS8: the GAME LAUNCH — the desktop's Play action. Writes the game
 * bytes to a temp file + runs it shell-free. Returns the pid, -1 on
 * failure. */
int wubu_session_launch_game(void *hosted, const uint8_t *game,
                             size_t size, const char *name);

/* the session names (for the /n control plane) */
const char *wubu_session_name(int s);

#endif
