/*
 * control_panel.h  --  WuBuOS Control Panel
 *
 * Phase 4.5: Win98/XP style Control Panel with applet system.
 * Applets: Display, Network, Sound, Theme/Personalization
 */

#ifndef WUBU_DOSGUI_CONTROLPANEL_H
#define WUBU_DOSGUI_CONTROLPANEL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* the world snapshot type (forward — the applets include wubu_world.h) */
struct wubu_world;

/* -- Applet System ------------------------------------------------- */

#define CP_MAX_APPLETS        16   /* 10 in use. Headroom is the guard: a register() past the bound returns -1 and
                                    * the newest applet silently never appears -- that is how this bound grew from 8. */
#define CP_MAX_RECENT_ENTRIES 16
/* Sidebar width: CP_SIDEBAR_W in control_panel.c (ask controlpanel_sidebar_w()). */
#define CP_CONTENT_MARGIN     16

typedef enum {
    CP_APPLET_DISPLAY     = 0,
    CP_APPLET_NETWORK     = 1,
    CP_APPLET_SOUND       = 2,
    CP_APPLET_THEME       = 3,
    CP_APPLET_KEYBOARD    = 4,
    CP_APPLET_MOUSE       = 5,
    CP_APPLET_PROGRAMS    = 6,  /* Add/Remove Programs */
    CP_APPLET_SYSTEM      = 7,  /* System properties */
    CP_APPLET_HARDWARE    = 8,  /* the machine the AGI perceives */
    CP_APPLET_PKG_SYNC    = 9,  /* signed revocation-feed sync control */
    CP_APPLET_FIRMWARE    = 10, /* BIOS/SMBIOS identity + what can update it (fwupd parity) */
    CP_APPLET_MIRROR      = 11, /* package mirrorlist, ranked (reflector parity) */
    CP_APPLET_ACCOUNT     = 12, /* the signed-in user (AccountsControl parity) */
    CP_APPLET_LIMITS      = 13, /* family limits: hours and days (ParentalControls parity) */
    CP_APPLET_SIGNIN      = 14, /* sign-in options: fingerprint state (BioEnrollment parity) */
    CP_APPLET_AI          = 15, /* the model endpoint this machine can reach (Client.AIX parity) */
    CP_APPLET_PEOPLE      = 16, /* contacts (PeopleExperienceHost parity) */
} CpAppletId;

typedef struct CpApplet CpApplet;

/* Applet lifecycle callbacks */
typedef void  (*CpAppletInitFn)    (CpApplet *applet);
/* fb_w/fb_h are the FULL surface (for the stride); x/y/w/h are the content
 * region. Without fb_w an applet has to guess the stride -- cp_sound guessed
 * 800 and drew its volume bar in the wrong place on every other screen. */
typedef void  (*CpAppletRenderFn)  (CpApplet *applet, uint32_t *fb,
                                    int fb_w, int fb_h, int x, int y, int w, int h);
typedef void  (*CpAppletMouseFn)   (CpApplet *applet, int x, int y, int btn, int kind);
typedef void  (*CpAppletKeyFn)     (CpApplet *applet, uint32_t key, uint32_t mods);
typedef void  (*CpAppletCleanupFn) (CpApplet *applet);

struct CpApplet {
    CpAppletId          id;
    char                name[48];
    char                desc[128];
    uint32_t            icon_color;
    CpAppletInitFn      init;
    CpAppletRenderFn    render;
    CpAppletMouseFn     mouse;
    CpAppletKeyFn       key;
    CpAppletCleanupFn   cleanup;
    void               *user_data;      /* Applet-specific state */
    bool                initialized;
};

/* -- Control Panel Manager ---------------------------------------- */

typedef struct {
    CpApplet            applets[CP_MAX_APPLETS];
    int                 applet_count;
    int                 active_applet;    /* Currently selected in sidebar */
    bool                open;
    int                 win_id;           /* Window ID if open in window */
    int                 sidebar_scroll;   /* For many applets */
} ControlPanel;

