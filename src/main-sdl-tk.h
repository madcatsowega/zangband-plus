/*
 * ZAngband+ ZAngbandTk-Inspired Handheld UI Extensions
 * Included directly by src/main-sdl.c.
 *
 * Adds:
 *   1. 3-Tab Character Sheet:
 *      - Tab 0: Overview (with Chaos Patron + mutation count + full buffs/debuffs)
 *      - Tab 1: ZAngbandTk Equipment-by-Slot Resistance/Flag Matrix + Skills
 *      - Tab 2: Mutations & Racial Powers with exact mechanical effects, 1-tap Activate & Wheel Bind
 *   2. Racial & Mutation Powers Tab inside UI_SPELL (+ WHEEL_POWER support)
 *   3. ZAngbandTk 5-Tab Graphical Knowledge & Progress Hub:
 *      Quests | Uniques | Pets & Upkeep | Artifacts | Towns & Dungeons
 *   4. Detailed Breath & Spell Recall lines on Monster Lore Card
 */

#ifndef INCLUDED_ZANG_MAIN_SDL_TK_H
#define INCLUDED_ZANG_MAIN_SDL_TK_H

#include "wild.h"

/* ========================================================================= */
/* Exact Racial/Mutation Power Success Calculation (mirrors racial.c)        */
/* ========================================================================= */
static int tk_racial_fail(int min_level, int use_stat, int difficulty)
{
	int i, val, sum = 0;
	int stat;

	if (!p_ptr || use_stat < 0 || use_stat >= 6) return 100;
	stat = p_ptr->stat[use_stat].cur;
	if (stat <= 180) stat /= 10;
	else stat += 18 - 180;
	if (stat < 1) stat = 1;

	if (p_ptr->lev < min_level || p_ptr->tim.confused) return 100;

	if (p_ptr->tim.stun)
		difficulty += p_ptr->tim.stun;
	else if (p_ptr->lev > min_level)
	{
		int lev_adj = (p_ptr->lev - min_level) / 3;
		if (lev_adj > 10) lev_adj = 10;
		difficulty -= lev_adj;
	}
	if (difficulty < 5) difficulty = 5;
	difficulty = difficulty / 2;

	for (i = 1; i <= stat; i++)
	{
		val = i - difficulty;
		if (val > 0) sum += (val <= difficulty) ? val : difficulty;
	}
	if (difficulty == 0) return 0;
	{
		int succ = ((sum * 100) / difficulty) / stat;
		if (succ < 0) succ = 0;
		if (succ > 100) succ = 100;
		return 100 - succ;
	}
}

