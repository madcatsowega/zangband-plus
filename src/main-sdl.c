/* File: main-sdl.c
 *
 * Native SDL 2.30.11 + Vivante GC200 ZAngband+ Frontend for RS-97 Plus (RetroFW 2.3+).
 *
 * Features:
 * - Tear-free, zero-blip double-buffered GC200 rendering (PRESENTVSYNC)
 * - True 3D Isometric view (Color / Parchment / Blue Map) + Gervais 2001 32x32 + ASCII
 * - Real-time GC200 radial torchlight, sprite shadows, Unique halos, status pips & VFX
 * - Native Graphical Handheld Overlays over the live Isometric dungeon:
 *     * Graphical Inventory, Equipment, Item Actions & Item Inspection Card
 *     * Graphical Town Shops & Home (Buy / Sell / Take / Stash tabs)
 *     * Graphical Spellbook (Cast / Study tabs) & 1-tap Quick-Cast
 *     * Graphical Floor Loot Picker, Character Sheet, Stairs Card & Overhead Tactical Map
 * - Smart Context 'A' Button with live HUD pill (stairs, pickup/loot, open door,
 *   disarm trap, enter shop, attack adjacent monster, search, [y/n/k], -more-)
 * - Caves of Qud-style 8-way Movement:
 *     * Hold L + D-pad = 45-degree diagonal move (Tap L = OSK)
 *     * Hold R + D-pad = Auto-run / sprint (Tap R = Commands)
 *     * Simultaneous D-pad chording also supported
 */
#include "angband.h"

#ifdef USE_SDL

#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_image.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Native RS-97 Plus physical framebuffer dimensions (2:1 wide pixels) */
#define RF_W 320
#define RF_H 480

/* ZAngbandTK HUD layout on 320x480 */
#define HUD_TOP_H  56
#define HUD_BOT_H  54
#define MAP_Y0     HUD_TOP_H
#define MAP_H      (RF_H - HUD_TOP_H - HUD_BOT_H)

/* View modes */
#define VIEW_ISO_COLOR 0
#define VIEW_ISO_INK   1
#define VIEW_ISO_BLUE  2
#define VIEW_GERVAIS   3
#define VIEW_ASCII     4
#define VIEW_COUNT     5

/* Tile zoom levels */
#define ZOOM_CLOSE  0
#define ZOOM_MEDIUM 1
#define ZOOM_WIDE   2
#define ZOOM_COUNT  3

/* Special overlay / menu command codes (ch <= 0) */
#define ACT_HELP       0
#define ACT_VIEW      (-2)
#define ACT_ZOOM      (-3)
#define ACT_MINIMAP   (-4)
#define ACT_ISOPAD    (-5)
#define ACT_SCALE     (-6)
#define ACT_INVEN     (-7)
#define ACT_EQUIP     (-8)
#define ACT_CHAR      (-9)
#define ACT_REST_FULL (-10)
#define ACT_PICKUP    (-11)
#define ACT_OVERMAP   (-12)
#define ACT_SPELL     (-13)
#define ACT_QCAST     (-14)
#define ACT_AUTOEXP   (-15)
#define ACT_MSGLOG    (-16)
#define ACT_MONINFO   (-17)
#define ACT_SFX       (-18)
#define ACT_KNOWLEDGE (-19)
#define ACT_POWERS    (-20)
#define ACT_MUTATIONS (-21)

/* Isometric tile sheet constants (64x80 tiles, 16 cols x 40 rows) */
#define ISO_TW         64
#define ISO_TH         80
#define ISO_COLS       16
#define ISO_STRIP_ROWS 20
#define ISO_STRIPS     2

/* Gervais 2001 tile sheet constants (32x32 tiles, 128 cols x 35 rows) */
#define DVG_TW         32
#define DVG_TH         32
#define DVG_STRIP_COLS 32
#define DVG_STRIPS     4

/* Isometric terrain kinds */
#define ISO_KIND_NONE  0
#define ISO_KIND_TILE  1
#define ISO_KIND_WALL  2
#define ISO_KIND_DOOR  3
#define ISO_KIND_SHOP  4

/* Display scale presets for full-screen text/birth/store/ASCII mode */
typedef struct {
	const char *name;
	const char *file;
	int cell_w;
	int cell_h;
} rf_scale_t;

static const rf_scale_t rf_scales[] = {
	{ "6x13 Bold (80x24)", "6X13B.FON",   6, 13 },
	{ "6x12 Crisp (80x26)","6x12x.fon",   6, 12 },
	{ "6x10 Dense (80x32)","6x10x.fon",   6, 10 },
	{ "8x13 Bold (80x24)", "8X13B.FON",   8, 13 },
	{ "8x12 Bold (80x26)", "8x12xb.fon",  8, 12 },
	{ "7x13 Bold (80x24)", "7X13B.FON",   7, 13 },
};
static const int rf_n_scales = (int)(sizeof rf_scales / sizeof rf_scales[0]);

static const char *view_mode_names[VIEW_COUNT] = {
	"Isometric (Color)",
	"Isometric (Parchment)",
	"Isometric (Blue Map)",
	"Gervais 2001 (32x32)",
	"Classic ASCII"
};

static const char *zoom_names[ZOOM_COUNT] = {
	"Close",
	"Medium",
	"Wide"
};

static int rf_view_mode = VIEW_ISO_COLOR;
static int rf_zoom      = ZOOM_MEDIUM;
static int rf_minimap   = 1;
static int rf_isopad    = 0;
static int rf_scale     = 0;
static int rf_sfx       = 1;

cptr help_sdl[] =
{
	"To use SDL2 ZAngband+ (RetroFW 2.3+ handheld)",
	NULL
};

/* ------------------------------------------------------------------ */
/* Core SDL2 / Terminal State                                         */
/* ------------------------------------------------------------------ */

static SDL_Window   *win = NULL;
static SDL_Renderer *ren = NULL;

static TTF_Font *term_font = NULL;
static TTF_Font *hud_font  = NULL;
static int hud_cw = 8, hud_ch = 16;

static int cell_w = 6, cell_h = 13;
static int term_cols = 80, term_rows = 24;
static int term_tex_w = 480, term_tex_h = 312;

static SDL_Texture *term_tex = NULL;
static SDL_Surface *term_surf = NULL;
static SDL_Surface *term_glyph_cache[16][96];
static SDL_Texture *hud_glyph_cache[16][96];

static term term_main_body;
static byte *fb_attr = NULL;
static char *fb_char = NULL;
static int curs_x = 0, curs_y = 0;
static int curs_vis = 1;
static int term_dirty = 1;

/* Shoulder & Y modifier state for Caves of Qud-style Tap vs. Hold */
static int mod_l_held = 0;
static int mod_l_used = 0;
static int mod_r_held = 0;
static int mod_r_used = 0;
static int mod_y_held = 0;
static int mod_y_used = 0;
static int map_writes_this_frame = 0;
static int title_show_credits = 0;
static Uint32 last_present_ms = 0;
static int pending_redraw = 0;

/* Transient spell/arrow projectile overlay */
#define MAX_PROJ 24
typedef struct {
	int gx, gy;
	byte attr;
	char ch;
	Uint32 expire;
} proj_fx_t;
static proj_fx_t proj_fx[MAX_PROJ];
static int proj_fx_count = 0;

/* Floating combat damage / heal / kill numbers & hit-flash tracking */
#define MAX_FLOAT_FX 16
typedef struct {
	int gx, gy;
	char text[12];
	Uint8 r, g, b;
	Uint32 start;
	Uint32 expire;
} float_fx_t;
static float_fx_t float_fx[MAX_FLOAT_FX];
static int float_fx_n = 0;

#define MAX_TRACK_MON 1024
static int mon_prev_hp[MAX_TRACK_MON];
static short mon_prev_x[MAX_TRACK_MON];
static short mon_prev_y[MAX_TRACK_MON];
static Uint32 mon_hit_until[MAX_TRACK_MON];
static int player_prev_hp = -1;
static Uint32 player_hit_until = 0;
static int vfx_last_depth = -999;

/* ------------------------------------------------------------------ */
/* ZAngbandTK Tileset Atlases & Mapping Tables                        */
/* ------------------------------------------------------------------ */

static SDL_Texture *dvg_strips[DVG_STRIPS];
static int dvg_loaded = 0;

static SDL_Texture *iso_strips[ISO_STRIPS];
static int iso_loaded_style = -1;
static Uint8 iso_paper[3] = { 10, 10, 14 };

typedef struct {
	unsigned char row;
	unsigned char col;
	unsigned char valid;
} dvg_tile_t;

static dvg_tile_t *mon_tiles = NULL;
static int mon_tiles_n = 0;
static dvg_tile_t *obj_tiles = NULL;
static int obj_tiles_n = 0;
static dvg_tile_t feat_dvg_lit[256];
static dvg_tile_t feat_dvg_dark[256];
static dvg_tile_t player_dvg_tile;
static int player_cached_race = -1;
static int player_cached_class = -1;
static int tiles_mapped = 0;

#define MAX_PRF_ENTRIES 1600
typedef struct {
	char name[52];
	unsigned char row;
	unsigned char col;
} prf_entry_t;

static prf_entry_t prf_mon[MAX_PRF_ENTRIES];
static int prf_mon_n = 0;
static prf_entry_t prf_obj[MAX_PRF_ENTRIES];
static int prf_obj_n = 0;

typedef struct {
	unsigned char kind;
	short cell;
	short cut;
	unsigned char vars;
} iso_feat_t;

static iso_feat_t iso_feat_map[256];
static int iso_feat_inited = 0;

/* ------------------------------------------------------------------ */
/* Handheld Graphical UI State                                        */
/* ------------------------------------------------------------------ */

typedef enum {
	UI_NONE = 0,
	UI_OSK,
	UI_ACTION,
	UI_CMD,
	UI_SYS,
	UI_HELP,
	UI_INVEN,
	UI_ITEM_ACT,
	UI_ITEM_INFO,
	UI_CHARSHEET,
	UI_SPELL,
	UI_FLOOR,
	UI_OVERMAP,
	UI_STORE_INFO,
	UI_BIND_WHEEL,
	UI_MON_INFO,
	UI_MSGLOG,
	UI_TITLE_NEW,
	UI_TITLE_DEL,
	UI_KNOWLEDGE
} ui_mode_t;

static ui_mode_t ui_mode = UI_NONE;
static int osk_r = 2, osk_c = 5;
static int osk_shift = 0;
static int list_sel = 0;
static int cmd_page = 0;
static int shown_tip = 0;

/* Graphical Store state (auto-active while rf_active_store != NULL) */
static int store_tab = 0;      /* 0 = Buy / Take, 1 = Sell / Stash */
static int store_sel = 0;
static store_type *store_last_ptr = NULL;

/* Graphical Spellbook state */
#define MAX_UI_SPELLS 64
typedef struct {
	char book_slot;
	char spell_ch;
	int  realm;
	int  spell_idx;
	int  mana;
	int  chance;
	int  level;
	object_type *book_ptr;
	char name[36];
	char info[32];
} ui_spell_t;

static ui_spell_t ui_spells[MAX_UI_SPELLS];
static int ui_spell_n = 0;
static int ui_spell_tab = 0;   /* 0 = Cast, 1 = Study */
static int ui_spell_sel = 0;
static char qcast_book = 0;
static char qcast_spell = 0;
static char qcast_name[36] = "";

/* Graphical Floor Pile Loot state */
#define MAX_UI_FLOOR 32
typedef struct {
	object_type *o_ptr;
	int  floor_idx;
	byte attr;
	char desc[96];
} ui_floor_item_t;

static ui_floor_item_t ui_floor_list[MAX_UI_FLOOR];
static int ui_floor_n = 0;
static int ui_floor_sel = 0;
static int ui_info_from_floor = 0;

/* Graphical Overhead Tactical Map pan state */
static int omap_pan_x = 0;
static int omap_pan_y = 0;

/* Visual Hold-Y 4-Slot Quick-Action Wheel (0=Up, 1=Right, 2=Down, 3=Left) */
#define WHEEL_EMPTY 0
#define WHEEL_ITEM  1
#define WHEEL_SPELL 2
#define WHEEL_POWER 3

typedef struct {
	int kind;           /* WHEEL_EMPTY / WHEEL_ITEM / WHEEL_SPELL */
	int item_cmd;       /* 'q', 'r', 'a', 'u', 'z', 'E', 'f', 'A', 'w' */
	int item_kidx;      /* k_idx to match live slot in pack/equip */
	int spell_realm;    /* 1..7 */
	int spell_idx;      /* 0..31 */
	char label[24];
} wheel_slot_t;

static wheel_slot_t wheel_slots[4];
static wheel_slot_t wheel_pending_bind;
static ui_mode_t wheel_bind_return = UI_NONE;

/* Graphical Monster Lore, Message Log & Character Sheet Tab state */
static int ui_mon_ridx = 0;
static int ui_msg_scroll = 0;
static int ui_char_tab = 0; /* 0 = Overview, 1 = Resists & Skills */

/* Multi-Character Save Manager state (Title Screen) */
#define MAX_TITLE_SAVES 16
typedef struct {
	char filename[64];
	char disp_name[32];
	long size_kb;
} title_save_t;

static title_save_t title_saves[MAX_TITLE_SAVES];
static int title_save_n = 0;
static int title_saves_scanned = 0;
static int title_sel = 0;        /* 0..title_save_n-1 = saves, title_save_n = + New Character */
static char new_hero_name[20] = "";
static int new_name_r = 0, new_name_c = 0;

/* BFS Auto-Explore & Map Auto-Travel state */
#define AUTO_NONE    0
#define AUTO_EXPLORE 1
#define AUTO_TRAVEL  2
static int auto_mode = AUTO_NONE;
static int auto_tx = 0, auto_ty = 0;
static int auto_start_hp = 0;
static int auto_prev_x = -1, auto_prev_y = -1;
static int auto_prev2_x = -1, auto_prev2_y = -1;
static int auto_stuck = 0;
static Uint32 auto_next_tick = 0;

#define BFS_WIN 96
#define BFS_SZ  (BFS_WIN * BFS_WIN)
static byte  bfs_vis[BFS_SZ];
static short bfs_qx[BFS_SZ];
static short bfs_qy[BFS_SZ];
static byte  bfs_dir[BFS_SZ];

/* Per-level visited grid so Auto-Explore NEVER oscillates between explored squares */
static byte auto_visited[MAX_HGT * MAX_WID];
static int  auto_vis_depth = -999;
static int  auto_vis_wx = -999, auto_vis_wy = -999;

/* Graphical Inventory / Equipment state */
#define MAX_UI_INV 64
typedef struct {
	object_type *o_ptr;
	char slot_ch;       /* 'a'..'z' letter for ZAngband command queue */
	int  equip_slot;    /* -1 for backpack, 0..EQUIP_MAX-1 for equipment */
	byte attr;
	char desc[96];
} ui_inv_item_t;

static ui_inv_item_t ui_inv_list[MAX_UI_INV];
static int ui_inv_n = 0;
static int ui_inv_tab = 0;     /* 0 = Backpack, 1 = Equipment */
static int ui_inv_sel = 0;

typedef struct {
	const char *label;
	int cmd_ch;         /* >0: ZAngband command char, -1: Graphical Examine */
	int need_slash;     /* 1 if equipment item needs '/' before slot_ch */
} ui_iact_t;

static ui_iact_t ui_iacts[12];
static int ui_iact_n = 0;
static int ui_iact_sel = 0;

/* Smart Context 'A' Action descriptor */
typedef struct {
	char label[32];
	int  key1;
	int  key2;
} smart_act_t;

typedef struct { const char *lab; int ch; } osk_key_t;
static const osk_key_t osk_rows[4][11] = {
	{{"1",'1'},{"2",'2'},{"3",'3'},{"4",'4'},{"5",'5'},{"6",'6'},{"7",'7'},{"8",'8'},{"9",'9'},{"0",'0'},{"<",-1}},
	{{"q",'q'},{"w",'w'},{"e",'e'},{"r",'r'},{"t",'t'},{"y",'y'},{"u",'u'},{"i",'i'},{"o",'o'},{"p",'p'},{"En",-2}},
	{{"a",'a'},{"s",'s'},{"d",'d'},{"f",'f'},{"g",'g'},{"h",'h'},{"j",'j'},{"k",'k'},{"l",'l'},{"-",'-'},{"+",'+'}},
	{{"Sh",-4},{"z",'z'},{"x",'x'},{"c",'c'},{"v",'v'},{"b",'b'},{"n",'n'},{"m",'m'},{".",'.'},{"Sp",-3},{"?",'?'}},
};

typedef struct { const char *name; int ch; int ctrl; } cmd_item_t;
typedef struct { const char *title; const cmd_item_t *items; int n; } cmd_page_t;

static const cmd_item_t cmds_action[] = {
	{ "Auto-Explore      (R+A)", ACT_AUTOEXP,   0 },
	{ "Overhead Map (Travel)",   ACT_OVERMAP,   0 },
	{ "Character Sheet & Mut",   ACT_CHAR,      0 },
	{ "Mutations & Powers  (U)", ACT_MUTATIONS, 0 },
	{ "Spellbook / Powers",      ACT_SPELL,     0 },
	{ "Quick-Cast Last",         ACT_QCAST,     0 },
	{ "Knowledge / Quests  (~)", ACT_KNOWLEDGE, 0 },
	{ "Monster Lore",            ACT_MONINFO,   0 },
	{ "Message & Combat Log",    ACT_MSGLOG,    0 },
	{ "Rest Until Healed",       ACT_REST_FULL, 0 },
};
static const int n_action = (int)(sizeof cmds_action / sizeof cmds_action[0]);

static char lab_view[56];
static char lab_zoom[48];
static char lab_minimap[48];
static char lab_isopad[48];
static char lab_scale[48];
static char lab_sfx[48];
static cmd_item_t cmds_sys_live[18];
static int n_sys_live = 0;

static void build_sys_menu(void)
{
	int i = 0;

	sprintf(lab_view, "View: %s", view_mode_names[rf_view_mode]);
	cmds_sys_live[i].name = lab_view;
	cmds_sys_live[i].ch = ACT_VIEW;
	cmds_sys_live[i].ctrl = 0;
	i++;

	sprintf(lab_zoom, "Tile Zoom: %s", zoom_names[rf_zoom]);
	cmds_sys_live[i].name = lab_zoom;
	cmds_sys_live[i].ch = ACT_ZOOM;
	cmds_sys_live[i].ctrl = 0;
	i++;

	sprintf(lab_minimap, "Minimap: %s", rf_minimap ? "On" : "Off");
	cmds_sys_live[i].name = lab_minimap;
	cmds_sys_live[i].ch = ACT_MINIMAP;
	cmds_sys_live[i].ctrl = 0;
	i++;

	sprintf(lab_isopad, "Iso D-Pad: %s", rf_isopad ? "Isometric" : "Standard");
	cmds_sys_live[i].name = lab_isopad;
	cmds_sys_live[i].ch = ACT_ISOPAD;
	cmds_sys_live[i].ctrl = 0;
	i++;

	sprintf(lab_scale, "Text Font: %s", rf_scales[rf_scale].name);
	cmds_sys_live[i].name = lab_scale;
	cmds_sys_live[i].ch = ACT_SCALE;
	cmds_sys_live[i].ctrl = 0;
	i++;

	sprintf(lab_sfx, "Sound SFX: %s", rf_sfx ? "On" : "Off");
	cmds_sys_live[i].name = lab_sfx;
	cmds_sys_live[i].ch = ACT_SFX;
	cmds_sys_live[i].ctrl = 0;
	i++;

	cmds_sys_live[i].name = "Controls Help";
	cmds_sys_live[i].ch = ACT_HELP; cmds_sys_live[i].ctrl = 0; i++;
	cmds_sys_live[i].name = "Character Sheet";
	cmds_sys_live[i].ch = ACT_CHAR; cmds_sys_live[i].ctrl = 0; i++;
	cmds_sys_live[i].name = "Message Log";
	cmds_sys_live[i].ch = ACT_MSGLOG; cmds_sys_live[i].ctrl = 0; i++;
	cmds_sys_live[i].name = "Options            (=)";
	cmds_sys_live[i].ch = '='; cmds_sys_live[i].ctrl = 0; i++;
	cmds_sys_live[i].name = "Game Help          (?)";
	cmds_sys_live[i].ch = '?'; cmds_sys_live[i].ctrl = 0; i++;
	cmds_sys_live[i].name = "Save Game       Ctrl-S";
	cmds_sys_live[i].ch = 's'; cmds_sys_live[i].ctrl = 1; i++;
	cmds_sys_live[i].name = "Save & Quit     Ctrl-X";
	cmds_sys_live[i].ch = 'x'; cmds_sys_live[i].ctrl = 1; i++;
	cmds_sys_live[i].name = "Quit               (Q)";
	cmds_sys_live[i].ch = 'Q'; cmds_sys_live[i].ctrl = 0; i++;
	n_sys_live = i;
}

static const cmd_item_t cmds_common[] = {
	{ "Inventory / Equip", ACT_INVEN, 0 },
	{ "Equipment Tab",     ACT_EQUIP, 0 },
	{ "Get        (g)",    ACT_PICKUP, 0 },
	{ "Look       (l)",    'l', 0 },
	{ "Target     (*)",    '*', 0 },
	{ "Search     (s)",    's', 0 },
	{ "Rest Full",         ACT_REST_FULL, 0 },
	{ "Stay       (.)",    '.', 0 },
	{ "Open       (o)",    'o', 0 },
	{ "Close      (c)",    'c', 0 },
	{ "Disarm     (D)",    'D', 0 },
	{ "Tunnel     (T)",    'T', 0 },
	{ "Go up      (<)",    '<', 0 },
	{ "Go down    (>)",    '>', 0 },
};
static const cmd_item_t cmds_items[] = {
	{ "Inventory / Equip", ACT_INVEN, 0 },
	{ "Wield/wear (w)",    'w', 0 },
	{ "Take off   (t)",    't', 0 },
	{ "Quaff      (q)",    'q', 0 },
	{ "Read       (r)",    'r', 0 },
	{ "Eat        (E)",    'E', 0 },
	{ "Use staff  (u)",    'u', 0 },
	{ "Aim wand   (a)",    'a', 0 },
	{ "Zap rod    (z)",    'z', 0 },
	{ "Refuel     (F)",    'F', 0 },
	{ "Activate   (A)",    'A', 0 },
	{ "Fire       (f)",    'f', 0 },
	{ "Throw      (v)",    'v', 0 },
	{ "Drop       (d)",    'd', 0 },
};
static const cmd_item_t cmds_magic[] = {
	{ "Spellbook  (m)", ACT_SPELL,  0 },
	{ "Powers/Mut (U)", ACT_POWERS, 0 },
	{ "Quick-Cast",     ACT_QCAST,  0 },
	{ "Browse     (b)", 'b', 0 },
	{ "Gain spells(G)", 'G', 0 },
	{ "Pet cmds   (p)", 'p', 0 },
};
static const cmd_item_t cmds_info[] = {
	{ "Character Sheet", ACT_CHAR,      0 },
	{ "Mutations & Pwr", ACT_MUTATIONS, 0 },
	{ "Knowledge Hub",   ACT_KNOWLEDGE, 0 },
	{ "Full Char  (C)",  'C', 0 },
	{ "Overhead Map",    ACT_OVERMAP,   0 },
	{ "Monster Lore",    ACT_MONINFO,   0 },
	{ "Message Log",     ACT_MSGLOG,    0 },
	{ "Quests  Ctrl-Q",  'q', 1 },
	{ "Help       (?)",  '?', 0 },
	{ "Options    (=)",  '=', 0 },
	{ "Redraw   CtrlR",  'r', 1 },
	{ "Save    Ctrl-S",  's', 1 },
	{ "Save/Quit CtrlX", 'x', 1 },
	{ "Quit       (Q)",  'Q', 0 },
};
static const cmd_page_t cmd_pages[] = {
	{ "Common", cmds_common, (int)(sizeof cmds_common / sizeof cmds_common[0]) },
	{ "Items",  cmds_items,  (int)(sizeof cmds_items  / sizeof cmds_items[0])  },
	{ "Magic",  cmds_magic,  (int)(sizeof cmds_magic  / sizeof cmds_magic[0])  },
	{ "Info",   cmds_info,   (int)(sizeof cmds_info   / sizeof cmds_info[0])   },
};
static const int n_cmd_pages = (int)(sizeof cmd_pages / sizeof cmd_pages[0]);

/* ------------------------------------------------------------------ */
/* Forward Declarations                                               */
/* ------------------------------------------------------------------ */

static void present_all(void);
static int load_iso_style(int style);
static int grid_shop_overlay(int x, int y);
static int is_map_graphical_active(void);
static void get_map_center(int *cx, int *cy, int *has_look, int *lx, int *ly);
static int is_yn_prompt(const char *s);

/* ------------------------------------------------------------------ */
/* Preferences                                                        */
/* ------------------------------------------------------------------ */

static void rf_prefs_path(char *buf, int n)
{
	const char *home;
	if (ANGBAND_DIR_USER && ANGBAND_DIR_USER[0])
	{
		path_build(buf, n, ANGBAND_DIR_USER, "rf_tk_display.cfg");
		return;
	}
	home = getenv("HOME");
	if (!home) home = ".";
	sprintf(buf, "%s/.zangband_tk_display.cfg", home);
}

static void rf_save_prefs(void)
{
	char path[1024];
	FILE *fp;
	int i;
	rf_prefs_path(path, 1024);
	fp = fopen(path, "w");
	if (!fp) return;
	fprintf(fp, "view=%d\n", rf_view_mode);
	fprintf(fp, "zoom=%d\n", rf_zoom);
	fprintf(fp, "minimap=%d\n", rf_minimap);
	fprintf(fp, "isopad=%d\n", rf_isopad);
	fprintf(fp, "scale=%d\n", rf_scale);
	fprintf(fp, "sfx=%d\n", rf_sfx);
	for (i = 0; i < 4; i++)
	{
		if (wheel_slots[i].kind != WHEEL_EMPTY)
		{
			fprintf(fp, "w%d=%d,%d,%d,%d,%d,%s\n", i,
			        wheel_slots[i].kind, wheel_slots[i].item_cmd,
			        wheel_slots[i].item_kidx, wheel_slots[i].spell_realm,
			        wheel_slots[i].spell_idx, wheel_slots[i].label);
		}
	}
	fclose(fp);
}

static void rf_load_prefs(void)
{
	char path[1024], line[160];
	FILE *fp;
	const char *e;

	rf_view_mode = VIEW_ISO_COLOR;
	rf_zoom = ZOOM_MEDIUM;
	rf_minimap = 1;
	rf_isopad = 0;
	rf_scale = 0;
	rf_sfx = 1;
	memset(wheel_slots, 0, sizeof(wheel_slots));

	rf_prefs_path(path, 1024);
	fp = fopen(path, "r");
	if (fp)
	{
		while (fgets(line, sizeof(line), fp))
		{
			if (strncmp(line, "view=", 5) == 0)
				rf_view_mode = atoi(line + 5);
			else if (strncmp(line, "zoom=", 5) == 0)
				rf_zoom = atoi(line + 5);
			else if (strncmp(line, "minimap=", 8) == 0)
				rf_minimap = atoi(line + 8);
			else if (strncmp(line, "isopad=", 7) == 0)
				rf_isopad = atoi(line + 7);
			else if (strncmp(line, "scale=", 6) == 0)
				rf_scale = atoi(line + 6);
			else if (strncmp(line, "sfx=", 4) == 0)
				rf_sfx = atoi(line + 4);
			else if (line[0] == 'w' && line[1] >= '0' && line[1] <= '3' && line[2] == '=')
			{
				int wi = line[1] - '0';
				int k, ic, ki, sr, si;
				char lbl[24];
				lbl[0] = '\0';
				if (sscanf(line + 3, "%d,%d,%d,%d,%d,%23[^\r\n]",
				           &k, &ic, &ki, &sr, &si, lbl) >= 5)
				{
					wheel_slots[wi].kind = k;
					wheel_slots[wi].item_cmd = ic;
					wheel_slots[wi].item_kidx = ki;
					wheel_slots[wi].spell_realm = sr;
					wheel_slots[wi].spell_idx = si;
					strncpy(wheel_slots[wi].label, lbl, sizeof(wheel_slots[wi].label) - 1);
					wheel_slots[wi].label[sizeof(wheel_slots[wi].label) - 1] = '\0';
				}
			}
		}
		fclose(fp);
	}

	e = getenv("ZANG_VIEW");
	if (e) rf_view_mode = atoi(e);
	e = getenv("ZANG_ZOOM");
	if (e) rf_zoom = atoi(e);

	if (rf_view_mode < 0 || rf_view_mode >= VIEW_COUNT) rf_view_mode = VIEW_ISO_COLOR;
	if (rf_zoom < 0 || rf_zoom >= ZOOM_COUNT) rf_zoom = ZOOM_MEDIUM;
	if (rf_scale < 0 || rf_scale >= rf_n_scales) rf_scale = 0;
	rf_minimap = rf_minimap ? 1 : 0;
	rf_isopad = rf_isopad ? 1 : 0;
	rf_sfx = rf_sfx ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Procedural Retro SDL2 Sound Effects Engine (SDL_QueueAudio)        */
/* ------------------------------------------------------------------ */

static SDL_AudioDeviceID sfx_dev = 0;
static Uint32 sfx_lfsr = 0xACE1u;

static void sfx_init(void)
{
	SDL_AudioSpec want, have;
	if (sfx_dev) return;
	if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO))
	{
		if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) return;
	}
	memset(&want, 0, sizeof(want));
	want.freq = 22050;
	want.format = AUDIO_S16SYS;
	want.channels = 1;
	want.samples = 512;
	want.callback = NULL; /* Push via SDL_QueueAudio: zero thread contention */
	sfx_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (sfx_dev)
		SDL_PauseAudioDevice(sfx_dev, 0);
}

static void sfx_shutdown(void)
{
	if (sfx_dev)
	{
		SDL_CloseAudioDevice(sfx_dev);
		sfx_dev = 0;
	}
}

static void sfx_queue_tone(int f0, int f1, int ms, int vol, int noise_pct)
{
	static Sint16 buf[4096];
	int n = (22050 * ms) / 1000;
	int i;
	Uint32 phase = 0;

	if (!rf_sfx || !sfx_dev || n <= 0) return;
	if (n > 4096) n = 4096;
	/* Avoid runaway queue buildup on rapid auto-run/combat */
	if (SDL_GetQueuedAudioSize(sfx_dev) > 12000)
		SDL_ClearQueuedAudio(sfx_dev);

	for (i = 0; i < n; i++)
	{
		int freq = f0 + ((f1 - f0) * i) / n;
		int env, tri, ns, samp;
		Uint32 step;

		if (freq < 40) freq = 40;
		step = (Uint32)(((Uint32)freq * 2971u)); /* ~2^16 / 22050 * 1000 scaled */
		phase += (step << 6);

		/* Smooth triangle wave from top 16 bits of phase */
		{
			Uint32 p16 = (phase >> 16) & 0xFFFFu;
			tri = (p16 < 32768u) ? ((int)p16 - 16384) : (49151 - (int)p16);
			tri = (tri * 2);
		}

		/* Soft attack + exponential-like decay envelope */
		if (i < 44) env = (i * 256) / 44;
		else        env = ((n - i) * 256) / n;
		env = (env * env) >> 8;

		if (noise_pct > 0)
		{
			sfx_lfsr = (sfx_lfsr >> 1) ^ (-(sfx_lfsr & 1u) & 0xB400u);
			ns = (int)((sfx_lfsr & 0xFFFFu)) - 32768;
			samp = (tri * (100 - noise_pct) + ns * noise_pct) / 100;
		}
		else
		{
			samp = tri;
		}

		samp = (samp * vol * env) >> 16;
		if (samp > 26000) samp = 26000;
		if (samp < -26000) samp = -26000;
		buf[i] = (Sint16)samp;
	}

	SDL_QueueAudio(sfx_dev, buf, (Uint32)(n * (int)sizeof(Sint16)));
}

static void sfx_trigger(int v)
{
	if (!rf_sfx || !sfx_dev) return;
	switch (v)
	{
		case SOUND_HIT:
		case SOUND_BITE:
		case SOUND_CLAW:
		case SOUND_CRUSH:
			sfx_queue_tone(210, 85, 55, 110, 45);
			break;
		case SOUND_MISS:
		case SOUND_HITWALL:
			sfx_queue_tone(320, 170, 35, 55, 60);
			break;
		case SOUND_KILL:
		case SOUND_N_KILL:
			sfx_queue_tone(440, 290, 65, 95, 15);
			sfx_queue_tone(587, 660, 75, 90, 0);
			break;
		case SOUND_U_KILL:
		case SOUND_LEVEL:
		case SOUND_QUEST:
		case SOUND_WINNER:
			sfx_queue_tone(523, 523, 65, 105, 0);
			sfx_queue_tone(659, 659, 65, 105, 0);
			sfx_queue_tone(784, 1046, 125, 110, 0);
			break;
		case SOUND_QUAFF:
		case SOUND_HEAL:
		case SOUND_X_HEAL:
		case SOUND_EAT:
			sfx_queue_tone(392, 587, 55, 85, 0);
			sfx_queue_tone(587, 784, 70, 80, 0);
			break;
		case SOUND_ZAP:
		case SOUND_SCROLL:
		case SOUND_TELEPORT:
		case SOUND_TPOTHER:
		case SOUND_M_SPELL:
		case SOUND_ATK_SPELL:
			sfx_queue_tone(780, 340, 95, 85, 10);
			break;
		case SOUND_BALL:
		case SOUND_BREATH:
		case SOUND_EXPLODE:
		case SOUND_ROCKET:
			sfx_queue_tone(180, 55, 120, 120, 75);
			break;
		case SOUND_BUY:
		case SOUND_SELL:
			sfx_queue_tone(988, 988, 40, 85, 0);
			sfx_queue_tone(1318, 1318, 70, 90, 0);
			break;
		case SOUND_OPENDOOR:
		case SOUND_SHUTDOOR:
		case SOUND_DIG:
			sfx_queue_tone(160, 115, 45, 75, 55);
			break;
		case SOUND_SHOOT:
			sfx_queue_tone(640, 240, 45, 80, 40);
			break;
		case SOUND_STUDY:
			sfx_queue_tone(440, 660, 80, 85, 0);
			break;
		case SOUND_TPLEVEL:
		case SOUND_FALL:
			sfx_queue_tone(420, 210, 110, 85, 10);
			break;
		case SOUND_WARN:
		case SOUND_FAIL:
		case SOUND_ILLEGAL:
			sfx_queue_tone(240, 190, 75, 90, 0);
			break;
		case SOUND_DEATH:
			sfx_queue_tone(310, 95, 220, 115, 25);
			break;
		default:
			break;
	}
}

/* ------------------------------------------------------------------ */
/* Path & Colour Helpers                                              */
/* ------------------------------------------------------------------ */

static void build_xtra_path(char *out, int out_sz, const char *sub, const char *name)
{
	char p1[1024];
	FILE *fp;

	if (ANGBAND_DIR_XTRA && ANGBAND_DIR_XTRA[0])
	{
		path_make(p1, ANGBAND_DIR_XTRA, sub);
		path_build(out, out_sz, p1, name);
		fp = fopen(out, "rb");
		if (fp) { fclose(fp); return; }
	}
	sprintf(out, "./lib/xtra/%s/%s", sub, name);
	fp = fopen(out, "rb");
	if (fp) { fclose(fp); return; }
	sprintf(out, "lib/xtra/%s/%s", sub, name);
}

