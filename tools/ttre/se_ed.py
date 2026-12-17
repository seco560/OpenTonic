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

# Script nodes, by retail's numbers (ai.se_translate): Operator_Dot(perso, member), the MainActor keyword, If and Then ...
DOT, MAIN_ACTOR, IF, THEN = 12, 5, 0, 1
COND, OR, NOT, IN_BEHAVIOUR = 1, 1, 2, 56
PROC, FORCE_BEHAVIOUR, FORCE_REFLEX = 4, 237, 238
CHANGE_MAP_AT = 29  # Proc_ChangeMapAtPosition: the SE's is (level, place, camera place); retail's has a number, unused, before
                    # the places. Of the functions both games' scripts call, the one whose arguments' places differ (35
                    # and 37, ResetSpeed / ResetOrientation, take none in the SE: nothing reads as 0, which is the reset)
INTEGER = 12
BEHAVIOUR = 32  # a node's type: its ref names one

# SE behaviour or reflex -> retail's. Not here = no counterpart: a force of it is left out (Reader.left_out).
BEHAVIOURS = {
    'B0': 'B0',      # back to play
    'B3': 'B90',     # in the air, steering (with R2, as retail's bounces)
    'B4': 'B1',      # hurt: one hit point off, thrown up
    'B5': 'B15',     # no script of his own: held (pyramide's target, with R4, while its room turns)
    'B16': 'B11',    # the popcorn machine: to the target's place, Super Ed
    'B17': 'B93',    # Super Ed
    'B18': 'B12',    # Super Ed bends the bars of the target
    'B20': 'B14',    # dies
    'B21': 'B15',    # held: standing, no control (with R4)
    'B34': 'B93',    # Super Ed standing, what the bars ask (InBehaviour). Not B22, its nearest script: nothing takes retail
                     # Ed there, and retail's own bars ask for his mode, 100 and up, instead
    'B54': 'B28',    # takes aim (first person)
    'B55': 'B29',    # aiming
    'B57': 'B31',    # becomes the chameleon's target, with its power
    'B59': 'B32',    # stops aiming
    'B60': 'B33',    # himself again
    'B61': 'B34',    # works a lever one way (the SE's state 172, retail's 143)
    'B62': 'B35',    # ... and the other (171, 142)
    'B69': 'B41',    # the extra hit point's cheer
    'B71': 'B15',    # sud0's barge Doc talks to him: the SE's turns to him and stays within 2.6 (its R28 walks him after
                     # the Doc beyond 6); retail has no such one: held where he stands, until the Doc's B0 / R0
    'B82': 'B47',    # takes hold of a stick (dsg 40 - 41 from the target)
    'B84': 'B49',    # lets go of it
    'B87': 'B51',    # presses the target's button
    'B88': 'B52',    # Super Ed at once (the cheat)
    'B89': 'B53',    # carried: turns on the spot
    'B92': 'B56',    # thrown by the catapult
    'B96': 'B60',    # falls into nothing
    'R0': 'R0',      # his play reflex
    'R2': 'R2',      # in the air
    'R28': 'R4',     # with B71
    'R4': 'R4',      # none: nothing hurts or moves him
}
# B59 is retail's B32, not its neighbour B30 (a jump): both put the mode back to 0 and play the way out of aim.
# Left out on purpose: B52 / R24 (skiing: the mode zones switch to the skier, se.mode_zones), B58 (puts the target in the inventory: PROC 142 does it here).

# A behaviour asked about (InBehaviour) that is not the one to force: retail has Super Ed's steps apart from his stand.
TESTED = {'B17': 'B95'}  # marmite's Fin_SuperEd, met on the way through: his time is up

# SE B96 is one rule over its own clock: forced again while he falls, it goes on. Retail's B60 is a schedule that starts
# over (its clock too), then goes through the others here until he is put back: so it is forced only outside them
# (pyramide's Gun_GenPierre2 forces it every frame he is in its zone, and he lands inside: he never came back).
FALLING = ('B96', (60, 77, 73, 102, 99))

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

# SE B21 (held) leaves his reflex alone, so many scripts let him go with B0 only (29 places: cavedoc's BEN_Breizh, Land's
# entrance). Retail's B15 takes him to its R31, then R37, which only R0 ends (and in R37, off the ground, he is held again
# for good: B102): a force of B0 with no reflex beside it takes R0 with it.
RELEASE = ('B0', 'R0')

