"""Special Edition Ed read as retail Ed (docs/SE.md "The level persos run").

The SE levels are played with the retail Ed (docs/SE.md "Playing them"), but their persos' scripts speak to SE Ed: they
force his behaviours, read and write his dsgvars and test his buttons, all numbered as in his own model. This module
turns those into retail Ed's, so one Ed serves both editions and the core needs no SE case.

How the pairs were found (2026-12-11): SE Ed's scripts and retail Ed's are two versions of the same ones. Each behaviour,
reflex and dsgvar the SE levels name (33 and 19 over the 11 levels) was matched by the similarity of the scripts, then
read side by side; the note after each says what both do. Nothing here is a guess by number alone.
"""
import collections

from . import ai

DOT, MAIN_ACTOR = 12, 5  # Operator_Dot(perso, member) and the MainActor keyword (retail's numbers: ai.se_translate)

# SE behaviour or reflex -> retail's. Not here = no counterpart: a force of it is left out (Reader.left_out).
BEHAVIOURS = {
    'B0': 'B0',      # back to play
    'B3': 'B90',     # in the air, steering (with R2, as retail's bounces)
    'B4': 'B1',      # hurt: one hit point off, thrown up
    'B16': 'B11',    # the popcorn machine: to the target's place, Super Ed
    'B17': 'B93',    # Super Ed standing
    'B18': 'B12',    # Super Ed bends the bars of the target
    'B20': 'B14',    # dies
    'B21': 'B15',    # held: standing, no control (with R4)
    'B34': 'B22',    # Super Ed waiting (InBehaviour)
    'B54': 'B28',    # takes aim (first person)
    'B55': 'B29',    # aiming
    'B57': 'B31',    # becomes the chameleon's target, with its power
    'B59': 'B32',    # stops aiming
    'B60': 'B33',    # himself again
    'B61': 'B34',    # works a lever one way (the SE's state 172, retail's 143)
    'B62': 'B35',    # ... and the other (171, 142)
    'B69': 'B41',    # the extra hit point's cheer
    'B82': 'B47',    # takes hold of a stick (dsg 40 - 41 from the target)
    'B84': 'B49',    # lets go of it
    'B87': 'B51',    # presses the target's button
    'B88': 'B52',    # Super Ed at once (the cheat)
    'B89': 'B53',    # carried: turns on the spot
    'B92': 'B56',    # thrown by the catapult
    'B96': 'B60',    # falls into nothing
    'R0': 'R0',      # his play reflex
    'R2': 'R2',      # in the air
    'R4': 'R4',      # none: nothing hurts or moves him
}
# B59 is retail's B32, not its neighbour B30 (a jump): both put the mode back to 0 and play the way out of aim.
# Left out on purpose: B52 / R24 (skiing: the mode zones switch to the skier, se.mode_zones), B71 / R28 (follows Doc's
# barge on sud0), B5 (the second half of B4), B58 (puts the target in the inventory: PROC 142 does it here).

# SE dsgvar -> retail's. Not here = no counterpart: it reads 0, a write to it is dropped (NO_DSGVAR).
DSGVARS = {
    3: 57,    # the perso he acts on
    7: 0,     # his mode (MODES)
    11: 58,   # the bars are bent
    21: 16,   # how far in front of the target he stands for a button or a lever ...
    22: 17,   # ... and how high
    26: 15,   # how long he stays Super Ed (ms)
    38: 13,   # which way he leans the stick
    40: 86,   # where on the target the stick is ...
    41: 87,   # ... and his hand on it
    47: 119,  # when he fell
    52: 8,    # the camera sees him (R0 and the other reflexes set it)
    61: 9,    # he is striking with the stick
}
# Left out: 62 (the bees: the inventory's save value 0 here, INVENTORY), 12 / 39 / 42 (switches of SE B101's own idles),
# 23 (wings on), 27-29 (the ski camera), 36 (the cannon's direction).

# The mode's values: the same numbers in both (0 stands, 1 walks, 2 runs, 3 jumps, 5 hurt, 6 in the air, 10 aims, 13 at a
# stick, 100.. Super Ed), but flying, 4 in the SE (its B51 / B81), is retail's 17 (B26 / B46).
MODE = 7
MODES = {4: 17}

# The SE's input entries (their own address in the fix, the same on every level) -> retail Ed's, by ai.label's names. Both
# are formulas over the keys and the pad's axes: the directions by axis and range, the others by what Ed does with them.
BUTTONS = {
    0x146a500: 'x-100..-20', 0x146a5a0: 'x20..110', 0x146a640: 'y-110..-20', 0x146a6e0: 'y20..110',
    0x146b2e4: 'left x-100..-20', 0x146b414: 'right x20..110', 0x146b61c: 'up y-110..-30', 0x146b824: 'down y30..110',
    0x146ba74: 'speedup y-110..-95',
    0x146bb5c: 'jump',
    0x146bd2c: 'lateral',
    0x146be14: 'action',
    0x146befc: 'shoot', 0x146c00c: 'shoot',  # two entries of one formula
}