static SDL_Color rgb_from_attr(byte a)
{
	SDL_Color c;
	byte *t = angband_color_table[a & 0x0F];
	c.r = t[1];
	c.g = t[2];
	c.b = t[3];
	c.a = 255;
	return c;
}

static void push_key(int ch)
{
	if (Term) Term_keypress(ch);
}

static void push_ctrl(int ch)
{
	if (ch >= 'a' && ch <= 'z') push_key(ch - 'a' + 1);
	else if (ch >= 'A' && ch <= 'Z') push_key(ch - 'A' + 1);
	else push_key(ch);
}

static void str_norm(char *dst, int dst_sz, const char *src)
{
	int j = 0;
	const char *p = src;

	if (!p) { dst[0] = '\0'; return; }
	while (*p == ' ' || *p == '&' || *p == '~') p++;
	if (tolower((unsigned char)p[0]) == 't' && tolower((unsigned char)p[1]) == 'h' &&
	    tolower((unsigned char)p[2]) == 'e' && p[3] == ' ')
		p += 4;
	while (*p && j < dst_sz - 1)
	{
		unsigned char c = (unsigned char)*p++;
		if (c == '~' || c == '&') continue;
		if (c == ' ' && (j == 0 || dst[j - 1] == ' ')) continue;
		dst[j++] = (char)tolower(c);
	}
	while (j > 0 && dst[j - 1] == ' ') j--;
	dst[j] = '\0';
}

static void fmt_stat_val(int val, char *buf)
{
	if (val >= 400)
		sprintf(buf, "  40+ ");
	else
		sprintf(buf, " %2d.%d", val / 10, val % 10);
}

/* ------------------------------------------------------------------ */
/* Fonts & Glyph Caches                                               */
/* ------------------------------------------------------------------ */

static TTF_Font *open_font_file(const char *name, int ptsize)
{
	char path[1024];
	build_xtra_path(path, sizeof(path), "font", name);
	return TTF_OpenFont(path, ptsize);
}

static void term_glyph_cache_clear(void)
{
	int a, c;
	for (a = 0; a < 16; a++)
		for (c = 0; c < 96; c++)
			if (term_glyph_cache[a][c])
			{
				SDL_FreeSurface(term_glyph_cache[a][c]);
				term_glyph_cache[a][c] = NULL;
			}
}

static void hud_glyph_cache_clear(void)
{
	int a, c;
	for (a = 0; a < 16; a++)
		for (c = 0; c < 96; c++)
			if (hud_glyph_cache[a][c])
			{
				SDL_DestroyTexture(hud_glyph_cache[a][c]);
				hud_glyph_cache[a][c] = NULL;
			}
}

static SDL_Surface *term_glyph_get(byte a, char ch)
{
	int ci, ai;
	SDL_Color fg;
	char s[2];

	if ((unsigned char)ch < 32 || (unsigned char)ch > 127) ch = '?';
	ci = (unsigned char)ch - 32;
	ai = a & 0x0F;
	if (term_glyph_cache[ai][ci]) return term_glyph_cache[ai][ci];
	if (!term_font) return NULL;
	fg = rgb_from_attr(ai);
	s[0] = ch;
	s[1] = '\0';
	term_glyph_cache[ai][ci] = TTF_RenderText_Solid(term_font, s, fg);
	return term_glyph_cache[ai][ci];
}

static SDL_Texture *hud_glyph_get(byte a, char ch)
{
	int ci, ai;
	SDL_Color fg;
	SDL_Surface *surf;
	SDL_Texture *tex;
	char s[2];

	if ((unsigned char)ch < 32 || (unsigned char)ch > 127) ch = '?';
	ci = (unsigned char)ch - 32;
	ai = a & 0x0F;
	if (hud_glyph_cache[ai][ci]) return hud_glyph_cache[ai][ci];
	if (!hud_font || !ren) return NULL;
	fg = rgb_from_attr(ai);
	s[0] = ch;
	s[1] = '\0';
	surf = TTF_RenderText_Solid(hud_font, s, fg);
	if (!surf) return NULL;
	tex = SDL_CreateTextureFromSurface(ren, surf);
	SDL_FreeSurface(surf);
	if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
	hud_glyph_cache[ai][ci] = tex;
	return tex;
}

static void hud_text(int x, int y, byte attr, const char *s, int max_chars)
{
	int i = 0;
	if (!s || !ren) return;
	while (s[i] && (max_chars <= 0 || i < max_chars))
	{
		if (s[i] != ' ')
		{
			SDL_Texture *t = hud_glyph_get(attr, s[i]);
			if (t)
			{
				SDL_Rect dst;
				dst.x = x + i * hud_cw;
				dst.y = y;
				dst.w = hud_cw;
				dst.h = hud_ch;
				SDL_RenderCopy(ren, t, NULL, &dst);
			}
		}
		i++;
	}
}

static void hud_text_rgb(int x, int y, Uint8 r, Uint8 g, Uint8 b, const char *s, int max_chars)
{
	int i = 0;
	if (!s || !ren) return;
	while (s[i] && (max_chars <= 0 || i < max_chars))
	{
		if (s[i] != ' ')
		{
			SDL_Texture *t = hud_glyph_get(TERM_WHITE, s[i]);
			if (t)
			{
				SDL_Rect dst;
				dst.x = x + i * hud_cw;
				dst.y = y;
				dst.w = hud_cw;
				dst.h = hud_ch;
				SDL_SetTextureColorMod(t, r, g, b);
				SDL_RenderCopy(ren, t, NULL, &dst);
				SDL_SetTextureColorMod(t, 255, 255, 255);
			}
		}
		i++;
	}
}

static void fill_rect(int x, int y, int w, int h, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
	SDL_Rect rc;
	rc.x = x; rc.y = y; rc.w = w; rc.h = h;
	SDL_SetRenderDrawColor(ren, r, g, b, a);
	SDL_RenderFillRect(ren, &rc);
}

static void draw_box(int x, int y, int w, int h, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
	SDL_Rect rc;
	SDL_SetRenderDrawColor(ren, r, g, b, a);
	rc.x = x; rc.y = y; rc.w = w; rc.h = 2; SDL_RenderFillRect(ren, &rc);
	rc.y = y + h - 2; SDL_RenderFillRect(ren, &rc);
	rc.x = x; rc.y = y; rc.w = 1; rc.h = h; SDL_RenderFillRect(ren, &rc);
	rc.x = x + w - 1; SDL_RenderFillRect(ren, &rc);
}

/* ------------------------------------------------------------------ */
/* GC200-Safe Multi-Strip Atlas Loaders                               */
/* ------------------------------------------------------------------ */

static void free_iso_strips(void)
{
	int i;
	for (i = 0; i < ISO_STRIPS; i++)
	{
		if (iso_strips[i])
		{
			SDL_DestroyTexture(iso_strips[i]);
			iso_strips[i] = NULL;
		}
	}
	iso_loaded_style = -1;
}

static void free_dvg_strips(void)
{
	int i;
	for (i = 0; i < DVG_STRIPS; i++)
	{
		if (dvg_strips[i])
		{
			SDL_DestroyTexture(dvg_strips[i]);
			dvg_strips[i] = NULL;
		}
	}
	dvg_loaded = 0;
}

static int load_dvg_atlas(void)
{
	char path[1024];
	SDL_Surface *raw, *rgba, *strip;
	int i, strip_w, strip_h;

	if (dvg_loaded) return 1;
	if (!ren) return 0;

	build_xtra_path(path, sizeof(path), "tiles/gervais-2001", "32x32.png");
	raw = IMG_Load(path);
	if (!raw) return 0;

	rgba = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0);
	SDL_FreeSurface(raw);
	if (!rgba) return 0;

	strip_w = DVG_STRIP_COLS * DVG_TW;
	strip_h = rgba->h;

	for (i = 0; i < DVG_STRIPS; i++)
	{
		SDL_Rect src;
		int sw = strip_w;
		if (i * strip_w >= rgba->w) break;
		if (i * strip_w + sw > rgba->w) sw = rgba->w - i * strip_w;

		strip = SDL_CreateRGBSurfaceWithFormat(0, sw, strip_h, 32, SDL_PIXELFORMAT_RGBA32);
		if (!strip) continue;
		SDL_SetSurfaceBlendMode(rgba, SDL_BLENDMODE_NONE);
		src.x = i * strip_w; src.y = 0; src.w = sw; src.h = strip_h;
		SDL_BlitSurface(rgba, &src, strip, NULL);
		dvg_strips[i] = SDL_CreateTextureFromSurface(ren, strip);
		SDL_FreeSurface(strip);
		if (dvg_strips[i])
			SDL_SetTextureBlendMode(dvg_strips[i], SDL_BLENDMODE_BLEND);
	}
	SDL_FreeSurface(rgba);
	dvg_loaded = (dvg_strips[0] != NULL);
	return dvg_loaded;
}

static int load_iso_style(int style)
{
	char path[1024];
	const char *fname;
	SDL_Surface *raw, *rgba, *strip;
	int i, strip_h;

	if (style < VIEW_ISO_COLOR || style > VIEW_ISO_BLUE) return 0;
	if (iso_loaded_style == style && iso_strips[0]) return 1;
	if (!ren) return 0;

	free_iso_strips();

	if (style == VIEW_ISO_INK)
	{
		fname = "iso-ink.png";
		iso_paper[0] = 236; iso_paper[1] = 226; iso_paper[2] = 199;
	}
	else if (style == VIEW_ISO_BLUE)
	{
		fname = "iso-blue.png";
		iso_paper[0] = 247; iso_paper[1] = 247; iso_paper[2] = 242;
	}
	else
	{
		fname = "iso-colour.png";
		iso_paper[0] = 10; iso_paper[1] = 10; iso_paper[2] = 14;
	}

	build_xtra_path(path, sizeof(path), "tiles/iso", fname);
	raw = IMG_Load(path);
	if (!raw) return 0;

	rgba = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0);
	SDL_FreeSurface(raw);
	if (!rgba) return 0;

	strip_h = ISO_STRIP_ROWS * ISO_TH;

	for (i = 0; i < ISO_STRIPS; i++)
	{
		SDL_Rect src;
		int sh = strip_h;
		if (i * strip_h >= rgba->h) break;
		if (i * strip_h + sh > rgba->h) sh = rgba->h - i * strip_h;

		strip = SDL_CreateRGBSurfaceWithFormat(0, rgba->w, sh, 32, SDL_PIXELFORMAT_RGBA32);
		if (!strip) continue;
		SDL_SetSurfaceBlendMode(rgba, SDL_BLENDMODE_NONE);
		src.x = 0; src.y = i * strip_h; src.w = rgba->w; src.h = sh;
		SDL_BlitSurface(rgba, &src, strip, NULL);
		iso_strips[i] = SDL_CreateTextureFromSurface(ren, strip);
		SDL_FreeSurface(strip);
		if (iso_strips[i])
			SDL_SetTextureBlendMode(iso_strips[i], SDL_BLENDMODE_BLEND);
	}
	SDL_FreeSurface(rgba);
	if (iso_strips[0])
	{
		iso_loaded_style = style;
		return 1;
	}
	return 0;
}

static void blit_dvg_tile(int row, int col, int dx, int dy, int dw, int dh,
                          Uint8 mr, Uint8 mg, Uint8 mb)
{
	int strip = col / DVG_STRIP_COLS;
	SDL_Rect src, dst;
	SDL_Texture *tex;

	if (strip < 0 || strip >= DVG_STRIPS) return;
	tex = dvg_strips[strip];
	if (!tex) return;

	src.x = (col % DVG_STRIP_COLS) * DVG_TW;
	src.y = row * DVG_TH;
	src.w = DVG_TW;
	src.h = DVG_TH;
	dst.x = dx; dst.y = dy; dst.w = dw; dst.h = dh;

	SDL_SetTextureColorMod(tex, mr, mg, mb);
	SDL_RenderCopy(ren, tex, &src, &dst);
}

static void blit_iso_cell(int cell, int dx, int dy, int dw, int dh,
                          Uint8 mr, Uint8 mg, Uint8 mb)
{
	int crow, ccol, strip;
	SDL_Rect src, dst;
	SDL_Texture *tex;

	if (cell < 0 || cell >= 640) return;
	crow = cell / ISO_COLS;
	ccol = cell % ISO_COLS;
	strip = crow / ISO_STRIP_ROWS;
	if (strip < 0 || strip >= ISO_STRIPS) return;
	tex = iso_strips[strip];
	if (!tex) return;

	src.x = ccol * ISO_TW;
	src.y = (crow % ISO_STRIP_ROWS) * ISO_TH;
	src.w = ISO_TW;
	src.h = ISO_TH;
	dst.x = dx; dst.y = dy; dst.w = dw; dst.h = dh;

	SDL_SetTextureColorMod(tex, mr, mg, mb);
	SDL_RenderCopy(ren, tex, &src, &dst);
}

/* ------------------------------------------------------------------ */
/* Isometric & Gervais 2001 Feature / Monster / Object Mapping        */
/* ------------------------------------------------------------------ */

static void set_iso_feat(int f, int kind, int cell, int cut, int vars)
{
	if (f < 0 || f >= 256) return;
	iso_feat_map[f].kind = (unsigned char)kind;
	iso_feat_map[f].cell = (short)cell;
	iso_feat_map[f].cut  = (short)cut;
	iso_feat_map[f].vars = (unsigned char)vars;
}

static void set_dvg_feat(int f, int lr, int lc, int dr, int dc)
{
	if (f < 0 || f >= 256) return;
	feat_dvg_lit[f].row = (unsigned char)lr;
	feat_dvg_lit[f].col = (unsigned char)lc;
	feat_dvg_lit[f].valid = 1;
	feat_dvg_dark[f].row = (unsigned char)dr;
	feat_dvg_dark[f].col = (unsigned char)dc;
	feat_dvg_dark[f].valid = 1;
}

static void init_feature_maps(void)
{
	int i;
	if (iso_feat_inited) return;
	iso_feat_inited = 1;

	memset(iso_feat_map, 0, sizeof(iso_feat_map));
	memset(feat_dvg_lit, 0, sizeof(feat_dvg_lit));
	memset(feat_dvg_dark, 0, sizeof(feat_dvg_dark));

	for (i = 1; i < 256; i++)
	{
		set_iso_feat(i, ISO_KIND_TILE, 620, 620, 1);
		set_dvg_feat(i, 0x1F, 0x00, 0x1F, 0x02);
	}

	set_iso_feat(FEAT_NONE,          ISO_KIND_NONE,   0,   0, 1);
	set_iso_feat(FEAT_FLOOR,         ISO_KIND_TILE, 620, 620, 1);
	set_iso_feat(FEAT_FLOOR_TILE,    ISO_KIND_TILE, 620, 620, 1);
	set_iso_feat(FEAT_FLOOR_WOOD,    ISO_KIND_TILE, 620, 620, 1);
	set_iso_feat(FEAT_PEBBLES,       ISO_KIND_TILE, 630, 630, 1);
	set_iso_feat(FEAT_SAND,          ISO_KIND_TILE, 632, 632, 1);
	set_iso_feat(FEAT_SALT,          ISO_KIND_TILE, 632, 632, 1);
	set_iso_feat(FEAT_WET_MUD,       ISO_KIND_TILE, 624, 624, 1);
	set_iso_feat(FEAT_DRY_MUD,       ISO_KIND_TILE, 619, 619, 1);
	set_iso_feat(FEAT_SOLID_LAVA,    ISO_KIND_TILE, 619, 619, 1);

	set_iso_feat(FEAT_CLOSED,        ISO_KIND_DOOR, 614, 612, 1);
	set_iso_feat(FEAT_OPEN,          ISO_KIND_DOOR, 627, 625, 1);
	set_iso_feat(FEAT_BROKEN,        ISO_KIND_DOOR, 610, 608, 1);
	set_iso_feat(FEAT_LESS,          ISO_KIND_TILE, 636, 636, 1);
	set_iso_feat(FEAT_MORE,          ISO_KIND_TILE, 617, 617, 1);

	set_iso_feat(FEAT_SECRET,        ISO_KIND_WALL,   0,  64, 4);
	set_iso_feat(FEAT_RUBBLE,        ISO_KIND_TILE, 631, 631, 1);
	set_iso_feat(FEAT_BOULDER,       ISO_KIND_TILE, 631, 631, 1);
	set_iso_feat(FEAT_MAGMA,         ISO_KIND_WALL, 160, 224, 4);
	set_iso_feat(FEAT_QUARTZ,        ISO_KIND_WALL, 240, 304, 4);
	set_iso_feat(FEAT_MAGMA_K,       ISO_KIND_WALL, 320, 384, 4);
	set_iso_feat(FEAT_QUARTZ_K,      ISO_KIND_WALL, 400, 464, 4);

	set_iso_feat(FEAT_WALL_EXTRA,    ISO_KIND_WALL,   0,  64, 4);
	set_iso_feat(FEAT_WALL_INNER,    ISO_KIND_WALL,   0,  64, 4);
	set_iso_feat(FEAT_WALL_OUTER,    ISO_KIND_WALL,   0,  64, 4);
	set_iso_feat(FEAT_WALL_SOLID,    ISO_KIND_WALL,   0,  64, 4);
	set_iso_feat(FEAT_PILLAR,        ISO_KIND_WALL,   0,  64, 4);
	set_iso_feat(FEAT_OBELISK,       ISO_KIND_WALL,  80, 144, 4);

	set_iso_feat(FEAT_PERM_EXTRA,    ISO_KIND_WALL,  80, 144, 4);
	set_iso_feat(FEAT_PERM_INNER,    ISO_KIND_WALL,  80, 144, 4);
	set_iso_feat(FEAT_PERM_OUTER,    ISO_KIND_WALL,  80, 144, 4);
	set_iso_feat(FEAT_PERM_SOLID,    ISO_KIND_WALL,  80, 144, 4);

	set_iso_feat(FEAT_DEEP_WATER,    ISO_KIND_TILE, 616, 616, 1);
	set_iso_feat(FEAT_SHAL_WATER,    ISO_KIND_TILE, 634, 634, 1);
	set_iso_feat(FEAT_OCEAN_WATER,   ISO_KIND_TILE, 633, 633, 1);
	set_iso_feat(FEAT_TREE_WATER,    ISO_KIND_TILE, 634, 634, 1);
	set_iso_feat(FEAT_DEEP_LAVA,     ISO_KIND_TILE, 622, 622, 1);
	set_iso_feat(FEAT_SHAL_LAVA,     ISO_KIND_TILE, 622, 622, 1);
	set_iso_feat(FEAT_DEEP_ACID,     ISO_KIND_TILE, 624, 624, 1);
	set_iso_feat(FEAT_SHAL_ACID,     ISO_KIND_TILE, 624, 624, 1);

	set_iso_feat(FEAT_DIRT,          ISO_KIND_TILE, 619, 619, 1);
	set_iso_feat(FEAT_GRASS,         ISO_KIND_TILE, 621, 621, 1);
	set_iso_feat(FEAT_BUSH,          ISO_KIND_TILE, 621, 621, 1);
	set_iso_feat(FEAT_TREES,         ISO_KIND_TILE, 635, 635, 1);
	set_iso_feat(FEAT_PINE_TREE,     ISO_KIND_TILE, 635, 635, 1);
	set_iso_feat(FEAT_SNOW_TREE,     ISO_KIND_TILE, 635, 635, 1);
	set_iso_feat(FEAT_JUNGLE,        ISO_KIND_TILE, 635, 635, 1);
	set_iso_feat(FEAT_MOUNTAIN,      ISO_KIND_TILE, 623, 623, 1);
	set_iso_feat(FEAT_SNOW_MOUNTAIN, ISO_KIND_TILE, 623, 623, 1);
	set_iso_feat(FEAT_FENCE,         ISO_KIND_WALL, 480, 544, 4);
	set_iso_feat(FEAT_WELL,          ISO_KIND_TILE, 634, 634, 1);
	set_iso_feat(FEAT_FOUNTAIN,      ISO_KIND_TILE, 634, 634, 1);

	set_dvg_feat(FEAT_FLOOR,         0x1F, 0x00, 0x1F, 0x02);
	set_dvg_feat(FEAT_CLOSED,        0x1F, 0x03, 0x1F, 0x05);
	set_dvg_feat(FEAT_OPEN,          0x1F, 0x06, 0x1F, 0x08);
	set_dvg_feat(FEAT_BROKEN,        0x1F, 0x09, 0x1F, 0x0B);
	set_dvg_feat(FEAT_LESS,          0x1F, 0x0C, 0x1F, 0x0E);
	set_dvg_feat(FEAT_MORE,          0x1F, 0x0F, 0x1F, 0x11);
	set_dvg_feat(FEAT_SECRET,        0x1F, 0x12, 0x1F, 0x14);
	set_dvg_feat(FEAT_RUBBLE,        0x16, 0x15, 0x16, 0x17);
	set_dvg_feat(FEAT_MAGMA,         0x16, 0x18, 0x16, 0x1A);
	set_dvg_feat(FEAT_QUARTZ,        0x16, 0x1B, 0x16, 0x1D);
	set_dvg_feat(FEAT_MAGMA_K,       0x16, 0x1E, 0x16, 0x20);
	set_dvg_feat(FEAT_QUARTZ_K,      0x16, 0x21, 0x16, 0x23);
	set_dvg_feat(FEAT_WALL_EXTRA,    0x1F, 0x12, 0x1F, 0x14);
	set_dvg_feat(FEAT_WALL_INNER,    0x1F, 0x12, 0x1F, 0x14);
	set_dvg_feat(FEAT_WALL_OUTER,    0x1F, 0x12, 0x1F, 0x14);
	set_dvg_feat(FEAT_WALL_SOLID,    0x1F, 0x12, 0x1F, 0x14);
	set_dvg_feat(FEAT_PERM_EXTRA,    0x1F, 0x15, 0x1F, 0x17);
	set_dvg_feat(FEAT_PERM_INNER,    0x1F, 0x15, 0x1F, 0x17);
	set_dvg_feat(FEAT_PERM_OUTER,    0x1F, 0x15, 0x1F, 0x17);
	set_dvg_feat(FEAT_PERM_SOLID,    0x1F, 0x15, 0x1F, 0x17);
	set_dvg_feat(FEAT_GRASS,         0x17, 0x16, 0x17, 0x17);
	set_dvg_feat(FEAT_DIRT,          0x17, 0x13, 0x17, 0x14);
	set_dvg_feat(FEAT_SAND,          0x17, 0x19, 0x17, 0x1A);
	set_dvg_feat(FEAT_TREES,         0x17, 0x25, 0x17, 0x26);
	set_dvg_feat(FEAT_PINE_TREE,     0x17, 0x25, 0x17, 0x26);
	set_dvg_feat(FEAT_SNOW_TREE,     0x17, 0x25, 0x17, 0x26);
	set_dvg_feat(FEAT_JUNGLE,        0x17, 0x25, 0x17, 0x26);
	set_dvg_feat(FEAT_SHAL_WATER,    0x17, 0x28, 0x17, 0x29);
	set_dvg_feat(FEAT_DEEP_WATER,    0x17, 0x2B, 0x17, 0x2C);
	set_dvg_feat(FEAT_OCEAN_WATER,   0x17, 0x2B, 0x17, 0x2C);
	set_dvg_feat(FEAT_SHAL_LAVA,     0x16, 0x3D, 0x16, 0x3F);
	set_dvg_feat(FEAT_DEEP_LAVA,     0x16, 0x3D, 0x16, 0x3F);
	set_dvg_feat(FEAT_MOUNTAIN,      0x17, 0x22, 0x17, 0x23);
	set_dvg_feat(FEAT_SNOW_MOUNTAIN, 0x17, 0x22, 0x17, 0x23);
}

static void parse_prf_file(const char *fname)
{
	char path[1024], line[256];
	FILE *fp;

	build_xtra_path(path, sizeof(path), "tiles/gervais-2001", fname);
	fp = fopen(path, "r");
	if (!fp) return;

	while (fgets(line, sizeof(line), fp))
	{
		unsigned int ra, ca;
		char *p1, *p2, *p3;
		if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;

		if (strncmp(line, "monster:", 8) == 0 && prf_mon_n < MAX_PRF_ENTRIES)
		{
			p1 = line + 8;
			p2 = strchr(p1, ':');
			if (!p2) continue;
			*p2++ = '\0';
			if (sscanf(p2, "%x:%x", &ra, &ca) == 2 && (ra & 0x80) && (ca & 0x80))
			{
				str_norm(prf_mon[prf_mon_n].name, sizeof(prf_mon[0].name), p1);
				prf_mon[prf_mon_n].row = (unsigned char)(ra & 0x7F);
				prf_mon[prf_mon_n].col = (unsigned char)(ca & 0x7F);
				prf_mon_n++;
			}
		}
		else if (strncmp(line, "object:", 7) == 0 && prf_obj_n < MAX_PRF_ENTRIES)
		{
			p1 = line + 7;
			p2 = strchr(p1, ':');
			if (!p2) continue;
			p2++;
			p3 = strchr(p2, ':');
			if (!p3) continue;
			*p3++ = '\0';
			if (sscanf(p3, "%x:%x", &ra, &ca) == 2 && (ra & 0x80) && (ca & 0x80))
			{
				str_norm(prf_obj[prf_obj_n].name, sizeof(prf_obj[0].name), p2);
				prf_obj[prf_obj_n].row = (unsigned char)(ra & 0x7F);
				prf_obj[prf_obj_n].col = (unsigned char)(ca & 0x7F);
				prf_obj_n++;
			}
		}
	}
	fclose(fp);
}

static int find_prf_entry(const prf_entry_t *arr, int n, const char *norm_name)
{
	int i;
	for (i = 0; i < n; i++)
		if (strcmp(arr[i].name, norm_name) == 0)
			return i;
	return -1;
}

static dvg_tile_t fallback_obj_tile_for_kind(byte tval, int sval, int kidx)
{
	dvg_tile_t t;
	t.valid = 1;
	switch (tval)
	{
		case TV_SWORD:       t.row = 0x0A; t.col = 0x03; break;
		case TV_POLEARM:     t.row = 0x0A; t.col = 0x1C; break;
		case TV_HAFTED:      t.row = 0x0A; t.col = 0x12; break;
		case TV_BOW:         t.row = 0x0A; t.col = 0x2B; break;
		case TV_ARROW:       t.row = 0x0A; t.col = 0x31; break;
		case TV_BOLT:        t.row = 0x0A; t.col = 0x33; break;
		case TV_SHOT:        t.row = 0x0A; t.col = 0x36; break;
		case TV_DIGGING:     t.row = 0x07; t.col = 0x1B; break;
		case TV_SOFT_ARMOR:  t.row = 0x00; t.col = 0x28; break;
		case TV_HARD_ARMOR:  t.row = 0x00; t.col = 0x2F; break;
		case TV_DRAG_ARMOR:  t.row = 0x00; t.col = 0x3B; break;
		case TV_SHIELD:      t.row = 0x00; t.col = 0x20; break;
		case TV_HELM:        t.row = 0x00; t.col = 0x0D; break;
		case TV_CROWN:       t.row = 0x00; t.col = 0x12; break;
		case TV_CLOAK:       t.row = 0x00; t.col = 0x03; break;
		case TV_GLOVES:      t.row = 0x00; t.col = 0x19; break;
		case TV_BOOTS:       t.row = 0x00; t.col = 0x17; break;
		case TV_RING:        t.row = 0x05; t.col = (unsigned char)(0x00 + (kidx % 22)); break;
		case TV_AMULET:      t.row = 0x05; t.col = (unsigned char)(0x1E + (kidx % 10)); break;
		case TV_POTION:      t.row = 0x08; t.col = (unsigned char)(0x00 + (kidx % 32)); break;
		case TV_SCROLL:      t.row = 0x07; t.col = (unsigned char)(0x12 + (kidx % 4));  break;
		case TV_WAND:        t.row = 0x09; t.col = (unsigned char)(0x00 + (kidx % 12)); break;
		case TV_ROD:         t.row = 0x09; t.col = (unsigned char)(0x0D + (kidx % 6));  break;
		case TV_STAFF:       t.row = 0x09; t.col = (unsigned char)(0x13 + (kidx % 12)); break;
		case TV_FOOD:
			if (sval < 20)
				{ t.row = 0x02; t.col = (unsigned char)(0x07 + (sval % 9)); } /* Mushrooms */
			else if (sval == 35)
				{ t.row = 0x02; t.col = 0x04; } /* Ration */
			else if (sval == 32)
				{ t.row = 0x02; t.col = 0x02; } /* Biscuit */
			else if (sval == 37)
				{ t.row = 0x02; t.col = 0x06; } /* Waybread */
			else
				{ t.row = 0x02; t.col = 0x03; } /* Meat / Venison */
			break;
		case TV_LITE:        t.row = 0x07; t.col = (sval == 0) ? 0x1A : 0x19; break;
		case TV_GOLD:        t.row = 0x07; t.col = 0x09; break;
		case TV_CHEST:       t.row = 0x07; t.col = 0x00; break;
		case TV_FLASK:       t.row = 0x07; t.col = 0x17; break;
		case TV_SPIKE:       t.row = 0x07; t.col = 0x18; break;
		case TV_BOTTLE:      t.row = 0x07; t.col = 0x16; break;
		case TV_SKELETON:    t.row = 0x07; t.col = 0x2E; break;
		case TV_JUNK:        t.row = 0x07; t.col = 0x2C; break;
		case TV_STATUE:      t.row = 0x07; t.col = 0x33; break;
		case TV_FIGURINE:    t.row = 0x07; t.col = 0x34; break;
		case TV_LIFE_BOOK:   t.row = 0x06; t.col = 0x1B; break;
		case TV_SORCERY_BOOK:t.row = 0x06; t.col = 0x2D; break;
		case TV_NATURE_BOOK: t.row = 0x06; t.col = 0x24; break;
		case TV_CHAOS_BOOK:  t.row = 0x06; t.col = 0x05; break;
		case TV_DEATH_BOOK:  t.row = 0x06; t.col = 0x36; break;
		case TV_TRUMP_BOOK:  t.row = 0x06; t.col = 0x06; break;
		case TV_ARCANE_BOOK: t.row = 0x06; t.col = 0x00; break;
		default:             t.row = 0x07; t.col = 0x36; break;
	}
	return t;
}

static dvg_tile_t get_obj_tile(const object_type *o_ptr)
{
	if (o_ptr && o_ptr->k_idx > 0 && o_ptr->k_idx < obj_tiles_n &&
	    obj_tiles && obj_tiles[o_ptr->k_idx].valid)
		return obj_tiles[o_ptr->k_idx];
	return fallback_obj_tile_for_kind(o_ptr ? o_ptr->tval : 0,
	                                  o_ptr ? (int)o_ptr->sval : 0,
	                                  o_ptr ? (int)o_ptr->k_idx : 0);
}

static void build_game_tile_maps(void)
{
	int i, idx;
	dvg_tile_t char_fallback[128];
	char nbuf[52];

	if (tiles_mapped || !z_info || !r_info || !k_info || !r_name || !k_name)
		return;

	init_feature_maps();
	prf_mon_n = 0;
	prf_obj_n = 0;
	parse_prf_file("graf-dvg.prf");
	parse_prf_file("graf-ztk.prf");

	mon_tiles_n = (int)z_info->r_max;
	obj_tiles_n = (int)z_info->k_max;
	mon_tiles = (dvg_tile_t *)calloc((size_t)mon_tiles_n, sizeof(dvg_tile_t));
	obj_tiles = (dvg_tile_t *)calloc((size_t)obj_tiles_n, sizeof(dvg_tile_t));
	memset(char_fallback, 0, sizeof(char_fallback));

	if (mon_tiles)
	{
		for (i = 1; i < mon_tiles_n; i++)
		{
			if (!r_info[i].name) continue;
			str_norm(nbuf, sizeof(nbuf), r_name + r_info[i].name);
			idx = find_prf_entry(prf_mon, prf_mon_n, nbuf);
			if (idx >= 0)
			{
				unsigned char dc = (unsigned char)r_info[i].d_char;
				mon_tiles[i].row = prf_mon[idx].row;
				mon_tiles[i].col = prf_mon[idx].col;
				mon_tiles[i].valid = 1;
				if (dc < 128 && !char_fallback[dc].valid)
					char_fallback[dc] = mon_tiles[i];
			}
		}
		for (i = 1; i < mon_tiles_n; i++)
		{
			unsigned char dc;
			if (mon_tiles[i].valid || !r_info[i].name) continue;
			dc = (unsigned char)r_info[i].d_char;
			if (dc < 128 && char_fallback[dc].valid)
				mon_tiles[i] = char_fallback[dc];
			else
			{
				mon_tiles[i].row = 0x0B;
				mon_tiles[i].col = 0x00;
				mon_tiles[i].valid = 1;
			}
		}
	}

	if (obj_tiles)
	{
		for (i = 1; i < obj_tiles_n; i++)
		{
			if (!k_info[i].name) continue;
			str_norm(nbuf, sizeof(nbuf), k_name + k_info[i].name);
			idx = find_prf_entry(prf_obj, prf_obj_n, nbuf);
			if (idx >= 0)
			{
				obj_tiles[i].row = prf_obj[idx].row;
				obj_tiles[i].col = prf_obj[idx].col;
				obj_tiles[i].valid = 1;
			}
			else
			{
				obj_tiles[i] = fallback_obj_tile_for_kind(k_info[i].tval, (int)k_info[i].sval, i);
			}
		}
	}

	player_dvg_tile.row = 0x03;
	player_dvg_tile.col = 0x07;
	player_dvg_tile.valid = 1;
	player_cached_race = -1;
	player_cached_class = -1;
	tiles_mapped = 1;
}

static void update_player_sprite(void)
{
	int r, c;
	const char *rname, *cname;
	int col_off = 0, row_base = 0x03;

	if (!p_ptr) return;
	r = p_ptr->rp.prace;
	c = p_ptr->rp.pclass;
	if (r == player_cached_race && c == player_cached_class) return;
	player_cached_race = r;
	player_cached_class = c;

	rname = (r >= 0 && r < MAX_RACES) ? race_info[r].title : "Human";
	cname = (c >= 0 && c < MAX_CLASS) ? class_info[c].title : "Warrior";

	if (strstr(cname, "Mage") || strstr(cname, "Mind") || strstr(cname, "Chaos"))
		col_off = 0x00;
	else if (strstr(cname, "Priest") || strstr(cname, "Monk"))
		col_off = 0x02;
	else if (strstr(cname, "Rogue"))
		col_off = 0x03;
	else if (strstr(cname, "Ranger"))
		col_off = 0x04;
	else if (strstr(cname, "Paladin"))
		col_off = 0x05;
	else
		col_off = 0x07;

	if (strstr(rname, "Half-Elf"))     col_off += 0x08;
	else if (strstr(rname, "Elf"))     col_off += 0x10;
	else if (strstr(rname, "Hobbit"))  col_off += 0x18;
	else if (strstr(rname, "Dwarf"))   col_off += 0x28;
	else if (strstr(rname, "Orc"))     col_off += 0x30;
	else if (strstr(rname, "Troll"))   col_off += 0x38;
	else if (strstr(rname, "Gnome"))   col_off += 0x40;

	player_dvg_tile.row = (unsigned char)row_base;
	player_dvg_tile.col = (unsigned char)(col_off & 0x7F);
	player_dvg_tile.valid = 1;
}