/* Global instance */
extern ControlPanel g_controlpanel;

/* -- Public API ---------------------------------------------------- */

/* Lifecycle */
void controlpanel_init(void);
void controlpanel_shutdown(void);

/* Applet registration */
int  controlpanel_register_applet(const CpApplet *applet);
void controlpanel_unregister_applet(CpAppletId id);
CpApplet *controlpanel_get_applet(CpAppletId id);

/* Window management */
void controlpanel_show(void);
void controlpanel_hide(void);
bool controlpanel_is_open(void);
void controlpanel_toggle(void);

/* Input handling */
void controlpanel_handle_key(uint32_t key, uint32_t mods);
void controlpanel_handle_mouse(int x, int y, int btn, int kind);

/* Rendering (called from WM) */
void controlpanel_render(uint32_t *fb, int fb_w, int fb_h);

/* -- Built-in Applet Factories ------------------------------------ */
/* These create pre-configured applets for standard categories */

CpApplet cp_create_display_applet(void);
CpApplet cp_create_network_applet(void);
CpApplet cp_create_sound_applet(void);
CpApplet cp_create_theme_applet(void);
CpApplet cp_create_hardware_applet(void);
CpApplet cp_create_firmware_applet(void);   /* control_panel_firmware.c */
CpApplet cp_create_mirror_applet(void);     /* control_panel_mirror.c */
int      cp_firmware_test_summary(char *out, size_t cap);
CpApplet cp_create_account_applet(void);    /* control_panel_account.c */
CpApplet cp_create_limits_applet(void);     /* control_panel_limits.c */
const void *cp_limits_test_policy(bool *dirty);
CpApplet cp_create_signin_applet(void);     /* control_panel_signin.c */
const void *cp_signin_test_probe(void);
int      cp_mirror_test_rows(char *first_url, size_t cap);
int      cp_account_test_login(char *out, size_t cap);
const char *cp_display_last_drawn(void);   /* the body line the Display page actually drew */
int  cp_display_row_count(void);           /* measured facts the Display page shows */
const char *cp_network_last_drawn(void);   /* the rows the Network page actually drew */
CpApplet cp_create_ai_applet(void);
const char *cp_ai_last_drawn(void);        /* the rows the AI page actually drew */
void        cp_ai_test_measure(void);      /* force a probe without a frame loop */
CpApplet cp_create_people_applet(void);
const char *cp_people_last_drawn(void);    /* the rows the People page actually drew */
void        cp_people_test_reload(void);   /* re-read the store without a frame loop */
CpApplet cp_create_programs_applet(void);
const char *cp_programs_last_drawn(void);  /* the rows the Programs page actually drew */
void        cp_programs_test_reload(void); /* re-read the registry without a frame loop */
const char *cp_theme_last_drawn(void);     /* and the Theme page */

/* The launcher the desktop's Settings icon uses (src/apps/apps.c). Creates a WM window whose draw is
 * this engine. Returns NULL when there is no window manager in the link. */
struct DosGuiWindow;
struct DosGuiWindow *control_panel_launch(void);

/* Chrome geometry: the renderer and the hit-test share these, and tests can ask for them. */
void controlpanel_render_at(uint32_t *fb, int fb_w, int fb_h, int ox, int oy, int ow, int oh);
int  controlpanel_sidebar_w(void);
int  controlpanel_header_h(void);
bool controlpanel_sidebar_row_rect(int i, int *x, int *y, int *w, int *h);
/* Test-only: override the line height the sidebar rows are sized from (0 = real metrics). */
void controlpanel_test_line_h(int h);
int  controlpanel_sidebar_hit(int mx, int my);
int controlpanel_active_index(void);
int controlpanel_applet_count(void);   /* the page the sidebar has selected */
CpApplet *controlpanel_page_at(int index);   /* a page by position (NULL out of range) */
typedef int (*WorldStateFn)(char *buf, size_t cap);
void cp_hardware_set_provider(WorldStateFn fn);
int cp_hardware_test_render(char *out, size_t cap);