# The inventory: a retail perso names the save value its pickup adds to (perso +0x34); the SE's is empty ({0, 0}) and its
# scripts add to dsgvars instead. The slots here are retail's for the families of the same names; a hive gives the
# SE's 20 bees (STH_ruche_jaune: Ed.dsg62 += 20). {family: (slot, amount)}.
INVENTORY = {'gen_ruche_j': (0, 20), 'gen_abeille': (0, 1), 'doc_domino': (1, 1), 'doc_elicon': (2, 1),
             'doc_kyou': (3, 1), 'doc_pig': (4, 1), 'doc_plum': (5, 1), 'doc_ressor': (6, 1)}

# What retail Ed's scripts generate, by instance name: the SE has the same templates (its bee, its splash).
GENERATED = ('LOL_Actor1', 'DS3_Actor1')

NO_DSGVAR = 0xFFFF  # out of any perso's range: the core reads 0 there and drops what is written


class RetailEd:
    """What the SE export needs of the retail level its Ed comes from (se.donor): his AI model, his buttons' order (the
    .ttai's) and the ids his scripts name the generated persos by."""

    def __init__(self, level, levels_dir):
        from . import level as lvl, sna
        d = lvl.LevelData(sna.Level(levels_dir, level))
        self.ai = ai.AI(d, d.perso_in_fix[0][0])
        ids = d.perso_ids()
        self.generated = {name: ids[t.loc] for t in d.spawnables() for name in [d.perso_names(t.loc)[2]]
                          if name in GENERATED}
        self.buttons = {}  # ai.label's name -> index
        for ref, k in ai.button_order(self.ai).items():
            n = next(n for n in self.ai.nodes() if n.type == 14 and n.ref == ref)
            self.buttons.setdefault(ai.label(self.ai, n, {})[len('btn('):-1], k)
        missing = set(BUTTONS.values()) - set(self.buttons)
        if missing:
            raise ValueError(f'{level}: retail Ed tests no button {sorted(missing)}')


class Reader:
    """Turns an SE level's scripts about Ed into retail's (cast.chunk). `left_out` counts what had no counterpart."""

    def __init__(self, d, retail):
        self.d, self.retail = d, retail
        self.ed = d.perso_in_fix[0][0]
        self.left_out = collections.Counter()
        self._names = ai.AI(d, self.ed).beh_names
        self.behaviours = {loc: int(BEHAVIOURS[name][1:]) | (0x10000 if name[0] == 'R' else 0)
                           for loc, name in self._names.items() if name in BEHAVIOURS}

    def buttons(self, a):
        """{button entry: retail Ed's button index} of a perso's scripts (ai.export's main_buttons)."""
        out = {}
        for n in a.nodes():
            if n.type != 14 or not n.ref:
                continue
            name = BUTTONS.get(self.d.un('I', n.ref)[0])
            if name is None:
                self.left_out['a button'] += 1
            else:
                out[n.ref] = self.retail.buttons[name]
        return out

    def translate(self, a):
        """Rewrites, in place, the dsgvars of Ed a perso's scripts name and the values they give or compare his mode to."""
        for b in a.behaviours:
            for script in b.scripts + ([b.schedule] if b.schedule else []):
                self._walk(a, script)

    def _is_ed(self, n):
        return (n.type == 24 and n.ref == self.ed) or (n.type == 0 and n.param == MAIN_ACTOR)

    def _dsgvar(self, n):
        """The dsgvar node of Dot(Ed, dsgvar), else None."""
        c = n.children
        if n.type == 2 and n.param == DOT and len(c) == 2 and c[1].type == 11 and self._is_ed(c[0]):
            return c[1]
        return None

    def _walk(self, a, nodes):
        for n in nodes:
            if any(m is not None and m.param == MODE for m in map(self._dsgvar, n.children)):
                for value in n.children:  # its siblings: Equal(Ed.mode, 4), Assign(Ed.mode, 4)
                    if value.type == 12:
                        value.param = MODES.get(value.param, value.param)
            if n.type == 32 and n.ref in self._names and n.ref not in self.behaviours:
                self.left_out[self._names[n.ref]] += 1
            member = self._dsgvar(n)
            self._walk(a, n.children)
            if member is not None:
                if member.param not in DSGVARS:
                    self.left_out[f'dsg{member.param}'] += 1
                member.param = DSGVARS.get(member.param, NO_DSGVAR)
