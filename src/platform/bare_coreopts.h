// bare_coreopts.h - the core options this port answers itself.
//
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
// ---------------------------------------------------------------------------
// Why this file exists
// ---------------------------------------------------------------------------
//
// BM-DOS is a libretro *frontend* for exactly one core (dosbox-core).  We have
// no option screen and no per-user option file, so the honest default for
// RETRO_ENVIRONMENT_GET_VARIABLE is "no", and that is what bare_libretro.cpp
// used to answer - after which dosbox-core falls back to the default baked into
// its own option table.
//
// That fallback is fine for the ~40 options that agree with what we want, and
// it is wrong for the CPU cycles ones, which are the ones that decide how fast
// the emulated machine runs.  In the core (libretro_core_options.cpp, revision
// pinned in DOSBOX_REV, table "CORE_OPT_CPU_CYCLES_MODE" and friends) the
// defaults are:
//
//     cpu_cycles_mode            fixed
//     cpu_cycles_multiplier      10000
//     cpu_cycles                   1          -> 1 x 10000 = 10000
//     cpu_cycles_multiplier_fine 1000
//     cpu_cycles_fine              0          -> 0 x 1000  =     0
//                                             ----------------------
//                                             "fixed 10000"
//
// and 10000 cycles is DOSBox's 386DX class.  The target is a **486DX2 at
// 66 MHz**, which is 23880 in the scale the core's own documentation uses
// (src/cpu/cpu.cpp turns "fixed N" straight into CPU_CycleMax, and that number
// is the classic "cycles" figure).
//
// ---------------------------------------------------------------------------
// The part that has to be read carefully
// ---------------------------------------------------------------------------
//
// The obvious fix is the one that was in the tree before this file existed:
// ship `cycles=fixed 23880` in sd/dosbox.conf and let the core read it.  That
// looks right and is half wrong, because dosbox-core does not simply *read* the
// .conf - it rewrites the variable from its option table.  In the pinned
// revision, libretro.cpp:
//
//     start_dosbox()          parse .conf  ->  control->Init()
//                             dosbox_initialiazed = true
//                             check_variables()            <- second pass
//
// and in that second pass `check_cpu_cycle_variables()` calls
// `update_dosbox_variable("cpu", "cycles", make_cpu_cycles_string())`.  The
// early-out is `if (dosbox_initialiazed && compare_dosbox_variable(...))` - it
// only skips when the *computed* string already equals the .conf value, and the
// computed string comes from the core options.  So with a frontend that answers
// GET_VARIABLE with "no":
//
//     .conf says  fixed 23880
//     computed is fixed 10000
//     they differ  -> update_dosbox_variable() runs
//     HandleInputline("cycles=fixed 10000") -> sync_core_opts_to_conf()
//     -> "lock changed options": core_cycles is locked to 10000
//
// The last step is what makes it invisible.  The lock replaces the option's
// value *list* with the single value that was just applied, so the core options
// screen - when there is one - shows 10000 as the only choice, and the .conf
// line reads as if it had been honoured.
//
// So the number the emulated machine runs at is not the .conf's.  It is
// whatever the option table says, and the option table's default is 386-class.
// Fixing it in the .conf alone therefore cannot work, and "it is in the .conf,
// so it is right" is precisely the false green this port keeps paying for.
//
// ---------------------------------------------------------------------------
// What we do instead
// ---------------------------------------------------------------------------
//
// Answer GET_VARIABLE for the five options that make up that expression, so the
// computed string is the one we want and the .conf and the core agree:
//
//     cpu_cycles_mode             fixed
//     cpu_cycles                  2
//     cpu_cycles_multiplier       10000     ->   2 x 10000 = 20000
//     cpu_cycles_fine             4
//     cpu_cycles_multiplier_fine  1000      ->   4 x 1000  =  4000
//                                               ------------------
//                                               24000 cycles
//
// Why 24000 and not exactly 23880: the core's arithmetic is
// `cpu_cycles * cpu_cycles_multiplier + cpu_cycles_fine * fine_multiplier`,
// where both values are limited to 0..9, the coarse multipliers are
// {100, 1000, 10000, 100000} and the fine ones {1, 10, 100, 1000, 10000}.  That
// is a grid of, at most, 900000 in steps of 100 near this size, and 23880 is
// not on it.  The nearest expressible values are 23700 (2x10000 + 37x100, and
// 37 is not a legal value either), no: the reachable neighbours are 23000
// (2x10000 + 3x1000) and 24000 (2x10000 + 4x1000).  24000 is 0.5 % above
// 23880 - under one percent of the emulated clock, far below the jitter of an
// interpreter, and the same machine class.  The target is a 486DX2 at
// 66 MHz, not for a digit; the header says which figure it is and why.
//
// The alternative - answering "fixed 23880" from *our* side by rewriting the
// variable after the core's second pass - was rejected: it would fight the core
// for ownership of a variable during startup, and a race there boots at the
// wrong speed silently.  Two sources of truth is how the .conf got into this
// mess in the first place.
//
// ---------------------------------------------------------------------------
// Scope
// ---------------------------------------------------------------------------
//
// Only the options in the table below are answered.  Everything else still gets
// "no" and the core's own default, which is what the port wants for the other
// forty.  This is not an option system; it is one correction with a fence
// around it, and the fence has a test (check-coreopts).
//
// There is one more entry, "vga_hz", and it is the exception that proves the
// rule: what it answers is "0", which is the core's own default.  It owns the
// key and changes nothing - see the note on it further down, which also records
// why every attempt to make it a setting (.65 to .65f) was removed.
//
// No Circle and no libretro here: this compiles on the host, which is the whole
// point of it being a separate header.
//
// This file is original to BM-DOS unless stated otherwise, and is distributed
// under the GNU General Public License version 3.  The binary it is part of
// links Circle and DOSBox-core (both GPL), so GPL-3.0 is what it inherits.
// See LICENSE in the repository root.