/* ========================================================================= */
/* Exact Mechanical Explanations for All 96 ZAngband Mutations               */
/* ========================================================================= */
static const char *tk_mutation_mech(int set_idx, u32b mask)
{
	if (set_idx == 0)
	{
		switch (mask)
		{
			case MUT1_SPIT_ACID:   return "Acid bolt (Lv*2 dmg); rad-2 ball at Lv20+";
			case MUT1_BR_FIRE:     return "Fire breath cone (Lv*2 dmg)";
			case MUT1_HYPN_GAZE:   return "Charm monster (-1 WIS passive)";
			case MUT1_TELEKINES:   return "Fetch distant item (-1 CON passive)";
			case MUT1_VTELEPORT:   return "Teleport self (range 10 + 4*Lv)";
			case MUT1_MIND_BLST:   return "Psi bolt (3+Lv/5)d3 (-1 STR passive)";
			case MUT1_RADIATION:   return "Nuke ball around self (Lv*2, -1 CON)";
			case MUT1_VAMPIRISM:   return "Adjacent life drain (Lv*2) + heal + food";
			case MUT1_SMELL_MET:   return "Detect nearby treasure & veins";
			case MUT1_SMELL_MON:   return "Detect nearby living monsters";
			case MUT1_BLINK:       return "Short-range phase door (range 10)";
			case MUT1_EAT_ROCK:    return "Eat wall tile -> turns to floor + food";
			case MUT1_SWAP_POS:    return "Teleport-swap position with a monster";
			case MUT1_SHRIEK:      return "Sound ball (4*Lv) + wake foes (-1 CHR)";
			case MUT1_ILLUMINE:    return "Light room + 2d(Lv/2) (-2 Stealth)";
			case MUT1_DET_CURSE:   return "Reveal cursed items in pack & gear";
			case MUT1_BERSERK:     return "Berserk: +24 hit, -10 AC, +30HP, rFear";
			case MUT1_POLYMORPH:   return "Re-roll & mutate your own body!";
			case MUT1_MIDAS_TCH:   return "Turn an item in pack into gold";
			case MUT1_GROW_MOLD:   return "Summon friendly molds around you";
			case MUT1_RESIST:      return "Temp resist Acid/Elec/Fire/Cold/Pois";
			case MUT1_EARTHQUAKE:  return "Collapse walls in radius 10 around you";
			case MUT1_EAT_MAGIC:   return "Drain charges from wand/staff -> SP";
			case MUT1_WEIGH_MAG:   return "Sense magic aura & level danger";
			case MUT1_STERILITY:   return "Prevent monster breeding on level";
			case MUT1_PANIC_HIT:   return "Melee strike + instant teleport away";
			case MUT1_DAZZLE:      return "Stun/confuse/scare all visible foes";
			case MUT1_LASER_EYE:   return "Light beam (Lv*2 dmg)";
			case MUT1_RECALL:      return "Word of Recall (town <-> dungeon)";
			case MUT1_BANISH:      return "Banish evil monsters in sight";
			case MUT1_COLD_TOUCH:  return "Adjacent frost strike (Lv*2 dmg)";
			case MUT1_LAUNCHER:    return "Super-powered item throw (2x+ dmg)";
			default: break;
		}
	}
	else if (set_idx == 1)
	{
		switch (mask)
		{
			case MUT2_BERS_RAGE:   return "Randomly triggers Berserk Rage";
			case MUT2_COWARDICE:   return "Randomly causes Fear in combat";
			case MUT2_RTELEPORT:   return "Randomly teleports you on turns";
			case MUT2_ALCOHOL:     return "Randomly confuses / hallucinates";
			case MUT2_HALLU:       return "Randomly triggers Hallucination";
			case MUT2_FLATULENT:   return "Randomly emits Poison cloud (Lv dmg)";
			case MUT2_SCOR_TAIL:   return "Innate +3d7 poison tail melee attack";
			case MUT2_HORNS:       return "Innate +2d6 forehead horn melee attack";
			case MUT2_BEAK:        return "Innate +2d4 sharp beak melee attack";
			case MUT2_ATT_DEMON:   return "Randomly attracts hostile Demons";
			case MUT2_PROD_MANA:   return "Randomly fires wild Mana bolts";
			case MUT2_SPEED_FLUX:  return "Randomly triggers Haste or Slow";
			case MUT2_BANISH_ALL:  return "Randomly banishes nearby monsters";
			case MUT2_EAT_LIGHT:   return "Drains light/fuel to heal HP & food";
			case MUT2_TRUNK:       return "Innate +1d4 elephant trunk melee attack";
			case MUT2_ATT_ANIMAL:  return "Randomly attracts hostile Animals";
			case MUT2_TENTACLES:   return "Innate +2d5 tentacle melee attack";
			case MUT2_RAW_CHAOS:   return "Randomly emits raw Chaos bursts";
			case MUT2_NORMALITY:   return "Slowly cures other mutations over time";
			case MUT2_WRAITH:      return "Randomly grants brief Wraithform (walk walls)";
			case MUT2_POLY_WOUND:  return "Taking damage can cause new mutations";
			case MUT2_WASTING:     return "Slowly drains random stats over time";
			case MUT2_ATT_DRAGON:  return "Randomly attracts hostile Dragons";
			case MUT2_WEIRD_MIND:  return "Randomly grants temporary Telepathy";
			case MUT2_NAUSEA:      return "Randomly loses food / nutrition";
			case MUT2_CHAOS_GIFT:  return "Chaos Patron grants gifts on level-up!";
			case MUT2_WALK_SHAD:   return "Randomly alters reality / level";
			case MUT2_WARNING:     return "Warns of lethal danger / traps";
			case MUT2_INVULN:      return "Randomly grants brief Invulnerability!";
			case MUT2_SP_TO_HP:    return "Converts SP into HP when wounded";
			case MUT2_HP_TO_SP:    return "Converts HP into SP when low on mana";
			case MUT2_DISARM:      return "Randomly drops your wielded weapon";
			default: break;
		}
	}
	else if (set_idx == 2)
	{
		switch (mask)
		{
			case MUT3_HYPER_STR:   return "Passive: +4 STR";
			case MUT3_PUNY:        return "Passive: -4 STR";
			case MUT3_HYPER_INT:   return "Passive: +4 INT & +4 WIS";
			case MUT3_MORONIC:     return "Passive: -4 INT & -4 WIS";
			case MUT3_RESILIENT:   return "Passive: +4 CON";
			case MUT3_XTRA_FAT:    return "Passive: +2 CON, -2 Speed";
			case MUT3_ALBINO:      return "Passive: -4 CON";
			case MUT3_FLESH_ROT:   return "Passive: -2 CON, -1 CHR, no Regen";
			case MUT3_SILLY_VOI:   return "Passive: -4 CHR";
			case MUT3_BLANK_FAC:   return "Passive: -1 CHR";
			case MUT3_ILL_NORM:    return "Passive: Masks ugly mutations (+0 CHR)";
			case MUT3_XTRA_EYES:   return "Passive: +15 Search & Perception";
			case MUT3_MAGIC_RES:   return "Passive: +15+Lv/5 Magic Saving Throw";
			case MUT3_XTRA_NOIS:   return "Passive: -3 Stealth";
			case MUT3_INFRAVIS:    return "Passive: +30ft Infravision";
			case MUT3_XTRA_LEGS:   return "Passive: +3 Speed";
			case MUT3_SHORT_LEG:   return "Passive: -3 Speed";
			case MUT3_ELEC_TOUC:   return "Passive: Electric aura (shocks attackers)";
			case MUT3_FIRE_BODY:   return "Passive: Fire aura + permanent Light";
			case MUT3_WART_SKIN:   return "Passive: +5 AC, -2 CHR";
			case MUT3_SCALES:      return "Passive: +10 AC, -1 CHR";
			case MUT3_IRON_SKIN:   return "Passive: +25 AC, -1 DEX";
			case MUT3_WINGS:       return "Passive: Feather Falling (no fall dmg)";
			case MUT3_FEARLESS:    return "Passive: Permanent Resist Fear";
			case MUT3_REGEN:       return "Passive: Rapid HP Regeneration";
			case MUT3_ESP:         return "Passive: Permanent Telepathy (ESP)";
			case MUT3_LIMBER:      return "Passive: +3 DEX";
			case MUT3_ARTHRITIS:   return "Passive: -3 DEX";
			case MUT3_BAD_LUCK:    return "Passive: Cursed luck (worse drops/rolls)";
			case MUT3_VULN_ELEM:   return "Passive: 2x damage from Acid/Elec/Fire/Cold!";
			case MUT3_MOTION:      return "Passive: Free Action & +1 Stealth";
			case MUT3_GOOD_LUCK:   return "Passive: White Aura (better luck & loot)";
			default: break;
		}
	}
	return "Special mutation effect.";
}

/* ========================================================================= */
/* Live Racial & Mutation Power List (mirrors racial.c exact 'a'..'z' order) */
/* ========================================================================= */
#define MAX_UI_POWERS 40
typedef struct {
	char  letter;       /* 'a'..'z' inside 'U' command */
	int   is_racial;    /* 1 = racial power, 0 = MUT1 mutation */
	u32b  mut_mask;     /* for MUT1 mutation */
	int   level;
	int   cost;
	int   fail;
	char  name[40];
	char  mech[64];
} ui_power_t;