# What retail Ed's scripts generate, by instance name: the SE has the same templates (its bee, its splash).
GENERATED = ('LOL_Actor1', 'DS3_Actor1')

NO_DSGVAR = 0xFFFF  # out of any perso's range: the core reads 0 there and drops what is written


def _set_depth(nodes, depth):
    for n in nodes:
        n.depth = depth
        _set_depth(n.children, depth + 1)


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
        self.falls = {loc for loc, name in self._names.items() if name == FALLING[0]}
        by_name = {name: loc for loc, name in self._names.items()}
        self.release, self.play_reflex = (by_name[name] for name in RELEASE)
        self.behaviours = {('retail Ed', k): k for k in FALLING[1]}  # what _once names
        self.behaviours |= {('retail Ed', int(name[1:])): int(name[1:]) for name in TESTED.values()}
        self.behaviours |= {loc: int(BEHAVIOURS[name][1:]) | (0x10000 if name[0] == 'R' else 0)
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
        """Rewrites, in place, the dsgvars of Ed a perso's scripts name, the values they give or compare his mode to, and
        his fall (FALLING), his release (RELEASE)."""
        for b in a.behaviours:
            for script in b.scripts + ([b.schedule] if b.schedule else []):
                self._walk(a, script)
                self._release(script)
                self._once(script)

    def _once(self, statements):
        """Each ForceBehaviour(Ed, SE B96) under an If that he is not falling already."""
        for i in reversed(range(len(statements))):
            n = statements[i]
            self._once(n.children)
            if not (n.type == PROC and n.param == FORCE_BEHAVIOUR and n.children[1].ref in self.falls):
                continue
            who, depth = n.children[0], n.depth
            test = None
            for k in FALLING[1]:
                one = ai.Node(COND, IN_BEHAVIOUR, 0, children=[
                    ai.Node(who.type, who.param, 0, who.ref), ai.Node(BEHAVIOUR, 0, 0, ('retail Ed', k))])
                test = ai.Node(COND, OR, 0, children=[test, one]) if test else one
            guard = [ai.Node(0, IF, 0, children=[ai.Node(COND, NOT, 0, children=[test])]), ai.Node(0, THEN, 0, children=[n])]
            _set_depth(guard, depth)
            statements[i:i + 1] = guard

    def _release(self, statements):
        """R0 after each force of Ed's B0 that has no force of a reflex of his beside it."""
        forces = [n for n in statements if n.type == PROC and n.param in (FORCE_BEHAVIOUR, FORCE_REFLEX)
                  and len(n.children) == 2 and self._is_ed(n.children[0])]
        alone = not any(n.param == FORCE_REFLEX for n in forces)
        for i in reversed(range(len(statements))):
            n = statements[i]
            self._release(n.children)
            if alone and n.param == FORCE_BEHAVIOUR and any(n is f for f in forces) and n.children[1].ref == self.release:
                who, to = n.children
                reflex = ai.Node(PROC, FORCE_REFLEX, 0, children=[
                    ai.Node(who.type, who.param, 0, who.ref), ai.Node(to.type, to.param, 0, self.play_reflex)])
                _set_depth([reflex], n.depth)
                statements.insert(i + 1, reflex)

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
            if n.type == PROC and n.param == CHANGE_MAP_AT and len(n.children) == 3:
                n.children.insert(1, ai.Node(INTEGER, 0, n.depth + 1))
            if any(m is not None and m.param == MODE for m in map(self._dsgvar, n.children)):
                for value in n.children:  # its siblings: Equal(Ed.mode, 4), Assign(Ed.mode, 4)
                    if value.type == 12:
                        value.param = MODES.get(value.param, value.param)
            if n.type == COND and n.param == IN_BEHAVIOUR and self._names.get(n.children[1].ref) in TESTED:
                n.children[1].ref = ('retail Ed', int(TESTED[self._names[n.children[1].ref]][1:]))
            if n.type == 32 and n.ref in self._names and n.ref not in self.behaviours:
                self.left_out[self._names[n.ref]] += 1
            member = self._dsgvar(n)
            self._walk(a, n.children)
            if member is not None:
                if member.param not in DSGVARS:
                    self.left_out[f'dsg{member.param}'] += 1
                member.param = DSGVARS.get(member.param, NO_DSGVAR)