#ifndef BARE_COREOPTS_H
#define BARE_COREOPTS_H

#include <cstddef>
#include <cstring>

namespace bare_coreopts
{

// ---------------------------------------------------------------------------
// The number
// ---------------------------------------------------------------------------

/// Emulated cycles, in DOSBox's "cycles" units (one cycle is one emulated
/// instruction per millisecond of emulated time). 486DX2-66 class.
///
/// Reference points from the core's own documentation, same scale:
///   286 @ 12 MHz     1510        386DX @ 33 MHz     6075
///   486DX @ 33 MHz  12010        486DX2 @ 66 MHz   23880
///   486DX4 @ 100 MHz 33445       Pentium @ 75 MHz  40072
///
/// This is the 486DX2 @ 66 MHz entry.  23880 cannot be spelled in
/// the core's coarse/fine option pairs (see the file comment), so what is
/// answered is 24000, which is that machine to within 0.5 %.
constexpr int CYCLES_DEFAULT = 24000;

/// How CYCLES_DEFAULT is spelled to the core: `cpu_cycles` x its coarse
/// multiplier, plus `cpu_cycles_fine` x its fine multiplier.  Kept as named
/// constants rather than literals so the test can check the arithmetic instead
/// of trusting the comment.
constexpr int COARSE_VALUE = 2;		///< cpu_cycles           (0..9 in the core)
constexpr int COARSE_MULTIPLIER = 10000;	///< cpu_cycles_multiplier
constexpr int FINE_VALUE = 4;		///< cpu_cycles_fine      (0..9 in the core)
constexpr int FINE_MULTIPLIER = 1000;	///< cpu_cycles_multiplier_fine

static_assert (COARSE_VALUE * COARSE_MULTIPLIER + FINE_VALUE * FINE_MULTIPLIER
		== CYCLES_DEFAULT,
	       "the coarse/fine spelling must add up to CYCLES_DEFAULT");

static_assert (COARSE_VALUE >= 0 && COARSE_VALUE <= 9,
	       "the core's cpu_cycles option only offers 0..9");

static_assert (FINE_VALUE >= 0 && FINE_VALUE <= 9,
	       "the core's cpu_cycles_fine option only offers 0..9");

// ---------------------------------------------------------------------------
// vga_hz: answered as "0", and nothing else
// ---------------------------------------------------------------------------
//
// The core has an option that REPLACES the emulated video mode's refresh rate
// instead of reporting it (src/hardware/vga_draw.cpp):
//
//     if (hz_override == 0) fps = clock/(vtotal*htotal);   // the mode's own
//     else                  fps = std::max(50, hz_override);
//
// .65 spent several rounds exposing it: a constant, then a /boot.conf key, then
// a "pin" that moved the pacer, the panel and the thread budget.  All of it was
// removed in .65g, and this is why, because the reason is worth keeping:
//
//   * it cannot make a machine that fails to reach its mode's rate reach it.  A
//     70 Hz mode presenting 34 frames stays at 34; this option only ever LOWERS
//     the bar, and lowering it makes the emulated machine run slower - a
//     different fault with a different cure;
//   * the only thing it could disguise was a pacer that was not metering at all,
//     and that is fixed properly in kernel.cpp (.65f);
//   * and it was unreadable from the outside: a setting that changes the speed
//     of the emulated machine, that dosbox.conf cannot set, and that needed a
//     star in the panel to be told apart from a machine that cannot keep up.
//
// So the port answers "0" - the core's own default, "leave the mode alone" - and
// there is no other value, no key in /boot.conf and nothing on the panel.  One
// less thing to explain and one less thing to get wrong.
//
// (The core does not even match this answer, which is its own quirk: the value
// list for this option is built from ints whose toString() is empty, so no
// frontend answer can match and CoreOptions::operator[] falls back to the option
// default.  That default is 0, so the effect is exactly what this file means.)
// ---------------------------------------------------------------------------
// The table
// ---------------------------------------------------------------------------

/// The options this port answers.  The names are the core's keys verbatim
/// (libretro_core_options.h, CORE_OPT_CPU_CYCLES_* and CORE_OPT_CORE_VGA_REFRESH);
/// a typo here would silently fall through to the core default, so the test
/// checks them one by one against the strings as written there.
///
/// Note that "vga_hz" is in this table as "0" on purpose: answering it is how
/// the key name gets checked against the core, and "0" is the core's default, so
/// the entry is a no-op.  The value is what the frontend answers for it.
struct TVariable
{
	const char *pName;
	const char *pValue;