static ui_power_t ui_powers[MAX_UI_POWERS];
static int        ui_power_n = 0;

static void rebuild_ui_powers(void)
{
	int i, n = 0;
	ui_power_n = 0;
	if (!p_ptr) return;

	/* 1. Racial powers first (exact order from racial.c:685!) */
	for (i = 0; i < MAX_RACE_POWERS && n < MAX_UI_POWERS; i++)
	{
		const mutation_type *mp = &race_powers[i];
		if ((int)mp->which == p_ptr->rp.prace)
		{
			ui_power_t *pw = &ui_powers[n];
			pw->letter    = (char)('a' + n);
			pw->is_racial = 1;
			pw->mut_mask  = 0;
			pw->level     = mp->level;
			pw->cost      = mp->cost;
			pw->fail      = tk_racial_fail(mp->level, mp->stat, mp->diff);
			strncpy(pw->name, mp->name, sizeof(pw->name) - 1);
			pw->name[sizeof(pw->name) - 1] = '\0';
			strncpy(pw->mech, mp->desc_text ? mp->desc_text : "Racial power", sizeof(pw->mech) - 1);
			pw->mech[sizeof(pw->mech) - 1] = '\0';
			n++;
		}
	}

	/* 2. Activatable MUT1 mutations second (exact order from racial.c:703!) */
	for (i = 0; i < MUT_PER_SET && n < MAX_UI_POWERS; i++)
	{
		const mutation_type *mp = &mutations[i];
		if (p_ptr->muta1 & mp->which)
		{
			ui_power_t *pw = &ui_powers[n];
			pw->letter    = (char)('a' + n);
			pw->is_racial = 0;
			pw->mut_mask  = mp->which;
			pw->level     = mp->level;
			pw->cost      = mp->cost;
			pw->fail      = tk_racial_fail(mp->level, mp->stat, mp->diff);
			strncpy(pw->name, mp->name, sizeof(pw->name) - 1);
			pw->name[sizeof(pw->name) - 1] = '\0';
			strncpy(pw->mech, tk_mutation_mech(0, mp->which), sizeof(pw->mech) - 1);
			pw->mech[sizeof(pw->mech) - 1] = '\0';
			n++;
		}
	}
	ui_power_n = n;
}

static int tk_find_power_letter(const wheel_slot_t *ws, char *out_ch)
{
	int i;
	rebuild_ui_powers();
	for (i = 0; i < ui_power_n; i++)
	{
		if (ws->spell_realm == 0 && ui_powers[i].is_racial &&
		    strcmp(ui_powers[i].name, ws->label) == 0)
		{
			if (out_ch) *out_ch = ui_powers[i].letter;
			return 1;
		}
		if (ws->spell_realm == 1 && !ui_powers[i].is_racial &&
		    (u32b)ws->spell_idx == ui_powers[i].mut_mask)
		{
			if (out_ch) *out_ch = ui_powers[i].letter;
			return 1;
		}
	}
	return 0;
}

/* ========================================================================= */
/* Active Mutations List for Character Sheet Tab 2                           */
/* ========================================================================= */
#define MAX_UI_MUTS 64
typedef struct {
	int   kind;         /* 0=ACT (MUT1), 1=RND (MUT2), 2=PAS (MUT3), 3=RACE */
	char  power_ch;     /* 'a'..'z' if activatable via 'U', else 0 */
	u32b  mask;
	int   level;
	int   cost;
	int   fail;
	char  title[40];
	char  desc[72];
	char  mech[64];
} ui_mut_entry_t;

static ui_mut_entry_t ui_muts[MAX_UI_MUTS];
static int            ui_mut_n = 0;
static int            ui_mut_sel = 0;