/* the Display applet (world-driven) */
typedef const struct wubu_world *(*DisplaySnapFn)(void);
void cp_display_set_snapshot(DisplaySnapFn fn);
int cp_display_test_line(char *out, size_t cap);

/* the Network applet (world-driven) */
typedef const struct wubu_world *(*NetworkSnapFn)(void);
void cp_network_set_snapshot(NetworkSnapFn fn);
int cp_network_test_line(char *out, size_t cap);

/* the Theme applet (the theme engine) */
void cp_theme_set_pending(int theme_id);
int cp_theme_test_line(char *out, size_t cap);

/* -- Display Applet Types ------------------------------------------ */

#define CP_MAX_RESOLUTIONS  16
#define CP_MAX_REFRESH_RATES 8

typedef enum {
    CP_ORIENT_LANDSCAPE      = 0,
    CP_ORIENT_PORTRAIT       = 1,
    CP_ORIENT_LANDSCAPE_FLIP = 2,
    CP_ORIENT_PORTRAIT_FLIP  = 3,
} CpOrientation;

typedef struct {
    int width;
    int height;
    int refresh_rates[CP_MAX_REFRESH_RATES];
    int refresh_count;
    int current_refresh_idx;
} CpResolution;

typedef struct {
    CpResolution  resolutions[CP_MAX_RESOLUTIONS];
    int           resolution_count;
    int           current_res_idx;
    int           current_dpi;      /* 96, 120, 144, 192 (100%, 125%, 150%, 200%) */
    CpOrientation orientation;
    int           monitor_count;
    struct {
        int x, y;
        int width, height;
        bool primary;
        bool enabled;
    } monitors[4];
    bool          pending_changes;
} CpDisplayState;

/* -- Network Applet Types ------------------------------------------ */

#define CP_MAX_INTERFACES  8
#define CP_MAX_WIFI_NETWORKS 32
#define CP_MAX_IP_ADDRS    4

typedef enum {
    CP_IF_TYPE_ETHERNET = 0,
    CP_IF_TYPE_WIFI     = 1,
    CP_IF_TYPE_VPN      = 2,
    CP_IF_TYPE_TETHER   = 3,
    CP_IF_TYPE_LOOPBACK = 4,
    CP_IF_TYPE_UNKNOWN  = 5,
} CpInterfaceType;

typedef enum {
    CP_IF_STATE_UP       = 0,
    CP_IF_STATE_DOWN     = 1,
    CP_IF_STATE_CONNECTING = 2,
    CP_IF_STATE_DISCONNECTED = 3,
} CpInterfaceState;

typedef enum {
    CP_WIFI_SEC_OPEN     = 0,
    CP_WIFI_SEC_WEP      = 1,
    CP_WIFI_SEC_WPA      = 2,
    CP_WIFI_SEC_WPA2     = 3,
    CP_WIFI_SEC_WPA3     = 4,
    CP_WIFI_SEC_ENTERPRISE = 5,
} CpWifiSecurity;

typedef struct {
    char            name[32];       /* e.g., "eth0", "wlan0" */
    char            friendly[64];   /* e.g., "Intel Wi-Fi 6E AX210" */
    CpInterfaceType type;
    CpInterfaceState state;
    char            mac[18];
    char            ipv4[CP_MAX_IP_ADDRS][16];
    int             ipv4_count;
    char            ipv6[CP_MAX_IP_ADDRS][40];
    int             ipv6_count;
    char            gateway[16];
    char            dns[2][16];
    int             signal_bars;    /* 0-4 for wifi */
    bool            is_default;
    bool            enabled;
} CpNetworkInterface;

typedef struct {
    char            ssid[64];
    CpWifiSecurity  security;
    int             signal_bars;    /* 0-4 */
    int             frequency;      /* MHz */
    bool            connected;
} CpWifiNetwork;

