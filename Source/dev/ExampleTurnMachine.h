// ExampleTurnMachine -- R9's reference shape (CONVENTIONS.md §2.1): the engine-free logic class,
// distilled from the battle turn machine. A shape, not game code: it compiles so the conventions
// stay exercised; nothing else includes it.
// What: the turn counter -- which side acts next, and when the turn may hand over.
// Why its own module: one concern, named for its client counterpart (the turn machine).
// Cites: mechanics_research/turn_order_re.md -- the seed is §7.11, the alternation §7.2. The client
// facts and the demangled names live there; the @re tags below are pointers, not prose.
// Not modelled: the surprise flag's origin, per-unit changeTurn, pending damage.

#pragma once

class ExampleTurnMachine
{
public:
    // @re[0x1b0ae60] BattleManager::initBattle -> setStartTurn
    // Seed: the player first; a true `surprise` forces the enemy first. Prints the decision.
    static void seed(bool surprise, bool verbose);

    // @re[0x1b050c0] MissionBattleManager::getNextTurn
    // Strict alternation, 1 <-> 2. No speed, no roll.
    static int nextSide(int nowTurn);

    // @re[0x1b0a9c0] BattleManager::changeNextTurn
    // The hand-over: the new side, the counter bump, both parties' changeTurn, the acting one's initTurn.
    static int advance(int nowTurn);
};