static void rebuild_ui_mutations(void)
{
	int i, n = 0, pwr_idx = 0;
	ui_mut_n = 0;
	if (!p_ptr) return;

	/* Count racial powers first so MUT1 power letters match 'U' menu 100%! */
	for (i = 0; i < MAX_RACE_POWERS && n < MAX_UI_MUTS; i++)
	{
		const mutation_type *mp = &race_powers[i];
		if ((int)mp->which == p_ptr->rp.prace)
		{
			ui_mut_entry_t *e = &ui_muts[n++];
			e->kind     = 3;
			e->power_ch = (char)('a' + pwr_idx++);
			e->mask     = 0;
			e->level    = mp->level;
			e->cost     = mp->cost;
			e->fail     = tk_racial_fail(mp->level, mp->stat, mp->diff);
			strncpy(e->title, mp->name, sizeof(e->title) - 1); e->title[sizeof(e->title) - 1] = '\0';
			strncpy(e->desc, mp->desc_text ? mp->desc_text : "Racial power", sizeof(e->desc) - 1); e->desc[sizeof(e->desc) - 1] = '\0';
			sprintf(e->mech, "Racial Power: Lv%d  Cost:%d  Fail:%d%%", e->level, e->cost, e->fail);
		}
	}

	/* Set 0: MUT1 (Activatable) */
	for (i = 0; i < MUT_PER_SET && n < MAX_UI_MUTS; i++)
	{
		const mutation_type *mp = &mutations[i];
		if (p_ptr->muta1 & mp->which)
		{
			ui_mut_entry_t *e = &ui_muts[n++];
			e->kind     = 0;
			e->power_ch = (char)('a' + pwr_idx++);
			e->mask     = mp->which;
			e->level    = mp->level;
			e->cost     = mp->cost;
			e->fail     = tk_racial_fail(mp->level, mp->stat, mp->diff);
			strncpy(e->title, mp->name[0] ? mp->name : mp->desc_text, sizeof(e->title) - 1);
			e->title[sizeof(e->title) - 1] = '\0';
			strncpy(e->desc, mp->desc_text ? mp->desc_text : "", sizeof(e->desc) - 1);
			e->desc[sizeof(e->desc) - 1] = '\0';
			strncpy(e->mech, tk_mutation_mech(0, mp->which), sizeof(e->mech) - 1);
			e->mech[sizeof(e->mech) - 1] = '\0';
		}
	}

	/* Set 1: MUT2 (Random / Innate Attacks) */
	for (i = 0; i < MUT_PER_SET && n < MAX_UI_MUTS; i++)
	{
		const mutation_type *mp = &mutations[MUT_PER_SET + i];
		if (p_ptr->muta2 & mp->which)
		{
			ui_mut_entry_t *e = &ui_muts[n++];
			e->kind     = 1;
			e->power_ch = 0;
			e->mask     = mp->which;
			e->level    = 0;
			e->cost     = 0;
			e->fail     = 0;
			strncpy(e->title, mp->desc_text ? mp->desc_text : "Mutation", sizeof(e->title) - 1);
			e->title[sizeof(e->title) - 1] = '\0';
			strncpy(e->desc, mp->desc_text ? mp->desc_text : "", sizeof(e->desc) - 1);
			e->desc[sizeof(e->desc) - 1] = '\0';
			strncpy(e->mech, tk_mutation_mech(1, mp->which), sizeof(e->mech) - 1);
			e->mech[sizeof(e->mech) - 1] = '\0';
		}
	}

	/* Set 2: MUT3 (Passive Physical / Stat) */
	for (i = 0; i < MUT_PER_SET && n < MAX_UI_MUTS; i++)
	{
		const mutation_type *mp = &mutations[2 * MUT_PER_SET + i];
		if (p_ptr->muta3 & mp->which)
		{
			ui_mut_entry_t *e = &ui_muts[n++];
			e->kind     = 2;
			e->power_ch = 0;
			e->mask     = mp->which;
			e->level    = 0;
			e->cost     = 0;
			e->fail     = 0;
			strncpy(e->title, mp->desc_text ? mp->desc_text : "Mutation", sizeof(e->title) - 1);
			e->title[sizeof(e->title) - 1] = '\0';
			strncpy(e->desc, mp->desc_text ? mp->desc_text : "", sizeof(e->desc) - 1);
			e->desc[sizeof(e->desc) - 1] = '\0';
			strncpy(e->mech, tk_mutation_mech(2, mp->which), sizeof(e->mech) - 1);
			e->mech[sizeof(e->mech) - 1] = '\0';
		}
	}

	ui_mut_n = n;
	if (ui_mut_sel >= ui_mut_n) ui_mut_sel = (ui_mut_n > 0) ? (ui_mut_n - 1) : 0;
	if (ui_mut_sel < 0) ui_mut_sel = 0;
}

static int tk_count_mutations_only(void)
{
	int c = 0, i;
	if (!p_ptr) return 0;
	for (i = 0; i < 32; i++)
	{
		if (p_ptr->muta1 & (1UL << i)) c++;
		if (p_ptr->muta2 & (1UL << i)) c++;
		if (p_ptr->muta3 & (1UL << i)) c++;
	}
	return c;
}

/* ========================================================================= */
/* ZAngbandTk Equipment-by-Slot Resistance/Flag Matrix (Tab 1)               */
/* ========================================================================= */
static void draw_tk_equip_matrix(int left, int top, int pw)
{
	/* 12 equip slots: a=Wpn b=Bow c=R1 d=R2 e=Amu f=Lit g=Arm h=Clk i=Shd j=Hlm k=Glv l=Bot */
	static const char slot_ch[12] = "abcdefghijkl";
	typedef struct { const char *name; int fidx; u32b bit; int im_idx; u32b im_bit; int pflag_idx; u32b pflag_bit; } eq_row_t;
	static const eq_row_t rows[16] = {
		{ "Acid ", 1, TR1_RES_ACID,   1, TR1_IM_ACID, 1, TR1_RES_ACID   },
		{ "Elec ", 1, TR1_RES_ELEC,   1, TR1_IM_ELEC, 1, TR1_RES_ELEC   },
		{ "Fire ", 1, TR1_RES_FIRE,   1, TR1_IM_FIRE, 1, TR1_RES_FIRE   },
		{ "Cold ", 1, TR1_RES_COLD,   1, TR1_IM_COLD, 1, TR1_RES_COLD   },
		{ "Pois ", 1, TR1_RES_POIS,   1, TR1_IM_POIS, 1, TR1_RES_POIS   },
		{ "Fear ", 1, TR1_RES_FEAR,   0, 0,           1, TR1_RES_FEAR   },
		{ "Lite ", 1, TR1_RES_LITE,   3, TR3_IM_LITE, 1, TR1_RES_LITE   },
		{ "Dark ", 1, TR1_RES_DARK,   3, TR3_IM_DARK, 1, TR1_RES_DARK   },
		{ "Blind", 1, TR1_RES_BLIND,  0, 0,           1, TR1_RES_BLIND  },
		{ "Conf ", 1, TR1_RES_CONF,   0, 0,           1, TR1_RES_CONF   },
		{ "Sound", 1, TR1_RES_SOUND,  0, 0,           1, TR1_RES_SOUND  },
		{ "Shard", 1, TR1_RES_SHARDS, 0, 0,           1, TR1_RES_SHARDS },
		{ "Nethr", 1, TR1_RES_NETHER, 0, 0,           1, TR1_RES_NETHER },
		{ "Chaos", 1, TR1_RES_CHAOS,  0, 0,           1, TR1_RES_CHAOS  },
		{ "FreeA", 1, TR1_FREE_ACT,   0, 0,           1, TR1_FREE_ACT   },
		{ "SeeIv", 2, TR2_SEE_INVIS,  0, 0,           2, TR2_SEE_INVIS  },
	};
	object_flags eqf[12];
	int s, r;

	for (s = 0; s < 12; s++)
	{
		memset(&eqf[s], 0, sizeof(eqf[s]));
		if (p_ptr->equipment[s].k_idx)
			object_flags_known(&p_ptr->equipment[s], &eqf[s]);
	}

	/* Column Header: a b c d e f g h i j k l @ */
	hud_text_rgb(left + 8, top, 240, 215, 130, "Flag", 5);
	for (s = 0; s < 12; s++)
	{
		char ch[2];
		ch[0] = slot_ch[s]; ch[1] = '\0';
		hud_text_rgb(left + 58 + s * 16, top,
		             p_ptr->equipment[s].k_idx ? 220 : 95,
		             p_ptr->equipment[s].k_idx ? 230 : 105,
		             p_ptr->equipment[s].k_idx ? 250 : 120, ch, 1);
	}
	hud_text_rgb(left + 58 + 12 * 16 + 4, top, 250, 225, 110, "Tot", 3);
	fill_rect(left + 6, top + 16, pw - 12, 1, 95, 110, 135, 220);

	for (r = 0; r < 16; r++)
	{
		int ry = top + 20 + r * 17;
		int has_im = (rows[r].im_bit && (p_ptr->flags[rows[r].im_idx] & rows[r].im_bit));
		int has_res = (p_ptr->flags[rows[r].pflag_idx] & rows[r].pflag_bit) != 0;

		hud_text_rgb(left + 8, ry, has_im ? 110 : (has_res ? 140 : 145),
		             has_im ? 240 : (has_res ? 240 : 155),
		             has_im ? 255 : (has_res ? 155 : 175), rows[r].name, 5);

		for (s = 0; s < 12; s++)
		{
			int sx = left + 58 + s * 16;
			if (!p_ptr->equipment[s].k_idx)
				hud_text_rgb(sx, ry, 62, 68, 82, ".", 1);
			else if (rows[r].im_bit && (eqf[s].flags[rows[r].im_idx] & rows[r].im_bit))
				hud_text_rgb(sx, ry, 105, 235, 255, "*", 1);
			else if (eqf[s].flags[rows[r].fidx] & rows[r].bit)
				hud_text_rgb(sx, ry, 115, 245, 140, "+", 1);
			else
				hud_text_rgb(sx, ry, 85, 92, 110, ".", 1);
		}
		hud_text_rgb(left + 58 + 12 * 16 + 4, ry,
		             has_im ? 105 : (has_res ? 120 : 100),
		             has_im ? 235 : (has_res ? 245 : 108),
		             has_im ? 255 : (has_res ? 140 : 125),
		             has_im ? "IMM" : (has_res ? "YES" : "---"), 3);
	}
	hud_text_rgb(left + 8, top + 296, 150, 170, 195, "a:Wpn b:Bow c-d:Rng e:Amu f:Lit g:Arm h:Clk i:Shd j:Hlm k:Glv l:Bot", 36);
}