typedef struct {
    CpNetworkInterface interfaces[CP_MAX_INTERFACES];
    int                interface_count;
    CpWifiNetwork      wifi_networks[CP_MAX_WIFI_NETWORKS];
    int                wifi_count;
    int                selected_interface;
    int                selected_wifi;
    bool               scanning;
    char               passphrase[64];
    int                passphrase_len;
    bool               show_passphrase;
} CpNetworkState;

/* -- Sound Applet Types -------------------------------------------- */

#define CP_MAX_AUDIO_DEVICES 16

typedef enum {
    CP_AUDIO_OUTPUT = 0,
    CP_AUDIO_INPUT  = 1,
} CpAudioDirection;

typedef struct {
    char          name[64];
    char          description[128];
    CpAudioDirection direction;
    int           volume;         /* 0-100 */
    bool          mute;
    bool          is_default;
    int           channels;
    int           sample_rate;
    bool          active;         /* Currently playing/recording */
} CpAudioDevice;

typedef struct {
    CpAudioDevice output_devices[CP_MAX_AUDIO_DEVICES];
    int           output_count;
    CpAudioDevice input_devices[CP_MAX_AUDIO_DEVICES];
    int           input_count;
    int           master_volume;  /* 0-100 */
    bool          master_mute;
    int           selected_output;
    int           selected_input;
    bool          test_tone_playing;
} CpSoundState;

/* -- Theme/Personalization Applet Types ---------------------------- */

#define CP_MAX_THEMES        16
#define CP_MAX_CUSTOM_THEMES 8
#define CP_COLOR_ROLES       16

typedef enum {
    CP_COLOR_BG              = 0,
    CP_COLOR_FG              = 1,
    CP_COLOR_TITLE_ACTIVE    = 2,
    CP_COLOR_TITLE_INACTIVE  = 3,
    CP_COLOR_BUTTON_FACE     = 4,
    CP_COLOR_BUTTON_HOVER    = 5,
    CP_COLOR_BUTTON_PRESSED  = 6,
    CP_COLOR_BORDER_LIGHT    = 7,
    CP_COLOR_BORDER_DARK     = 8,
    CP_COLOR_BORDER_DARKEST  = 9,
    CP_COLOR_SELECT_BG       = 10,
    CP_COLOR_SELECT_TEXT     = 11,
    CP_COLOR_MENU_BG         = 12,
    CP_COLOR_MENU_TEXT       = 13,
    CP_COLOR_TOOLTIP_BG      = 14,
    CP_COLOR_DISABLED        = 15,
} CpColorRole;

typedef struct {
    char        name[48];
    uint32_t    colors[CP_COLOR_ROLES];
    bool        is_builtin;
    bool        rounded_buttons;
    bool        gradient_titles;
    bool        luna_start_button;
    char        wallpaper_path[256];
} CpTheme;

typedef struct {
    CpTheme       themes[CP_MAX_THEMES];
    int           theme_count;
    int           current_theme_idx;
    CpTheme       custom_themes[CP_MAX_CUSTOM_THEMES];
    int           custom_count;
    int           preview_theme_idx;    /* For live preview */
    char          wallpaper_path[256];
    int           wallpaper_mode;       /* 0=center, 1=tile, 2=stretch */
} CpThemeState;

/* -- Applet State Accessors ---------------------------------------- */

CpDisplayState *cp_display_state(void);
CpNetworkState *cp_network_state(void);
CpSoundState   *cp_sound_state(void);
CpThemeState   *cp_theme_state(void);

/* -- Helpers ------------------------------------------------------- */

const char *cp_color_role_name(CpColorRole role);
const char *cp_orientation_name(CpOrientation o);
const char *cp_wifi_sec_name(CpWifiSecurity s);
const char *cp_if_type_name(CpInterfaceType t);
const char *cp_if_state_name(CpInterfaceState s);

#endif /* WUBU_DOSGUI_CONTROLPANEL_H */