static int iso_shop_overlay_for_field(int t_idx)
{
	switch (t_idx)
	{
		case FT_STORE_GENERAL:   return 560;
		case FT_STORE_ARMOURY:   return 563;
		case FT_STORE_WEAPON:    return 566;
		case FT_STORE_TEMPLE:    return 593;
		case FT_STORE_ALCHEMIST: return 572;
		case FT_STORE_MAGIC:     return 575;
		case FT_STORE_BLACK:     return 578;
		case FT_STORE_HOME:      return 581;
		case FT_STORE_BOOK:      return 569;
		case FT_BUILD_WEAPON:    return 566;
		case FT_BUILD_RECHARGE:  return 605;
		case FT_BUILD_PLUS_WEAPON:
		case FT_BUILD_PLUS_ARMOUR: return 599;
		case FT_BUILD_MUTATE:    return 602;
		case FT_BUILD_MAP:       return 590;
		default:
			if (t_idx >= FT_STORE_WEAPON1 && t_idx <= FT_STORE_WARHALL2)
				return 566;
			return -1;
	}
}

static int grid_shop_overlay(int x, int y)
{
	cave_type *c_ptr;
	s16b f_idx;
	if (!in_bounds2(x, y)) return -1;
	c_ptr = area(x, y);
	f_idx = c_ptr->fld_idx;
	while (f_idx)
	{
		field_type *fl = &fld_list[f_idx];
		int ov = iso_shop_overlay_for_field(fl->t_idx);
		if (ov >= 0) return ov;
		f_idx = fl->next_f_idx;
	}
	return -1;
}

static int iso_grid_is_wall(int x, int y)
{
	pcave_type *pc;
	byte feat;
	if (!in_bounds2(x, y)) return 0;
	if (grid_shop_overlay(x, y) >= 0) return 1;
	pc = parea(x, y);
	feat = pc->feat;
	if (feat == FEAT_NONE) return 0;
	return (iso_feat_map[feat].kind == ISO_KIND_WALL) ? 1 : 0;
}

static int iso_grid_is_cut(int x, int y, int px, int py)
{
	int pdx = x - px;
	int pdy = y - py;
	return (pdx >= 0 && pdy >= 0 && (pdx + pdy) > 0 && pdx < 2 && pdy < 2);
}

static int iso_variant(int x, int y, int n)
{
	unsigned int h;
	if (n <= 1) return 0;
	h = (unsigned int)x * 0x9E3779B1u ^ (unsigned int)y * 0x85EBCA77u;
	h ^= h >> 15;
	h *= 0x2C1B3C6Du;
	h ^= h >> 12;
	return (int)(h % (unsigned int)n);
}

/* ------------------------------------------------------------------ */
/* Smart Context 'A' Button Logic                                     */
/* ------------------------------------------------------------------ */

static void extract_row0(char *out, int max_len)
{
	int x, last_ns = -1;
	int lim = (term_cols < max_len - 1) ? term_cols : (max_len - 1);
	for (x = 0; x < lim; x++)
	{
		char ch = fb_char ? fb_char[x] : ' ';
		out[x] = (ch >= 32 && ch <= 126) ? ch : ' ';
		if (out[x] != ' ') last_ns = x;
	}
	out[last_ns + 1] = '\0';
}

static void get_smart_action(smart_act_t *act)
{
	static const int adx[8] = { 0, 1, 0, -1, 1, 1, -1, -1 };
	static const int ady[8] = { -1, 0, 1, 0, -1, 1, 1, -1 };
	static const char adir[8] = { '8', '6', '2', '4', '9', '3', '1', '7' };
	cave_type *c_here;
	int px, py, i;

	strcpy(act->label, "Search");
	act->key1 = 's';
	act->key2 = 0;

	if (!p_ptr || !character_dungeon) return;
	px = p_ptr->px;
	py = p_ptr->py;
	if (!in_bounds2(px, py)) return;
	c_here = area(px, py);

	/* 1. Standing on Down Stairs */
	if (c_here->feat == FEAT_MORE)
	{
		strcpy(act->label, "Go Down >");
		act->key1 = '>';
		return;
	}
	/* 2. Standing on Up Stairs */
	if (c_here->feat == FEAT_LESS)
	{
		strcpy(act->label, "Go Up <");
		act->key1 = '<';
		return;
	}
	/* 3. Standing on an item (single -> pick up, 2+ -> graphical Floor Loot card!) */
	if (c_here->o_idx > 0)
	{
		object_type *o = &o_list[c_here->o_idx];
		int cnt = 0;
		s16b oi = c_here->o_idx;
		while (oi) { cnt++; oi = o_list[oi].next_o_idx; }
		if (cnt > 1)
		{
			sprintf(act->label, "Loot (%d)", cnt);
			act->key1 = -1; /* open UI_FLOOR */
		}
		else
		{
			char oname[80];
			object_desc(oname, o, FALSE, 0, sizeof(oname));
			sprintf(act->label, "Get %.13s", oname);
			act->key1 = always_pickup ? ',' : 'g';
		}
		return;
	}
	/* 4. Adjacent visible hostile monster -> Fight */
	for (i = 0; i < 8; i++)
	{
		int nx = px + adx[i], ny = py + ady[i];
		cave_type *nc;
		if (!in_bounds2(nx, ny)) continue;
		nc = area(nx, ny);
		if (nc->m_idx > 0 && m_list[nc->m_idx].ml)
		{
			monster_type *m = &m_list[nc->m_idx];
			const char *mn = r_name + r_info[m->r_idx].name;
			sprintf(act->label, "Hit %.13s", mn);
			act->key1 = adir[i];
			return;
		}
	}
	/* 5. Adjacent Closed Door -> Open */
	for (i = 0; i < 8; i++)
	{
		int nx = px + adx[i], ny = py + ady[i];
		if (!in_bounds2(nx, ny)) continue;
		if (area(nx, ny)->feat == FEAT_CLOSED)
		{
			strcpy(act->label, "Open Door");
			act->key1 = 'o';
			act->key2 = adir[i];
			return;
		}
	}
	/* 6. Adjacent Known Trap -> Disarm */
	for (i = 0; i < 8; i++)
	{
		int nx = px + adx[i], ny = py + ady[i];
		s16b f_idx;
		if (!in_bounds2(nx, ny)) continue;
		f_idx = area(nx, ny)->fld_idx;
		while (f_idx)
		{
			field_type *fl = &fld_list[f_idx];
			if ((fl->info & (FIELD_INFO_VIS | FIELD_INFO_MARK)) &&
			    fl->t_idx >= FT_TRAP_DOOR && fl->t_idx <= FT_TRAP_LOSE_MEMORY)
			{
				strcpy(act->label, "Disarm Trap");
				act->key1 = 'D';
				act->key2 = adir[i];
				return;
			}
			f_idx = fl->next_f_idx;
		}
	}
	/* 7. Adjacent Shop Entrance -> Enter Shop */
	for (i = 0; i < 8; i++)
	{
		int nx = px + adx[i], ny = py + ady[i];
		if (!in_bounds2(nx, ny)) continue;
		if (grid_shop_overlay(nx, ny) >= 0)
		{
			strcpy(act->label, "Enter Shop");
			act->key1 = adir[i];
			return;
		}
	}
	/* 8. Visible tracked target + Quick-Cast spell set -> Cast at target */
	if (p_ptr->health_who > 0 && m_list[p_ptr->health_who].ml &&
	    qcast_book && qcast_spell)
	{
		sprintf(act->label, "Cast %.10s", qcast_name[0] ? qcast_name : "Spell");
		act->key1 = -2; /* sentinel: fire quick-cast */
		return;
	}
}

/* ------------------------------------------------------------------ */
/* Native Graphical Inventory / Equipment Helpers                     */
/* ------------------------------------------------------------------ */

static void rebuild_ui_inventory(void)
{
	int i;
	object_type *o_ptr;

	ui_inv_n = 0;
	if (!p_ptr) return;

	if (ui_inv_tab == 0)
	{
		/* Backpack items */
		int idx = 0;
		OBJ_ITT_START(p_ptr->inventory, o_ptr)
		{
			if (ui_inv_n < MAX_UI_INV)
			{
				ui_inv_item_t *it = &ui_inv_list[ui_inv_n++];
				it->o_ptr = o_ptr;
				it->slot_ch = (char)I2A(idx);
				it->equip_slot = -1;
				it->attr = tval_to_attr[o_ptr->tval % 128];
				object_desc(it->desc, o_ptr, TRUE, 3, sizeof(it->desc));
			}
			idx++;
		}
		OBJ_ITT_END;
	}
	else
	{
		/* Equipment slots */
		for (i = 0; i < EQUIP_MAX; i++)
		{
			o_ptr = &p_ptr->equipment[i];
			if (!o_ptr->k_idx) continue;
			if (ui_inv_n < MAX_UI_INV)
			{
				ui_inv_item_t *it = &ui_inv_list[ui_inv_n++];
				it->o_ptr = o_ptr;
				it->slot_ch = (char)I2A(i);
				it->equip_slot = i;
				it->attr = tval_to_attr[o_ptr->tval % 128];
				object_desc(it->desc, o_ptr, TRUE, 3, sizeof(it->desc));
			}
		}
	}

	if (ui_inv_sel >= ui_inv_n) ui_inv_sel = ui_inv_n - 1;
	if (ui_inv_sel < 0) ui_inv_sel = 0;
}

static void add_iact(const char *label, int cmd_ch, int need_slash)
{
	if (ui_iact_n >= 12) return;
	ui_iacts[ui_iact_n].label = label;
	ui_iacts[ui_iact_n].cmd_ch = cmd_ch;
	ui_iacts[ui_iact_n].need_slash = need_slash;
	ui_iact_n++;
}

static void build_item_actions(const ui_inv_item_t *it)
{
	byte tv;
	ui_iact_n = 0;
	ui_iact_sel = 0;
	if (!it || !it->o_ptr) return;
	tv = it->o_ptr->tval;

	if (it->equip_slot >= 0)
	{
		/* Equipped item */
		add_iact("Take Off", 't', 0);
		add_iact("Activate", 'A', 0);
		add_iact("Examine",  -1,  0);
		return;
	}

	/* Backpack item: put primary contextual action at the very top! */
	switch (tv)
	{
		case TV_POTION:
			add_iact("Quaff", 'q', 0);
			break;
		case TV_SCROLL:
			add_iact("Read", 'r', 0);
			break;
		case TV_FOOD:
			add_iact("Eat", 'E', 0);
			break;
		case TV_WAND:
			add_iact("Aim Wand", 'a', 0);
			break;
		case TV_STAFF:
			add_iact("Use Staff", 'u', 0);
			break;
		case TV_ROD:
			add_iact("Zap Rod", 'z', 0);
			break;
		case TV_FLASK:
			add_iact("Refuel Light", 'F', 0);
			break;
		case TV_LIFE_BOOK:
		case TV_SORCERY_BOOK:
		case TV_NATURE_BOOK:
		case TV_CHAOS_BOOK:
		case TV_DEATH_BOOK:
		case TV_TRUMP_BOOK:
		case TV_ARCANE_BOOK:
			add_iact("Cast Spell", 'm', 0);
			add_iact("Browse Book", 'b', 0);
			add_iact("Gain / Study", 'G', 0);
			break;
		case TV_SWORD:
		case TV_POLEARM:
		case TV_HAFTED:
		case TV_BOW:
		case TV_DIGGING:
		case TV_SOFT_ARMOR:
		case TV_HARD_ARMOR:
		case TV_DRAG_ARMOR:
		case TV_SHIELD:
		case TV_HELM:
		case TV_CROWN:
		case TV_CLOAK:
		case TV_GLOVES:
		case TV_BOOTS:
		case TV_RING:
		case TV_AMULET:
		case TV_LITE:
			add_iact("Wield / Wear", 'w', 0);
			if (tv == TV_LITE) add_iact("Refuel Light", 'F', 0);
			break;
		case TV_SHOT:
		case TV_ARROW:
		case TV_BOLT:
			add_iact("Fire Ammo", 'f', 0);
			break;
		default:
			break;
	}

	add_iact("Examine",       -1,  0);
	add_iact("Bind Y-Wheel",  -2,  0);
	add_iact("Drop",          'd', 0);
	add_iact("Throw",         'v', 0);
	add_iact("Destroy",       'k', 0);
}

static void open_graphical_inventory(int tab)
{
	if (!p_ptr || !character_dungeon)
	{
		push_key(tab ? 'e' : 'i');
		return;
	}
	if (!dvg_loaded) load_dvg_atlas();
	build_game_tile_maps();
	ui_inv_tab = tab ? 1 : 0;
	ui_inv_sel = 0;
	rebuild_ui_inventory();
	ui_mode = UI_INVEN;
	present_all();
}

static void rebuild_ui_spells(void)
{
	int idx = 0;
	object_type *o_ptr;
	int known_filter = (ui_spell_tab == 0) ? 1 : 0;

	ui_spell_n = 0;
	if (!p_ptr || !mp_ptr || !p_ptr->spell.r[0].realm) return;

	OBJ_ITT_START(p_ptr->inventory, o_ptr)
	{
		int rslot = -1;
		int realm = 0;

		if (p_ptr->spell.r[0].realm && o_ptr->tval == REALM1_BOOK)
		{
			rslot = 0;
			realm = p_ptr->spell.r[0].realm;
		}
		else if (p_ptr->spell.r[1].realm && o_ptr->tval == REALM2_BOOK)
		{
			rslot = 1;
			realm = p_ptr->spell.r[1].realm;
		}

		if (rslot >= 0 && realm >= 1 && realm <= 7 && o_ptr->sval < 4)
		{
			int sp, pos = 0;
			for (sp = 0; sp < 32; sp++)
			{
				if (!(fake_spell_flags[o_ptr->sval] & (1L << sp))) continue;
				if (spell_okay(sp, known_filter ? TRUE : FALSE, realm - 1) &&
				    ui_spell_n < MAX_UI_SPELLS)
				{
					ui_spell_t *us = &ui_spells[ui_spell_n++];
					const magic_type *s_ptr = &mp_ptr->info[realm - 1][sp];
					us->book_slot = (char)I2A(idx);
					us->spell_ch  = (char)I2A(pos);
					us->realm     = realm;
					us->spell_idx = sp;
					us->mana      = spell_mana(sp, realm - 1);
					us->chance    = (int)spell_chance(sp, realm - 1);
					us->level     = (int)s_ptr->slevel;
					us->book_ptr  = o_ptr;
					strncpy(us->name, spell_names[realm - 1][sp], sizeof(us->name) - 1);
					us->name[sizeof(us->name) - 1] = '\0';
					us->info[0] = '\0';
					spell_info(us->info, sp, realm - 1);
				}
				pos++;
			}
		}
		idx++;
	}
	OBJ_ITT_END;

	if (ui_spell_sel >= ui_spell_n) ui_spell_sel = ui_spell_n - 1;
	if (ui_spell_sel < 0) ui_spell_sel = 0;
}

static int tk_find_power_letter(const wheel_slot_t *ws, char *out_ch);
static void rebuild_ui_powers(void);

static void open_graphical_spells(int tab)
{
	if (!p_ptr || !character_dungeon)
	{
		push_key(tab == 2 ? 'U' : (tab == 1 ? 'G' : 'm'));
		return;
	}
	if (!dvg_loaded) load_dvg_atlas();
	build_game_tile_maps();
	if (tab == 2 || !p_ptr->spell.r[0].realm)
		ui_spell_tab = 2;
	else
		ui_spell_tab = (tab == 1) ? 1 : 0;
	ui_spell_sel = 0;
	if (ui_spell_tab == 2) rebuild_ui_powers();
	else rebuild_ui_spells();
	ui_mode = UI_SPELL;
	present_all();
}

static void rebuild_ui_floor(void)
{
	cave_type *c_here;
	s16b oi;
	int idx = 0;

	ui_floor_n = 0;
	if (!p_ptr || !character_dungeon || !in_bounds2(p_ptr->px, p_ptr->py)) return;
	c_here = area(p_ptr->px, p_ptr->py);
	oi = c_here->o_idx;
	while (oi && ui_floor_n < MAX_UI_FLOOR)
	{
		object_type *o = &o_list[oi];
		ui_floor_item_t *fi = &ui_floor_list[ui_floor_n++];
		fi->o_ptr = o;
		fi->floor_idx = idx++;
		fi->attr = tval_to_attr[o->tval % 128];
		object_desc(fi->desc, o, TRUE, 3, sizeof(fi->desc));
		oi = o->next_o_idx;
	}
	if (ui_floor_sel >= ui_floor_n) ui_floor_sel = ui_floor_n - 1;
	if (ui_floor_sel < 0) ui_floor_sel = 0;
}

static void open_graphical_floor(void)
{
	if (!dvg_loaded) load_dvg_atlas();
	build_game_tile_maps();
	ui_floor_sel = 0;
	rebuild_ui_floor();
	if (ui_floor_n <= 1)
	{
		push_key(always_pickup ? ',' : 'g');
		return;
	}
	ui_mode = UI_FLOOR;
	present_all();
}

static void open_graphical_overmap(void)
{
	if (!p_ptr || !character_dungeon)
	{
		push_key('M');
		return;
	}
	omap_pan_x = p_ptr->px;
	omap_pan_y = p_ptr->py;
	ui_mode = UI_OVERMAP;
	present_all();
}

static void open_graphical_msglog(void)
{
	ui_msg_scroll = 0;
	ui_mode = UI_MSGLOG;
	present_all();
}

static int find_context_monster_ridx(void)
{
	int cx, cy, has_look, lx, ly;
	if (!p_ptr || !character_dungeon) return 0;
	get_map_center(&cx, &cy, &has_look, &lx, &ly);
	if (has_look && in_bounds2(lx, ly))
	{
		cave_type *c = area(lx, ly);
		if (c->m_idx > 0 && m_list[c->m_idx].ml)
			return (int)m_list[c->m_idx].r_idx;
	}
	if (p_ptr->health_who > 0 && m_list[p_ptr->health_who].ml)
		return (int)m_list[p_ptr->health_who].r_idx;
	if (p_ptr->monster_race_idx > 0 && p_ptr->monster_race_idx < z_info->r_max)
		return (int)p_ptr->monster_race_idx;
	return 0;
}

static void open_graphical_mon_info(int r_idx)
{
	if (r_idx <= 0) r_idx = find_context_monster_ridx();
	if (r_idx <= 0 || !z_info || r_idx >= z_info->r_max) return;
	if (!dvg_loaded) load_dvg_atlas();
	build_game_tile_maps();
	ui_mon_ridx = r_idx;
	ui_mode = UI_MON_INFO;
	present_all();
}

/* ------------------------------------------------------------------ */
/* Hold-Y Visual Quick-Action Wheel Helpers                           */
/* ------------------------------------------------------------------ */

static int default_cmd_for_tval(byte tv)
{
	switch (tv)
	{
		case TV_POTION: return 'q';
		case TV_SCROLL: return 'r';
		case TV_FOOD:   return 'E';
		case TV_WAND:   return 'a';
		case TV_STAFF:  return 'u';
		case TV_ROD:    return 'z';
		case TV_FLASK:  return 'F';
		case TV_SHOT:
		case TV_ARROW:
		case TV_BOLT:   return 'f';
		default:        return 'w';
	}
}

static object_type *wheel_find_item(const wheel_slot_t *ws, char *slot_out, int *is_equip_out)
{
	int idx = 0, i;
	object_type *o_ptr;
	if (slot_out) *slot_out = 0;
	if (is_equip_out) *is_equip_out = 0;
	if (!p_ptr || !ws || ws->kind != WHEEL_ITEM || ws->item_kidx <= 0) return NULL;

	if (ws->item_cmd == 'A')
	{
		for (i = 0; i < EQUIP_MAX; i++)
		{
			if (p_ptr->equipment[i].k_idx == ws->item_kidx)
			{
				if (slot_out) *slot_out = (char)I2A(i);
				if (is_equip_out) *is_equip_out = 1;
				return &p_ptr->equipment[i];
			}
		}
	}
	OBJ_ITT_START(p_ptr->inventory, o_ptr)
	{
		if (o_ptr->k_idx == ws->item_kidx)
		{
			if (slot_out) *slot_out = (char)I2A(idx);
			return o_ptr;
		}
		idx++;
	}
	OBJ_ITT_END;
	return NULL;
}

static int wheel_find_spell(const wheel_slot_t *ws, char *book_out, char *sp_out, object_type **book_ptr_out)
{
	int idx = 0;
	object_type *o_ptr;
	if (book_out) *book_out = 0;
	if (sp_out) *sp_out = 0;
	if (book_ptr_out) *book_ptr_out = NULL;
	if (!p_ptr || !ws || ws->kind != WHEEL_SPELL || ws->spell_realm < 1) return 0;

	OBJ_ITT_START(p_ptr->inventory, o_ptr)
	{
		int realm = 0;
		if (p_ptr->spell.r[0].realm == ws->spell_realm && o_ptr->tval == REALM1_BOOK)
			realm = ws->spell_realm;
		else if (p_ptr->spell.r[1].realm == ws->spell_realm && o_ptr->tval == REALM2_BOOK)
			realm = ws->spell_realm;

		if (realm && o_ptr->sval < 4 && (fake_spell_flags[o_ptr->sval] & (1L << ws->spell_idx)))
		{
			int sp, pos = 0;
			for (sp = 0; sp < 32; sp++)
			{
				if (!(fake_spell_flags[o_ptr->sval] & (1L << sp))) continue;
				if (sp == ws->spell_idx)
				{
					if (book_out) *book_out = (char)I2A(idx);
					if (sp_out) *sp_out = (char)I2A(pos);
					if (book_ptr_out) *book_ptr_out = o_ptr;
					return spell_okay(sp, TRUE, realm - 1) ? 1 : 0;
				}
				pos++;
			}
		}
		idx++;
	}
	OBJ_ITT_END;
	return 0;
}

static void fire_wheel_slot(int slot_idx)
{
	wheel_slot_t *ws;
	if (slot_idx < 0 || slot_idx >= 4 || !p_ptr) return;
	ws = &wheel_slots[slot_idx];
	if (ws->kind == WHEEL_ITEM)
	{
		char sch = 0;
		int is_eq = 0;
		if (wheel_find_item(ws, &sch, &is_eq) && sch)
		{
			push_key(ws->item_cmd ? ws->item_cmd : 'q');
			if (is_eq && ws->item_cmd != 'A' && ws->item_cmd != 't') push_key('/');
			push_key(sch);
		}
		else
		{
			sfx_trigger(SOUND_WARN);
		}
	}
	else if (ws->kind == WHEEL_SPELL)
	{
		char bch = 0, spch = 0;
		if (wheel_find_spell(ws, &bch, &spch, NULL) && bch && spch)
		{
			qcast_book = bch;
			qcast_spell = spch;
			strncpy(qcast_name, ws->label, sizeof(qcast_name) - 1);
			qcast_name[sizeof(qcast_name) - 1] = '\0';
			push_key('m');
			push_key(bch);
			push_key(spch);
		}
		else
		{
			sfx_trigger(SOUND_WARN);
		}
	}
	else if (ws->kind == WHEEL_POWER)
	{
		char pch = 0;
		if (tk_find_power_letter(ws, &pch) && pch)
		{
			push_key('U');
			push_key(pch);
		}
		else
		{
			sfx_trigger(SOUND_WARN);
		}
	}
	else
	{
		sfx_trigger(SOUND_MISS);
	}
}

/* ------------------------------------------------------------------ */
/* DCSS / Caves of Qud-Style BFS Auto-Explore & Map Auto-Travel       */
/* ------------------------------------------------------------------ */

static void stop_auto_move(void)
{
	auto_mode = AUTO_NONE;
	auto_stuck = 0;
}

static int auto_grid_has_trap(int gx, int gy)
{
	s16b fi = area(gx, gy)->fld_idx;
	while (fi)
	{
		field_type *fl = &fld_list[fi];
		if ((fl->info & (FIELD_INFO_VIS | FIELD_INFO_MARK)) &&
		    fl->t_idx >= FT_TRAP_DOOR && fl->t_idx <= FT_TRAP_LOSE_MEMORY)
			return 1;
		fi = fl->next_f_idx;
	}
	return 0;
}

static int auto_grid_walkable(int gx, int gy, int allow_shop_target, int tx, int ty)
{
	byte feat;
	if (!in_bounds2(gx, gy)) return 0;
	feat = parea(gx, gy)->feat;
	if (feat == FEAT_NONE) return 0;
	if (allow_shop_target && gx == tx && gy == ty && grid_shop_overlay(gx, gy) >= 0)
		return 1;
	if (grid_shop_overlay(gx, gy) >= 0) return 0;
	if (feat == FEAT_CLOSED) return 1;
	if (iso_feat_map[feat].kind == ISO_KIND_WALL) return 0;
	if (feat == FEAT_DEEP_WATER || feat == FEAT_DEEP_LAVA ||
	    feat == FEAT_SHAL_LAVA || feat == FEAT_RUBBLE || feat == FEAT_TREES)
		return 0;
	if (auto_grid_has_trap(gx, gy)) return 0;
	return 1;
}

static int auto_vis_index(int gx, int gy)
{
	int lx = gx, ly = gy;
	if (p_ptr->depth == 0)
	{
		lx = gx - (int)p_ptr->min_wid;
		ly = gy - (int)p_ptr->min_hgt;
	}
	if (lx < 0 || ly < 0 || lx >= MAX_WID || ly >= MAX_HGT) return -1;
	return ly * MAX_WID + lx;
}

static void auto_vis_sync_level(void)
{
	if (!p_ptr) return;
	if (auto_vis_depth != p_ptr->depth ||
	    (p_ptr->depth == 0 && (auto_vis_wx != (int)p_ptr->min_wid || auto_vis_wy != (int)p_ptr->min_hgt)))
	{
		memset(auto_visited, 0, sizeof(auto_visited));
		auto_vis_depth = p_ptr->depth;
		auto_vis_wx = (int)p_ptr->min_wid;
		auto_vis_wy = (int)p_ptr->min_hgt;
	}
}

static void auto_mark_visited(int gx, int gy)
{
	int idx = auto_vis_index(gx, gy);
	if (idx >= 0) auto_visited[idx] = 1;
}

static int auto_is_visited(int gx, int gy)
{
	int idx = auto_vis_index(gx, gy);
	return (idx >= 0) ? (int)auto_visited[idx] : 0;
}

static int auto_grid_is_explore_goal(int gx, int gy)
{
	/* Cardinal-only neighbors avoid permanently-unseen diagonal rock behind wall corners! */
	static const int cdx[4] = {  0,  0, -1,  1 };
	static const int cdy[4] = { -1,  1,  0,  0 };
	cave_type *c = area(gx, gy);
	int i;

	if (gx == p_ptr->px && gy == p_ptr->py) return 0;
	if (auto_is_visited(gx, gy)) return 0;

	if (parea(gx, gy)->feat == FEAT_CLOSED) return 1;
	if (c->o_idx > 0 && (o_list[c->o_idx].info & OB_SEEN)) return 1;

	for (i = 0; i < 4; i++)
	{
		int nx = gx + cdx[i], ny = gy + cdy[i];
		if (in_bounds2(nx, ny) && parea(nx, ny)->feat == FEAT_NONE)
			return 1;
	}
	return 0;
}

static char bfs_compute_next_dir(int mode, int tx, int ty, int *need_open_out)
{
	static const int ddx[8] = {  0,  0, -1,  1, -1,  1, -1,  1 };
	static const int ddy[8] = { -1,  1,  0,  0, -1, -1,  1,  1 };
	static const char dch[8]= { '8','2','4','6','7','9','1','3' };
	int ox = p_ptr->px - BFS_WIN / 2;
	int oy = p_ptr->py - BFS_WIN / 2;
	int head = 0, tail = 0;
	int sx = BFS_WIN / 2, sy = BFS_WIN / 2;

	if (need_open_out) *need_open_out = 0;
	memset(bfs_vis, 0, sizeof(bfs_vis));
	bfs_vis[sy * BFS_WIN + sx] = 1;
	bfs_qx[tail] = (short)sx;
	bfs_qy[tail] = (short)sy;
	bfs_dir[tail] = 0;
	tail++;

	while (head < tail)
	{
		int cx = (int)bfs_qx[head];
		int cy = (int)bfs_qy[head];
		char fdir = (char)bfs_dir[head];
		int gx = ox + cx, gy = oy + cy;
		int i;
		head++;

		if (head > 1)
		{
			if (mode == AUTO_TRAVEL && gx == tx && gy == ty)
			{
				/* Check if immediate next tile is a closed door */
				if (need_open_out)
				{
					for (i = 0; i < 8; i++)
					{
						if (dch[i] == fdir)
						{
							int nx = p_ptr->px + ddx[i], ny = p_ptr->py + ddy[i];
							if (in_bounds2(nx, ny) && parea(nx, ny)->feat == FEAT_CLOSED)
								*need_open_out = 1;
							break;
						}
					}
				}
				return fdir;
			}
			if (mode == AUTO_EXPLORE && auto_grid_is_explore_goal(gx, gy))
			{
				if (need_open_out)
				{
					for (i = 0; i < 8; i++)
					{
						if (dch[i] == fdir)
						{
							int nx = p_ptr->px + ddx[i], ny = p_ptr->py + ddy[i];
							if (in_bounds2(nx, ny) && parea(nx, ny)->feat == FEAT_CLOSED)
								*need_open_out = 1;
							break;
						}
					}
				}
				return fdir;
			}
		}

		/* Don't walk through closed doors in BFS without stopping to open them */
		if (head > 1 && parea(gx, gy)->feat == FEAT_CLOSED) continue;

		for (i = 0; i < 8; i++)
		{
			int nx = cx + ddx[i];
			int ny = cy + ddy[i];
			int ngx, ngy, idx;
			if (nx < 0 || ny < 0 || nx >= BFS_WIN || ny >= BFS_WIN) continue;
			idx = ny * BFS_WIN + nx;
			if (bfs_vis[idx]) continue;
			ngx = ox + nx;
			ngy = oy + ny;
			if (!auto_grid_walkable(ngx, ngy, mode == AUTO_TRAVEL, tx, ty)) continue;
			bfs_vis[idx] = 1;
			bfs_qx[tail] = (short)nx;
			bfs_qy[tail] = (short)ny;
			bfs_dir[tail] = (byte)(fdir ? fdir : dch[i]);
			tail++;
			if (tail >= BFS_SZ) break;
		}
	}
	return 0;
}

static int auto_danger_present(void)
{
	int i;
	char row0[84];

	if (!is_map_graphical_active() || ui_mode != UI_NONE || !p_ptr->cmd.inkey_flag)
		return 1;
	if (p_ptr->chp < auto_start_hp) return 1;
	if (p_ptr->tim.blind || p_ptr->tim.confused || p_ptr->tim.poisoned ||
	    p_ptr->tim.stun || p_ptr->tim.cut || p_ptr->food < PY_FOOD_ALERT)
		return 1;

	extract_row0(row0, sizeof(row0));
	if (is_yn_prompt(row0) || strstr(row0, "-more-")) return 1;

	/* Stop immediately on any visible hostile monster! */
	for (i = 1; i < m_max; i++)
	{
		if (m_list[i].r_idx && m_list[i].ml && m_list[i].hp > 0)
			return 1;
	}
	return 0;
}

static void start_auto_explore(void)
{
	if (!p_ptr || !character_dungeon) return;
	ui_mode = UI_NONE;
	auto_vis_sync_level();
	auto_mark_visited(p_ptr->px, p_ptr->py);
	auto_start_hp = (int)p_ptr->chp;
	auto_prev_x = -1;
	auto_prev_y = -1;
	auto_prev2_x = -1;
	auto_prev2_y = -1;
	auto_stuck = 0;
	if (auto_danger_present())
	{
		sfx_trigger(SOUND_WARN);
		present_all();
		return;
	}
	auto_mode = AUTO_EXPLORE;
	auto_next_tick = SDL_GetTicks();
	present_all();
}

static void start_auto_travel(int tx, int ty)
{
	if (!p_ptr || !character_dungeon) return;
	ui_mode = UI_NONE;
	auto_tx = tx;
	auto_ty = ty;
	auto_start_hp = (int)p_ptr->chp;
	auto_prev_x = -1;
	auto_prev_y = -1;
	auto_prev2_x = -1;
	auto_prev2_y = -1;
	auto_stuck = 0;
	if (auto_danger_present() || (tx == p_ptr->px && ty == p_ptr->py))
	{
		present_all();
		return;
	}
	auto_mode = AUTO_TRAVEL;
	auto_next_tick = SDL_GetTicks();
	present_all();
}

static void auto_step_tick(void)
{
	char dir;
	int need_open = 0;
	cave_type *ch;

	if (auto_mode == AUTO_NONE) return;
	auto_vis_sync_level();
	if (auto_danger_present())
	{
		stop_auto_move();
		present_all();
		return;
	}

	/* Mark current square visited so we NEVER bounce back to it */
	auto_mark_visited(p_ptr->px, p_ptr->py);

	/* Stop if we just stepped onto loot (in explore) or reached destination (in travel) */
	ch = area(p_ptr->px, p_ptr->py);
	if (auto_mode == AUTO_EXPLORE && auto_prev_x >= 0 &&
	    ch->o_idx > 0 && (o_list[ch->o_idx].info & OB_SEEN))
	{
		stop_auto_move();
		present_all();
		return;
	}
	if (auto_mode == AUTO_TRAVEL && p_ptr->px == auto_tx && p_ptr->py == auto_ty)
	{
		stop_auto_move();
		present_all();
		return;
	}

	/* Stuck / 2-step oscillation guard */
	if ((auto_prev_x == p_ptr->px && auto_prev_y == p_ptr->py) ||
	    (auto_prev2_x == p_ptr->px && auto_prev2_y == p_ptr->py))
	{
		auto_stuck++;
		if (auto_stuck >= 2)
		{
			stop_auto_move();
			present_all();
			return;
		}
	}
	else
	{
		auto_stuck = 0;
	}

	dir = bfs_compute_next_dir(auto_mode, auto_tx, auto_ty, &need_open);
	if (!dir)
	{
		stop_auto_move();
		present_all();
		return;
	}

	auto_prev2_x = auto_prev_x;
	auto_prev2_y = auto_prev_y;
	auto_prev_x = p_ptr->px;
	auto_prev_y = p_ptr->py;
	auto_next_tick = SDL_GetTicks() + 42;
	if (need_open) push_key('o');
	push_key(dir);
}

/* ------------------------------------------------------------------ */
/* ZAngbandTK Graphical Map & HUD Renderers                           */
/* ------------------------------------------------------------------ */

static int is_map_graphical_active(void)
{
	if (rf_view_mode == VIEW_ASCII) return 0;
	if (!character_dungeon || character_icky || !p_ptr) return 0;
	if (!dvg_loaded) load_dvg_atlas();
	if (rf_view_mode <= VIEW_ISO_BLUE)
	{
		if (!load_iso_style(rf_view_mode)) return 0;
	}
	else if (!dvg_loaded)
	{
		return 0;
	}
	build_game_tile_maps();
	return 1;
}