	/// \brief The values the core will accept for this option, as a '|' separated
	/// list, or nullptr when this port cannot know them.
	///
	/// It exists because of one line in .86's board log:
	///
	///     Current value for core option "ipx" not found.
	///
	/// `retro::CoreOptions::operator[]` looks the frontend's answer up in the
	/// option's own value list by string comparison, and on a miss it logs that
	/// and uses its default.  Answering a value the core does not know is worth
	/// exactly as much as answering nothing - so the answer is checked against
	/// the core's list here, in the port, before it is given (see
	/// BareCoreOptionIsAcceptable).
	const char *pAccepted;
};

constexpr TVariable VARIABLES[] =
{
	{ "cpu_cycles_mode",		"fixed",	"fixed|max|auto" },
	{ "cpu_cycles",			"2",		"0|1|2|3|4|5|6|7|8|9" },
	{ "cpu_cycles_multiplier",	"10000",	"100|1000|10000|100000" },
	{ "cpu_cycles_fine",		"4",		"0|1|2|3|4|5|6|7|8|9" },
	{ "cpu_cycles_multiplier_fine",	"1000",	"1|10|100|1000|10000" },
	// "0", and the reason is in CoreOptionValue: the comparison the core makes is
	// `a.toString() == var_val`, and for an int value toString() is
	// std::to_string(0) - the *label* ("OFF") is a different field that never
	// takes part in the comparison.  So "0" is a value the core's list contains
	// and "OFF" would not be.
	//
	// .86's log has three `Current value for core option "vga_hz" not found.`
	// lines, and this entry was NOT the cause: the same boot has the same line for
	// 62 other options whose values this port never touches (machine, sbtype,
	// core, ipx...), which is the frontend's option table being wrong as a whole -
	// see the value-lifetime note in bare_libretro.cpp.  Changing this answer to
	// "OFF" would have been a fix in the wrong place; it was tried for one edit
	// and reverted, and check-coreopts is what caught it.
	{ "vga_hz",			"0",		"0|50|51|52|53|54|55|56|57|58|59|60|61|62|63|64|65|66|67|68|69|70" },

// IPX.  The option exists only when the core is compiled with C_IPX, and the
	// port compiles it that way because the layer it needs is
	// src/platform/bare_sdlnet.cpp.
	//
	// **"true", and .85's board log is why.**  This entry was written in .84 with
	// the reasoning that answering the option is enough.  It is not:
	//
	//     C_IPX=1, the option answered "true", `[ipx] ipx=true` in dosbox.conf,
	//     and the board logged
	//         Variable ipx::ipx updated to false.
	//
	// The reason is in dosbox-core's libretro.cpp, line 875: after loading the
	// .conf it calls update_dosbox_variable("ipx", "ipx",
	// core_options[CORE_OPT_IPX].toString()) - and core_options[] is only the
	// frontend's answer when GET_VARIABLE SUCCEEDS.  If it fails, CoreOptions::
	// operator[] returns the option's defaultValue(), and THIS OPTION'S DEFAULT
	// IS FALSE (libretro_core_options.cpp).  So the .conf line was overwritten by
	// the core's own default, exactly as bare_coreopts.h already describes for
	// `cpu_cycles` - the same trap, one option along, and the log proved it.
	//
	// "true" and not the first value of the core's list ("true" as well, today):
	// the two agree here, and the port's answer is the one that does not change if
	// upstream moves its default.
	{ "ipx",			"true",		"true|false" },

	// log_method = frontend.  Not a setting of this port: it is the answer that
	// keeps the core talking to this frontend.
	//
	// .88's board log found it.  With the option list working (GET_CORE_OPTIONS_
	// VERSION answered, defaults answered - see bare_libretro.cpp), every option
	// started resolving, including `log_method`, whose default in the core is
	// **"frontend"**.  So the core now calls
	// `update_libretro_log_interface()` -> `use_libretro_log_cb()`, and from
	// `dosbox_initialiazed` onwards it stops calling this port's log callback:
	//
	//     00:00:25.65 core: MIDI: loaded '.../CREATIVE_8MBGM.SF2'
	//     00:00:25.71 core: RETRO_ENVIRONMENT_GET_VARIABLE failed ...   <- last line
	//     00:00:25.75 dosbox: core: keyboard callback installed
	//     00:00:25.78 core: Variable render::aspect updated to true.    <- not ours
	//
	// Two lines after the load, the left column changes from "core:" to "dosbox:"
	// and back.  That is the moment `log_method` is first read, and it is the
	// moment this port stops hearing the core - which is why `.88`'s log has no
	// `SF2 ... 930 ms` breakdown for the boot after it, and why a log can end in
	// the middle of the option list with nothing after it.
	//
	// Answered "frontend" for the same reason `vga_hz` is answered "0": it is the
	// core's own default, so the answer changes nothing except that it comes from
	// here.  What it *does* guarantee is that the value exists in the option's
	// list, so the core cannot fall back to a default that fights this port.
	{ "log_method",		"frontend",	"frontend|stdout/stderr" },
};

constexpr unsigned VariableCount = sizeof VARIABLES / sizeof VARIABLES[0];

// ---------------------------------------------------------------------------
// Lookup
// ---------------------------------------------------------------------------

/// The value this port answers for one core option, or nullptr when the option
/// is not ours to answer.
///
/// Deliberately a linear scan over seven entries: it runs during startup and is
/// then never called again, and a std::map here would be a heap allocation
/// before newlib's allocator is warm for no benefit.
// ---------------------------------------------------------------------------
// The name the core actually asks with
// ---------------------------------------------------------------------------
// ".88's board log, and the reason this comment exists:
//
//     (no error line at all for ipx)
//     00:00:25.91 core: Variable ipx::ipx updated to false.
//
// The port answers `ipx = "true"`, the core's own option list contains
// `{ "true", "false" }`, no line says the answer was unmatched - and the value
// applied is `false`, the core's default.  Read as "the answer arrived and was
// rejected", that makes no sense.  It was never asked for under that name.
//
// dosbox-core indexes its options by the SHORT key and then renames each one:
//
//     // libretro/src/libretro_core_options.cpp
//     CoreOptions core_options {
//         "dosbox_core_",        <- key_prefix
//
//     // libretro/src/CoreOptions.h, in the constructor
//     options_map_[option.key()] = &option;      // short: "ipx"
//     option.setKey(key_prefix_ + option.key()); // long:  "dosbox_core_ipx"
//
// and asks the frontend with the LONG one:
//
//     // libretro/src/CoreOptions.cpp, operator[]
//     retro_variable var{option->key().c_str(), nullptr};
//     if (!env_cb_(RETRO_ENVIRONMENT_GET_VARIABLE, &var)) { ... }
//
// Its own error message prints the SHORT one (`key`, the argument), which is
// why every complaint in every log this port has collected says `ipx`,
// `cpu_cycles_mode`, `log_level` and so on: those strings come from the caller,
// not from the question.  A frontend that only knows the short names passes every
// `strcmp` in Lookup(), falls through, and the core quietly applies its default.
//
// This is measured on the board, not inferred: `.88` has zero `dosbox_core_`
// anywhere in it, and zero error lines for any of the options answered here, while
// `ipx` still came out `false`.  Which of the two spellings a given libretro
// frontend sees is also not a matter of taste - libretro.h says core options are
// keyed by the strings the core submits, and the core submits the long ones.
//
// ~40 answers follow, so the prefix is stripped in one place rather than
// duplicated in the table: Lookup() accepts either spelling, so the table stays
// readable as the core's own key list.
static const char *StripKeyPrefix (const char *pName)
{
	static const char Prefix[] = "dosbox_core_";

	if (pName != nullptr && strncmp (pName, Prefix, sizeof Prefix - 1) == 0)
	{
		return pName + sizeof Prefix - 1;
	}

	return pName;
}

// ---------------------------------------------------------------------------
// How to know whether this worked, on the board
// ---------------------------------------------------------------------------
// The fix prints nothing of its own: with `ipx = true` the only difference is
// that the emulated machine has IPX.  So the ways to look at it have to be named,
// and the weak ones rejected:
//
//   * the log line `Variable ipx::ipx updated to false.` will go - but to WHICH
//     way is not predictable from here.  That line only appears when the value
//     applied differs from the one in dosbox.conf, and whether they differ is a
//     string comparison (`compare_dosbox_variable()`), so `.89` will show either
//     no line for ipx at all (they matched) or `updated to true`.  Both are good
//     news; **`updated to false` appearing again in `.89` is the real failure.**
//   * `disabled_dosbox_variables` / `locked_core_options` are not logged, so
//     nothing can be said about them from a log.
//   * `IPX: Out of dynamic sockets`, `IPX: Unable to open socket`,
//     `IPX: SDLNet_UDP_Send` are printed only when something is wrong or when a
//     game uses IPX, so their absence proves nothing.
//
// The check that does not depend on reading the log's silence is in the emulator
// itself, and it is a single word at the DOS prompt:
//
//     ipx.cpp:1096   IPX(Section* configuration) : ... { if (!Get_bool("ipx")) return; ... }
//     ipx.cpp:1160   PROGRAMS_MakeFile("IPXNET.COM", IPXNET_ProgramStart);
//
// The command is created *inside* the module constructor, **after** that early
// return, so with `ipx = false` there is no `IPXNET.COM` on the DOS drive at all
// and `IPXNET` answers with DOS's own "bad command"; with the option honoured it
// prints its help text (ipx.cpp:851-860).  One line typed, no interpretation.

inline const char *Lookup (const char *pName)
{
	if (pName == nullptr)
	{
		return nullptr;
	}

	pName = StripKeyPrefix (pName);

	for (unsigned i = 0; i < VariableCount; i++)
	{
		if (strcmp (pName, VARIABLES[i].pName) == 0)
		{
			return VARIABLES[i].pValue;
		}
	}

	return nullptr;
}

/// \brief Is this value one the core will accept for this key?
///
/// The lookup the core itself does (`CoreOptions::operator[]` compares the
/// frontend's string against each of the option's values) done on this side, so
/// that the port can notice a wrong answer at the moment it gives it instead of
/// reading about it in a board log three days later as
///
///     Current value for core option "X" not found.
///
/// Returns true for a key this table does not own (it is not ours to judge) and
/// for an entry with no list (nothing is known about it).
inline bool IsAcceptable (const char *pName, const char *pValue)
{
	if (pName == nullptr || pValue == nullptr)
	{
		return true;
	}

	// Same spelling question as Lookup(): the core asks with `dosbox_core_`
	// in front, and without stripping it here every key would look like "not
	// ours" and go unchecked - the check quietly doing nothing is worse than
	// not having it.
	pName = StripKeyPrefix (pName);

	for (unsigned i = 0; i < VariableCount; i++)
	{
		if (strcmp (pName, VARIABLES[i].pName) != 0)
		{
			continue;
		}

		if (VARIABLES[i].pAccepted == nullptr)
		{
			return true;
		}

		const char *pList = VARIABLES[i].pAccepted;
		const size_t nValue = strlen (pValue);

		while (*pList != '\0')
		{
			const char *pEnd = strchr (pList, '|');
			const size_t nItem = pEnd != nullptr
					    ? static_cast<size_t> (pEnd - pList) : strlen (pList);

			if (nItem == nValue && strncmp (pList, pValue, nValue) == 0)
			{
				return true;
			}

			if (pEnd == nullptr)
			{
				break;
			}

			pList = pEnd + 1;
		}

		return false;
	}

	return true;
}

/// Total number of emulated cycles per millisecond this port asks the core for.
/// Used by the kernel to put the same figure on screen as the one the emulator
/// is actually using: if the panel and the core ever disagree, the panel is
/// lying about the machine, and that is the kind of thing that hides for
/// several rounds.
constexpr int CyclesPerMilliSecond (void)
{
	return CYCLES_DEFAULT;
}

} // namespace bare_coreopts

#endif