/* ========================================================================= */
/* Character Sheet Tab 2: Mutations & Racial Powers (Full Mechanical Detail) */
/* ========================================================================= */
static void draw_tk_charsheet_mutations(int left, int top, int pw, int ph)
{
	int list_y = top + 40;
	int row_h = 26;
	int max_vis = 10;
	int start = 0, i;
	char hdr[64];

	rebuild_ui_mutations();
	if (ui_mut_sel >= max_vis) start = ui_mut_sel - max_vis + 1;

	if (p_ptr->rp.pclass == CLASS_CHAOS_WARRIOR || (p_ptr->muta2 & MUT2_CHAOS_GIFT))
	{
		const char *pname = (p_ptr->chaos_patron >= 0 && p_ptr->chaos_patron < MAX_PATRON)
		                    ? chaos_patrons[p_ptr->chaos_patron] : "Unknown";
		sprintf(hdr, "Patron: %s  |  Mutations: %d", pname, tk_count_mutations_only());
		hud_text_rgb(left + 10, top + 38, 250, 185, 110, hdr, 36);
		list_y = top + 58;
		max_vis = 9;
	}
	else
	{
		sprintf(hdr, "Racial Powers & Mutations (%d)", ui_mut_n);
		hud_text_rgb(left + 10, top + 38, 240, 215, 130, hdr, 36);
		list_y = top + 58;
		max_vis = 9;
	}

	if (ui_mut_n == 0)
	{
		hud_text_rgb(left + 14, list_y + 24, 175, 185, 205, "No racial powers or mutations.", 34);
		return;
	}

	for (i = 0; i < max_vis && (start + i) < ui_mut_n; i++)
	{
		int idx = start + i;
		ui_mut_entry_t *e = &ui_muts[idx];
		int ry = list_y + i * row_h;
		int sel = (idx == ui_mut_sel);
		const char *tag = (e->kind == 3) ? "RAC" : (e->kind == 0 ? "ACT" : (e->kind == 1 ? "RND" : "PAS"));
		Uint8 tr = (e->kind == 3) ? 245 : (e->kind == 0 ? 110 : (e->kind == 1 ? 250 : 140));
		Uint8 tg = (e->kind == 3) ? 215 : (e->kind == 0 ? 225 : (e->kind == 1 ? 185 : 240));
		Uint8 tb = (e->kind == 3) ? 105 : (e->kind == 0 ? 255 : (e->kind == 1 ? 95  : 155));

		fill_rect(left + 6, ry, pw - 12, row_h - 2,
		          sel ? 46 : 20, sel ? 78 : 26, sel ? 132 : 42, 245);
		if (sel) draw_box(left + 6, ry, pw - 12, row_h - 2, 220, 200, 115, 255);

		hud_text_rgb(left + 10, ry + 4, tr, tg, tb, tag, 3);
		hud_text_rgb(left + 44, ry + 4, 245, 248, 255, e->title, 28);
		if (e->power_ch)
		{
			char cbuf[12];
			sprintf(cbuf, "%dMP", e->cost);
			hud_text_rgb(left + pw - 50, ry + 4,
			             e->cost <= p_ptr->csp ? 120 : 245,
			             e->cost <= p_ptr->csp ? 220 : 95,
			             e->cost <= p_ptr->csp ? 255 : 95, cbuf, 5);
		}
	}

	/* Detailed Mechanical Explanation Card for Highlighted Mutation */
	{
		ui_mut_entry_t *cur = &ui_muts[ui_mut_sel];
		int cy = top + ph - 96;
		fill_rect(left + 6, cy, pw - 12, 64, 18, 24, 42, 255);
		draw_box(left + 6, cy, pw - 12, 64, 145, 165, 210, 235);
		hud_text_rgb(left + 12, cy + 5, 250, 230, 130, cur->desc, 35);
		hud_text_rgb(left + 12, cy + 25, 145, 240, 210, cur->mech, 35);
		if (cur->power_ch)
		{
			char pinfo[48];
			sprintf(pinfo, "Lv:%d  Cost:%d  Fail:%d%%  (A:Use  Y:Wheel)",
			        cur->level, cur->cost, cur->fail);
			hud_text_rgb(left + 12, cy + 44, 160, 215, 255, pinfo, 35);
		}
		else
		{
			hud_text_rgb(left + 12, cy + 44, 165, 175, 195,
			             cur->kind == 1 ? "Innate/Random effect (triggers automatically)"
			                            : "Passive body trait (always active)", 35);
		}
	}
}