static void get_map_center(int *cx, int *cy, int *has_look, int *lx, int *ly)
{
	*cx = p_ptr->px;
	*cy = p_ptr->py;
	*has_look = 0;
	*lx = *cx;
	*ly = *cy;

	if (curs_vis && curs_x >= COL_MAP && curs_y >= ROW_MAP &&
	    curs_x < term_cols && curs_y < term_rows - 1)
	{
		int gx = p_ptr->panel_x1 + (curs_x - COL_MAP);
		int gy = p_ptr->panel_y1 + (curs_y - ROW_MAP);
		if (in_bounds2(gx, gy) && (gx != p_ptr->px || gy != p_ptr->py))
		{
			*has_look = 1;
			*lx = gx;
			*ly = gy;
			*cx = gx;
			*cy = gy;
		}
	}
}

static void spawn_float_fx(int gx, int gy, const char *txt, Uint8 r, Uint8 g, Uint8 b)
{
	Uint32 now = SDL_GetTicks();
	int slot = float_fx_n;
	int i;

	if (slot >= MAX_FLOAT_FX)
	{
		slot = 0;
		for (i = 0; i < MAX_FLOAT_FX; i++)
		{
			if (now >= float_fx[i].expire) { slot = i; break; }
		}
	}
	else
	{
		float_fx_n++;
	}

	float_fx[slot].gx = gx;
	float_fx[slot].gy = gy;
	strncpy(float_fx[slot].text, txt, sizeof(float_fx[slot].text) - 1);
	float_fx[slot].text[sizeof(float_fx[slot].text) - 1] = '\0';
	float_fx[slot].r = r;
	float_fx[slot].g = g;
	float_fx[slot].b = b;
	float_fx[slot].start = now;
	float_fx[slot].expire = now + 680;
}

static void track_combat_fx(void)
{
	Uint32 now = SDL_GetTicks();
	int i, lim;
	char buf[12];

	if (!p_ptr || !character_dungeon) return;

	/* Reset tracking cleanly on depth transitions so no spurious numbers spawn */
	if (vfx_last_depth != p_ptr->depth || player_prev_hp < 0)
	{
		vfx_last_depth = p_ptr->depth;
		player_prev_hp = (int)p_ptr->chp;
		memset(mon_prev_hp, 0, sizeof(mon_prev_hp));
		memset(mon_hit_until, 0, sizeof(mon_hit_until));
		float_fx_n = 0;
		lim = (m_max < MAX_TRACK_MON) ? (int)m_max : MAX_TRACK_MON;
		for (i = 1; i < lim; i++)
		{
			if (m_list[i].r_idx && m_list[i].hp > 0)
			{
				mon_prev_hp[i] = (int)m_list[i].hp;
				mon_prev_x[i]  = (short)m_list[i].fx;
				mon_prev_y[i]  = (short)m_list[i].fy;
			}
		}
		return;
	}

	/* Track player damage / heal */
	if ((int)p_ptr->chp < player_prev_hp)
	{
		sprintf(buf, "-%d", player_prev_hp - (int)p_ptr->chp);
		spawn_float_fx(p_ptr->px, p_ptr->py, buf, 255, 70, 70);
		player_hit_until = now + 220;
	}
	else if ((int)p_ptr->chp > player_prev_hp + 2)
	{
		sprintf(buf, "+%d", (int)p_ptr->chp - player_prev_hp);
		spawn_float_fx(p_ptr->px, p_ptr->py, buf, 95, 255, 115);
	}
	player_prev_hp = (int)p_ptr->chp;

	/* Track monster damage / heals / kills */
	lim = (m_max < MAX_TRACK_MON) ? (int)m_max : MAX_TRACK_MON;
	for (i = 1; i < lim; i++)
	{
		monster_type *m = &m_list[i];
		int cur = (m->r_idx && m->hp > 0) ? (int)m->hp : 0;
		int prev = mon_prev_hp[i];

		if (prev > 0 && cur == 0)
		{
			/* Monster killed or disappeared near player */
			int dx = (int)mon_prev_x[i] - p_ptr->px;
			int dy = (int)mon_prev_y[i] - p_ptr->py;
			if (dx * dx + dy * dy <= 225)
				spawn_float_fx(mon_prev_x[i], mon_prev_y[i], "KILL!", 255, 225, 80);
		}
		else if (prev > 0 && cur < prev && m->ml)
		{
			sprintf(buf, "-%d", prev - cur);
			spawn_float_fx(m->fx, m->fy, buf, 255, 145, 55);
			mon_hit_until[i] = now + 200;
		}
		else if (prev > 0 && cur > prev + 2 && m->ml)
		{
			sprintf(buf, "+%d", cur - prev);
			spawn_float_fx(m->fx, m->fy, buf, 110, 240, 130);
		}

		mon_prev_hp[i] = cur;
		if (cur > 0)
		{
			mon_prev_x[i] = (short)m->fx;
			mon_prev_y[i] = (short)m->fy;
		}
	}
}

static void draw_tile_lighting_mod(int gx, int gy, int seen, int bright, int torchlit,
                                   Uint8 *mr, Uint8 *mg, Uint8 *mb)
{
	if (seen && torchlit)
	{
		/* Smooth radial warm amber torchlight falloff around the player */
		int dx = gx - p_ptr->px;
		int dy = gy - p_ptr->py;
		int d2 = dx * dx + dy * dy;
		int rad = (p_ptr->cur_lite > 1) ? (int)p_ptr->cur_lite : 2;
		int rad2 = rad * rad;
		int t = (d2 * 100) / (rad2 + 1);
		int fl = ((turn & 3) == 1) ? 4 : (((turn & 3) == 3) ? -4 : 0);
		int r, g, b;

		if (t > 100) t = 100;
		r = 255 - (t * 34) / 100 + fl;
		g = 246 - (t * 42) / 100 + (fl / 2);
		b = 212 - (t * 30) / 100;
		if (r > 255) r = 255;
		if (r < 0) r = 0;
		if (g > 255) g = 255;
		if (g < 0) g = 0;
		if (b > 255) b = 255;
		if (b < 0) b = 0;
		*mr = (Uint8)r;
		*mg = (Uint8)g;
		*mb = (Uint8)b;
	}
	else if (seen && bright)
	{
		/* Daylight in town vs cool moonlit ambient in lit dungeon rooms */
		if (p_ptr->depth == 0) { *mr = 238; *mg = 238; *mb = 232; }
		else                   { *mr = 208; *mg = 220; *mb = 242; }
	}
	else if (seen)
	{
		/* Seen in dark / infravision: cool twilight slate */
		*mr = 144; *mg = 158; *mb = 188;
	}
	else if (bright)
	{
		/* Remembered lit stone (fog-of-war) */
		*mr = 118; *mg = 126; *mb = 152;
	}
	else
	{
		/* Remembered unlit stone (deep atmospheric indigo-slate) */
		*mr = 84; *mg = 94; *mb = 124;
	}
}

static void draw_ground_shadow(int cx, int foot_y, int sw)
{
	int ow = (sw * 4) / 5;
	int iw = (sw * 3) / 5;
	if (ow < 6) ow = 6;
	if (iw < 4) iw = 4;
	fill_rect(cx - ow / 2, foot_y - 5, ow, 8, 0, 0, 0, 62);
	fill_rect(cx - iw / 2, foot_y - 3, iw, 5, 0, 0, 0, 118);
}

static void draw_grid_entities(int gx, int gy, int px_cx, int px_cy,
                               int sp_w, int sp_h, int seen, int is_iso)
{
	cave_type *c_ptr = area(gx, gy);
	Uint8 er = seen ? 255 : 125;
	Uint8 eg = seen ? 255 : 132;
	Uint8 eb = seen ? 255 : 158;
	int sx = px_cx - sp_w / 2;
	int sy = is_iso ? (px_cy - sp_h + sp_h / 5) : (px_cy - sp_h / 2);
	int foot_y = sy + sp_h - 2;
	Uint32 now = SDL_GetTicks();
	int i;

	if (c_ptr->fld_idx)
	{
		s16b f_idx = c_ptr->fld_idx;
		while (f_idx)
		{
			field_type *fl = &fld_list[f_idx];
			if (fl->info & (FIELD_INFO_VIS | FIELD_INFO_MARK))
			{
				if (fl->t_idx == FT_CORPSE)
				{
					draw_ground_shadow(px_cx, foot_y, (sp_w * 3) / 4);
					blit_dvg_tile(0x07, 0x2D, sx, sy, sp_w, sp_h, er, eg, eb);
					break;
				}
				else if (fl->t_idx == FT_SKELETON)
				{
					draw_ground_shadow(px_cx, foot_y, (sp_w * 3) / 4);
					blit_dvg_tile(0x07, 0x2E, sx, sy, sp_w, sp_h, er, eg, eb);
					break;
				}
				else if (fl->t_idx >= FT_TRAP_DOOR && fl->t_idx <= FT_TRAP_LOSE_MEMORY)
				{
					blit_dvg_tile(0x07, 0x25, sx, sy, sp_w, sp_h, er, eg, eb);
					break;
				}
				else if (fl->t_idx == FT_GLYPH_WARDING)
				{
					blit_dvg_tile(0x07, 0x29, sx, sy, sp_w, sp_h, er, eg, eb);
					break;
				}
				else if (fl->t_idx == FT_GLYPH_EXPLODE)
				{
					blit_dvg_tile(0x07, 0x27, sx, sy, sp_w, sp_h, er, eg, eb);
					break;
				}
			}
			f_idx = fl->next_f_idx;
		}
	}

	if (c_ptr->o_idx)
	{
		object_type *o_ptr = &o_list[c_ptr->o_idx];
		if (o_ptr->info & OB_SEEN)
		{
			dvg_tile_t ot = get_obj_tile(o_ptr);
			draw_ground_shadow(px_cx, foot_y, (sp_w * 3) / 4);
			blit_dvg_tile(ot.row, ot.col, sx, sy, sp_w, sp_h, er, eg, eb);
			/* Multi-item floor pile sparkle pip */
			if (o_ptr->next_o_idx)
			{
				fill_rect(sx + sp_w - 6, sy + 2, 5, 8, 255, 220, 75, 235);
				draw_box(sx + sp_w - 6, sy + 2, 5, 8, 40, 30, 10, 255);
			}
		}
	}

	if (gx == p_ptr->px && gy == p_ptr->py)
	{
		Uint8 pr = 255, pg = 255, pb = 255;
		if (now < player_hit_until) { pg = 125; pb = 115; }
		update_player_sprite();
		draw_ground_shadow(px_cx, foot_y, sp_w);
		/* Subtle warm torch aura at player's feet */
		fill_rect(px_cx - sp_w / 3, foot_y - 4, (sp_w * 2) / 3, 6, 255, 215, 110, 55);
		blit_dvg_tile(player_dvg_tile.row, player_dvg_tile.col,
		              sx, sy, sp_w, sp_h, pr, pg, pb);
	}
	else if (c_ptr->m_idx > 0)
	{
		int mi = (int)c_ptr->m_idx;
		monster_type *m_ptr = &m_list[mi];
		if (m_ptr->ml && m_ptr->r_idx > 0 && m_ptr->r_idx < mon_tiles_n &&
		    mon_tiles && mon_tiles[m_ptr->r_idx].valid)
		{
			dvg_tile_t mt = mon_tiles[m_ptr->r_idx];
			int is_uniq = (r_info[m_ptr->r_idx].flags[0] & RF0_UNIQUE) ? 1 : 0;
			Uint8 mr = 255, mg = 255, mb = 255;

			draw_ground_shadow(px_cx, foot_y, sp_w);

			/* Unique Boss golden floor halo */
			if (is_uniq)
			{
				fill_rect(px_cx - sp_w / 2 + 1, foot_y - 6, sp_w - 2, 8, 245, 195, 50, 110);
				draw_box(px_cx - sp_w / 2 + 1, foot_y - 6, sp_w - 2, 8, 255, 225, 95, 220);
			}

			/* Brief hit-flash tint when monster takes damage */
			if (mi < MAX_TRACK_MON && now < mon_hit_until[mi])
			{
				mg = 120;
				mb = 100;
			}
			else if (m_ptr->csleep)
			{
				mr = 200; mg = 210; mb = 240;
			}

			blit_dvg_tile(mt.row, mt.col, sx, sy, sp_w, sp_h, mr, mg, mb);

			if (m_ptr->invulner)
				draw_box(sx, sy, sp_w, sp_h, 90, 235, 255, 210);

			/* Tactical Monster Status Pip (top-right corner) */
			if (m_ptr->csleep || m_ptr->monfear || m_ptr->confused || m_ptr->stunned)
			{
				const char *pip = "z";
				Uint8 pr = 90, pg = 190, pb = 255;
				if (m_ptr->monfear)       { pip = "!"; pr = 255; pg = 230; pb = 70;  }
				else if (m_ptr->stunned)  { pip = "*"; pr = 255; pg = 155; pb = 60;  }
				else if (m_ptr->confused) { pip = "?"; pr = 240; pg = 110; pb = 255; }
				fill_rect(sx + sp_w - 9, sy - 2, 10, 15, 12, 16, 26, 215);
				hud_text_rgb(sx + sp_w - 8, sy - 2, pr, pg, pb, pip, 1);
			}

			if (m_ptr->maxhp > 0 && m_ptr->hp < m_ptr->maxhp)
			{
				int bw = sp_w - 4;
				int fill = (bw * m_ptr->hp) / m_ptr->maxhp;
				Uint8 hg = (m_ptr->hp * 3 < m_ptr->maxhp) ? 50 :
				           (m_ptr->hp * 2 < m_ptr->maxhp) ? 190 : 220;
				if (fill < 1 && m_ptr->hp > 0) fill = 1;
				fill_rect(sx + 2, sy + sp_h - 4, bw, 4, 20, 20, 20, 220);
				fill_rect(sx + 2, sy + sp_h - 4, fill, 4, 240, hg, 40, 255);
			}
		}
	}

	/* Multi-layer GC200 Glowing Spell / Bolt / Blast VFX */
	if (proj_fx_count > 0)
	{
		for (i = 0; i < proj_fx_count; i++)
		{
			if (proj_fx[i].gx == gx && proj_fx[i].gy == gy && now < proj_fx[i].expire)
			{
				SDL_Color c = rgb_from_attr(proj_fx[i].attr);
				char pch = proj_fx[i].ch;
				int cy0 = px_cy - sp_h / 4;

				if (pch == '-' || pch == '|' || pch == '/' || pch == '\\')
				{
					/* Directional magic bolt / arrow streak */
					fill_rect(px_cx - 7, cy0 - 10, 14, 20, c.r, c.g, c.b, 85);
					if (pch == '|')
						fill_rect(px_cx - 2, cy0 - 12, 4, 24, c.r, c.g, c.b, 235);
					else if (pch == '-')
						fill_rect(px_cx - 8, cy0 - 3, 16, 6, c.r, c.g, c.b, 235);
					else
						fill_rect(px_cx - 5, cy0 - 8, 10, 16, c.r, c.g, c.b, 225);
					fill_rect(px_cx - 2, cy0 - 4, 4, 8, 255, 255, 255, 240);
				}
				else
				{
					/* 3-layer glowing elemental energy orb / blast */
					fill_rect(px_cx - 10, cy0 - 18, 20, 36, c.r, c.g, c.b, 65);
					fill_rect(px_cx - 6,  cy0 - 12, 12, 24, c.r, c.g, c.b, 165);
					fill_rect(px_cx - 3,  cy0 - 6,   6, 12, 255, 255, 255, 240);
				}
				break;
			}
		}
	}

	/* Floating Combat Damage / Heal / Kill Numbers */
	if (float_fx_n > 0)
	{
		for (i = 0; i < float_fx_n; i++)
		{
			if (float_fx[i].gx == gx && float_fx[i].gy == gy && now < float_fx[i].expire)
			{
				int el = (int)(now - float_fx[i].start);
				int rise = (el * 26) / 680;
				int tx = px_cx - ((int)strlen(float_fx[i].text) * hud_cw) / 2;
				int ty = sy - 8 - rise;
				if (ty < MAP_Y0 + 2) ty = MAP_Y0 + 2;
				hud_text_rgb(tx + 1, ty + 2, 10, 10, 14, float_fx[i].text, 10);
				hud_text_rgb(tx, ty, float_fx[i].r, float_fx[i].g, float_fx[i].b,
				             float_fx[i].text, 10);
			}
		}
	}
}

static void render_iso_map(void)
{
	static const int iso_tw_z[ZOOM_COUNT] = { 48, 32, 24 };
	int tw = iso_tw_z[rf_zoom];
	int th = (tw * 5) / 2;
	int hw = tw / 2;
	int hh = tw / 2;
	int sp_w = (tw * 3) / 4;
	int sp_h = sp_w * 2;
	int vx = RF_W / 2;
	int vy = MAP_Y0 + MAP_H / 2 + hh;
	int smax, dmax, s, d;
	int cen_x, cen_y, has_look, look_x, look_y;
	SDL_Rect clip;

	clip.x = 0; clip.y = MAP_Y0; clip.w = RF_W; clip.h = MAP_H;
	SDL_RenderSetClipRect(ren, &clip);
	fill_rect(0, MAP_Y0, RF_W, MAP_H, iso_paper[0], iso_paper[1], iso_paper[2], 255);

	track_combat_fx();
	get_map_center(&cen_x, &cen_y, &has_look, &look_x, &look_y);
	smax = (MAP_H / 2) / hh + 5;
	dmax = (RF_W / 2) / hw + 3;

	for (s = -smax; s <= smax; s++)
	{
		for (d = -dmax; d <= dmax; d++)
		{
			int dx, dy, gx, gy, cx, cy, ox, oy;
			cave_type *c_ptr;
			pcave_type *pc_ptr;
			byte feat;
			int seen, glow, lite, bright, cut, shop_ov;
			Uint8 mr, mg, mb;

			if ((s + d) & 1) continue;
			dx = (s + d) / 2;
			dy = (s - d) / 2;
			gx = cen_x + dx;
			gy = cen_y + dy;
			if (!in_bounds2(gx, gy)) continue;

			pc_ptr = parea(gx, gy);
			feat = pc_ptr->feat;
			if (feat == FEAT_NONE) continue;

			c_ptr = area(gx, gy);
			seen = (pc_ptr->player & GRID_SEEN) ? 1 : 0;
			glow = (c_ptr->info & CAVE_GLOW) ? 1 : 0;
			lite = ((c_ptr->info & CAVE_MNLT) || (pc_ptr->player & GRID_LITE)) ? 1 : 0;
			bright = seen || glow;
			cut = iso_grid_is_cut(gx, gy, p_ptr->px, p_ptr->py);
			shop_ov = grid_shop_overlay(gx, gy);

			cx = vx + (dx - dy) * hw;
			cy = vy + (dx + dy) * hh;
			ox = cx - tw / 2;
			oy = cy + hh - th;

			draw_tile_lighting_mod(gx, gy, seen, bright, seen && lite, &mr, &mg, &mb);

			if (shop_ov >= 0)
			{
				int mask = iso_grid_is_wall(gx - 1, gy) * 1
				         | iso_grid_is_wall(gx, gy - 1) * 2
				         | iso_grid_is_wall(gx + 1, gy) * 4
				         | iso_grid_is_wall(gx, gy + 1) * 8;
				int we = mask & (1 | 4);
				int ns = mask & (2 | 8);
				int south = !(mask & 8);
				int east = !(mask & 4);
				int side = (ns && !we) ? (east ? 1 : (south ? 0 : 2))
				                       : (south ? 0 : (east ? 1 : 2));
				int high = cut ? mask : (mask
					& ~(iso_grid_is_cut(gx - 1, gy, p_ptr->px, p_ptr->py) * 1
					  | iso_grid_is_cut(gx, gy - 1, p_ptr->px, p_ptr->py) * 2
					  | iso_grid_is_cut(gx + 1, gy, p_ptr->px, p_ptr->py) * 4
					  | iso_grid_is_cut(gx, gy + 1, p_ptr->px, p_ptr->py) * 8));
				int wcell = (cut ? 544 : 480) + high;
				blit_iso_cell(wcell, ox, oy, tw, th, mr, mg, mb);
				if (!cut)
					blit_iso_cell(shop_ov + side, ox, oy, tw, th, mr, mg, mb);
			}
			else
			{
				iso_feat_t ft = iso_feat_map[feat];
				int cell = cut ? ft.cut : ft.cell;
				int mask = 0;

				if (p_ptr->depth == 0 &&
				    (feat == FEAT_PERM_EXTRA || feat == FEAT_PERM_INNER ||
				     feat == FEAT_PERM_OUTER || feat == FEAT_PERM_SOLID))
				{
					cell = cut ? 544 : 480;
				}

				if (ft.kind == ISO_KIND_WALL || ft.kind == ISO_KIND_DOOR)
				{
					mask = iso_grid_is_wall(gx - 1, gy) * 1
					     | iso_grid_is_wall(gx, gy - 1) * 2
					     | iso_grid_is_wall(gx + 1, gy) * 4
					     | iso_grid_is_wall(gx, gy + 1) * 8;
				}

				if (ft.kind == ISO_KIND_WALL)
				{
					int high = cut ? mask : (mask
						& ~(iso_grid_is_cut(gx - 1, gy, p_ptr->px, p_ptr->py) * 1
						  | iso_grid_is_cut(gx, gy - 1, p_ptr->px, p_ptr->py) * 2
						  | iso_grid_is_cut(gx + 1, gy, p_ptr->px, p_ptr->py) * 4
						  | iso_grid_is_cut(gx, gy + 1, p_ptr->px, p_ptr->py) * 8));
					if (!cut) cell += 16 * iso_variant(gx, gy, ft.vars);
					blit_iso_cell(cell + high, ox, oy, tw, th, mr, mg, mb);
				}
				else if (ft.kind == ISO_KIND_DOOR)
				{
					int we = mask & (1 | 4);
					int ns = mask & (2 | 8);
					blit_iso_cell(cell + ((ns && !we) ? 1 : 0), ox, oy, tw, th, mr, mg, mb);
				}
				else if (ft.kind == ISO_KIND_TILE)
				{
					blit_iso_cell(cell, ox, oy, tw, th, mr, mg, mb);
				}
			}

			draw_grid_entities(gx, gy, cx, cy, sp_w, sp_h, seen, 1);

			if (has_look && gx == look_x && gy == look_y)
				draw_box(cx - hw / 2, cy - hh / 2, hw, hh, 255, 230, 50, 255);
		}
	}

	if (SDL_GetTicks() < player_hit_until)
	{
		/* Subtle crimson damage flash border */
		fill_rect(0, MAP_Y0, RF_W, 5, 220, 30, 30, 145);
		fill_rect(0, MAP_Y0 + MAP_H - 5, RF_W, 5, 220, 30, 30, 145);
		fill_rect(0, MAP_Y0, 4, MAP_H, 220, 30, 30, 145);
		fill_rect(RF_W - 4, MAP_Y0, 4, MAP_H, 220, 30, 30, 145);
	}
	else if (p_ptr && p_ptr->mhp > 0 && p_ptr->chp * 100 < p_ptr->mhp * 30)
	{
		/* Low-HP (<30%) pulsing danger heartbeat border */
		Uint8 al = (Uint8)(55 + ((SDL_GetTicks() / 8) % 60));
		fill_rect(0, MAP_Y0, RF_W, 3, 210, 25, 25, al);
		fill_rect(0, MAP_Y0 + MAP_H - 3, RF_W, 3, 210, 25, 25, al);
		fill_rect(0, MAP_Y0, 3, MAP_H, 210, 25, 25, al);
		fill_rect(RF_W - 3, MAP_Y0, 3, MAP_H, 210, 25, 25, al);
	}

	SDL_RenderSetClipRect(ren, NULL);
}

static void render_gervais_map(void)
{
	static const int dvg_tw_z[ZOOM_COUNT] = { 24, 16, 12 };
	int tw = dvg_tw_z[rf_zoom];
	int th = tw * 2;
	int cols = RF_W / tw + 2;
	int rows = MAP_H / th + 2;
	int cen_x, cen_y, has_look, look_x, look_y;
	int x0, y0, gx, gy;
	SDL_Rect clip;

	clip.x = 0; clip.y = MAP_Y0; clip.w = RF_W; clip.h = MAP_H;
	SDL_RenderSetClipRect(ren, &clip);
	fill_rect(0, MAP_Y0, RF_W, MAP_H, 0, 0, 0, 255);

	track_combat_fx();
	get_map_center(&cen_x, &cen_y, &has_look, &look_x, &look_y);
	x0 = cen_x - cols / 2;
	y0 = cen_y - rows / 2;

	for (gy = y0; gy < y0 + rows; gy++)
	{
		for (gx = x0; gx < x0 + cols; gx++)
		{
			pcave_type *pc_ptr;
			cave_type *c_ptr;
			byte feat;
			int sx, sy, seen, glow, lite, bright;
			Uint8 mr, mg, mb;
			dvg_tile_t ft;

			if (!in_bounds2(gx, gy)) continue;
			pc_ptr = parea(gx, gy);
			feat = pc_ptr->feat;
			if (feat == FEAT_NONE) continue;

			c_ptr = area(gx, gy);
			seen = (pc_ptr->player & GRID_SEEN) ? 1 : 0;
			glow = (c_ptr->info & CAVE_GLOW) ? 1 : 0;
			lite = ((c_ptr->info & CAVE_MNLT) || (pc_ptr->player & GRID_LITE)) ? 1 : 0;
			bright = seen || glow;

			sx = (RF_W / 2) + (gx - cen_x) * tw - tw / 2;
			sy = MAP_Y0 + (MAP_H / 2) + (gy - cen_y) * th - th / 2;

			ft = bright ? feat_dvg_lit[feat] : feat_dvg_dark[feat];
			draw_tile_lighting_mod(gx, gy, seen, bright, seen && lite, &mr, &mg, &mb);
			if (ft.valid)
				blit_dvg_tile(ft.row, ft.col, sx, sy, tw, th, mr, mg, mb);

			if (grid_shop_overlay(gx, gy) >= 0)
				blit_dvg_tile(0x1F, 0x15, sx, sy, tw, th, mr, mg, mb);

			draw_grid_entities(gx, gy, sx + tw / 2, sy + th / 2, tw, th, seen, 0);

			if (has_look && gx == look_x && gy == look_y)
				draw_box(sx, sy, tw, th, 255, 230, 50, 255);
		}
	}

	SDL_RenderSetClipRect(ren, NULL);
}

static void render_minimap(void)
{
	int mw = 74, mh = 112;
	int mx = RF_W - mw - 4;
	int my = MAP_Y0 + 4;
	int rad_x = 18, rad_y = 26;
	int gx, gy;

	if (!rf_minimap || !p_ptr) return;

	fill_rect(mx, my, mw, mh, 8, 12, 22, 195);
	draw_box(mx, my, mw, mh, 140, 130, 90, 230);

	for (gy = p_ptr->py - rad_y; gy <= p_ptr->py + rad_y; gy++)
	{
		for (gx = p_ptr->px - rad_x; gx <= p_ptr->px + rad_x; gx++)
		{
			pcave_type *pc;
			cave_type *c;
			int px, py;
			byte feat;

			if (!in_bounds2(gx, gy)) continue;
			pc = parea(gx, gy);
			feat = pc->feat;
			if (feat == FEAT_NONE) continue;
			c = area(gx, gy);

			px = mx + 2 + (gx - (p_ptr->px - rad_x)) * 2;
			py = my + 2 + (gy - (p_ptr->py - rad_y)) * 2;
			if (px >= mx + mw - 2 || py >= my + mh - 2) continue;

			if (gx == p_ptr->px && gy == p_ptr->py)
				fill_rect(px, py, 2, 4, 80, 255, 100, 255);
			else if (c->m_idx > 0 && m_list[c->m_idx].ml)
				fill_rect(px, py, 2, 2, 255, 70, 70, 255);
			else if (feat == FEAT_LESS || feat == FEAT_MORE)
				fill_rect(px, py, 2, 2, 70, 230, 255, 255);
			else if (grid_shop_overlay(gx, gy) >= 0)
				fill_rect(px, py, 2, 2, 240, 190, 60, 255);
			else if (iso_feat_map[feat].kind == ISO_KIND_WALL)
				fill_rect(px, py, 2, 2, 150, 155, 170, 255);
			else if (c->o_idx && (o_list[c->o_idx].info & OB_SEEN))
				fill_rect(px, py, 2, 2, 240, 230, 110, 255);
			else if (pc->player & GRID_SEEN)
				fill_rect(px, py, 2, 2, 65, 75, 95, 255);
			else
				fill_rect(px, py, 2, 2, 35, 42, 55, 255);
		}
	}
}

static int is_yn_prompt(const char *s)
{
	if (!s || !s[0]) return 0;
	return (strstr(s, "[y/n") != NULL || strstr(s, "[Y/N") != NULL ||
	        strstr(s, "(y/n") != NULL || strstr(s, "(Y/N") != NULL);
}

static void render_tk_hud(void)
{
	char buf[84], row0[84];
	int hp_w, sp_w, fill, ac_tot, bx;

	extract_row0(row0, sizeof(row0));

	/* ---- Top ZAngbandTK Bar (y = 0..55) ---- */
	fill_rect(0, 0, RF_W, HUD_TOP_H, 16, 20, 32, 255);
	fill_rect(0, HUD_TOP_H - 2, RF_W, 2, 145, 130, 85, 255);

	ac_tot = p_ptr->dis_ac + p_ptr->dis_to_a;
	if (p_ptr->depth == 0)
		sprintf(buf, "%-10.10s L%-2d Town  AC:%-3d $%-6ld",
		        player_name[0] ? player_name : "Hero",
		        (int)p_ptr->lev, ac_tot, (long)p_ptr->au);
	else
		sprintf(buf, "%-10.10s L%-2d %4d' AC:%-3d $%-6ld",
		        player_name[0] ? player_name : "Hero",
		        (int)p_ptr->lev, (int)p_ptr->depth * 50, ac_tot, (long)p_ptr->au);
	hud_text_rgb(4, 2, 240, 230, 190, buf, 39);

	/* Graphical HP & SP Bars */
	hp_w = (p_ptr->msp > 0) ? 152 : 312;
	fill_rect(4, 20, hp_w, 16, 45, 16, 16, 255);
	if (p_ptr->mhp > 0)
	{
		int pct = (p_ptr->chp * 100) / p_ptr->mhp;
		Uint8 hr = (pct < 35) ? 220 : ((pct < 70) ? 210 : 40);
		Uint8 hg = (pct < 35) ? 40  : ((pct < 70) ? 165 : 170);
		fill = (hp_w * p_ptr->chp) / p_ptr->mhp;
		if (fill < 0) fill = 0;
		if (fill > hp_w) fill = hp_w;
		fill_rect(4, 20, fill, 16, hr, hg, 40, 255);
	}
	draw_box(4, 20, hp_w, 16, 110, 115, 130, 255);
	sprintf(buf, "HP %d/%d", (int)p_ptr->chp, (int)p_ptr->mhp);
	hud_text_rgb(10, 20, 255, 255, 255, buf, 18);

	if (p_ptr->msp > 0)
	{
		sp_w = 152;
		fill_rect(164, 20, sp_w, 16, 16, 24, 60, 255);
		fill = (sp_w * p_ptr->csp) / p_ptr->msp;
		if (fill < 0) fill = 0;
		if (fill > sp_w) fill = sp_w;
		fill_rect(164, 20, fill, 16, 45, 110, 220, 255);
		draw_box(164, 20, sp_w, 16, 110, 115, 130, 255);
		sprintf(buf, "SP %d/%d", (int)p_ptr->csp, (int)p_ptr->msp);
		hud_text_rgb(170, 20, 255, 255, 255, buf, 18);
	}

	/* Row 2: Target Monster Health Bar OR Steady Status/Hint + Smart [A:] Pill */
	if (character_dungeon && p_ptr->health_who > 0 && m_list[p_ptr->health_who].ml &&
	    m_list[p_ptr->health_who].maxhp > 0)
	{
		monster_type *tm = &m_list[p_ptr->health_who];
		const char *mname = r_name + r_info[tm->r_idx].name;
		int bw = 120;
		int mfill = (bw * tm->hp) / tm->maxhp;
		if (mfill < 0) mfill = 0;
		if (mfill > bw) mfill = bw;

		hud_text_rgb(4, 38, 255, 180, 120, mname, 22);
		fill_rect(RF_W - bw - 6, 40, bw, 12, 55, 16, 16, 255);
		fill_rect(RF_W - bw - 6, 40, mfill, 12, 220, 50, 50, 255);
		draw_box(RF_W - bw - 6, 40, bw, 12, 180, 110, 90, 255);
	}
	else
	{
		char pill[28];
		int pw = 0, px0 = RF_W - 4;
		Uint8 pr = 32, pg = 52, pb = 86;
		Uint8 br = 165, bg = 155, bb = 95;

		bx = 4;
		if (auto_mode == AUTO_EXPLORE) { hud_text_rgb(bx, 38, 110, 245, 195, "[EXPLORE]", 9); bx += 76; }
		else if (auto_mode == AUTO_TRAVEL) { hud_text_rgb(bx, 38, 130, 220, 255, "[TRAVEL]", 8); bx += 68; }
		else if (mod_l_held) { hud_text_rgb(bx, 38, 120, 230, 255, "[DIAG]", 6); bx += 52; }
		else if (mod_r_held) { hud_text_rgb(bx, 38, 255, 220, 90, "[RUN/R+A:Exp]", 13); bx += 108; }

		if (p_ptr->food < PY_FOOD_WEAK)      { hud_text_rgb(bx, 38, 255, 80, 80, "WEAK", 4); bx += 36; }
		else if (p_ptr->food < PY_FOOD_ALERT){ hud_text_rgb(bx, 38, 240, 200, 70, "Hngr", 4); bx += 36; }
		if (p_ptr->equipment[EQUIP_LITE].k_idx &&
		    p_ptr->equipment[EQUIP_LITE].tval == TV_LITE &&
		    p_ptr->equipment[EQUIP_LITE].pval > 0 &&
		    p_ptr->equipment[EQUIP_LITE].pval < 500)
			{ hud_text_rgb(bx, 38, 255, 165, 55, "Lite!", 5); bx += 44; }
		if (p_ptr->tim.blind)    { hud_text_rgb(bx, 38, 255, 160, 60, "Blnd", 4); bx += 36; }
		if (p_ptr->tim.confused) { hud_text_rgb(bx, 38, 255, 160, 60, "Conf", 4); bx += 36; }
		if (p_ptr->tim.poisoned) { hud_text_rgb(bx, 38, 80, 240, 80, "Pois", 4); bx += 36; }
		if (p_ptr->tim.cut)      { hud_text_rgb(bx, 38, 255, 70, 70, "Cut", 3); bx += 28; }
		if (p_ptr->tim.stun)     { hud_text_rgb(bx, 38, 255, 180, 60, "Stun", 4); bx += 36; }
		if (p_ptr->new_spells)   { hud_text_rgb(bx, 38, 110, 200, 255, "Study", 5); bx += 44; }

		/* Steady Smart Context [A: ...] pill (never blips during turn transitions!) */
		pill[0] = '\0';
		if (is_yn_prompt(row0))
		{
			strcpy(pill, "A:Yes B:No");
			pr = 26; pg = 72; pb = 42;
			br = 120; bg = 225; bb = 135;
		}
		else if (strstr(row0, "-more-"))
		{
			strcpy(pill, "A:More");
			pr = 74; pg = 58; pb = 22;
			br = 230; bg = 195; bb = 95;
		}
		else if (character_dungeon)
		{
			smart_act_t sa;
			get_smart_action(&sa);
			sprintf(pill, "A:%.14s", sa.label);
		}
		else
		{
			strcpy(pill, "A:Continue");
			pr = 74; pg = 58; pb = 22;
			br = 230; bg = 195; bb = 95;
		}

		if (pill[0])
		{
			pw = (int)strlen(pill) * hud_cw + 6;
			px0 = RF_W - pw - 4;
			if (px0 > bx + 2)
			{
				fill_rect(px0, 38, pw, 15, pr, pg, pb, 255);
				draw_box(px0, 38, pw, 15, br, bg, bb, 255);
				hud_text_rgb(px0 + 3, 38, 255, 245, 185, pill, 17);
			}
		}

		/* Steady compact left-side controls hint (clipped so it never overlaps pill) */
		if (bx == 4)
		{
			int max_ch = (px0 - 8) / hud_cw;
			if (max_ch >= 12)
				hud_text_rgb(4, 38, 150, 170, 195, "Y:Inv X:Look L:Dg R:Rn", max_ch);
			else if (max_ch >= 5)
				hud_text_rgb(4, 38, 150, 170, 195, "Y:Inv", max_ch);
		}
	}

	/* ---- Bottom Message & Live Prompt Bar (y = 426..479) ---- */
	fill_rect(0, RF_H - HUD_BOT_H, RF_W, HUD_BOT_H, 14, 18, 28, 255);
	fill_rect(0, RF_H - HUD_BOT_H, RF_W, 2, 145, 130, 85, 255);

	if (row0[0])
	{
		hud_text_rgb(4, RF_H - HUD_BOT_H + 4, 255, 245, 160, row0, 39);
		if (strlen(row0) > 39)
			hud_text_rgb(4, RF_H - HUD_BOT_H + 20, 255, 245, 160, row0 + 39, 39);
		else
		{
			cptr m0 = message_str(0);
			if (m0 && m0[0] && strcmp(m0, row0) != 0)
				hud_text_rgb(4, RF_H - HUD_BOT_H + 20, 185, 195, 215, m0, 39);
		}
		{
			cptr m1 = message_str(1);
			if (m1 && m1[0])
				hud_text_rgb(4, RF_H - HUD_BOT_H + 36, 130, 145, 170, m1, 39);
		}
	}
	else
	{
		cptr m0 = message_str(0);
		cptr m1 = message_str(1);
		cptr m2 = message_str(2);
		if (m0 && m0[0]) hud_text_rgb(4, RF_H - HUD_BOT_H + 4,  230, 235, 245, m0, 39);
		if (m1 && m1[0]) hud_text_rgb(4, RF_H - HUD_BOT_H + 20, 175, 185, 205, m1, 39);
		if (m2 && m2[0]) hud_text_rgb(4, RF_H - HUD_BOT_H + 36, 125, 138, 160, m2, 39);
	}
}

/* ------------------------------------------------------------------ */
/* Native Graphical Overlays (Inventory, Item Actions, Char Sheet)    */
/* ------------------------------------------------------------------ */

static void draw_graphical_inventory(void)
{
	int left = 6, top = 12, pw = RF_W - 12, ph = RF_H - 24;
	int row_h = 28;
	int list_y = top + 52;
	int ftr_h = 26;
	int max_vis = (ph - 52 - ftr_h) / row_h;
	int start = 0, i;
	char hdr[48];
	int w_cap;

	if (max_vis < 1) max_vis = 1;
	if (ui_inv_sel >= max_vis) start = ui_inv_sel - max_vis + 1;

	/* Semi-transparent dim over isometric dungeon */
	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 130);
	fill_rect(left, top, pw, ph, 14, 18, 30, 244);
	draw_box(left, top, pw, ph, 180, 160, 100, 255);

	/* Tab headers */
	fill_rect(left + 6, top + 6, 118, 22,
	          ui_inv_tab == 0 ? 55 : 26, ui_inv_tab == 0 ? 95 : 32, ui_inv_tab == 0 ? 175 : 48, 255);
	hud_text_rgb(left + 12, top + 9, 255, 255, 255, "Backpack", 10);

	fill_rect(left + 128, top + 6, 118, 22,
	          ui_inv_tab == 1 ? 55 : 26, ui_inv_tab == 1 ? 95 : 32, ui_inv_tab == 1 ? 175 : 48, 255);
	hud_text_rgb(left + 134, top + 9, 255, 255, 255, "Equipment", 10);

	/* Carried weight readout */
	w_cap = (adj_str_wgt[p_ptr->stat[A_STR].ind] * 100) / 2;
	sprintf(hdr, "Weight: %d.%d / %d.%d lb (%d items)",
	        p_ptr->total_weight / 10, p_ptr->total_weight % 10,
	        w_cap / 10, w_cap % 10, ui_inv_n);
	hud_text_rgb(left + 8, top + 32, 185, 195, 215, hdr, 36);
	fill_rect(left + 2, top + 50, pw - 4, 2, 100, 110, 135, 255);

	if (ui_inv_n == 0)
	{
		hud_text_rgb(left + 64, top + ph / 2 - 8, 170, 175, 190,
		             ui_inv_tab == 0 ? "(Backpack is empty)" : "(Nothing equipped)", 24);
	}
	else
	{
		for (i = 0; i < max_vis && (start + i) < ui_inv_n; i++)
		{
			int idx = start + i;
			ui_inv_item_t *it = &ui_inv_list[idx];
			int ry = list_y + i * row_h + 2;
			dvg_tile_t dt = get_obj_tile(it->o_ptr);
			SDL_Color col = rgb_from_attr(it->attr);
			char wbuf[12];
			int total_w = (int)it->o_ptr->weight * (int)it->o_ptr->number;

			if (idx == ui_inv_sel)
				fill_rect(left + 6, ry, pw - 12, row_h - 2, 52, 88, 160, 255);
			else
				fill_rect(left + 6, ry, pw - 12, row_h - 2, 24, 30, 44, 230);

			/* Actual Gervais 32x32 sprite (12x24 = 1:1 square on 320x480!) */
			if (dvg_loaded)
				blit_dvg_tile(dt.row, dt.col, left + 10, ry + 1, 12, 24, 255, 255, 255);

			if (ui_inv_tab == 1 && it->equip_slot >= 0)
			{
				char line[80];
				sprintf(line, "%s", it->desc);
				hud_text_rgb(left + 26, ry + 5, col.r, col.g, col.b, line, 27);
			}
			else
			{
				hud_text_rgb(left + 26, ry + 5, col.r, col.g, col.b, it->desc, 27);
			}

			sprintf(wbuf, "%d.%d", total_w / 10, total_w % 10);
			hud_text_rgb(left + pw - 8 - (int)strlen(wbuf) * hud_cw, ry + 5,
			             170, 180, 200, wbuf, 6);
		}
	}

	fill_rect(left + 2, top + ph - ftr_h, pw - 4, 2, 100, 110, 135, 255);
	hud_text_rgb(left + 8, top + ph - ftr_h + 5, 150, 235, 150,
	             "A:Use  X:Info  L/R:Tab  B:Close", 36);
}

static void draw_graphical_item_actions(void)
{
	ui_inv_item_t *it;
	dvg_tile_t dt;
	SDL_Color col;
	int pw = 256, ph, left, top, i;

	if (ui_inv_sel < 0 || ui_inv_sel >= ui_inv_n) return;
	it = &ui_inv_list[ui_inv_sel];
	dt = get_obj_tile(it->o_ptr);
	col = rgb_from_attr(it->attr);

	ph = 86 + ui_iact_n * 26 + 24;
	if (ph > RF_H - 32) ph = RF_H - 32;
	left = (RF_W - pw) / 2;
	top = (RF_H - ph) / 2;

	fill_rect(left, top, pw, ph, 12, 16, 28, 252);
	draw_box(left, top, pw, ph, 215, 190, 110, 255);

	/* Big Gervais 32x32 portrait (24x48 = crisp 1:1 square) */
	fill_rect(left + 10, top + 10, 28, 52, 24, 30, 46, 255);
	draw_box(left + 10, top + 10, 28, 52, 110, 120, 145, 255);
	if (dvg_loaded)
		blit_dvg_tile(dt.row, dt.col, left + 12, top + 12, 24, 48, 255, 255, 255);

	hud_text_rgb(left + 44, top + 12, col.r, col.g, col.b, it->desc, 25);
	if (strlen(it->desc) > 25)
		hud_text_rgb(left + 44, top + 28, col.r, col.g, col.b, it->desc + 25, 25);
	{
		char meta[40];
		int tw = (int)it->o_ptr->weight * (int)it->o_ptr->number;
		if (it->equip_slot >= 0)
			sprintf(meta, "%s  %d.%dlb", mention_use(it->equip_slot), tw / 10, tw % 10);
		else
			sprintf(meta, "Slot %c)  Wt:%d.%dlb", it->slot_ch, tw / 10, tw % 10);
		hud_text_rgb(left + 44, top + 46, 170, 180, 200, meta, 25);
	}

	fill_rect(left + 4, top + 70, pw - 8, 2, 100, 110, 135, 255);

	for (i = 0; i < ui_iact_n; i++)
	{
		int ry = top + 78 + i * 26;
		if (i == ui_iact_sel)
			fill_rect(left + 10, ry, pw - 20, 22, 60, 105, 190, 255);
		else
			fill_rect(left + 10, ry, pw - 20, 22, 26, 34, 52, 255);
		hud_text_rgb(left + 20, ry + 3, 255, 255, 255, ui_iacts[i].label, 26);
	}

	hud_text_rgb(left + 14, top + ph - 20, 150, 235, 150, "A:Confirm   B:Back", 28);
}

static void draw_graphical_item_info(void)
{
	ui_inv_item_t *it;
	object_type *o;
	dvg_tile_t dt;
	SDL_Color col;
	int left = 12, top = 40, pw = RF_W - 24, ph = RF_H - 80;
	int y;
	char buf[80];

	if (ui_inv_sel < 0 || ui_inv_sel >= ui_inv_n) return;
	it = &ui_inv_list[ui_inv_sel];
	o = it->o_ptr;
	dt = get_obj_tile(o);
	col = rgb_from_attr(it->attr);

	fill_rect(left, top, pw, ph, 12, 16, 28, 252);
	draw_box(left, top, pw, ph, 215, 190, 110, 255);

	fill_rect(left + 12, top + 12, 36, 68, 24, 30, 46, 255);
	draw_box(left + 12, top + 12, 36, 68, 130, 140, 165, 255);
	if (dvg_loaded)
		blit_dvg_tile(dt.row, dt.col, left + 14, top + 14, 32, 64, 255, 255, 255);

	hud_text_rgb(left + 56, top + 14, col.r, col.g, col.b, it->desc, 28);
	if (strlen(it->desc) > 28)
		hud_text_rgb(left + 56, top + 32, col.r, col.g, col.b, it->desc + 28, 28);

	sprintf(buf, "Qty: %d   Wt: %d.%d lb", (int)o->number,
	        (o->weight * o->number) / 10, (o->weight * o->number) % 10);
	hud_text_rgb(left + 56, top + 56, 185, 195, 215, buf, 28);

	fill_rect(left + 4, top + 88, pw - 8, 2, 100, 110, 135, 255);
	y = top + 98;

	if (o->dd && o->ds)
	{
		sprintf(buf, "Damage Dice: %dd%d", (int)o->dd, (int)o->ds);
		hud_text_rgb(left + 14, y, 250, 220, 140, buf, 33); y += 20;
	}
	if (o->ac || (object_known_p(o) && o->to_a))
	{
		if (object_known_p(o))
			sprintf(buf, "Armor Class: %d (%+d)", (int)o->ac, (int)o->to_a);
		else
			sprintf(buf, "Armor Class: %d", (int)o->ac);
		hud_text_rgb(left + 14, y, 160, 225, 255, buf, 33); y += 20;
	}
	if (object_known_p(o) && (o->to_h || o->to_d))
	{
		sprintf(buf, "Combat Bonus: (%+d, %+d)", (int)o->to_h, (int)o->to_d);
		hud_text_rgb(left + 14, y, 160, 240, 160, buf, 33); y += 20;
	}
	if (object_known_p(o) && o->pval)
	{
		sprintf(buf, "Charges / Pval: %d", (int)o->pval);
		hud_text_rgb(left + 14, y, 210, 200, 250, buf, 33); y += 20;
	}
	if (o->discount)
	{
		sprintf(buf, "Discount: %d%% off", (int)o->discount);
		hud_text_rgb(left + 14, y, 230, 210, 120, buf, 33); y += 20;
	}
	if (it->equip_slot >= 0)
	{
		sprintf(buf, "Slot: %s", mention_use(it->equip_slot));
		hud_text_rgb(left + 14, y, 190, 200, 220, buf, 33); y += 20;
	}
	if (y == top + 98)
	{
		hud_text_rgb(left + 14, y, 175, 185, 205, "Use Identify for full powers.", 33);
	}

	hud_text_rgb(left + 14, top + ph - 24, 150, 235, 150, "Press A / B to return", 32);
}

static const char *skill_rating_str(int val, int div, Uint8 *r, Uint8 *g, Uint8 *b)
{
	int v = (div > 0) ? (val / div) : val;
	if (v < 0)       { *r = 240; *g = 90;  *b = 90;  return "Very Bad"; }
	if (v < 2)       { *r = 245; *g = 135; *b = 90;  return "Bad"; }
	if (v < 4)       { *r = 235; *g = 195; *b = 100; return "Poor"; }
	if (v < 6)       { *r = 225; *g = 225; *b = 140; return "Fair"; }
	if (v < 9)       { *r = 165; *g = 235; *b = 155; return "Good"; }
	if (v < 12)      { *r = 120; *g = 240; *b = 185; return "Very Good"; }
	if (v < 16)      { *r = 110; *g = 225; *b = 255; return "Superb"; }
	if (v < 22)      { *r = 185; *g = 165; *b = 255; return "Heroic"; }
	*r = 255; *g = 220; *b = 95;
	return "Amber";
}

#include "main-sdl-tk.h"

static void draw_graphical_charsheet(void)
{
	static const char *snames[6] = { "STR", "INT", "WIS", "DEX", "CON", "CHR" };
	static const char *tab_names[3] = { "Overview", "Eq/Flags", "Mutations" };
	int left = 6, top = 10, pw = RF_W - 12, ph = RF_H - 20;
	int i, y;
	char buf[80], sv[16];
	const char *rname, *cname;

	if (!p_ptr) return;
	update_player_sprite();

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 145);
	fill_rect(left, top, pw, ph, 14, 18, 30, 250);
	draw_box(left, top, pw, ph, 185, 165, 105, 255);

	/* Three Tabs: Overview | Eq/Flags | Mutations */
	for (i = 0; i < 3; i++)
	{
		int tx = left + 6 + i * 99;
		int act = (ui_char_tab == i);
		fill_rect(tx, top + 6, 95, 22, act ? 55 : 26, act ? 95 : 32, act ? 175 : 48, 255);
		hud_text_rgb(tx + 12, top + 9, 255, 255, 255, tab_names[i], 10);
	}

	fill_rect(left + 4, top + 32, pw - 8, 2, 100, 110, 135, 255);

	if (ui_char_tab == 0)
	{
		/* ---- TAB 0: OVERVIEW & COMBAT ---- */
		long next_xp = 0;
		object_type *wpn = &p_ptr->equipment[EQUIP_WIELD];
		char buffs[80];
		int mut_ct = tk_count_mutations_only();

		fill_rect(left + 10, top + 40, 36, 68, 24, 30, 46, 255);
		draw_box(left + 10, top + 40, 36, 68, 135, 145, 170, 255);
		if (dvg_loaded)
			blit_dvg_tile(player_dvg_tile.row, player_dvg_tile.col,
			              left + 12, top + 42, 32, 64, 255, 255, 255);

		rname = (p_ptr->rp.prace < MAX_RACES) ? race_info[p_ptr->rp.prace].title : "Human";
		cname = (p_ptr->rp.pclass < MAX_CLASS) ? class_info[p_ptr->rp.pclass].title : "Warrior";
		hud_text_rgb(left + 54, top + 40, 250, 230, 140,
		             player_name[0] ? player_name : "Hero", 28);
		sprintf(buf, "%s %s", rname, cname);
		hud_text_rgb(left + 54, top + 58, 190, 215, 250, buf, 28);
		if (p_ptr->rp.pclass == CLASS_CHAOS_WARRIOR || (p_ptr->muta2 & MUT2_CHAOS_GIFT))
		{
			const char *pname = (p_ptr->chaos_patron >= 0 && p_ptr->chaos_patron < MAX_PATRON)
			                    ? chaos_patrons[p_ptr->chaos_patron] : "Chaos";
			sprintf(buf, "Patron: %s  (Mut:%d)", pname, mut_ct);
			hud_text_rgb(left + 54, top + 76, 250, 185, 115, buf, 29);
		}
		else if (p_ptr->spell.r[0].realm >= 1 && p_ptr->spell.r[0].realm <= 7)
		{
			sprintf(buf, "%s%s%s",
			        realm_names[p_ptr->spell.r[0].realm],
			        (p_ptr->spell.r[1].realm >= 1 && p_ptr->spell.r[1].realm <= 7) ? " / " : "",
			        (p_ptr->spell.r[1].realm >= 1 && p_ptr->spell.r[1].realm <= 7) ? realm_names[p_ptr->spell.r[1].realm] : "");
			hud_text_rgb(left + 54, top + 76, 185, 165, 245, buf, 28);
		}
		else if (mut_ct > 0)
		{
			sprintf(buf, "Mutations: %d (see Tab 3)", mut_ct);
			hud_text_rgb(left + 54, top + 76, 225, 165, 250, buf, 28);
		}
		sprintf(buf, "Lv %-2d  Depth: %d'  Turn:%ld",
		        (int)p_ptr->lev, (int)p_ptr->depth * 50, (long)turn);
		hud_text_rgb(left + 54, top + 94, 215, 220, 235, buf, 29);

		fill_rect(left + 4, top + 114, pw - 8, 2, 100, 110, 135, 255);

		/* Stats (2 columns x 3 rows, yellow when drained!) */
		y = top + 122;
		for (i = 0; i < 6; i++)
		{
			int col_x = left + 12 + (i / 3) * 144;
			int row_y = y + (i % 3) * 20;
			int drained = (p_ptr->stat[i].cur < p_ptr->stat[i].max);
			fmt_stat_val(p_ptr->stat[i].use, sv);
			sprintf(buf, "%s:%s", snames[i], sv);
			hud_text_rgb(col_x, row_y, drained ? 245 : 140, drained ? 210 : 230, drained ? 85 : 255, buf, 14);
		}

		y += 66;
		fill_rect(left + 4, y - 4, pw - 8, 2, 100, 110, 135, 255);

		sprintf(buf, "HP: %d/%d     SP: %d/%d",
		        (int)p_ptr->chp, (int)p_ptr->mhp, (int)p_ptr->csp, (int)p_ptr->msp);
		hud_text_rgb(left + 12, y + 4, 255, 245, 220, buf, 35);

		if (p_ptr->lev < PY_MAX_LEVEL)
			next_xp = ((long)player_exp[p_ptr->lev - 1] * (long)p_ptr->expfact) / 100L;
		sprintf(buf, "XP: %-8ld  Next: %ld", (long)p_ptr->exp, next_xp);
		hud_text_rgb(left + 12, y + 24, 240, 225, 130, buf, 35);

		sprintf(buf, "Gold: %-8ld AC: %d  Spd: %+d",
		        (long)p_ptr->au, (int)(p_ptr->dis_ac + p_ptr->dis_to_a), (int)(p_ptr->pspeed - 110));
		hud_text_rgb(left + 12, y + 44, 170, 235, 175, buf, 35);

		sprintf(buf, "Melee: (%+d,%+d)  %d blows/rd",
		        (int)p_ptr->dis_to_h, (int)p_ptr->dis_to_d, (int)p_ptr->num_blow);
		hud_text_rgb(left + 12, y + 64, 225, 230, 245, buf, 35);

		if (wpn->k_idx)
		{
			char wn[64];
			object_desc(wn, wpn, FALSE, 1, sizeof(wn));
			sprintf(buf, "Wpn: %.30s", wn);
		}
		else
		{
			strcpy(buf, "Wpn: Bare hands");
		}
		hud_text_rgb(left + 12, y + 84, 245, 210, 145, buf, 35);

		sprintf(buf, "Shots: %d/rd   Wt: %d.%d lb",
		        (int)p_ptr->num_fire, p_ptr->total_weight / 10, p_ptr->total_weight % 10);
		hud_text_rgb(left + 12, y + 104, 185, 195, 215, buf, 35);

		sprintf(buf, "Light: %d'   Infra: %d'   MaxLv: %d",
		        (int)p_ptr->cur_lite * 10, (int)p_ptr->see_infra * 10, (int)p_ptr->max_lev);
		hud_text_rgb(left + 12, y + 124, 170, 200, 230, buf, 35);

		/* Active Timed Buffs / Conditions */
		y += 150;
		fill_rect(left + 4, y - 4, pw - 8, 2, 90, 100, 125, 255);
		buffs[0] = '\0';
		if (p_ptr->tim.fast)        strcat(buffs, "Haste ");
		if (p_ptr->tim.hero)        strcat(buffs, "Hero ");
		if (p_ptr->tim.shero)       strcat(buffs, "Berserk ");
		if (p_ptr->tim.blessed)     strcat(buffs, "Bless ");
		if (p_ptr->tim.shield)      strcat(buffs, "Shield ");
		if (p_ptr->tim.protevil)    strcat(buffs, "ProtEvl ");
		if (p_ptr->tim.invis)       strcat(buffs, "SeeInv ");
		if (p_ptr->tim.invuln)      strcat(buffs, "Invuln ");
		if (p_ptr->tim.oppose_fire) strcat(buffs, "OpFire ");
		if (p_ptr->tim.oppose_cold) strcat(buffs, "OpCold ");
		if (p_ptr->tim.oppose_acid) strcat(buffs, "OpAcid ");
		if (p_ptr->tim.oppose_elec) strcat(buffs, "OpElec ");
		if (p_ptr->tim.poisoned)    strcat(buffs, "POIS! ");
		if (p_ptr->tim.blind)       strcat(buffs, "BLIND! ");
		if (p_ptr->tim.confused)    strcat(buffs, "CONF! ");
		hud_text_rgb(left + 12, y + 4, 240, 215, 130, "Active Effects:", 34);
		hud_text_rgb(left + 12, y + 24, buffs[0] ? 135 : 145, buffs[0] ? 240 : 155, buffs[0] ? 185 : 175,
		             buffs[0] ? buffs : "None active", 35);
	}
	else if (ui_char_tab == 1)
	{
		/* ---- TAB 1: ZANGBANDTK EQUIPMENT-BY-SLOT RESISTANCE MATRIX + SKILLS ---- */
		draw_tk_equip_matrix(left, top + 38, pw);

		y = top + 354;
		fill_rect(left + 4, y - 4, pw - 8, 2, 100, 110, 135, 255);
		{
			struct { const char *n; int val; int div; } sk[6];
			sk[0].n = "Fight"; sk[0].val = p_ptr->skills[SKILL_THN]; sk[0].div = 12;
			sk[1].n = "Bows "; sk[1].val = p_ptr->skills[SKILL_THB]; sk[1].div = 12;
			sk[2].n = "Save "; sk[2].val = p_ptr->skills[SKILL_SAV]; sk[2].div = 10;
			sk[3].n = "Stlth"; sk[3].val = p_ptr->skills[SKILL_STL]; sk[3].div = 1;
			sk[4].n = "Disrm"; sk[4].val = p_ptr->skills[SKILL_DIS]; sk[4].div = 8;
			sk[5].n = "Devic"; sk[5].val = p_ptr->skills[SKILL_DEV]; sk[5].div = 6;
			for (i = 0; i < 6; i++)
			{
				Uint8 sr, sg, sb;
				const char *rat = skill_rating_str(sk[i].val, sk[i].div, &sr, &sg, &sb);
				int sx = left + 8 + (i / 3) * 150;
				int sy = y + 4 + (i % 3) * 20;
				sprintf(buf, "%s:%-9.9s", sk[i].n, rat);
				hud_text_rgb(sx, sy, sr, sg, sb, buf, 16);
			}
		}
	}
	else
	{
		/* ---- TAB 2: MUTATIONS & RACIAL POWERS (MECHANICAL DETAIL) ---- */
		draw_tk_charsheet_mutations(left, top, pw, ph);
	}

	fill_rect(left + 4, top + ph - 26, pw - 8, 2, 100, 110, 135, 255);
	hud_text_rgb(left + 10, top + ph - 21, 150, 235, 150,
	             ui_char_tab == 2 ? "L/R:Tab U/D:Sel A:Use Y:Wheel B:Back"
	                              : "L/R:Tab  X:ASCII(C)  A/B:Close", 36);
}

static void draw_graphical_obj_card(const object_type *o, const char *desc,
                                    byte attr, int equip_slot, long price, const char *ftr)
{
	dvg_tile_t dt;
	SDL_Color col;
	int left = 12, top = 40, pw = RF_W - 24, ph = RF_H - 80;
	int y;
	char buf[80];

	if (!o) return;
	dt = get_obj_tile(o);
	col = rgb_from_attr(attr);

	fill_rect(left, top, pw, ph, 12, 16, 28, 252);
	draw_box(left, top, pw, ph, 215, 190, 110, 255);

	fill_rect(left + 12, top + 12, 36, 68, 24, 30, 46, 255);
	draw_box(left + 12, top + 12, 36, 68, 130, 140, 165, 255);
	if (dvg_loaded)
		blit_dvg_tile(dt.row, dt.col, left + 14, top + 14, 32, 64, 255, 255, 255);

	hud_text_rgb(left + 56, top + 14, col.r, col.g, col.b, desc, 28);
	if (strlen(desc) > 28)
		hud_text_rgb(left + 56, top + 32, col.r, col.g, col.b, desc + 28, 28);

	sprintf(buf, "Qty: %d   Wt: %d.%d lb", (int)o->number,
	        (o->weight * o->number) / 10, (o->weight * o->number) % 10);
	hud_text_rgb(left + 56, top + 56, 185, 195, 215, buf, 28);

	fill_rect(left + 4, top + 88, pw - 8, 2, 100, 110, 135, 255);
	y = top + 98;

	if (price > 0)
	{
		sprintf(buf, "Price: %ld gold", price);
		hud_text_rgb(left + 14, y, 245, 220, 95, buf, 33); y += 20;
	}
	if (o->dd && o->ds)
	{
		sprintf(buf, "Damage Dice: %dd%d", (int)o->dd, (int)o->ds);
		hud_text_rgb(left + 14, y, 250, 220, 140, buf, 33); y += 20;
	}
	if (o->ac || (object_known_p(o) && o->to_a))
	{
		if (object_known_p(o))
			sprintf(buf, "Armor Class: %d (%+d)", (int)o->ac, (int)o->to_a);
		else
			sprintf(buf, "Armor Class: %d", (int)o->ac);
		hud_text_rgb(left + 14, y, 160, 225, 255, buf, 33); y += 20;
	}
	if (object_known_p(o) && (o->to_h || o->to_d))
	{
		sprintf(buf, "Combat Bonus: (%+d, %+d)", (int)o->to_h, (int)o->to_d);
		hud_text_rgb(left + 14, y, 160, 240, 160, buf, 33); y += 20;
	}
	if (object_known_p(o) && o->pval)
	{
		sprintf(buf, "Charges / Pval: %d", (int)o->pval);
		hud_text_rgb(left + 14, y, 210, 200, 250, buf, 33); y += 20;
	}
	if (o->discount)
	{
		sprintf(buf, "Discount: %d%% off", (int)o->discount);
		hud_text_rgb(left + 14, y, 230, 210, 120, buf, 33); y += 20;
	}
	if (equip_slot >= 0)
	{
		sprintf(buf, "Slot: %s", mention_use(equip_slot));
		hud_text_rgb(left + 14, y, 190, 200, 220, buf, 33); y += 20;
	}
	if (y == top + 98)
		hud_text_rgb(left + 14, y, 175, 185, 205, "Use Identify for full powers.", 33);

	hud_text_rgb(left + 14, top + ph - 24, 150, 235, 150, ftr, 32);
}

static void draw_graphical_spellbook(void)
{
	int left = 6, top = 12, pw = RF_W - 12, ph = RF_H - 24;
	int row_h = 34;
	int list_y = top + 54;
	int ftr_h = 28;
	int max_vis = (ph - 54 - ftr_h) / row_h;
	int start = 0, i;
	char hdr[48], sub[48];

	if (max_vis < 1) max_vis = 1;
	if (ui_spell_sel >= max_vis) start = ui_spell_sel - max_vis + 1;

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 140);
	fill_rect(left, top, pw, ph, 14, 16, 32, 246);
	draw_box(left, top, pw, ph, 150, 130, 220, 255);

	/* Cast / Study / Powers Tabs */
	fill_rect(left + 5, top + 6, 76, 22,
	          ui_spell_tab == 0 ? 75 : 26, ui_spell_tab == 0 ? 55 : 28, ui_spell_tab == 0 ? 175 : 52, 255);
	hud_text_rgb(left + 12, top + 9, 255, 255, 255, "Cast(m)", 8);

	sprintf(hdr, "Study(%d)", (int)(p_ptr ? p_ptr->new_spells : 0));
	fill_rect(left + 84, top + 6, 76, 22,
	          ui_spell_tab == 1 ? 75 : 26, ui_spell_tab == 1 ? 55 : 28, ui_spell_tab == 1 ? 175 : 52, 255);
	hud_text_rgb(left + 89, top + 9, 255, 255, 255, hdr, 9);

	fill_rect(left + 163, top + 6, 76, 22,
	          ui_spell_tab == 2 ? 75 : 26, ui_spell_tab == 2 ? 55 : 28, ui_spell_tab == 2 ? 175 : 52, 255);
	hud_text_rgb(left + 168, top + 9, 255, 255, 255, "Pwr(U)", 8);

	sprintf(hdr, "SP:%d", (int)p_ptr->csp);
	hud_text_rgb(left + 244, top + 9, 110, 200, 255, hdr, 8);

	if (ui_spell_tab == 2)
	{
		rebuild_ui_powers();
		if (ui_spell_sel >= ui_power_n) ui_spell_sel = (ui_power_n > 0) ? (ui_power_n - 1) : 0;
		if (ui_spell_sel >= max_vis) start = ui_spell_sel - max_vis + 1;
		sprintf(sub, "Racial & Mutation Powers (%d)  HP:%d", ui_power_n, (int)p_ptr->chp);
		hud_text_rgb(left + 8, top + 32, 240, 210, 140, sub, 36);
		fill_rect(left + 2, top + 50, pw - 4, 2, 100, 95, 150, 255);
		if (ui_power_n == 0)
		{
			hud_text_rgb(left + 16, list_y + 24, 175, 180, 205, "No racial or active mutation powers.", 34);
		}
		else
		{
			for (i = 0; i < max_vis && (start + i) < ui_power_n; i++)
			{
				int idx = start + i;
				ui_power_t *pw_p = &ui_powers[idx];
				int ry = list_y + i * row_h;
				int can_use = (p_ptr->lev >= pw_p->level);
				Uint8 fr = (pw_p->fail >= 50) ? 245 : ((pw_p->fail >= 20) ? 240 : 120);
				Uint8 fg = (pw_p->fail >= 50) ? 85  : ((pw_p->fail >= 20) ? 205 : 235);

				fill_rect(left + 4, ry, pw - 8, row_h - 2,
				          idx == ui_spell_sel ? 62 : 22, idx == ui_spell_sel ? 52 : 24, idx == ui_spell_sel ? 140 : 42, 240);
				if (idx == ui_spell_sel) draw_box(left + 4, ry, pw - 8, row_h - 2, 220, 200, 120, 255);

				hud_text_rgb(left + 10, ry + 1, can_use ? 250 : 145, can_use ? 245 : 145, can_use ? 210 : 165, pw_p->name, 22);
				sprintf(sub, "%2dC", pw_p->cost);
				hud_text_rgb(left + 210, ry + 1, 115, 215, 255, sub, 5);
				sprintf(sub, "%2d%%", pw_p->fail);
				hud_text_rgb(left + 252, ry + 1, fr, fg, 95, sub, 4);
				hud_text_rgb(left + 10, ry + 16, 155, 225, 205, pw_p->mech, 35);
			}
		}
		fill_rect(left + 2, top + ph - ftr_h, pw - 4, 2, 100, 95, 150, 255);
		hud_text_rgb(left + 8, top + ph - ftr_h + 6, 160, 240, 175, "A:Activate Y:Wheel L/R:Tab B:Exit", 36);
		return;
	}

	sprintf(sub, "Realms: %s%s%s",
	        (p_ptr->spell.r[0].realm >= 1 && p_ptr->spell.r[0].realm <= 7) ? realm_names[p_ptr->spell.r[0].realm] : "None",
	        (p_ptr->spell.r[1].realm >= 1 && p_ptr->spell.r[1].realm <= 7) ? " / " : "",
	        (p_ptr->spell.r[1].realm >= 1 && p_ptr->spell.r[1].realm <= 7) ? realm_names[p_ptr->spell.r[1].realm] : "");
	hud_text_rgb(left + 8, top + 32, 200, 190, 240, sub, 36);
	fill_rect(left + 2, top + 50, pw - 4, 2, 100, 95, 150, 255);

	if (ui_spell_n == 0)
	{
		hud_text_rgb(left + 16, list_y + 24, 175, 180, 205,
		             ui_spell_tab == 0 ? "No castable spells in pack." : "No spells ready to study.", 34);
		hud_text_rgb(left + 16, list_y + 46, 140, 150, 175,
		             "Press Left/Right to switch tab.", 34);
	}
	else
	{
		for (i = 0; i < max_vis && (start + i) < ui_spell_n; i++)
		{
			int idx = start + i;
			ui_spell_t *us = &ui_spells[idx];
			int ry = list_y + i * row_h;
			dvg_tile_t bt = get_obj_tile(us->book_ptr);
			int can_mp = (us->mana <= p_ptr->csp);
			Uint8 fr = (us->chance >= 50) ? 245 : ((us->chance >= 20) ? 240 : 120);
			Uint8 fg = (us->chance >= 50) ? 85  : ((us->chance >= 20) ? 205 : 235);

			if (idx == ui_spell_sel)
			{
				fill_rect(left + 4, ry, pw - 8, row_h - 2, 62, 52, 140, 255);
				draw_box(left + 4, ry, pw - 8, row_h - 2, 195, 180, 255, 255);
			}
			else
			{
				fill_rect(left + 4, ry, pw - 8, row_h - 2, 22, 24, 42, 230);
			}

			if (dvg_loaded)
				blit_dvg_tile(bt.row, bt.col, left + 8, ry + 3, 13, 26, 255, 255, 255);

			hud_text_rgb(left + 26, ry + 1, 245, 245, 255, us->name, 22);
			sprintf(sub, "%2dMP", us->mana);
			hud_text_rgb(left + 206, ry + 1, can_mp ? 105 : 245, can_mp ? 210 : 75, can_mp ? 255 : 75, sub, 5);
			sprintf(sub, "%2d%%", us->chance);
			hud_text_rgb(left + 252, ry + 1, fr, fg, 95, sub, 4);

			if (us->info[0])
				hud_text_rgb(left + 26, ry + 16, 170, 185, 215, us->info, 32);
			else
			{
				sprintf(sub, "Lv %d %s", us->level, realm_names[us->realm]);
				hud_text_rgb(left + 26, ry + 16, 155, 165, 195, sub, 32);
			}
		}
	}

	fill_rect(left + 2, top + ph - ftr_h, pw - 4, 2, 100, 95, 150, 255);
	hud_text_rgb(left + 8, top + ph - ftr_h + 6, 160, 240, 175,
	             ui_spell_tab == 0 ? "A:Cast Y:Wheel L/R:Tab B:Exit" : "A:Study  L/R:Tab  B:Close", 36);
}