/* ========================================================================= */
/* ZAngbandTk 5-Tab Graphical Knowledge & Progress Hub (UI_KNOWLEDGE)        */
/*   0: Quests  1: Uniques  2: Pets & Upkeep  3: Artifacts  4: World         */
/* ========================================================================= */
static int ui_know_tab = 0;
static int ui_know_sel = 0;

static const char *tk_compass_dir(int dx, int dy)
{
	if (dx == 0 && dy == 0) return "Here";
	if (dy < 0 && dx == 0) return "N";
	if (dy < 0 && dx > 0)  return "NE";
	if (dy == 0 && dx > 0) return "E";
	if (dy > 0 && dx > 0)  return "SE";
	if (dy > 0 && dx == 0) return "S";
	if (dy > 0 && dx < 0)  return "SW";
	if (dy == 0 && dx < 0) return "W";
	return "NW";
}

#define MAX_KNOW_ROWS 128
typedef struct {
	char  line1[44];
	char  line2[44];
	Uint8 r, g, b;
	int   mon_ridx;  /* >0 to draw David Gervais monster sprite */
	int   obj_kidx;  /* >0 to draw David Gervais object sprite */
} tk_know_row_t;

static tk_know_row_t ui_know_rows[MAX_KNOW_ROWS];
static int           ui_know_n = 0;
static char          ui_know_sub[56] = "";