static void draw_graphical_floor_loot(void)
{
	int left = 10, top = 46, pw = RF_W - 20, ph = RF_H - 92;
	int row_h = 28;
	int list_y = top + 34;
	int ftr_h = 26;
	int max_vis = (ph - 34 - ftr_h) / row_h;
	int start = 0, i;
	char hdr[48];

	if (max_vis < 1) max_vis = 1;
	if (ui_floor_sel >= max_vis) start = ui_floor_sel - max_vis + 1;

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 130);
	fill_rect(left, top, pw, ph, 14, 18, 30, 248);
	draw_box(left, top, pw, ph, 215, 185, 95, 255);

	sprintf(hdr, "FLOOR LOOT (%d items)", ui_floor_n);
	hud_text_rgb(left + 10, top + 8, 250, 230, 135, hdr, 34);
	fill_rect(left + 2, top + 30, pw - 4, 2, 100, 110, 135, 255);

	for (i = 0; i < max_vis && (start + i) < ui_floor_n; i++)
	{
		int idx = start + i;
		ui_floor_item_t *fi = &ui_floor_list[idx];
		int ry = list_y + i * row_h;
		SDL_Color col = rgb_from_attr(fi->attr);
		dvg_tile_t dt = get_obj_tile(fi->o_ptr);

		if (idx == ui_floor_sel)
		{
			fill_rect(left + 4, ry, pw - 8, row_h - 2, 55, 95, 175, 255);
			draw_box(left + 4, ry, pw - 8, row_h - 2, 215, 210, 145, 255);
		}
		else
		{
			fill_rect(left + 4, ry, pw - 8, row_h - 2, 24, 30, 44, 225);
		}

		if (dvg_loaded)
			blit_dvg_tile(dt.row, dt.col, left + 8, ry + 1, 12, 24, 255, 255, 255);

		hud_text_rgb(left + 24, ry + 5, col.r, col.g, col.b, fi->desc, 32);
	}

	fill_rect(left + 2, top + ph - ftr_h, pw - 4, 2, 100, 110, 135, 255);
	hud_text_rgb(left + 8, top + ph - ftr_h + 5, 150, 235, 150,
	             "A:Get Y:All X:Info R:Del B:Exit", 35);
}

static void draw_graphical_overmap(void)
{
	int top = 30, bot = 44;
	int map_w = RF_W - 8;
	int map_h = RF_H - top - bot;
	int cw = 3, ch = 5;
	int cols = map_w / cw;
	int rows = map_h / ch;
	int x0 = omap_pan_x - cols / 2;
	int y0 = omap_pan_y - rows / 2;
	int gx, gy;
	char hdr[64];

	fill_rect(0, 0, RF_W, RF_H, 8, 11, 20, 255);
	fill_rect(0, 0, RF_W, top, 16, 20, 34, 255);
	fill_rect(0, top - 2, RF_W, 2, 155, 140, 90, 255);

	if (p_ptr->depth == 0)
		sprintf(hdr, "TACTICAL MAP: Town  (%d,%d)", omap_pan_x, omap_pan_y);
	else
		sprintf(hdr, "TACTICAL MAP: %d'  (%d,%d)", (int)p_ptr->depth * 50, omap_pan_x, omap_pan_y);
	hud_text_rgb(6, 6, 250, 230, 145, hdr, 38);

	for (gy = y0; gy < y0 + rows; gy++)
	{
		for (gx = x0; gx < x0 + cols; gx++)
		{
			pcave_type *pc;
			cave_type *c;
			byte feat;
			int px, py;

			if (!in_bounds2(gx, gy)) continue;
			pc = parea(gx, gy);
			feat = pc->feat;
			if (feat == FEAT_NONE) continue;
			c = area(gx, gy);

			px = 4 + (gx - x0) * cw;
			py = top + (gy - y0) * ch;

			if (gx == p_ptr->px && gy == p_ptr->py)
			{
				fill_rect(px - 1, py - 1, cw + 2, ch + 2, 70, 255, 100, 255);
			}
			else if (c->m_idx > 0 && m_list[c->m_idx].ml)
			{
				fill_rect(px, py, cw, ch, 255, 65, 65, 255);
			}
			else if (feat == FEAT_LESS || feat == FEAT_MORE)
			{
				fill_rect(px, py, cw, ch, 65, 235, 255, 255);
			}
			else if (grid_shop_overlay(gx, gy) >= 0)
			{
				fill_rect(px, py, cw, ch, 245, 195, 65, 255);
			}
			else if (feat == FEAT_CLOSED || feat == FEAT_OPEN)
			{
				fill_rect(px, py, cw, ch, 195, 140, 75, 255);
			}
			else if (iso_feat_map[feat].kind == ISO_KIND_WALL)
			{
				if (pc->player & GRID_SEEN)
					fill_rect(px, py, cw, ch, 170, 175, 192, 255);
				else
					fill_rect(px, py, cw, ch, 110, 118, 136, 255);
			}
			else if (c->o_idx && (o_list[c->o_idx].info & OB_SEEN))
			{
				fill_rect(px, py, cw, ch, 245, 230, 95, 255);
			}
			else if (pc->player & GRID_SEEN)
			{
				fill_rect(px, py, cw, ch, 58, 68, 90, 255);
			}
			else
			{
				fill_rect(px, py, cw, ch, 28, 34, 48, 255);
			}
		}
	}

	/* Bright Yellow Travel Crosshair at center (omap_pan_x, omap_pan_y) */
	{
		int cx = 4 + (omap_pan_x - x0) * cw;
		int cy = top + (omap_pan_y - y0) * ch;
		draw_box(cx - 3, cy - 3, cw + 6, ch + 6, 255, 235, 65, 255);
	}

	/* Legend & controls bar */
	fill_rect(0, RF_H - bot, RF_W, bot, 14, 18, 30, 255);
	fill_rect(0, RF_H - bot, RF_W, 2, 155, 140, 90, 255);
	fill_rect(8,   RF_H - bot + 7, 8, 10, 70, 255, 100, 255);
	hud_text_rgb(19, RF_H - bot + 4, 210, 220, 235, "You", 4);
	fill_rect(54,  RF_H - bot + 7, 8, 10, 255, 65, 65, 255);
	hud_text_rgb(65, RF_H - bot + 4, 210, 220, 235, "Foe", 4);
	fill_rect(100, RF_H - bot + 7, 8, 10, 65, 235, 255, 255);
	hud_text_rgb(111, RF_H - bot + 4, 210, 220, 235, "Stair", 5);
	fill_rect(162, RF_H - bot + 7, 8, 10, 245, 230, 95, 255);
	hud_text_rgb(173, RF_H - bot + 4, 210, 220, 235, "Loot", 4);
	fill_rect(218, RF_H - bot + 7, 8, 10, 245, 195, 65, 255);
	hud_text_rgb(229, RF_H - bot + 4, 210, 220, 235, "Shop", 4);

	hud_text_rgb(8, RF_H - 20, 150, 235, 150, "Pad:Pan A:Travel X:Center B:Exit", 38);
}

static int store_get_list_count(void)
{
	int cnt = 0;
	object_type *o_ptr;
	if (!rf_active_store || !p_ptr) return 0;
	if (store_tab == 0)
	{
		OBJ_ITT_START(rf_active_store->stock, o_ptr) { cnt++; } OBJ_ITT_END;
	}
	else
	{
		OBJ_ITT_START(p_ptr->inventory, o_ptr) { cnt++; } OBJ_ITT_END;
	}
	return cnt;
}

static object_type *store_get_item_at(int target, char *slot_out)
{
	int idx = 0;
	object_type *o_ptr;
	if (slot_out) *slot_out = 'a';
	if (!rf_active_store || !p_ptr || target < 0) return NULL;
	if (store_tab == 0)
	{
		OBJ_ITT_START(rf_active_store->stock, o_ptr)
		{
			if (idx == target)
			{
				if (slot_out) *slot_out = (char)I2A(idx % 12);
				return o_ptr;
			}
			idx++;
		}
		OBJ_ITT_END;
	}
	else
	{
		OBJ_ITT_START(p_ptr->inventory, o_ptr)
		{
			if (idx == target)
			{
				if (slot_out) *slot_out = (char)I2A(idx);
				return o_ptr;
			}
			idx++;
		}
		OBJ_ITT_END;
	}
	return NULL;
}

static void draw_graphical_store(void)
{
	int left = 4, top = 6, pw = RF_W - 8, ph = RF_H - 12;
	int row_h = 26;
	int list_y = top + 72;
	int bot_h = 62;
	int max_vis = (ph - 72 - bot_h) / row_h;
	int is_home, total, start = 0, i;
	char hdr[64], row0[84], pbuf[20], desc[96];
	object_type *o_ptr;
	cptr owner;

	if (!rf_active_store || !p_ptr) return;
	if (!dvg_loaded) load_dvg_atlas();
	build_game_tile_maps();

	if (store_last_ptr != rf_active_store)
	{
		store_last_ptr = rf_active_store;
		store_tab = 0;
		store_sel = 0;
	}

	is_home = (rf_active_store->type == BUILD_STORE_HOME) ? 1 : 0;
	total = store_get_list_count();
	if (store_sel >= total) store_sel = total - 1;
	if (store_sel < 0) store_sel = 0;
	if (max_vis < 1) max_vis = 1;
	if (store_sel >= max_vis) start = store_sel - max_vis + 1;

	/* Darkened slate backdrop + ornate ZAngbandTK store panel */
	fill_rect(0, 0, RF_W, RF_H, 10, 12, 20, 255);
	fill_rect(left, top, pw, ph, 16, 20, 32, 252);
	draw_box(left, top, pw, ph, 205, 175, 95, 255);

	/* Store Title + Gold */
	hud_text_rgb(left + 8, top + 6, 250, 230, 130,
	             rf_active_store_name ? rf_active_store_name : "Town Shop", 24);
	sprintf(hdr, "$%ld", (long)p_ptr->au);
	hud_text_rgb(left + pw - (int)strlen(hdr) * hud_cw - 8, top + 6,
	             250, 220, 80, hdr, 14);

	if (!is_home)
	{
		owner = quark_str(rf_active_store->owner_name);
		sprintf(hdr, "%s (max $%ld)", owner ? owner : "Merchant",
		        (long)rf_active_store->max_cost * 100L);
		hud_text_rgb(left + 8, top + 24, 175, 190, 215, hdr, 36);
	}
	else
	{
		sprintf(hdr, "Storage (%d/%d slots)", total, (int)rf_active_store->max_stock);
		hud_text_rgb(left + 8, top + 24, 175, 195, 220, hdr, 36);
	}

	/* Buy/Sell (or Take/Stash) Tabs */
	fill_rect(left + 6, top + 44, 146, 22,
	          store_tab == 0 ? 55 : 26, store_tab == 0 ? 95 : 32, store_tab == 0 ? 175 : 48, 255);
	hud_text_rgb(left + 16, top + 47, 255, 255, 255,
	             is_home ? "Home Stock" : "Buy from Shop", 16);

	fill_rect(left + 158, top + 44, 146, 22,
	          store_tab == 1 ? 55 : 26, store_tab == 1 ? 95 : 32, store_tab == 1 ? 175 : 48, 255);
	hud_text_rgb(left + 168, top + 47, 255, 255, 255,
	             is_home ? "Stash Pack" : "Sell Pack", 16);

	fill_rect(left + 2, top + 68, pw - 4, 2, 100, 110, 135, 255);

	/* Item Rows */
	if (total == 0)
	{
		hud_text_rgb(left + 16, list_y + 24, 170, 180, 200,
		             store_tab == 0 ? "(Store is empty)" : "(Backpack is empty)", 32);
	}
	else
	{
		for (i = 0; i < max_vis && (start + i) < total; i++)
		{
			int idx = start + i;
			int ry = list_y + i * row_h;
			dvg_tile_t dt;
			SDL_Color col;
			long price = 0;
			int desc_max = is_home ? 33 : 25;

			o_ptr = store_get_item_at(idx, NULL);
			if (!o_ptr) continue;

			if (idx == store_sel)
			{
				fill_rect(left + 4, ry, pw - 8, row_h - 2, 55, 95, 175, 255);
				draw_box(left + 4, ry, pw - 8, row_h - 2, 220, 210, 140, 255);
			}
			else
			{
				fill_rect(left + 4, ry, pw - 8, row_h - 2, 24, 30, 44, 225);
			}

			dt = get_obj_tile(o_ptr);
			if (dvg_loaded)
				blit_dvg_tile(dt.row, dt.col, left + 8, ry + 1, 11, 22, 255, 255, 255);

			col = rgb_from_attr(tval_to_attr[o_ptr->tval % 128]);
			object_desc(desc, o_ptr, TRUE, 3, sizeof(desc));
			hud_text_rgb(left + 22, ry + 4, col.r, col.g, col.b, desc, desc_max);

			if (!is_home)
			{
				if (store_tab == 0)
				{
					price = (long)price_item(o_ptr, FALSE);
					sprintf(pbuf, "%ldg", price);
					hud_text_rgb(left + pw - (int)strlen(pbuf) * hud_cw - 8, ry + 4,
					             (price <= p_ptr->au) ? 140 : 245,
					             (price <= p_ptr->au) ? 240 : 85,
					             (price <= p_ptr->au) ? 130 : 85, pbuf, 10);
				}
				else
				{
					price = (long)o_ptr->temp_cost;
					if (price > 0)
					{
						sprintf(pbuf, "+%ldg", price);
						hud_text_rgb(left + pw - (int)strlen(pbuf) * hud_cw - 8, ry + 4,
						             245, 220, 95, pbuf, 10);
					}
					else
					{
						hud_text_rgb(left + pw - 26, ry + 4, 125, 130, 145, "---", 3);
					}
				}
			}
		}
	}

	/* Live Prompt / Message & Controls Footer inside Store */
	fill_rect(left + 2, top + ph - bot_h, pw - 4, 2, 145, 130, 85, 255);
	fill_rect(left + 2, top + ph - bot_h + 2, pw - 4, bot_h - 4, 12, 16, 26, 255);

	extract_row0(row0, sizeof(row0));
	if (row0[0])
	{
		hud_text_rgb(left + 8, top + ph - bot_h + 6, 255, 245, 155, row0, 36);
		if (strlen(row0) > 36)
			hud_text_rgb(left + 8, top + ph - bot_h + 22, 255, 245, 155, row0 + 36, 36);
	}
	else
	{
		cptr m0 = message_str(0);
		if (m0 && m0[0])
			hud_text_rgb(left + 8, top + ph - bot_h + 6, 200, 210, 225, m0, 36);
	}

	if (is_yn_prompt(row0))
		hud_text_rgb(left + 8, top + ph - 20, 135, 245, 145, "A:Yes   B:No", 36);
	else if (strstr(row0, "-more-"))
		hud_text_rgb(left + 8, top + ph - 20, 245, 220, 110, "A:Continue", 36);
	else if (!p_ptr->cmd.inkey_flag && row0[0])
		hud_text_rgb(left + 8, top + ph - 20, 245, 225, 135, "A:Confirm  L:OSK  B:Cancel", 36);
	else
		hud_text_rgb(left + 8, top + ph - 20, 150, 235, 150,
		             store_tab == 0
		               ? (is_home ? "A:Take  L/R:Tab  X:Info  B:Exit" : "A:Buy  L/R:Tab  X:Info  B:Exit")
		               : (is_home ? "A:Stash L/R:Tab  X:Info  B:Exit" : "A:Sell L/R:Tab  X:Info  B:Exit"),
		             36);
}

/* ------------------------------------------------------------------ */
/* Visual Hold-Y Quick-Action Wheel, Monster Lore, MsgLog & Title     */
/* ------------------------------------------------------------------ */

static void draw_quick_wheel(void)
{
	/* 4 compass cards: 0=Up, 1=Right, 2=Down, 3=Left */
	static const char *dirs[4] = { "UP", "RIGHT", "DOWN", "LEFT" };
	int cx = RF_W / 2;
	int cy = MAP_Y0 + MAP_H / 2;
	int cw = 114, ch = 64;
	int px[4], py[4];
	int i;

	px[0] = cx - cw / 2;       py[0] = cy - ch - 44;  /* Up */
	px[1] = RF_W - cw - 8;     py[1] = cy - ch / 2;   /* Right */
	px[2] = cx - cw / 2;       py[2] = cy + 44;       /* Down */
	px[3] = 8;                 py[3] = cy - ch / 2;   /* Left */

	fill_rect(0, MAP_Y0, RF_W, MAP_H, 4, 6, 14, 155);

	/* Center Hub */
	fill_rect(cx - 38, cy - 28, 76, 56, 22, 28, 48, 246);
	draw_box(cx - 38, cy - 28, 76, 56, 235, 200, 95, 255);
	hud_text_rgb(cx - 28, cy - 20, 250, 225, 125, "Y-WHEEL", 7);
	hud_text_rgb(cx - 32, cy - 2,  185, 210, 240, "Pad:Fire", 8);
	hud_text_rgb(cx - 28, cy + 12, 145, 225, 165, "Tap:Inv", 7);

	for (i = 0; i < 4; i++)
	{
		wheel_slot_t *ws = &wheel_slots[i];
		int x = px[i], y = py[i];
		int avail = 0;
		dvg_tile_t dt;
		char meta[20];
		dt.valid = 0;
		meta[0] = '\0';

		fill_rect(x, y, cw, ch, 16, 22, 38, 246);
		draw_box(x, y, cw, ch, ws->kind ? 195 : 95, ws->kind ? 175 : 105, ws->kind ? 105 : 125, 255);
		hud_text_rgb(x + 6, y + 4, 245, 215, 115, dirs[i], 6);

		if (ws->kind == WHEEL_ITEM)
		{
			object_type *o = wheel_find_item(ws, NULL, NULL);
			if (o)
			{
				avail = 1;
				dt = get_obj_tile(o);
				sprintf(meta, "x%d", (int)o->number);
			}
			else
			{
				strcpy(meta, "Out");
			}
		}
		else if (ws->kind == WHEEL_SPELL)
		{
			object_type *bk = NULL;
			if (wheel_find_spell(ws, NULL, NULL, &bk) && bk)
			{
				int mp = spell_mana(ws->spell_idx, ws->spell_realm - 1);
				avail = (mp <= p_ptr->csp) ? 1 : 0;
				dt = get_obj_tile(bk);
				sprintf(meta, "%dMP", mp);
			}
			else
			{
				strcpy(meta, "NoBk");
			}
		}
		else if (ws->kind == WHEEL_POWER)
		{
			char pch = 0;
			if (tk_find_power_letter(ws, &pch) && pch)
			{
				avail = 1;
				strcpy(meta, "Pwr");
			}
			else
			{
				strcpy(meta, "N/A");
			}
		}

		if (ws->kind == WHEEL_EMPTY)
		{
			hud_text_rgb(x + 10, y + 26, 120, 130, 155, "(Empty)", 12);
			hud_text_rgb(x + 6,  y + 44, 100, 110, 135, "Bind in Y/Spl", 13);
		}
		else
		{
			if (dvg_loaded && dt.valid)
				blit_dvg_tile(dt.row, dt.col, x + 6, y + 22, 16, 32,
				              avail ? 255 : 110, avail ? 255 : 110, avail ? 255 : 120);
			hud_text_rgb(x + 26, y + 22, avail ? 245 : 140, avail ? 245 : 140, avail ? 255 : 155,
			             ws->label, 10);
			if (strlen(ws->label) > 10)
				hud_text_rgb(x + 26, y + 38, avail ? 215 : 125, avail ? 225 : 125, avail ? 240 : 140,
				             ws->label + 10, 10);
			if (meta[0])
				hud_text_rgb(x + cw - (int)strlen(meta) * hud_cw - 5, y + 4,
				             avail ? 135 : 235, avail ? 235 : 90, avail ? 175 : 90, meta, 6);
		}
	}
}

static void draw_bind_wheel(void)
{
	int left = 18, top = 110, pw = RF_W - 36, ph = 240;
	static const char *dnames[4] = { "UP   ", "RIGHT", "DOWN ", "LEFT " };
	int i;
	char buf[48];

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 165);
	fill_rect(left, top, pw, ph, 14, 18, 32, 252);
	draw_box(left, top, pw, ph, 235, 200, 95, 255);

	hud_text_rgb(left + 12, top + 10, 250, 225, 120, "BIND TO Y-WHEEL SLOT", 30);
	sprintf(buf, "Action: %.22s", wheel_pending_bind.label);
	hud_text_rgb(left + 12, top + 32, 165, 225, 255, buf, 32);
	fill_rect(left + 6, top + 54, pw - 12, 2, 105, 115, 145, 255);

	for (i = 0; i < 4; i++)
	{
		sprintf(buf, "%s : %.20s", dnames[i],
		        wheel_slots[i].kind ? wheel_slots[i].label : "(Empty)");
		hud_text_rgb(left + 14, top + 66 + i * 28, 230, 235, 245, buf, 32);
	}

	fill_rect(left + 6, top + ph - 52, pw - 12, 2, 105, 115, 145, 255);
	hud_text_rgb(left + 12, top + ph - 44, 150, 240, 160, "Press D-pad U/R/D/L to bind", 32);
	hud_text_rgb(left + 12, top + ph - 24, 215, 180, 145, "X:Clear All   B:Cancel", 32);
}

static void draw_graphical_mon_info(void)
{
	monster_race *r_ptr;
	int left = 8, top = 16, pw = RF_W - 16, ph = RF_H - 32;
	int is_uniq, spd_diff, y, i, bx;
	char buf[80], traits[96];
	const char *mname;

	if (ui_mon_ridx <= 0 || !z_info || ui_mon_ridx >= z_info->r_max) return;
	r_ptr = &r_info[ui_mon_ridx];
	mname = r_name + r_ptr->name;
	is_uniq = (r_ptr->flags[0] & RF0_UNIQUE) ? 1 : 0;

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 150);
	fill_rect(left, top, pw, ph, 14, 18, 30, 250);
	draw_box(left, top, pw, ph, is_uniq ? 245 : 185, is_uniq ? 200 : 165, is_uniq ? 70 : 105, 255);

	/* Big Monster Portrait */
	fill_rect(left + 10, top + 10, 36, 68, 24, 30, 46, 255);
	draw_box(left + 10, top + 10, 36, 68, is_uniq ? 245 : 135, is_uniq ? 205 : 145, is_uniq ? 80 : 170, 255);
	if (dvg_loaded && mon_tiles && ui_mon_ridx < mon_tiles_n && mon_tiles[ui_mon_ridx].valid)
		blit_dvg_tile(mon_tiles[ui_mon_ridx].row, mon_tiles[ui_mon_ridx].col,
		              left + 12, top + 12, 32, 64, 255, 255, 255);

	hud_text_rgb(left + 54, top + 12, is_uniq ? 255 : 245, is_uniq ? 220 : 235, is_uniq ? 95 : 225,
	             mname, 28);
	sprintf(buf, "Depth: %d'   XP: %ld", (int)r_ptr->level * 50, (long)r_ptr->mexp);
	hud_text_rgb(left + 54, top + 34, 185, 210, 240, buf, 28);
	sprintf(buf, "Kills: %d   Deaths: %d", (int)r_ptr->r_tkills, (int)r_ptr->r_deaths);
	hud_text_rgb(left + 54, top + 54, 175, 225, 175, buf, 28);

	fill_rect(left + 4, top + 86, pw - 8, 2, 100, 110, 135, 255);
	y = top + 96;

	/* Combat stats & Speed comparison vs Player */
	spd_diff = (int)r_ptr->speed - (int)p_ptr->pspeed;
	sprintf(buf, "HP Dice: %dd%d   AC: %d", (int)r_ptr->hdice, (int)r_ptr->hside, (int)r_ptr->ac);
	hud_text_rgb(left + 12, y, 240, 235, 215, buf, 34); y += 22;

	if (spd_diff > 0)
		sprintf(buf, "Speed: %+d (FASTER by %+d!)", (int)r_ptr->speed - 110, spd_diff);
	else if (spd_diff < 0)
		sprintf(buf, "Speed: %+d (Slower by %d)", (int)r_ptr->speed - 110, -spd_diff);
	else
		sprintf(buf, "Speed: %+d (Same as you)", (int)r_ptr->speed - 110);
	hud_text_rgb(left + 12, y,
	             spd_diff > 0 ? 255 : (spd_diff < 0 ? 130 : 220),
	             spd_diff > 0 ? 110 : (spd_diff < 0 ? 240 : 225),
	             spd_diff > 0 ? 100 : (spd_diff < 0 ? 140 : 235), buf, 34);
	y += 26;

	/* Trait & Resistance Badges */
	traits[0] = '\0';
	if (is_uniq) strcat(traits, "UNIQUE ");
	if (r_ptr->flags[2] & RF2_EVIL)    strcat(traits, "EVIL ");
	if (r_ptr->flags[2] & RF2_UNDEAD)  strcat(traits, "UNDEAD ");
	if (r_ptr->flags[2] & RF2_DEMON)   strcat(traits, "DEMON ");
	if (r_ptr->flags[2] & RF2_DRAGON)  strcat(traits, "DRAGON ");
	if (r_ptr->flags[2] & RF2_ANIMAL)  strcat(traits, "ANIMAL ");
	if (traits[0])
	{
		hud_text_rgb(left + 12, y, 250, 210, 115, traits, 34);
		y += 22;
	}

	bx = left + 12;
	if (r_ptr->flags[2] & RF2_IM_FIRE) { hud_text_rgb(bx, y, 255, 115, 70,  "R-Fir", 5); bx += 46; }
	if (r_ptr->flags[2] & RF2_IM_COLD) { hud_text_rgb(bx, y, 115, 215, 255, "R-Cld", 5); bx += 46; }
	if (r_ptr->flags[2] & RF2_IM_ACID) { hud_text_rgb(bx, y, 130, 240, 120, "R-Acd", 5); bx += 46; }
	if (r_ptr->flags[2] & RF2_IM_ELEC) { hud_text_rgb(bx, y, 245, 235, 100, "R-Elc", 5); bx += 46; }
	if (r_ptr->flags[2] & RF2_IM_POIS) { hud_text_rgb(bx, y, 150, 230, 110, "R-Poi", 5); bx += 46; }
	if (bx > left + 12) y += 22;

	draw_tk_mon_spells(r_ptr, left, &y);
	if (r_ptr->freq_spell > 0)
	{
		sprintf(buf, "Magic Frequency: 1 in %d turns", (int)(100 / (r_ptr->freq_spell > 0 ? r_ptr->freq_spell : 1)));
		hud_text_rgb(left + 12, y, 195, 165, 255, buf, 34);
		y += 20;
	}

	/* Melee Attacks */
	fill_rect(left + 4, y + 2, pw - 8, 2, 90, 100, 125, 255);
	y += 10;
	hud_text_rgb(left + 12, y, 240, 215, 130, "Melee Attacks:", 32); y += 20;
	for (i = 0; i < 4; i++)
	{
		if (!r_ptr->blow[i].method) continue;
		if (r_ptr->blow[i].d_dice && r_ptr->blow[i].d_side)
			sprintf(buf, "  Attack %d: %dd%d dmg", i + 1,
			        (int)r_ptr->blow[i].d_dice, (int)r_ptr->blow[i].d_side);
		else
			sprintf(buf, "  Attack %d: Special effect", i + 1);
		hud_text_rgb(left + 12, y, 225, 225, 235, buf, 34);
		y += 18;
	}

	fill_rect(left + 4, top + ph - 26, pw - 8, 2, 100, 110, 135, 255);
	hud_text_rgb(left + 12, top + ph - 21, 150, 235, 150, "Press A / B to return", 34);
}

static void draw_graphical_msglog(void)
{
	int left = 6, top = 12, pw = RF_W - 12, ph = RF_H - 24;
	int row_h = 20;
	int list_y = top + 34;
	int ftr_h = 26;
	int max_vis = (ph - 34 - ftr_h) / row_h;
	int i;

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 145);
	fill_rect(left, top, pw, ph, 14, 18, 30, 248);
	draw_box(left, top, pw, ph, 175, 160, 105, 255);

	hud_text_rgb(left + 10, top + 8, 250, 230, 135, "MESSAGE & COMBAT LOG", 34);
	fill_rect(left + 2, top + 30, pw - 4, 2, 100, 110, 135, 255);

	for (i = 0; i < max_vis; i++)
	{
		cptr msg = message_str((s16b)(ui_msg_scroll + i));
		Uint8 r = 210, g = 218, b = 232;
		int ry = list_y + i * row_h;
		if (!msg || !msg[0]) break;

		if (strstr(msg, "hits you") || strstr(msg, "bites") || strstr(msg, "claws") ||
		    strstr(msg, "Low hitpoint") || strstr(msg, "die") || strstr(msg, "poison"))
			{ r = 255; g = 115; b = 105; }
		else if (strstr(msg, "kill") || strstr(msg, "destroy") || strstr(msg, "level") ||
		         strstr(msg, "heal") || strstr(msg, "better"))
			{ r = 135; g = 240; b = 145; }
		else if (strstr(msg, "gold") || strstr(msg, "find") || strstr(msg, "have "))
			{ r = 245; g = 225; b = 115; }
		else if (strstr(msg, "cast") || strstr(msg, "spell") || strstr(msg, "scroll"))
			{ r = 145; g = 210; b = 255; }

		hud_text_rgb(left + 8, ry, r, g, b, msg, 36);
	}

	fill_rect(left + 2, top + ph - ftr_h, pw - 4, 2, 100, 110, 135, 255);
	hud_text_rgb(left + 8, top + ph - ftr_h + 5, 150, 235, 150,
	             "U/D:Scroll   A/B:Close", 35);
}

static int is_title_screen_active(void)
{
	int r;
	if (character_generated || character_dungeon || title_show_credits || !fb_char)
		return 0;
	for (r = 0; r < term_rows && r < 10; r++)
	{
		char line[84];
		int c, n = (term_cols < 80) ? term_cols : 80;
		for (c = 0; c < n; c++) line[c] = fb_char[r * term_cols + c];
		line[n] = '\0';
		if (strstr(line, "Zangband") || strstr(line, "ZAngband"))
			return 1;
	}
	return 0;
}

static void scan_title_saves(void)
{
	DIR *dp;
	struct dirent *de;

	title_save_n = 0;
	title_saves_scanned = 1;
	if (!ANGBAND_DIR_SAVE || !ANGBAND_DIR_SAVE[0]) return;

	dp = opendir(ANGBAND_DIR_SAVE);
	if (!dp) return;

	while ((de = readdir(dp)) != NULL && title_save_n < MAX_TITLE_SAVES)
	{
		char full[1024];
		struct stat st;
		const char *nm = de->d_name;
		const char *dot;

		if (nm[0] == '.') continue;
		if (strcmp(nm, "delete.me") == 0 || strcmp(nm, "makefile.zb") == 0) continue;

		path_build(full, sizeof(full), ANGBAND_DIR_SAVE, nm);
		if (stat(full, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 128) continue;

		strncpy(title_saves[title_save_n].filename, nm, sizeof(title_saves[0].filename) - 1);
		title_saves[title_save_n].filename[sizeof(title_saves[0].filename) - 1] = '\0';

		/* Strip leading "<uid>." prefix (e.g., "0.Corwin" -> "Corwin") */
		dot = strchr(nm, '.');
		if (dot && dot[1])
			strncpy(title_saves[title_save_n].disp_name, dot + 1, sizeof(title_saves[0].disp_name) - 1);
		else
			strncpy(title_saves[title_save_n].disp_name, nm, sizeof(title_saves[0].disp_name) - 1);
		title_saves[title_save_n].disp_name[sizeof(title_saves[0].disp_name) - 1] = '\0';
		title_saves[title_save_n].size_kb = (long)((st.st_size + 1023) / 1024);
		title_save_n++;
	}
	closedir(dp);

	if (title_sel > title_save_n) title_sel = title_save_n;
	if (title_sel < 0) title_sel = 0;
}

static void title_pick_random_name(void)
{
	static const char *presets[] = {
		"Corwin", "Merlin", "Benedict", "Fiona", "Random",
		"Kaelen", "Lyra", "Thorin", "Aelindra", "Vesper",
		"Gareth", "Brand", "Deirdre", "Julian", "Bleys"
	};
	static int ridx = 0;
	int tries = (int)(sizeof(presets) / sizeof(presets[0]));
	while (tries-- > 0)
	{
		const char *cand = presets[ridx % (int)(sizeof(presets) / sizeof(presets[0]))];
		int dup = 0, i;
		ridx++;
		for (i = 0; i < title_save_n; i++)
			if (strcmp(title_saves[i].disp_name, cand) == 0) { dup = 1; break; }
		if (!dup)
		{
			strncpy(new_hero_name, cand, sizeof(new_hero_name) - 1);
			new_hero_name[sizeof(new_hero_name) - 1] = '\0';
			return;
		}
	}
	sprintf(new_hero_name, "Hero%d", title_save_n + 1);
}

static void draw_graphical_title(void)
{
	int left = 10, top = 12, pw = RF_W - 20, ph = RF_H - 24;
	int list_y = top + 196;
	int row_h = 28;
	int max_vis = 6;
	int total = title_save_n + 1; /* Existing saves + "+ New Character" */
	int start = 0, i;
	char buf[64];

	if (!dvg_loaded) load_dvg_atlas();
	if (!title_saves_scanned) scan_title_saves();
	if (title_sel >= max_vis) start = title_sel - max_vis + 1;

	fill_rect(0, 0, RF_W, RF_H, 10, 12, 22, 255);
	fill_rect(left, top, pw, ph, 16, 20, 36, 255);
	draw_box(left, top, pw, ph, 220, 185, 95, 255);
	draw_box(left + 4, top + 4, pw - 8, ph - 8, 125, 105, 60, 255);

	/* Warm crest behind Ancient Red Dragon */
	fill_rect(RF_W / 2 - 34, top + 18, 68, 108, 34, 24, 38, 255);
	draw_box(RF_W / 2 - 34, top + 18, 68, 108, 215, 175, 85, 255);
	if (dvg_loaded)
		blit_dvg_tile(0x0C, 0x1D, RF_W / 2 - 24, top + 24, 48, 96, 255, 255, 255);

	hud_text_rgb(RF_W / 2 - 76, top + 136, 255, 224, 102, "Z A N G B A N D  +", 20);
	hud_text_rgb(RF_W / 2 - 84, top + 160, 185, 195, 225, "The Dungeons of Chaos", 24);

	fill_rect(left + 12, top + 184, pw - 24, 2, 120, 115, 85, 255);

	/* Multi-Character Save List + New Character */
	for (i = 0; i < max_vis && (start + i) < total; i++)
	{
		int idx = start + i;
		int ry = list_y + i * row_h;
		int is_new = (idx == title_save_n);

		if (idx == title_sel)
		{
			fill_rect(left + 12, ry, pw - 24, row_h - 3, 46, 84, 158, 255);
			draw_box(left + 12, ry, pw - 24, row_h - 3, 240, 215, 115, 255);
		}
		else
		{
			fill_rect(left + 12, ry, pw - 24, row_h - 3, 24, 30, 48, 235);
		}

		if (is_new)
		{
			hud_text_rgb(left + 22, ry + 5, 145, 245, 165, "+ New Character", 26);
		}
		else
		{
			hud_text_rgb(left + 22, ry + 5, 255, 245, 200, title_saves[idx].disp_name, 20);
			sprintf(buf, "%ld KB", title_saves[idx].size_kb);
			hud_text_rgb(left + pw - (int)strlen(buf) * hud_cw - 20, ry + 5,
			             170, 195, 225, buf, 10);
		}
	}

	fill_rect(left + 12, top + ph - 48, pw - 24, 2, 105, 115, 140, 255);
	hud_text_rgb(left + 14, top + ph - 40, 150, 235, 150,
	             (title_sel < title_save_n) ? "A:Continue  X:Delete  St:Sys" : "A:Create Hero   St:System", 34);
	hud_text_rgb(left + 14, top + ph - 21, 175, 190, 215,
	             "U/D:Choose Hero   L:Credits", 34);
}

static void draw_title_new_hero(void)
{
	static const char *rows[4] = {
		"ABCDEFGHIJ",
		"KLMNOPQRST",
		"UVWXYZ-_< ",
		"OK  RND   "
	};
	int left = 12, top = 54, pw = RF_W - 24, ph = RF_H - 108;
	int r, c;
	char buf[40];

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 165);
	fill_rect(left, top, pw, ph, 14, 18, 32, 252);
	draw_box(left, top, pw, ph, 235, 200, 95, 255);

	hud_text_rgb(left + 14, top + 10, 250, 225, 120, "NAME YOUR NEW HERO", 30);

	/* Name input box */
	fill_rect(left + 14, top + 36, pw - 28, 28, 24, 34, 58, 255);
	draw_box(left + 14, top + 36, pw - 28, 28, 170, 195, 240, 255);
	sprintf(buf, "%s_", new_hero_name);
	hud_text_rgb(left + 22, top + 42, 255, 250, 215, buf, 22);

	/* Compact 3x10 letter grid */
	for (r = 0; r < 3; r++)
	{
		for (c = 0; c < 10; c++)
		{
			int gx = left + 12 + c * 27;
			int gy = top + 82 + r * 44;
			int sel = (r == new_name_r && c == new_name_c);
			char lbl[2];
			lbl[0] = rows[r][c];
			lbl[1] = '\0';
			fill_rect(gx, gy, 24, 36, sel ? 65 : 26, sel ? 110 : 34, sel ? 195 : 54, 255);
			draw_box(gx, gy, 24, 36, sel ? 245 : 90, sel ? 225 : 100, sel ? 120 : 130, 255);
			hud_text_rgb(gx + 8, gy + 10, 255, 255, 255, lbl, 1);
		}
	}

	/* Bottom action row: Start Hero | Random Name | Backspace */
	for (c = 0; c < 3; c++)
	{
		static const char *blab[3] = { "Start Hero", "Random", "Delete" };
		int bx = left + 12 + c * 92;
		int by = top + 220;
		int sel = (new_name_r == 3 && new_name_c == c);
		fill_rect(bx, by, 86, 36, sel ? 55 : 28, sel ? 125 : 38, sel ? 85 : 56, 255);
		draw_box(bx, by, 86, 36, sel ? 245 : 105, sel ? 225 : 115, sel ? 120 : 140, 255);
		hud_text_rgb(bx + 6, by + 10, 255, 255, 255, blab[c], 10);
	}

	hud_text_rgb(left + 12, top + ph - 46, 150, 235, 150, "A:Type/OK  Y:Random  X:Start", 34);
	hud_text_rgb(left + 12, top + ph - 24, 210, 195, 165, "B:Backspace / Cancel", 34);
}

static void draw_title_del_confirm(void)
{
	int left = 24, top = 160, pw = RF_W - 48, ph = 136;
	char buf[48];

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 175);
	fill_rect(left, top, pw, ph, 22, 16, 24, 252);
	draw_box(left, top, pw, ph, 235, 95, 85, 255);

	hud_text_rgb(left + 14, top + 14, 255, 125, 110, "DELETE SAVED HERO?", 28);
	if (title_sel >= 0 && title_sel < title_save_n)
	{
		sprintf(buf, "Hero: %s (%ld KB)", title_saves[title_sel].disp_name, title_saves[title_sel].size_kb);
		hud_text_rgb(left + 14, top + 44, 250, 235, 195, buf, 28);
	}
	hud_text_rgb(left + 14, top + 72, 185, 195, 215, "This cannot be undone.", 28);
	hud_text_rgb(left + 14, top + ph - 28, 150, 240, 155, "A : Yes, Delete    B : Cancel", 30);
}

/* ------------------------------------------------------------------ */
/* Classic Full-Screen Terminal Renderer (Birth/Stores/Options/ASCII) */
/* ------------------------------------------------------------------ */

static void render_terminal_screen(void)
{
	int x, y;
	SDL_Rect dst;

	if (!term_surf || !term_tex || !fb_attr || !fb_char) return;

	if (term_dirty)
	{
		SDL_FillRect(term_surf, NULL, SDL_MapRGB(term_surf->format, 0, 0, 0));
		for (y = 0; y < term_rows; y++)
		{
			for (x = 0; x < term_cols; x++)
			{
				int i = y * term_cols + x;
				char ch = fb_char[i];
				if (ch && ch != ' ')
				{
					SDL_Surface *g = term_glyph_get(fb_attr[i], ch);
					if (g)
					{
						SDL_Rect src, d;
						src.x = 0; src.y = 0; src.w = cell_w; src.h = cell_h;
						d.x = x * cell_w; d.y = y * cell_h; d.w = cell_w; d.h = cell_h;
						SDL_BlitSurface(g, &src, term_surf, &d);
					}
				}
			}
		}
		if (curs_vis && curs_x >= 0 && curs_y >= 0 &&
		    curs_x < term_cols && curs_y < term_rows)
		{
			SDL_Rect cr;
			cr.x = curs_x * cell_w;
			cr.y = curs_y * cell_h + cell_h - 2;
			cr.w = cell_w;
			cr.h = 2;
			SDL_FillRect(term_surf, &cr, SDL_MapRGB(term_surf->format, 255, 230, 40));
		}
		SDL_UpdateTexture(term_tex, NULL, term_surf->pixels, term_surf->pitch);
		term_dirty = 0;
	}

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 255);
	dst.x = 0; dst.y = 0; dst.w = RF_W; dst.h = RF_H;
	SDL_RenderCopy(ren, term_tex, NULL, &dst);
}

static int apply_display_scale(void)
{
	const rf_scale_t *p = &rf_scales[rf_scale];
	TTF_Font *new_font = open_font_file(p->file, 0);
	int n, cols, rows;

	if (!new_font) return 0;

	term_glyph_cache_clear();
	if (term_font) TTF_CloseFont(term_font);
	term_font = new_font;

	cell_w = p->cell_w;
	cell_h = p->cell_h;
	cols = 480 / cell_w;
	rows = 320 / cell_h;
	if (cols < 80) cols = 80;
	if (rows < 24) rows = 24;

	term_cols = cols;
	term_rows = rows;
	term_tex_w = term_cols * cell_w;
	term_tex_h = term_rows * cell_h;

	if (term_surf) SDL_FreeSurface(term_surf);
	if (term_tex) SDL_DestroyTexture(term_tex);
	term_surf = SDL_CreateRGBSurfaceWithFormat(0, term_tex_w, term_tex_h, 32, SDL_PIXELFORMAT_RGBA32);
	term_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, term_tex_w, term_tex_h);

	n = term_cols * term_rows;
	if (fb_attr) free(fb_attr);
	if (fb_char) free(fb_char);
	fb_attr = (byte *)calloc((size_t)n, 1);
	fb_char = (char *)malloc((size_t)n);
	if (fb_char) memset(fb_char, ' ', (size_t)n);
	term_dirty = 1;

	Term_resize(term_cols, term_rows);
	resize_map();
	Term_redraw();
	rf_save_prefs();
	return 1;
}

/* ------------------------------------------------------------------ */
/* List / OSK / Help Overlays                                         */
/* ------------------------------------------------------------------ */

static void draw_list_panel(const char *hdr, const char *ftr,
                            const cmd_item_t *list, int n, int sel)
{
	int panel_w = RF_W - 12;
	int panel_h = RF_H - 32;
	int left = 6, top = 16;
	int line_h = 24, hdr_h = 28, ftr_h = 24;
	int max_vis = (panel_h - hdr_h - ftr_h) / line_h;
	int start = 0, i;

	if (max_vis < 1) max_vis = 1;
	if (sel < 0) sel = 0;
	if (sel >= n) sel = n - 1;
	if (sel >= max_vis) start = sel - max_vis + 1;

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 120);
	fill_rect(left, top, panel_w, panel_h, 14, 18, 30, 244);
	draw_box(left, top, panel_w, panel_h, 175, 155, 100, 255);

	hud_text_rgb(left + 8, top + 6, 250, 230, 140, hdr, 36);
	fill_rect(left + 2, top + hdr_h - 2, panel_w - 4, 2, 90, 100, 130, 255);

	for (i = 0; i < max_vis && (start + i) < n; i++)
	{
		int idx = start + i;
		int ry = top + hdr_h + i * line_h + 2;
		if (idx == sel)
			fill_rect(left + 6, ry, panel_w - 12, line_h - 2, 55, 95, 175, 255);
		else
			fill_rect(left + 6, ry, panel_w - 12, line_h - 2, 26, 32, 48, 225);

		hud_text_rgb(left + 12, ry + 3, 255, 255, 255, list[idx].name, 34);
	}

	fill_rect(left + 2, top + panel_h - ftr_h, panel_w - 4, 2, 90, 100, 130, 255);
	hud_text_rgb(left + 8, top + panel_h - ftr_h + 4, 150, 235, 150, ftr, 36);
}

static void draw_osk(void)
{
	int cellw = RF_W / 11;
	int cellh = 34;
	int hdr = 22;
	int panel_h = hdr + cellh * 4 + 8;
	int top = RF_H - panel_h;
	int i, j;

	fill_rect(0, top, RF_W, panel_h, 14, 18, 30, 245);
	fill_rect(0, top, RF_W, 2, 175, 155, 100, 255);
	hud_text_rgb(4, top + 4, 240, 230, 150, "OSK L:Off A:Key B:Del Y:Spc X:Ent", 39);

	for (i = 0; i < 4; i++)
	{
		for (j = 0; j < 11; j++)
		{
			const osk_key_t *k = &osk_rows[i][j];
			int rx = j * cellw + 2;
			int ry = top + hdr + i * cellh + 2;
			int rw = cellw - 3;
			int rh = cellh - 4;
			char lab[8];
			int ch = k->ch;

			if (i == osk_r && j == osk_c)
				fill_rect(rx, ry, rw, rh, 65, 120, 220, 255);
			else
				fill_rect(rx, ry, rw, rh, 36, 44, 62, 255);

			if (ch >= 'a' && ch <= 'z' && osk_shift)
				sprintf(lab, "%c", ch - 'a' + 'A');
			else
			{
				strncpy(lab, k->lab, sizeof(lab) - 1);
				lab[sizeof(lab) - 1] = '\0';
			}
			hud_text_rgb(rx + 4, ry + (rh - hud_ch) / 2, 255, 255, 255, lab, 3);
		}
	}
}

static void draw_help(void)
{
	int left = 8, top = 12;
	int pw = RF_W - 16, ph = RF_H - 24;
	int y, i;
	static const char *lines[] = {
		"ZANGBAND+ HANDHELD CONTROLS",
		"",
		"D-pad     Move (8-way w/ chording)",
		"Hold L+D  45-deg Diagonal Move!",
		"Hold R+D  Auto-Run / Sprint!",
		"A         Smart Action (see HUD!)",
		"          Stairs/Loot/Door/Trap/Hit",
		"B         Cancel / Escape / No",
		"Y         Graphical Inv & Equip",
		"X         Look around (l)",
		"Tap L     On-Screen Keyboard",
		"Tap R     All Commands (paged)",
		"Select    Actions/Spells/Map/Char",
		"Start     System (Iso/Zoom/Save)",
		"",
		"In Inventory / Shops / Spells:",
		"  U/D:Pick  L/R:Tab  A:Use  X:Info",
		"  No keyboard needed!",
		"",
		"Press A / B / Select to close",
		NULL
	};

	fill_rect(left, top, pw, ph, 12, 16, 28, 248);
	draw_box(left, top, pw, ph, 180, 160, 100, 255);
	y = top + 10;
	for (i = 0; lines[i]; i++)
	{
		if (i == 0)
			hud_text_rgb(left + 10, y, 250, 225, 120, lines[i], 36);
		else
			hud_text_rgb(left + 10, y, 225, 232, 245, lines[i], 36);
		y += 20;
	}
}

static void render_level_transition(void)
{
	int left = 18, top = MAP_Y0 + 78, pw = RF_W - 36, ph = 200;
	char hdr[64], row0[84];
	dvg_tile_t st;

	fill_rect(0, MAP_Y0, RF_W, MAP_H, 12, 15, 24, 255);
	fill_rect(left, top, pw, ph, 18, 24, 38, 252);
	draw_box(left, top, pw, ph, 200, 175, 105, 255);

	/* Stairs icon from Gervais 2001 tile sheet */
	if (dvg_loaded)
	{
		st = (p_ptr->depth == 0) ? feat_dvg_lit[FEAT_LESS] : feat_dvg_lit[FEAT_MORE];
		fill_rect(left + 14, top + 16, 36, 68, 26, 34, 52, 255);
		draw_box(left + 14, top + 16, 36, 68, 135, 145, 170, 255);
		if (st.valid)
			blit_dvg_tile(st.row, st.col, left + 16, top + 18, 32, 64, 255, 255, 255);
	}

	if (p_ptr->depth == 0)
		strcpy(hdr, "Ascending to Town");
	else
		sprintf(hdr, "Dungeon Depth %d'", (int)p_ptr->depth * 50);

	hud_text_rgb(left + 58, top + 24, 250, 230, 140, hdr, 27);
	hud_text_rgb(left + 58, top + 48, 185, 205, 230,
	             p_ptr->depth == 0 ? "Returning to the surface..." : "Entering new level...", 27);

	fill_rect(left + 8, top + 96, pw - 16, 2, 95, 105, 130, 255);

	extract_row0(row0, sizeof(row0));
	if (row0[0])
	{
		hud_text_rgb(left + 14, top + 108, 255, 245, 170, row0, 32);
		if (strlen(row0) > 32)
			hud_text_rgb(left + 14, top + 128, 255, 245, 170, row0 + 32, 32);
	}
	else
	{
		cptr m0 = message_str(0);
		if (m0 && m0[0])
			hud_text_rgb(left + 14, top + 108, 235, 240, 250, m0, 32);
	}

	hud_text_rgb(left + 14, top + ph - 26, 150, 235, 150, "Press A to continue", 32);
}

static void present_all(void)
{
	char hdr[64];
	Uint32 now;
	if (!ren) return;

	/* Guarantee >=18ms since last FBIOPAN_DISPLAY so JZ4760B LCDC finishes scanning
	 * the previous page before GC200 draws to the backbuffer (eliminates full-screen blips!). */
	now = SDL_GetTicks();
	if (last_present_ms > 0 && (now - last_present_ms) < 18)
		SDL_Delay(18 - (now - last_present_ms));
	pending_redraw = 0;

	if (rf_view_mode != VIEW_ASCII && rf_active_store != NULL && p_ptr)
	{
		draw_graphical_store();
	}
	else if (is_map_graphical_active())
	{
		if (rf_view_mode <= VIEW_ISO_BLUE)
			render_iso_map();
		else
			render_gervais_map();

		render_minimap();
		render_tk_hud();
		if (mod_y_held && ui_mode == UI_NONE)
			draw_quick_wheel();
	}
	else if (rf_view_mode != VIEW_ASCII && character_generated &&
	         p_ptr && p_ptr->state.playing && !character_icky)
	{
		/* Seamless ZAngband+ level-transition screen (stairs up/down) -- zero ASCII flash! */
		if (!dvg_loaded) load_dvg_atlas();
		render_level_transition();
		render_tk_hud();
	}
	else if (rf_view_mode != VIEW_ASCII && is_title_screen_active())
	{
		draw_graphical_title();
	}
	else
	{
		render_terminal_screen();
	}

	if (ui_mode == UI_OSK)
		draw_osk();
	else if (ui_mode == UI_STORE_INFO && rf_active_store)
	{
		object_type *so = store_get_item_at(store_sel, NULL);
		if (so)
		{
			char sdesc[96];
			long pr = (rf_active_store->type == BUILD_STORE_HOME) ? 0L
			          : (store_tab == 0 ? (long)price_item(so, FALSE) : (long)so->temp_cost);
			object_desc(sdesc, so, TRUE, 3, sizeof(sdesc));
			draw_graphical_obj_card(so, sdesc, tval_to_attr[so->tval % 128], -1, pr,
			                        "Press A / B to return to shop");
		}
	}
	else if (ui_mode == UI_INVEN)
		draw_graphical_inventory();
	else if (ui_mode == UI_ITEM_ACT)
	{
		draw_graphical_inventory();
		draw_graphical_item_actions();
	}
	else if (ui_mode == UI_ITEM_INFO)
	{
		if (ui_info_from_floor && ui_floor_sel >= 0 && ui_floor_sel < ui_floor_n)
		{
			ui_floor_item_t *fi = &ui_floor_list[ui_floor_sel];
			draw_graphical_floor_loot();
			draw_graphical_obj_card(fi->o_ptr, fi->desc, fi->attr, -1, 0L,
			                        "Press A / B to return");
		}
		else
		{
			draw_graphical_inventory();
			draw_graphical_item_info();
		}
	}
	else if (ui_mode == UI_SPELL)
		draw_graphical_spellbook();
	else if (ui_mode == UI_FLOOR)
		draw_graphical_floor_loot();
	else if (ui_mode == UI_OVERMAP)
		draw_graphical_overmap();
	else if (ui_mode == UI_BIND_WHEEL)
		draw_bind_wheel();
	else if (ui_mode == UI_MON_INFO)
		draw_graphical_mon_info();
	else if (ui_mode == UI_MSGLOG)
		draw_graphical_msglog();
	else if (ui_mode == UI_TITLE_NEW)
		draw_title_new_hero();
	else if (ui_mode == UI_TITLE_DEL)
		draw_title_del_confirm();
	else if (ui_mode == UI_CHARSHEET)
		draw_graphical_charsheet();
	else if (ui_mode == UI_KNOWLEDGE)
		draw_graphical_knowledge();
	else if (ui_mode == UI_ACTION)
		draw_list_panel("EXPLORE & HERO (Sel/B:Close)", "A:Run  U/D:Move",
		                cmds_action, n_action, list_sel);
	else if (ui_mode == UI_SYS)
	{
		build_sys_menu();
		draw_list_panel("SYSTEM (Start/B:Close)", "A/L/R:Toggle  U/D:Move",
		                cmds_sys_live, n_sys_live, list_sel);
	}
	else if (ui_mode == UI_CMD)
	{
		sprintf(hdr, "CMDS %d/%d: %s",
		        cmd_page + 1, n_cmd_pages, cmd_pages[cmd_page].title);
		draw_list_panel(hdr, "A:Run  L/R:Page  R/B:Close",
		                cmd_pages[cmd_page].items, cmd_pages[cmd_page].n, list_sel);
	}
	else if (ui_mode == UI_HELP)
		draw_help();

	SDL_RenderPresent(ren);
	last_present_ms = SDL_GetTicks();
}

/* ------------------------------------------------------------------ */
/* Menu Actions & Caves of Qud-Style Input                            */
/* ------------------------------------------------------------------ */

static void cycle_view_mode(int dir)
{
	rf_view_mode = (rf_view_mode + VIEW_COUNT + dir) % VIEW_COUNT;
	if (rf_view_mode <= VIEW_ISO_BLUE)
		load_iso_style(rf_view_mode);
	rf_save_prefs();
}

static void cycle_zoom(int dir)
{
	rf_zoom = (rf_zoom + ZOOM_COUNT + dir) % ZOOM_COUNT;
	rf_save_prefs();
}

static void cycle_scale(int dir)
{
	int tries = rf_n_scales;
	do
	{
		rf_scale = (rf_scale + rf_n_scales + dir) % rf_n_scales;
		if (apply_display_scale()) break;
	} while (--tries > 0);
}

static void osk_activate(void)
{
	int ch = osk_rows[osk_r][osk_c].ch;
	if (ch == -1) { push_key('\b'); return; }
	if (ch == -2) { push_key('\r'); return; }
	if (ch == -3) { push_key(' '); return; }
	if (ch == -4) { osk_shift = !osk_shift; present_all(); return; }
	if (osk_shift && ch >= 'a' && ch <= 'z') ch = ch - 'a' + 'A';
	push_key(ch);
	if (osk_shift && ch >= 'A' && ch <= 'Z')
	{
		osk_shift = 0;
		present_all();
	}
}

static void run_cmd(const cmd_item_t *c)
{
	if (!c) return;

	if (c->ch == ACT_VIEW)    { cycle_view_mode(+1); present_all(); return; }
	if (c->ch == ACT_ZOOM)    { cycle_zoom(+1);      present_all(); return; }
	if (c->ch == ACT_MINIMAP) { rf_minimap = !rf_minimap; rf_save_prefs(); present_all(); return; }
	if (c->ch == ACT_ISOPAD)  { rf_isopad = !rf_isopad;   rf_save_prefs(); present_all(); return; }
	if (c->ch == ACT_SCALE)   { cycle_scale(+1);     present_all(); return; }
	if (c->ch == ACT_SFX)     { rf_sfx = !rf_sfx; if (rf_sfx) { sfx_init(); sfx_trigger(SOUND_BUY); } rf_save_prefs(); present_all(); return; }
	if (c->ch == ACT_HELP)    { ui_mode = UI_HELP;   present_all(); return; }
	if (c->ch == ACT_AUTOEXP) { start_auto_explore(); return; }
	if (c->ch == ACT_MSGLOG)  { open_graphical_msglog(); return; }
	if (c->ch == ACT_MONINFO) { open_graphical_mon_info(0); return; }
	if (c->ch == ACT_INVEN)   { open_graphical_inventory(0); return; }
	if (c->ch == ACT_EQUIP)   { open_graphical_inventory(1); return; }
	if (c->ch == ACT_CHAR)
	{
		if (p_ptr && character_dungeon)
		{
			ui_char_tab = 0;
			ui_mode = UI_CHARSHEET;
			present_all();
		}
		else
		{
			ui_mode = UI_NONE;
			present_all();
			push_key('C');
		}
		return;
	}
	if (c->ch == ACT_MUTATIONS)
	{
		if (p_ptr && character_dungeon)
		{
			ui_char_tab = 2;
			ui_mut_sel = 0;
			ui_mode = UI_CHARSHEET;
			present_all();
		}
		else
		{
			ui_mode = UI_NONE;
			present_all();
			push_key('U');
		}
		return;
	}
	if (c->ch == ACT_POWERS)
	{
		open_graphical_spells(2);
		return;
	}
	if (c->ch == ACT_KNOWLEDGE)
	{
		if (p_ptr && character_dungeon)
		{
			if (!dvg_loaded) load_dvg_atlas();
			build_game_tile_maps();
			ui_know_tab = 0;
			ui_know_sel = 0;
			rebuild_ui_knowledge();
			ui_mode = UI_KNOWLEDGE;
			present_all();
		}
		else
		{
			ui_mode = UI_NONE;
			present_all();
			push_key('~');
		}
		return;
	}
	if (c->ch == ACT_REST_FULL)
	{
		ui_mode = UI_NONE;
		present_all();
		push_key('R');
		push_key('*');
		push_key('\r');
		return;
	}
	if (c->ch == ACT_PICKUP)
	{
		ui_mode = UI_NONE;
		present_all();
		if (p_ptr && character_dungeon && in_bounds2(p_ptr->px, p_ptr->py) &&
		    area(p_ptr->px, p_ptr->py)->o_idx > 0 &&
		    o_list[area(p_ptr->px, p_ptr->py)->o_idx].next_o_idx != 0)
			open_graphical_floor();
		else
			push_key(always_pickup ? ',' : 'g');
		return;
	}
	if (c->ch == ACT_OVERMAP) { open_graphical_overmap(); return; }
	if (c->ch == ACT_SPELL)   { open_graphical_spells(0); return; }
	if (c->ch == ACT_QCAST)
	{
		if (qcast_book && qcast_spell)
		{
			ui_mode = UI_NONE;
			present_all();
			push_key('m');
			push_key(qcast_book);
			push_key(qcast_spell);
		}
		else
		{
			open_graphical_spells(0);
		}
		return;
	}

	ui_mode = UI_NONE;
	present_all();
	if (c->ctrl) push_ctrl(c->ch);
	else if (c->ch) push_key(c->ch);
}

static char compute_dpad_dir(SDL_Keycode k)
{
	const Uint8 *st = SDL_GetKeyboardState(NULL);
	int up    = (k == SDLK_UP)    || st[SDL_SCANCODE_UP];
	int down  = (k == SDLK_DOWN)  || st[SDL_SCANCODE_DOWN];
	int left  = (k == SDLK_LEFT)  || st[SDL_SCANCODE_LEFT];
	int right = (k == SDLK_RIGHT) || st[SDL_SCANCODE_RIGHT];

	/* 1. Direct D-pad chorded diagonals */
	if (up && left)    return '7';
	if (up && right)   return '9';
	if (down && left)  return '1';
	if (down && right) return '3';

	/* 2. Hold L + D-pad = 45-degree rotated diagonal movement (Qud style) */
	if (mod_l_held)
	{
		mod_l_used = 1;
		if (k == SDLK_UP)    return '7'; /* NW */
		if (k == SDLK_RIGHT) return '9'; /* NE */
		if (k == SDLK_DOWN)  return '3'; /* SE */
		if (k == SDLK_LEFT)  return '1'; /* SW */
	}

	/* 3. Optional Iso-Aligned D-pad mode */
	if (rf_isopad && is_map_graphical_active() && rf_view_mode <= VIEW_ISO_BLUE)
	{
		if (k == SDLK_UP)    return '7';
		if (k == SDLK_DOWN)  return '3';
		if (k == SDLK_LEFT)  return '1';
		if (k == SDLK_RIGHT) return '9';
	}

	/* 4. Standard cardinal */
	if (k == SDLK_UP)    return '8';
	if (k == SDLK_DOWN)  return '2';
	if (k == SDLK_LEFT)  return '4';
	if (k == SDLK_RIGHT) return '6';
	return 0;
}

static void handle_key_up(SDL_Keysym ks)
{
	SDL_Keycode k = ks.sym;

	/* L release: if not used as diagonal modifier, toggle OSK */
	if (k == SDLK_TAB)
	{
		int was_used = mod_l_used;
		mod_l_held = 0;
		mod_l_used = 0;
		if (!was_used)
		{
			ui_mode = (ui_mode == UI_OSK) ? UI_NONE : UI_OSK;
		}
		present_all();
		return;
	}

	/* R release: if not used as Auto-Run modifier, toggle All Commands */
	if (k == SDLK_BACKSPACE)
	{
		int was_used = mod_r_used;
		mod_r_held = 0;
		mod_r_used = 0;
		if (!was_used)
		{
			if (ui_mode == UI_CMD)
				ui_mode = UI_NONE;
			else
			{
				ui_mode = UI_CMD;
				list_sel = 0;
				cmd_page = 0;
			}
		}
		present_all();
		return;
	}
	/* Y release: if not used as Quick-Wheel modifier, open Graphical Inventory! */
	if (k == SDLK_LSHIFT)
	{
		if (mod_y_held)
		{
			int was_used = mod_y_used;
			mod_y_held = 0;
			mod_y_used = 0;
			if (!was_used && is_map_graphical_active() && p_ptr->cmd.inkey_flag)
				open_graphical_inventory(0);
			else
				present_all();
		}
		return;
	}
}