static void rebuild_ui_knowledge(void)
{
	int i, n = 0;
	ui_know_n = 0;
	ui_know_sub[0] = '\0';
	if (!p_ptr) return;

	if (ui_know_tab == 0)
	{
		/* Quests */
		int act = 0, done = 0;
		for (i = 0; i < q_max && n < MAX_KNOW_ROWS; i++)
		{
			quest_type *qp = &quest[i];
			const char *st = NULL;
			Uint8 cr = 220, cg = 225, cb = 240;
			if (!qp->name[0]) continue;
			if (qp->status == QUEST_STATUS_TAKEN)          { st = "ACTIVE";    cr = 255; cg = 225; cb = 105; act++; }
			else if (qp->status == QUEST_STATUS_COMPLETED) { st = "TURN IN!";  cr = 120; cg = 245; cb = 145; act++; }
			else if (qp->status == QUEST_STATUS_FINISHED)  { st = "FINISHED";  cr = 130; cg = 165; cb = 145; done++; }
			else continue;

			strncpy(ui_know_rows[n].line1, qp->name, sizeof(ui_know_rows[n].line1) - 1);
			ui_know_rows[n].line1[sizeof(ui_know_rows[n].line1) - 1] = '\0';
			sprintf(ui_know_rows[n].line2, "[%s]  %s", st,
			        (qp->place > 0 && qp->place < place_count) ? place[qp->place].name : "Wilderness");
			ui_know_rows[n].r = cr; ui_know_rows[n].g = cg; ui_know_rows[n].b = cb;
			ui_know_rows[n].mon_ridx = 0; ui_know_rows[n].obj_kidx = 0;
			n++;
		}
		sprintf(ui_know_sub, "Active: %d   Completed: %d", act, done);
	}
	else if (ui_know_tab == 1)
	{
		/* Known Uniques */
		int alive = 0, slain = 0;
		if (z_info)
		{
			for (i = 1; i < z_info->r_max && n < MAX_KNOW_ROWS; i++)
			{
				monster_race *rp = &r_info[i];
				if (!(rp->flags[0] & RF0_UNIQUE)) continue;
				if (!rp->r_sights && !rp->r_tkills) continue;
				if (rp->max_num == 0) slain++; else alive++;

				strncpy(ui_know_rows[n].line1, r_name + rp->name, sizeof(ui_know_rows[n].line1) - 1);
				ui_know_rows[n].line1[sizeof(ui_know_rows[n].line1) - 1] = '\0';
				sprintf(ui_know_rows[n].line2, "Depth %d'   %s",
				        (int)rp->level * 50, rp->max_num == 0 ? "SLAIN" : "ALIVE");
				ui_know_rows[n].r = rp->max_num == 0 ? 125 : 255;
				ui_know_rows[n].g = rp->max_num == 0 ? 235 : 145;
				ui_know_rows[n].b = rp->max_num == 0 ? 145 : 115;
				ui_know_rows[n].mon_ridx = i;
				ui_know_rows[n].obj_kidx = 0;
				n++;
			}
		}
		sprintf(ui_know_sub, "Known Uniques: %d Alive, %d Slain", alive, slain);
	}
	else if (ui_know_tab == 2)
	{
		/* Current Pets & Upkeep */
		int t_friends = 0, t_levels = 0, upkeep = 0;
		for (i = m_max - 1; i >= 1 && n < MAX_KNOW_ROWS; i--)
		{
			monster_type *m = &m_list[i];
			monster_race *rp;
			if (!m->r_idx || !is_pet(m)) continue;
			rp = &r_info[m->r_idx];
			t_friends++;
			t_levels += rp->level;
			strncpy(ui_know_rows[n].line1, r_name + rp->name, sizeof(ui_know_rows[n].line1) - 1);
			ui_know_rows[n].line1[sizeof(ui_know_rows[n].line1) - 1] = '\0';
			sprintf(ui_know_rows[n].line2, "Lv%d  HP %d/%d", (int)rp->level, (int)m->hp, (int)m->maxhp);
			ui_know_rows[n].r = 125; ui_know_rows[n].g = 240; ui_know_rows[n].b = 205;
			ui_know_rows[n].mon_ridx = m->r_idx;
			ui_know_rows[n].obj_kidx = 0;
			n++;
		}
		if (cp_ptr && cp_ptr->pet_upkeep_div > 0 &&
		    t_friends > 1 + (p_ptr->lev / cp_ptr->pet_upkeep_div))
		{
			upkeep = t_levels;
			if (upkeep > 95) upkeep = 95;
			else if (upkeep < 5) upkeep = 5;
		}
		sprintf(ui_know_sub, "Pets: %d   Mana Upkeep: %d%%", t_friends, upkeep);
	}
	else if (ui_know_tab == 3)
	{
		/* Discovered Artifacts */
		if (z_info)
		{
			for (i = 1; i < z_info->a_max && n < MAX_KNOW_ROWS; i++)
			{
				artifact_type *ap = &a_info[i];
				if (!ap->name || !ap->cur_num) continue;
				strncpy(ui_know_rows[n].line1, a_name + ap->name, sizeof(ui_know_rows[n].line1) - 1);
				ui_know_rows[n].line1[sizeof(ui_know_rows[n].line1) - 1] = '\0';
				sprintf(ui_know_rows[n].line2, "Artifact Lv %d  (Value %ldgp)", (int)ap->level, (long)ap->cost);
				ui_know_rows[n].r = 255; ui_know_rows[n].g = 220; ui_know_rows[n].b = 100;
				ui_know_rows[n].mon_ridx = 0;
				ui_know_rows[n].obj_kidx = lookup_kind(ap->tval, ap->sval);
				n++;
			}
		}
		sprintf(ui_know_sub, "Discovered Artifacts: %d", n);
	}
	else
	{
		/* Visited Towns & Dungeons with Wilderness Direction */
		int wx = p_ptr->wilderness_x / 16;
		int wy = p_ptr->wilderness_y / 16;
		for (i = 1; i < (int)place_count && n < MAX_KNOW_ROWS; i++)
		{
			place_type *pl = &place[i];
			int visited = 0, j;
			int dx, dy, dist;
			if (pl->quest_num) continue;
			for (j = 0; j < pl->numstores; j++)
				if (pl->store[j].x || pl->store[j].y) { visited = 1; break; }
			if (!visited && !pl->dungeon) continue;
			if (!visited && pl->dungeon && pl->dungeon->recall_depth == 0) continue;

			dx = (int)pl->x - wx;
			dy = (int)pl->y - wy;
			dist = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);

			strncpy(ui_know_rows[n].line1, pl->name, sizeof(ui_know_rows[n].line1) - 1);
			ui_know_rows[n].line1[sizeof(ui_know_rows[n].line1) - 1] = '\0';
			if (pl->dungeon)
				sprintf(ui_know_rows[n].line2, "Dungeon %d'-%d'  Dir:%s (%d)",
				        (int)pl->dungeon->min_level * 50, (int)pl->dungeon->max_level * 50,
				        tk_compass_dir(dx, dy), dist);
			else
				sprintf(ui_know_rows[n].line2, "Town (%d shops)  Dir:%s (%d)",
				        (int)pl->numstores, tk_compass_dir(dx, dy), dist);
			ui_know_rows[n].r = pl->dungeon ? 245 : 145;
			ui_know_rows[n].g = pl->dungeon ? 180 : 230;
			ui_know_rows[n].b = pl->dungeon ? 115 : 255;
			ui_know_rows[n].mon_ridx = 0;
			ui_know_rows[n].obj_kidx = 0;
			n++;
		}
		sprintf(ui_know_sub, "Known Towns & Dungeons: %d", n);
	}

	ui_know_n = n;
	if (ui_know_sel >= ui_know_n) ui_know_sel = (ui_know_n > 0) ? (ui_know_n - 1) : 0;
	if (ui_know_sel < 0) ui_know_sel = 0;
}