static void handle_key(SDL_Keysym ks, int is_repeat)
{
	SDL_Keycode k = ks.sym;
	static Uint32 last_tog = 0;
	Uint32 now = SDL_GetTicks();
	int debounced = (now - last_tog >= 180);

	/* Any key immediately cancels active Auto-Explore / Map Auto-Travel! */
	if (auto_mode != AUTO_NONE)
	{
		stop_auto_move();
		present_all();
		return;
	}

	/* Hold-Y Visual Quick-Action Wheel D-pad fire */
	if (mod_y_held && ui_mode == UI_NONE &&
	    (k == SDLK_UP || k == SDLK_RIGHT || k == SDLK_DOWN || k == SDLK_LEFT))
	{
		int slot = (k == SDLK_UP) ? 0 : (k == SDLK_RIGHT) ? 1 : (k == SDLK_DOWN) ? 2 : 3;
		if (!is_repeat)
		{
			mod_y_used = 1;
			mod_y_held = 0;
			present_all();
			fire_wheel_slot(slot);
		}
		return;
	}

	/* Graphical Title Screen Controls (Multi-Save Picker + New Character) */
	if (ui_mode == UI_NONE && rf_view_mode != VIEW_ASCII && is_title_screen_active())
	{
		int total = title_save_n + 1;
		if (!title_saves_scanned) { scan_title_saves(); total = title_save_n + 1; }

		if (k == SDLK_UP && total > 0)
		{
			title_sel = (title_sel > 0) ? (title_sel - 1) : (total - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN && total > 0)
		{
			title_sel = (title_sel + 1 < total) ? (title_sel + 1) : 0;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_LCTRL)
		{
			if (title_sel < title_save_n)
			{
				/* Load selected saved character! */
				strncpy(player_name, title_saves[title_sel].disp_name, sizeof(player_name) - 1);
				player_name[sizeof(player_name) - 1] = '\0';
				path_build(savefile, sizeof(savefile), ANGBAND_DIR_SAVE,
				           title_saves[title_sel].filename);
				sfx_trigger(SOUND_BUY);
				push_key(' ');
			}
			else
			{
				/* Open Name Your New Hero screen */
				title_pick_random_name();
				new_name_r = 3;
				new_name_c = 0;
				ui_mode = UI_TITLE_NEW;
				present_all();
			}
			return;
		}
		if (!is_repeat && k == SDLK_SPACE && title_sel < title_save_n)
		{
			ui_mode = UI_TITLE_DEL;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_TAB)
		{
			title_show_credits = 1;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_RETURN && debounced)
		{
			last_tog = now;
			ui_mode = UI_SYS;
			list_sel = 0;
			present_all();
			return;
		}
		return;
	}

	/* ---- Title: Name Your New Hero ---- */
	if (ui_mode == UI_TITLE_NEW)
	{
		static const char *rows[3] = {
			"ABCDEFGHIJ",
			"KLMNOPQRST",
			"UVWXYZ-_< "
		};
		int launch = 0;
		if (k == SDLK_UP)
		{
			new_name_r = (new_name_r > 0) ? (new_name_r - 1) : 3;
			if (new_name_r == 3 && new_name_c > 2) new_name_c = 2;
			present_all();
			return;
		}
		if (k == SDLK_DOWN)
		{
			new_name_r = (new_name_r < 3) ? (new_name_r + 1) : 0;
			if (new_name_r == 3 && new_name_c > 2) new_name_c = 2;
			present_all();
			return;
		}
		if (k == SDLK_LEFT)
		{
			int maxc = (new_name_r == 3) ? 2 : 9;
			new_name_c = (new_name_c > 0) ? (new_name_c - 1) : maxc;
			present_all();
			return;
		}
		if (k == SDLK_RIGHT)
		{
			int maxc = (new_name_r == 3) ? 2 : 9;
			new_name_c = (new_name_c < maxc) ? (new_name_c + 1) : 0;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_LSHIFT)
		{
			title_pick_random_name();
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_SPACE)
		{
			launch = 1;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN))
		{
			if (new_name_r == 3)
			{
				if (new_name_c == 0) launch = 1;
				else if (new_name_c == 1) { title_pick_random_name(); present_all(); return; }
				else
				{
					int len = (int)strlen(new_hero_name);
					if (len > 0) new_hero_name[len - 1] = '\0';
					present_all();
					return;
				}
			}
			else
			{
				char ch = rows[new_name_r][new_name_c];
				int len = (int)strlen(new_hero_name);
				if (ch == '<')
				{
					if (len > 0) new_hero_name[len - 1] = '\0';
				}
				else if (ch != ' ' && len < 14)
				{
					if (len > 0 && ch >= 'A' && ch <= 'Z')
						ch = (char)(ch - 'A' + 'a');
					new_hero_name[len] = ch;
					new_hero_name[len + 1] = '\0';
				}
				present_all();
				return;
			}
		}
		if (launch)
		{
			if (!new_hero_name[0]) title_pick_random_name();
			strncpy(player_name, new_hero_name, sizeof(player_name) - 1);
			player_name[sizeof(player_name) - 1] = '\0';
			process_player_name(TRUE);
			ui_mode = UI_NONE;
			sfx_trigger(SOUND_LEVEL);
			push_key(' ');
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		return;
	}

	/* ---- Title: Delete Save Confirmation ---- */
	if (ui_mode == UI_TITLE_DEL)
	{
		if (!is_repeat && k == SDLK_LCTRL)
		{
			if (title_sel >= 0 && title_sel < title_save_n)
			{
				char full[1024];
				path_build(full, sizeof(full), ANGBAND_DIR_SAVE, title_saves[title_sel].filename);
				remove(full);
				sfx_trigger(SOUND_DROP);
				scan_title_saves();
			}
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		return;
	}

	/* L press: arm diagonal modifier (toggles OSK on tap release) */
	if (k == SDLK_TAB)
	{
		if (is_repeat) return;
		if (ui_mode != UI_NONE)
		{
			mod_l_held = 0; mod_l_used = 1;
			ui_mode = (ui_mode == UI_OSK) ? UI_NONE : UI_OSK;
			present_all();
			return;
		}
		mod_l_held = 1;
		mod_l_used = 0;
		present_all();
		return;
	}

	/* R press: arm Auto-Run modifier (toggles Commands on tap release) */
	if (k == SDLK_BACKSPACE)
	{
		if (is_repeat) return;
		if (ui_mode != UI_NONE)
		{
			mod_r_held = 0; mod_r_used = 1;
			if (ui_mode == UI_CMD) ui_mode = UI_NONE;
			else { ui_mode = UI_CMD; list_sel = 0; cmd_page = 0; }
			present_all();
			return;
		}
		mod_r_held = 1;
		mod_r_used = 0;
		present_all();
		return;
	}

	/* ---- Bind Y-Wheel Slot Picker ---- */
	if (ui_mode == UI_BIND_WHEEL)
	{
		int slot = -1;
		if (k == SDLK_UP)    slot = 0;
		if (k == SDLK_RIGHT) slot = 1;
		if (k == SDLK_DOWN)  slot = 2;
		if (k == SDLK_LEFT)  slot = 3;
		if (slot >= 0)
		{
			wheel_slots[slot] = wheel_pending_bind;
			rf_save_prefs();
			sfx_trigger(SOUND_STUDY);
			ui_mode = wheel_bind_return;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_SPACE)
		{
			memset(wheel_slots, 0, sizeof(wheel_slots));
			rf_save_prefs();
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = wheel_bind_return;
			present_all();
		}
		return;
	}

	/* ---- Graphical Monster Lore Card ---- */
	if (ui_mode == UI_MON_INFO)
	{
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_LALT ||
		                   k == SDLK_ESCAPE || k == SDLK_SPACE || k == SDLK_LSHIFT))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- Graphical Message Log ---- */
	if (ui_mode == UI_MSGLOG)
	{
		if (k == SDLK_UP && ui_msg_scroll > 0)
		{
			ui_msg_scroll--;
			present_all();
			return;
		}
		if (k == SDLK_DOWN && ui_msg_scroll < 40)
		{
			ui_msg_scroll++;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- Graphical Store Item Info Card ---- */
	if (ui_mode == UI_STORE_INFO)
	{
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_LALT ||
		                   k == SDLK_ESCAPE || k == SDLK_SPACE))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- Graphical Knowledge & Progress Hub (5 Tabs) ---- */
	if (ui_mode == UI_KNOWLEDGE)
	{
		if (!is_repeat && (k == SDLK_LEFT || k == SDLK_TAB))
		{
			ui_know_tab = (ui_know_tab + 4) % 5;
			ui_know_sel = 0;
			rebuild_ui_knowledge();
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_RIGHT || k == SDLK_BACKSPACE))
		{
			ui_know_tab = (ui_know_tab + 1) % 5;
			ui_know_sel = 0;
			rebuild_ui_knowledge();
			present_all();
			return;
		}
		if (k == SDLK_UP && ui_know_n > 0)
		{
			ui_know_sel = (ui_know_sel > 0) ? (ui_know_sel - 1) : (ui_know_n - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN && ui_know_n > 0)
		{
			ui_know_sel = (ui_know_sel + 1) % ui_know_n;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN) && ui_know_n > 0 && ui_know_tab == 1)
		{
			int ridx = ui_know_rows[ui_know_sel].mon_ridx;
			if (ridx > 0)
			{
				ui_mon_ridx = ridx;
				ui_mode = UI_MON_INFO;
				present_all();
				return;
			}
		}
		if (!is_repeat && k == SDLK_SPACE) /* X = Full ASCII Knowledge (~) */
		{
			ui_mode = UI_NONE;
			present_all();
			push_key('~');
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- Graphical Spellbook & Powers Overlay (3 Tabs: Cast | Study | Powers) ---- */
	if (ui_mode == UI_SPELL)
	{
		int cnt = (ui_spell_tab == 2) ? ui_power_n : ui_spell_n;
		if (k == SDLK_UP && cnt > 0)
		{
			ui_spell_sel = (ui_spell_sel > 0) ? (ui_spell_sel - 1) : (cnt - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN && cnt > 0)
		{
			ui_spell_sel = (ui_spell_sel + 1 < cnt) ? (ui_spell_sel + 1) : 0;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LEFT || k == SDLK_TAB))
		{
			ui_spell_tab = (ui_spell_tab + 2) % 3;
			ui_spell_sel = 0;
			if (ui_spell_tab == 2) rebuild_ui_powers(); else rebuild_ui_spells();
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_RIGHT || k == SDLK_BACKSPACE))
		{
			ui_spell_tab = (ui_spell_tab + 1) % 3;
			ui_spell_sel = 0;
			if (ui_spell_tab == 2) rebuild_ui_powers(); else rebuild_ui_spells();
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_LSHIFT && cnt > 0 && (ui_spell_tab == 0 || ui_spell_tab == 2))
		{
			memset(&wheel_pending_bind, 0, sizeof(wheel_pending_bind));
			if (ui_spell_tab == 0)
			{
				ui_spell_t *sp = &ui_spells[ui_spell_sel];
				wheel_pending_bind.kind = WHEEL_SPELL;
				wheel_pending_bind.spell_realm = sp->realm;
				wheel_pending_bind.spell_idx = sp->spell_idx;
				strncpy(wheel_pending_bind.label, sp->name, sizeof(wheel_pending_bind.label) - 1);
			}
			else
			{
				ui_power_t *pw_p = &ui_powers[ui_spell_sel];
				wheel_pending_bind.kind = WHEEL_POWER;
				wheel_pending_bind.spell_realm = pw_p->is_racial ? 0 : 1;
				wheel_pending_bind.spell_idx = (int)pw_p->mut_mask;
				strncpy(wheel_pending_bind.label, pw_p->name, sizeof(wheel_pending_bind.label) - 1);
			}
			wheel_bind_return = UI_SPELL;
			ui_mode = UI_BIND_WHEEL;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN) && cnt > 0)
		{
			if (ui_spell_tab == 2)
			{
				char pch = ui_powers[ui_spell_sel].letter;
				ui_mode = UI_NONE;
				present_all();
				push_key('U');
				push_key(pch);
			}
			else
			{
				ui_spell_t sp = ui_spells[ui_spell_sel];
				ui_mode = UI_NONE;
				present_all();
				if (ui_spell_tab == 0)
				{
					qcast_book = sp.book_slot;
					qcast_spell = sp.spell_ch;
					strncpy(qcast_name, sp.name, sizeof(qcast_name) - 1);
					qcast_name[sizeof(qcast_name) - 1] = '\0';
					push_key('m');
					push_key(sp.book_slot);
					push_key(sp.spell_ch);
				}
				else
				{
					push_key('G');
					push_key(sp.book_slot);
					push_key(sp.spell_ch);
				}
			}
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		return;
	}

	/* ---- Graphical Floor Pile Loot Overlay ---- */
	if (ui_mode == UI_FLOOR)
	{
		if (k == SDLK_UP && ui_floor_n > 0)
		{
			ui_floor_sel = (ui_floor_sel > 0) ? (ui_floor_sel - 1) : (ui_floor_n - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN && ui_floor_n > 0)
		{
			ui_floor_sel = (ui_floor_sel + 1 < ui_floor_n) ? (ui_floor_sel + 1) : 0;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_SPACE && ui_floor_n > 0)
		{
			ui_info_from_floor = 1;
			ui_mode = UI_ITEM_INFO;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_LSHIFT && ui_floor_n > 0)
		{
			/* Y = Pick Up All */
			int i;
			ui_mode = UI_NONE;
			present_all();
			push_key(always_pickup ? ',' : 'g');
			if (!easy_floor && carry_query_flag)
			{
				for (i = 0; i < ui_floor_n; i++)
				{
					object_type *o = ui_floor_list[i].o_ptr;
					if (o && o->tval != TV_GOLD && !auto_pickup_okay(o) && inven_carry_okay(o))
						push_key('y');
				}
			}
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN) && ui_floor_n > 0)
		{
			int sel = ui_floor_sel;
			int i;
			ui_mode = UI_NONE;
			present_all();
			push_key(always_pickup ? ',' : 'g');
			if (easy_floor)
			{
				push_key((char)I2A(sel));
				if (carry_query_flag) push_key('y');
			}
			else if (carry_query_flag)
			{
				for (i = 0; i < ui_floor_n; i++)
				{
					object_type *o = ui_floor_list[i].o_ptr;
					if (o && o->tval != TV_GOLD && !auto_pickup_okay(o) && inven_carry_okay(o))
						push_key(i == sel ? 'y' : 'n');
				}
			}
			return;
		}
		if (!is_repeat && k == SDLK_BACKSPACE && ui_floor_n > 0)
		{
			/* R = Destroy selected floor item */
			int sel = ui_floor_sel;
			int i;
			ui_mode = UI_NONE;
			present_all();
			push_key(always_pickup ? ',' : 'g');
			if (easy_floor)
			{
				push_key((char)I2A(sel));
				if (carry_query_flag) push_key('k');
			}
			else if (carry_query_flag)
			{
				for (i = 0; i < ui_floor_n; i++)
				{
					object_type *o = ui_floor_list[i].o_ptr;
					if (o && o->tval != TV_GOLD && !auto_pickup_okay(o) && inven_carry_okay(o))
						push_key(i == sel ? 'k' : 'n');
				}
			}
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		return;
	}

	/* ---- Graphical Full-Screen Overhead Tactical Map ---- */
	if (ui_mode == UI_OVERMAP)
	{
		if (k == SDLK_UP)    { omap_pan_y -= 6; present_all(); return; }
		if (k == SDLK_DOWN)  { omap_pan_y += 6; present_all(); return; }
		if (k == SDLK_LEFT)  { omap_pan_x -= 6; present_all(); return; }
		if (k == SDLK_RIGHT) { omap_pan_x += 6; present_all(); return; }
		if (!is_repeat && k == SDLK_SPACE)
		{
			omap_pan_x = p_ptr->px;
			omap_pan_y = p_ptr->py;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_LCTRL)
		{
			/* A on Overhead Map -> BFS Auto-Travel to crosshair! */
			start_auto_travel(omap_pan_x, omap_pan_y);
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE || k == SDLK_RETURN))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- Graphical Item Info Card ---- */
	if (ui_mode == UI_ITEM_INFO)
	{
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_LALT ||
		                   k == SDLK_ESCAPE || k == SDLK_SPACE))
		{
			ui_mode = ui_info_from_floor ? UI_FLOOR : UI_INVEN;
			ui_info_from_floor = 0;
			present_all();
		}
		return;
	}

	/* ---- Graphical Item Action Picker ---- */
	if (ui_mode == UI_ITEM_ACT)
	{
		if (k == SDLK_UP && ui_iact_n > 0)
		{
			ui_iact_sel = (ui_iact_sel > 0) ? (ui_iact_sel - 1) : (ui_iact_n - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN && ui_iact_n > 0)
		{
			ui_iact_sel = (ui_iact_sel + 1 < ui_iact_n) ? (ui_iact_sel + 1) : 0;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN) && ui_iact_n > 0)
		{
			ui_iact_t act = ui_iacts[ui_iact_sel];
			ui_inv_item_t it = ui_inv_list[ui_inv_sel];
			if (act.cmd_ch == -1)
			{
				ui_info_from_floor = 0;
				ui_mode = UI_ITEM_INFO;
				present_all();
				return;
			}
			if (act.cmd_ch == -2)
			{
				char short_name[48];
				memset(&wheel_pending_bind, 0, sizeof(wheel_pending_bind));
				wheel_pending_bind.kind = WHEEL_ITEM;
				wheel_pending_bind.item_cmd = (it.equip_slot >= 0) ? 'A' : default_cmd_for_tval(it.o_ptr->tval);
				wheel_pending_bind.item_kidx = (int)it.o_ptr->k_idx;
				object_desc(short_name, it.o_ptr, FALSE, 0, sizeof(short_name));
				strncpy(wheel_pending_bind.label, short_name, sizeof(wheel_pending_bind.label) - 1);
				wheel_bind_return = UI_INVEN;
				ui_mode = UI_BIND_WHEEL;
				present_all();
				return;
			}
			if (act.cmd_ch == 'm' || act.cmd_ch == 'G')
			{
				open_graphical_spells(act.cmd_ch == 'G' ? 1 : 0);
				return;
			}
			ui_mode = UI_NONE;
			present_all();
			push_key(act.cmd_ch);
			if (act.need_slash) push_key('/');
			push_key(it.slot_ch);
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_INVEN;
			present_all();
			return;
		}
		return;
	}

	/* ---- Graphical Inventory & Equipment ---- */
	if (ui_mode == UI_INVEN)
	{
		if (k == SDLK_UP && ui_inv_n > 0)
		{
			ui_inv_sel = (ui_inv_sel > 0) ? (ui_inv_sel - 1) : (ui_inv_n - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN && ui_inv_n > 0)
		{
			ui_inv_sel = (ui_inv_sel + 1 < ui_inv_n) ? (ui_inv_sel + 1) : 0;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LEFT || k == SDLK_RIGHT))
		{
			ui_inv_tab = !ui_inv_tab;
			ui_inv_sel = 0;
			rebuild_ui_inventory();
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN) && ui_inv_n > 0)
		{
			build_item_actions(&ui_inv_list[ui_inv_sel]);
			ui_mode = UI_ITEM_ACT;
			present_all();
			return;
		}
		if (!is_repeat && k == SDLK_SPACE && ui_inv_n > 0)
		{
			ui_mode = UI_ITEM_INFO;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE || k == SDLK_LSHIFT))
		{
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		return;
	}

	/* ---- Graphical Character Sheet (3 Tabs: Overview | Eq/Flags | Mutations) ---- */
	if (ui_mode == UI_CHARSHEET)
	{
		if (!is_repeat && (k == SDLK_LEFT || k == SDLK_TAB))
		{
			ui_char_tab = (ui_char_tab + 2) % 3;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_RIGHT || k == SDLK_BACKSPACE))
		{
			ui_char_tab = (ui_char_tab + 1) % 3;
			present_all();
			return;
		}
		if (ui_char_tab == 2 && ui_mut_n > 0)
		{
			if (k == SDLK_UP)
			{
				ui_mut_sel = (ui_mut_sel > 0) ? (ui_mut_sel - 1) : (ui_mut_n - 1);
				present_all();
				return;
			}
			if (k == SDLK_DOWN)
			{
				ui_mut_sel = (ui_mut_sel + 1) % ui_mut_n;
				present_all();
				return;
			}
			if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN))
			{
				if (ui_muts[ui_mut_sel].power_ch)
				{
					char pch = ui_muts[ui_mut_sel].power_ch;
					ui_mode = UI_NONE;
					present_all();
					push_key('U');
					push_key(pch);
					return;
				}
			}
			if (!is_repeat && k == SDLK_LSHIFT && ui_muts[ui_mut_sel].power_ch)
			{
				ui_mut_entry_t *e = &ui_muts[ui_mut_sel];
				memset(&wheel_pending_bind, 0, sizeof(wheel_pending_bind));
				wheel_pending_bind.kind = WHEEL_POWER;
				wheel_pending_bind.spell_realm = (e->kind == 3) ? 0 : 1;
				wheel_pending_bind.spell_idx = (int)e->mask;
				strncpy(wheel_pending_bind.label, e->title, sizeof(wheel_pending_bind.label) - 1);
				wheel_bind_return = UI_CHARSHEET;
				ui_mode = UI_BIND_WHEEL;
				present_all();
				return;
			}
		}
		if (!is_repeat && k == SDLK_SPACE)
		{
			ui_mode = UI_NONE;
			present_all();
			push_key('C');
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_LALT ||
		                   k == SDLK_ESCAPE || k == SDLK_RETURN))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- OSK ---- */
	if (ui_mode == UI_OSK)
	{
		if (k == SDLK_UP)    { if (osk_r > 0) osk_r--; present_all(); return; }
		if (k == SDLK_DOWN)  { if (osk_r < 3) osk_r++; present_all(); return; }
		if (k == SDLK_LEFT)  { if (osk_c > 0) osk_c--; present_all(); return; }
		if (k == SDLK_RIGHT) { if (osk_c < 10) osk_c++; present_all(); return; }
		if (k == SDLK_LCTRL || k == SDLK_RETURN) { osk_activate(); present_all(); return; }
		if (k == SDLK_LALT)   { push_key('\b'); return; }
		if (k == SDLK_LSHIFT) { push_key(' '); return; }
		if (k == SDLK_SPACE)  { push_key('\r'); return; }
		if (k == SDLK_ESCAPE) { ui_mode = UI_NONE; present_all(); return; }
		return;
	}

	/* ---- HELP ---- */
	if (ui_mode == UI_HELP)
	{
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_LALT || k == SDLK_ESCAPE ||
		                   k == SDLK_RETURN || k == SDLK_SPACE))
		{
			ui_mode = UI_NONE;
			present_all();
		}
		return;
	}

	/* ---- ACTION / CMD / SYS lists ---- */
	if (ui_mode == UI_ACTION || ui_mode == UI_CMD || ui_mode == UI_SYS)
	{
		const cmd_item_t *list = cmds_action;
		int n = n_action;

		if (ui_mode == UI_CMD)
		{
			list = cmd_pages[cmd_page].items;
			n = cmd_pages[cmd_page].n;
		}
		else if (ui_mode == UI_SYS)
		{
			list = cmds_sys_live;
			n = n_sys_live;
		}

		if (k == SDLK_UP)
		{
			list_sel = (list_sel > 0) ? (list_sel - 1) : (n - 1);
			present_all();
			return;
		}
		if (k == SDLK_DOWN)
		{
			list_sel = (list_sel + 1 < n) ? (list_sel + 1) : 0;
			present_all();
			return;
		}
		if (ui_mode == UI_SYS && (k == SDLK_LEFT || k == SDLK_RIGHT))
		{
			int dir = (k == SDLK_RIGHT) ? +1 : -1;
			if (list[list_sel].ch == ACT_VIEW)    { cycle_view_mode(dir); present_all(); return; }
			if (list[list_sel].ch == ACT_ZOOM)    { cycle_zoom(dir);      present_all(); return; }
			if (list[list_sel].ch == ACT_MINIMAP) { rf_minimap = !rf_minimap; rf_save_prefs(); present_all(); return; }
			if (list[list_sel].ch == ACT_ISOPAD)  { rf_isopad = !rf_isopad;   rf_save_prefs(); present_all(); return; }
			if (list[list_sel].ch == ACT_SCALE)   { cycle_scale(dir);     present_all(); return; }
			if (list[list_sel].ch == ACT_SFX)     { rf_sfx = !rf_sfx; if (rf_sfx) { sfx_init(); sfx_trigger(SOUND_BUY); } rf_save_prefs(); present_all(); return; }
		}
		if (ui_mode == UI_CMD && k == SDLK_LEFT)
		{
			cmd_page = (cmd_page + n_cmd_pages - 1) % n_cmd_pages;
			list_sel = 0;
			present_all();
			return;
		}
		if (ui_mode == UI_CMD && k == SDLK_RIGHT)
		{
			cmd_page = (cmd_page + 1) % n_cmd_pages;
			list_sel = 0;
			present_all();
			return;
		}
		if (!is_repeat && (k == SDLK_LCTRL || k == SDLK_RETURN))
		{
			run_cmd(&list[list_sel]);
			return;
		}
		if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
		{
			ui_mode = UI_NONE;
			present_all();
			return;
		}
		return;
	}

	/* ---- No overlay active ---- */

	/* Native Graphical Store Input (when inside any Town Shop or Home!) */
	if (rf_view_mode != VIEW_ASCII && rf_active_store != NULL && p_ptr)
	{
		char row0[84];
		int total = store_get_list_count();
		extract_row0(row0, sizeof(row0));

		/* Start still opens System menu */
		if (k == SDLK_RETURN && !is_repeat && debounced && p_ptr->cmd.inkey_flag)
		{
			last_tog = now;
			ui_mode = UI_SYS;
			list_sel = 0;
			present_all();
			return;
		}

		/* If store is waiting on a sub-prompt (confirm [y/n], quantity, -more-), route A/B cleanly */
		if (!p_ptr->cmd.inkey_flag)
		{
			if (!is_repeat && k == SDLK_LCTRL)
			{
				if (is_yn_prompt(row0)) push_key('y');
				else if (strstr(row0, "-more-")) push_key(' ');
				else push_key('\r');
				return;
			}
			if (!is_repeat && k == SDLK_LALT)
			{
				if (is_yn_prompt(row0)) push_key('n');
				else push_key(ESCAPE);
				return;
			}
		}
		else
		{
			if (k == SDLK_UP && total > 0)
			{
				store_sel = (store_sel > 0) ? (store_sel - 1) : (total - 1);
				if (store_tab == 0) p_ptr->state.store_top = (store_sel / 12) * 12;
				present_all();
				return;
			}
			if (k == SDLK_DOWN && total > 0)
			{
				store_sel = (store_sel + 1 < total) ? (store_sel + 1) : 0;
				if (store_tab == 0) p_ptr->state.store_top = (store_sel / 12) * 12;
				present_all();
				return;
			}
			if (!is_repeat && (k == SDLK_LEFT || k == SDLK_RIGHT))
			{
				store_tab = !store_tab;
				store_sel = 0;
				if (store_tab == 0) p_ptr->state.store_top = 0;
				present_all();
				return;
			}
			if (!is_repeat && k == SDLK_SPACE && total > 0)
			{
				ui_mode = UI_STORE_INFO;
				present_all();
				return;
			}
			if (!is_repeat && k == SDLK_LCTRL && total > 0)
			{
				char slot_ch = 'a';
				object_type *so = store_get_item_at(store_sel, &slot_ch);
				if (so)
				{
					if (store_tab == 0)
					{
						p_ptr->state.store_top = (store_sel / 12) * 12;
						push_key('g');
						push_key(slot_ch);
					}
					else if (rf_active_store->type == BUILD_STORE_HOME || so->temp_cost > 0)
					{
						push_key('d');
						push_key(slot_ch);
					}
				}
				return;
			}
			if (!is_repeat && (k == SDLK_LALT || k == SDLK_ESCAPE))
			{
				push_key(ESCAPE);
				return;
			}
			return;
		}
	}

	/* Select: Exploration & Hero Hub (Controls Help lives in Start -> Controls Help) */
	if (k == SDLK_ESCAPE)
	{
		if (is_repeat || !debounced) return;
		last_tog = now;
		ui_mode = UI_ACTION;
		list_sel = 0;
		present_all();
		return;
	}

	/* Start: System menu */
	if (k == SDLK_RETURN)
	{
		if (is_repeat || !debounced) return;
		last_tog = now;
		ui_mode = UI_SYS;
		list_sel = 0;
		present_all();
		return;
	}

	/* D-pad: 8-way Caves of Qud movement + Hold R Auto-Run */
	if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT)
	{
		char dir = compute_dpad_dir(k);
		if (dir)
		{
			if (mod_r_held && p_ptr && character_dungeon && !character_icky && p_ptr->cmd.inkey_flag)
			{
				mod_r_used = 1;
				push_key('.');
				push_key(dir);
			}
			else
			{
				push_key(dir);
			}
		}
		return;
	}

	/* A button: Hold R+A = Auto-Explore; otherwise Smart Context Action / Confirm */
	if (k == SDLK_LCTRL)
	{
		if (is_repeat) return;
		if (mod_r_held && is_map_graphical_active() && p_ptr->cmd.inkey_flag)
		{
			mod_r_used = 1;
			start_auto_explore();
			return;
		}
		if (is_map_graphical_active() && p_ptr->cmd.inkey_flag)
		{
			smart_act_t sa;
			get_smart_action(&sa);
			if (sa.key1 == -1)
			{
				open_graphical_floor();
				return;
			}
			if (sa.key1 == -2 && qcast_book && qcast_spell)
			{
				push_key('m');
				push_key(qcast_book);
				push_key(qcast_spell);
				return;
			}
			if (sa.key1) push_key(sa.key1);
			if (sa.key2) push_key(sa.key2);
			return;
		}
		/* Check for [y/n] / [y/n/k] or -more- on row 0 */
		{
			char row0[84];
			extract_row0(row0, sizeof(row0));
			if (is_yn_prompt(row0))
			{
				push_key('y');
				return;
			}
			if (strstr(row0, "-more-"))
			{
				push_key(' ');
				return;
			}
		}
		push_key('\r');
		return;
	}

	/* B button: 'n' on [y/n] / [y/n/k] prompt, otherwise Escape */
	if (k == SDLK_LALT)
	{
		if (is_repeat) return;
		{
			char row0[84];
			extract_row0(row0, sizeof(row0));
			if (is_yn_prompt(row0))
			{
				push_key('n');
				return;
			}
		}
		push_key(ESCAPE);
		return;
	}

	/* Y button: Hold Y = Visual 4-Slot Quick Wheel, Tap Y = Graphical Inventory;
	 * In Look mode over a monster -> opens Graphical Monster Lore Card! */
	if (k == SDLK_LSHIFT)
	{
		if (is_repeat) return;
		if (is_map_graphical_active() && !p_ptr->cmd.inkey_flag)
		{
			int r_idx = find_context_monster_ridx();
			if (r_idx > 0)
			{
				open_graphical_mon_info(r_idx);
				return;
			}
		}
		if (is_map_graphical_active() && p_ptr->cmd.inkey_flag)
		{
			mod_y_held = 1;
			mod_y_used = 0;
			present_all();
			return;
		}
		push_key('i');
		return;
	}

	/* X button: Look around ('l') */
	if (k == SDLK_SPACE)
	{
		if (!is_repeat) push_key('l');
		return;
	}

	/* Direct keyboard passthrough */
	if (k >= 32 && k < 127)
	{
		int ch = (int)k;
		if ((ks.mod & KMOD_SHIFT) && ch >= 'a' && ch <= 'z')
			ch = ch - 'a' + 'A';
		push_key(ch);
	}
}

/* ------------------------------------------------------------------ */
/* Term Hooks                                                         */
/* ------------------------------------------------------------------ */

static errr Term_xtra_sdl_event(int wait)
{
	SDL_Event ev;
	if (wait)
	{
		/* Flush any coalesced mid-turn redraw right as we settle to wait for input! */
		if (pending_redraw)
			present_all();
		if (auto_mode != AUTO_NONE)
		{
			while (auto_mode != AUTO_NONE)
			{
				if (SDL_PollEvent(&ev))
				{
					if (ev.type == SDL_QUIT) quit(NULL);
					else if (ev.type == SDL_KEYDOWN)
						handle_key(ev.key.keysym, ev.key.repeat ? 1 : 0);
					else if (ev.type == SDL_KEYUP)
						handle_key_up(ev.key.keysym);
					return 0;
				}
				if (SDL_GetTicks() >= auto_next_tick)
				{
					auto_step_tick();
					return 0;
				}
				SDL_Delay(10);
			}
		}
		if (!SDL_WaitEvent(&ev)) return 1;
	}
	else
	{
		if (!SDL_PollEvent(&ev)) return 1;
	}
	if (ev.type == SDL_QUIT)
		quit(NULL);
	else if (ev.type == SDL_KEYDOWN)
		handle_key(ev.key.keysym, ev.key.repeat ? 1 : 0);
	else if (ev.type == SDL_KEYUP)
		handle_key_up(ev.key.keysym);
	return 0;
}

static errr Term_xtra_sdl(int n, int v)
{
	switch (n)
	{
		case TERM_XTRA_NOISE:
			return 0;
		case TERM_XTRA_SOUND:
			sfx_trigger(v);
			return 0;
		case TERM_XTRA_FRESH:
			if (map_writes_this_frame > 12)
				proj_fx_count = 0;
			map_writes_this_frame = 0;
			/* Coalesce redundant sub-VBlank mid-turn flips so LCDC never tears/blips! */
			if (is_map_graphical_active() && ui_mode == UI_NONE &&
			    last_present_ms > 0 && (SDL_GetTicks() - last_present_ms) < 18)
			{
				pending_redraw = 1;
				return 0;
			}
			present_all();
			return 0;
		case TERM_XTRA_SHAPE:
			curs_vis = v ? 1 : 0;
			term_dirty = 1;
			return 0;
		case TERM_XTRA_EVENT:
			return Term_xtra_sdl_event(v);
		case TERM_XTRA_FLUSH:
			stop_auto_move();
			while (!Term_xtra_sdl_event(FALSE)) ;
			return 0;
		case TERM_XTRA_DELAY:
			if (v > 0)
			{
				present_all();
				Term_xtra_sdl_event(FALSE);
				SDL_Delay((Uint32)v);
			}
			return 0;
		case TERM_XTRA_REACT:
			return 0;
	}
	return 1;
}

static errr Term_curs_sdl(int x, int y)
{
	curs_x = x;
	curs_y = y;
	term_dirty = 1;
	return 0;
}

static errr Term_wipe_sdl(int x, int y, int n)
{
	int i;
	if (y < 0 || y >= term_rows || x >= term_cols) return 0;
	if (x < 0) { n += x; x = 0; }
	for (i = 0; i < n; i++)
	{
		int idx;
		if (x + i >= term_cols) break;
		idx = y * term_cols + x + i;
		fb_attr[idx] = TERM_DARK;
		fb_char[idx] = ' ';
	}
	term_dirty = 1;
	return 0;
}

static errr Term_text_sdl(int x, int y, int n, byte a, cptr s)
{
	int i;
	if (y < 0 || y >= term_rows || x >= term_cols || !s) return 0;
	if (x < 0) { n += x; s -= x; x = 0; }
	for (i = 0; i < n; i++)
	{
		int idx;
		if (x + i >= term_cols) break;
		idx = y * term_cols + x + i;
		fb_attr[idx] = a;
		fb_char[idx] = s[i];
	}
	if (character_dungeon && !character_icky && p_ptr &&
	    x >= COL_MAP && y >= ROW_MAP && y < term_rows - 1)
	{
		map_writes_this_frame += n;
		/* Only capture true transient spell/bolt projectiles -- NEVER full-map panel redraws! */
		if (n == 1 && map_writes_this_frame <= 8)
		{
			char pc = s[0];
			if (pc == '*' || pc == '|' || pc == '-' || pc == '/' || pc == '\\')
			{
				int gx = p_ptr->panel_x1 + (x - COL_MAP);
				int gy = p_ptr->panel_y1 + (y - ROW_MAP);
				if (in_bounds2(gx, gy))
				{
					cave_type *cp = area(gx, gy);
					byte ft = parea(gx, gy)->feat;
					if (cp->o_idx == 0 && ft != FEAT_MAGMA_K && ft != FEAT_QUARTZ_K)
					{
						if (proj_fx_count >= MAX_PROJ) proj_fx_count = 0;
						proj_fx[proj_fx_count].gx = gx;
						proj_fx[proj_fx_count].gy = gy;
						proj_fx[proj_fx_count].attr = a;
						proj_fx[proj_fx_count].ch = pc;
						proj_fx[proj_fx_count].expire = SDL_GetTicks() + 140;
						proj_fx_count++;
					}
				}
			}
		}
	}
	term_dirty = 1;
	return 0;
}

static void Term_init_sdl(term *t)
{
	int i, n;
	(void)t;
	if (!fb_attr || !fb_char) return;
	n = term_cols * term_rows;
	for (i = 0; i < n; i++)
	{
		fb_attr[i] = TERM_DARK;
		fb_char[i] = ' ';
	}
	term_dirty = 1;
}

static void Term_nuke_sdl(term *t)
{
	(void)t;
}

static void hook_quit(cptr str)
{
	(void)str;
	sfx_shutdown();
	term_glyph_cache_clear();
	hud_glyph_cache_clear();
	free_iso_strips();
	free_dvg_strips();
	if (mon_tiles) { free(mon_tiles); mon_tiles = NULL; }
	if (obj_tiles) { free(obj_tiles); obj_tiles = NULL; }
	if (term_surf) { SDL_FreeSurface(term_surf); term_surf = NULL; }
	if (term_tex)  { SDL_DestroyTexture(term_tex); term_tex = NULL; }
	if (term_font) { TTF_CloseFont(term_font); term_font = NULL; }
	if (hud_font)  { TTF_CloseFont(hud_font); hud_font = NULL; }
	if (fb_attr)   { free(fb_attr); fb_attr = NULL; }
	if (fb_char)   { free(fb_char); fb_char = NULL; }
	if (ren)       { SDL_DestroyRenderer(ren); ren = NULL; }
	if (win)       { SDL_DestroyWindow(win); win = NULL; }
	IMG_Quit();
	TTF_Quit();
	SDL_Quit();
}

/* ------------------------------------------------------------------ */
/* Init                                                               */
/* ------------------------------------------------------------------ */

errr init_sdl(void)
{
	int n;
	const rf_scale_t *p;

	if (SDL_Init(SDL_INIT_VIDEO) < 0)
		return 1;
	if (TTF_Init() < 0)
	{
		SDL_Quit();
		return 1;
	}
	IMG_Init(IMG_INIT_PNG);

	SDL_ShowCursor(SDL_DISABLE);
	SDL_StopTextInput();

	win = SDL_CreateWindow(VERSION_NAME,
	                       SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
	                       RF_W, RF_H, SDL_WINDOW_SHOWN);
	if (!win)
	{
		IMG_Quit(); TTF_Quit(); SDL_Quit();
		return 1;
	}

	/* PRESENTVSYNC enables true /dev/fb0 backbuffer + atomic flip (ZERO blip!) */
	ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!ren)
		ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
	if (!ren)
		ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
	if (!ren)
	{
		SDL_DestroyWindow(win);
		IMG_Quit(); TTF_Quit(); SDL_Quit();
		return 1;
	}
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

	rf_load_prefs();
	if (rf_sfx) sfx_init();
	p = &rf_scales[rf_scale];

	hud_font = open_font_file("topaz8.ttf", 16);
	if (!hud_font) hud_font = open_font_file("8x16x.fon", 0);
	if (!hud_font) hud_font = open_font_file("8x12xb.fon", 0);
	hud_cw = 8;
	hud_ch = 16;

	term_font = open_font_file(p->file, 0);
	if (!term_font) term_font = open_font_file("6X13B.FON", 0);
	if (!term_font) term_font = open_font_file("8x12xb.fon", 0);

	cell_w = p->cell_w;
	cell_h = p->cell_h;
	if (cell_w < 1) cell_w = 6;
	if (cell_h < 1) cell_h = 13;

	term_cols = 480 / cell_w;
	term_rows = 320 / cell_h;
	if (term_cols < 80) term_cols = 80;
	if (term_rows < 24) term_rows = 24;
	term_tex_w = term_cols * cell_w;
	term_tex_h = term_rows * cell_h;

	term_surf = SDL_CreateRGBSurfaceWithFormat(0, term_tex_w, term_tex_h, 32, SDL_PIXELFORMAT_RGBA32);
	term_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, term_tex_w, term_tex_h);

	n = term_cols * term_rows;
	fb_attr = (byte *)calloc((size_t)n, 1);
	fb_char = (char *)malloc((size_t)n);
	if (!fb_attr || !fb_char || !term_surf || !term_tex)
	{
		hook_quit(NULL);
		return 1;
	}
	memset(fb_char, ' ', (size_t)n);
	memset(term_glyph_cache, 0, sizeof(term_glyph_cache));
	memset(hud_glyph_cache, 0, sizeof(hud_glyph_cache));
	memset(dvg_strips, 0, sizeof(dvg_strips));
	memset(iso_strips, 0, sizeof(iso_strips));

	init_feature_maps();
	load_dvg_atlas();
	if (rf_view_mode <= VIEW_ISO_BLUE)
		load_iso_style(rf_view_mode);

	term_init(&term_main_body, term_cols, term_rows, 256);
	term_main_body.soft_cursor = TRUE;
	term_main_body.always_text = TRUE;
	term_main_body.attr_blank = TERM_DARK;
	term_main_body.char_blank = ' ';
	term_main_body.init_hook = Term_init_sdl;
	term_main_body.nuke_hook = Term_nuke_sdl;
	term_main_body.text_hook = Term_text_sdl;
	term_main_body.wipe_hook = Term_wipe_sdl;
	term_main_body.curs_hook = Term_curs_sdl;
	term_main_body.xtra_hook = Term_xtra_sdl;

	Term_activate(&term_main_body);
	angband_term[0] = &term_main_body;
	term_screen = &term_main_body;
	ANGBAND_SYS = "sdl";

	quit_aux = hook_quit;
	present_all();
	return 0;
}

#endif /* USE_SDL */