static void draw_graphical_knowledge(void)
{
	static const char *tnames[5] = { "Quest", "Uniq", "Pets", "Artf", "World" };
	int left = 6, top = 10, pw = RF_W - 12, ph = RF_H - 20;
	int row_h = 34, list_y = top + 56, ftr_h = 26;
	int max_vis = (ph - 56 - ftr_h) / row_h;
	int start = 0, i;

	if (max_vis < 1) max_vis = 1;
	if (ui_know_sel >= max_vis) start = ui_know_sel - max_vis + 1;

	fill_rect(0, 0, RF_W, RF_H, 0, 0, 0, 145);
	fill_rect(left, top, pw, ph, 14, 18, 30, 250);
	draw_box(left, top, pw, ph, 185, 165, 105, 255);

	/* 5-Tab Bar */
	for (i = 0; i < 5; i++)
	{
		int tx = left + 5 + i * 60;
		int act = (i == ui_know_tab);
		fill_rect(tx, top + 6, 57, 22, act ? 55 : 24, act ? 95 : 30, act ? 175 : 46, 255);
		hud_text_rgb(tx + 7, top + 9, act ? 255 : 175, act ? 255 : 185, act ? 255 : 205, tnames[i], 6);
	}

	hud_text_rgb(left + 10, top + 34, 240, 220, 130, ui_know_sub, 36);
	fill_rect(left + 4, top + 52, pw - 8, 2, 100, 110, 135, 255);

	if (ui_know_n == 0)
	{
		hud_text_rgb(left + 16, list_y + 24, 175, 185, 205, "Nothing recorded yet in this tab.", 34);
	}
	else
	{
		for (i = 0; i < max_vis && (start + i) < ui_know_n; i++)
		{
			int idx = start + i;
			tk_know_row_t *row = &ui_know_rows[idx];
			int ry = list_y + i * row_h;
			int sel = (idx == ui_know_sel);
			int tx = left + 10;

			fill_rect(left + 4, ry, pw - 8, row_h - 2,
			          sel ? 46 : 20, sel ? 76 : 26, sel ? 132 : 42, 245);
			if (sel) draw_box(left + 4, ry, pw - 8, row_h - 2, 220, 200, 115, 255);

			if (row->mon_ridx > 0 && dvg_loaded && mon_tiles && row->mon_ridx < mon_tiles_n && mon_tiles[row->mon_ridx].valid)
			{
				blit_dvg_tile(mon_tiles[row->mon_ridx].row, mon_tiles[row->mon_ridx].col,
				              left + 8, ry + 2, 14, 28, 255, 255, 255);
				tx = left + 28;
			}
			else if (row->obj_kidx > 0 && dvg_loaded && obj_tiles && row->obj_kidx < obj_tiles_n && obj_tiles[row->obj_kidx].valid)
			{
				blit_dvg_tile(obj_tiles[row->obj_kidx].row, obj_tiles[row->obj_kidx].col,
				              left + 8, ry + 2, 14, 28, 255, 255, 255);
				tx = left + 28;
			}

			hud_text_rgb(tx, ry + 2, row->r, row->g, row->b, row->line1, 32);
			hud_text_rgb(tx, ry + 17, 175, 195, 220, row->line2, 32);
		}
	}

	fill_rect(left + 4, top + ph - ftr_h, pw - 8, 2, 100, 110, 135, 255);
	hud_text_rgb(left + 8, top + ph - ftr_h + 5, 150, 235, 150,
	             ui_know_tab == 1 ? "L/R:Tab  A:Monster Lore  X:ASCII(~)  B:Exit"
	                              : "L/R:Tab  U/D:Scroll  X:ASCII(~)  B:Exit", 36);
}

/* ========================================================================= */
/* Detailed Monster Breath & Spell Recall Lines (ZAngbandTk Recall Window)   */
/* ========================================================================= */
static void draw_tk_mon_spells(const monster_race *r_ptr, int left, int *py)
{
	char buf[96];
	int y = *py;

	/* Specific Breath Types */
	buf[0] = '\0';
	if (r_ptr->flags[3] & RF3_BR_ACID) strcat(buf, "Acid ");
	if (r_ptr->flags[3] & RF3_BR_ELEC) strcat(buf, "Elec ");
	if (r_ptr->flags[3] & RF3_BR_FIRE) strcat(buf, "Fire ");
	if (r_ptr->flags[3] & RF3_BR_COLD) strcat(buf, "Cold ");
	if (r_ptr->flags[3] & RF3_BR_POIS) strcat(buf, "Pois ");
	if (r_ptr->flags[3] & RF3_BR_NETH) strcat(buf, "Neth ");
	if (r_ptr->flags[3] & RF3_BR_LITE) strcat(buf, "Lite ");
	if (r_ptr->flags[3] & RF3_BR_DARK) strcat(buf, "Dark ");
	if (r_ptr->flags[3] & RF3_BR_CONF) strcat(buf, "Conf ");
	if (r_ptr->flags[3] & RF3_BR_SOUN) strcat(buf, "Snd ");
	if (r_ptr->flags[3] & RF3_BR_CHAO) strcat(buf, "Chao ");
	if (r_ptr->flags[3] & RF3_BR_DISE) strcat(buf, "Disn ");
	if (r_ptr->flags[3] & RF3_BR_NEXU) strcat(buf, "Nex ");
	if (r_ptr->flags[3] & RF3_BR_TIME) strcat(buf, "Time ");
	if (r_ptr->flags[3] & RF3_BR_SHAR) strcat(buf, "Shrd ");
	if (r_ptr->flags[3] & RF3_BR_PLAS) strcat(buf, "Plas ");
	if (r_ptr->flags[3] & RF3_BR_MANA) strcat(buf, "Mana ");
	if (r_ptr->flags[3] & RF3_BR_DISI) strcat(buf, "Disi ");
	if (buf[0])
	{
		char line[112];
		sprintf(line, "Breathes: %s", buf);
		hud_text_rgb(left + 12, y, 255, 130, 95, line, 35);
		y += 20;
	}

	/* Key Spells */
	buf[0] = '\0';
	if (r_ptr->flags[4] & (RF4_BA_FIRE | RF4_BA_COLD | RF4_BA_ACID | RF4_BA_ELEC | RF4_BA_POIS | RF4_BA_NETH | RF4_BA_MANA | RF4_BA_DARK))
		strcat(buf, "Balls ");
	if (r_ptr->flags[4] & (RF4_BO_FIRE | RF4_BO_COLD | RF4_BO_ACID | RF4_BO_NETH | RF4_BO_MANA | RF4_BO_PLAS | RF4_BO_ICEE))
		strcat(buf, "Bolts ");
	if (r_ptr->flags[5] & RF5_HEAL)      strcat(buf, "Heal ");
	if (r_ptr->flags[5] & RF5_HASTE)     strcat(buf, "Haste ");
	if (r_ptr->flags[5] & RF5_BLINK)     strcat(buf, "Blink ");
	if (r_ptr->flags[5] & (RF5_TELE_TO | RF5_TELE_AWAY | RF5_TELE_LEVEL)) strcat(buf, "Tele ");
	if (r_ptr->flags[5] & RF5_SUMMON_MASK) strcat(buf, "Summon! ");
	if (buf[0])
	{
		char line[112];
		sprintf(line, "Spells: %s", buf);
		hud_text_rgb(left + 12, y, 195, 165, 255, line, 35);
		y += 20;
	}

	*py = y;
}

#endif /* INCLUDED_ZANG_MAIN_SDL_TK_H */
