# PandaMart ViceNet 2.1

A bridge between **PandaMart** and **ViceNet**. The people of Vice City find out what you buy, hire and bribe, and
each person knows only what they would have reason to know.

It's **one file**, `PandaMartViceNet.asi`. It runs inside the game: there's no EXE, no Python and no window.

Works with **PandaMart v5.2.1** (the `phonemod` DLL in VODKA's `mods` folder) and **ViceNet 2.1.36**. It also still
reads the older PandaMart builds that wrote `logs\play.log`.

It needs nothing but Windows itself: the only file it imports from is `kernel32.dll`. Version 2.0 also used the C
runtime (`msvcrt.dll`), and on some setups VISE couldn't load it ("Windows error 127"). That is gone.

## Install
Copy `PandaMartViceNet.asi` into VODKA's `plugins` folder, next to `ViceNet.asi`
(`%LOCALAPPDATA%\VODKA\plugins\`). Then start the game.

When it first runs, it creates the `plugins\PandaMartViceNet\` folder and puts these files in it:
- `status.txt`: what you own, and what each person around you knows right now. It's updated every 3 seconds.
- `events-<date>.log`: a journal of every purchase, hire, bribe, takings collection and sale.
- `ledger.txt`: what you own and what you paid.
- `PandaMartViceNet.ini`: the settings.

The mod finds PandaMart's log by itself: `phonemod.log` in VODKA's data folder (`%LOCALAPPDATA%\larp\data`, or a
`data` folder beside `vodka.exe`), or beside the DLL in `mods`. PandaMart creates the log when the game starts, and
the mod keeps looking until it appears. If it's somewhere else, write its path after `pandamart_log` in the .ini file.

**Upgrading from 1.0:** delete `PandaMartViceNet\PandaMartViceNet.exe`, `config.json` and `README.md` from your
plugins folder. They're no longer used.

## Who knows what, and who knows the price
**Prices only reach most people as a memory made when you buy.** Each purchase becomes a ViceNet event that
includes the price. The people with you when it happens, such as your companions, remember it the way ViceNet
remembers anything they witness. Your nearest companion also reacts to it on the spot.

Apart from those memories, their ongoing context says only what you own, never what you paid:

| Who | What they know |
|---|---|
| Your companions | What you own: homes (and which is your main home), businesses, drug operations, vehicles, ship, yachts and garages, with no prices. They know your PandaMart bodyguards are paid security and not crew, and that they themselves aren't hired help. They also know about any road closure or look-away in force, and whether you're inside your own place or aboard your own ship. |
| Staff at your business | You own it and you're their boss, since what date, your upgrades, and when you last collected the takings. |
| Customers there, and neighbours of your homes | That the place is yours. |
| House staff, the ship's captain and crew, yacht crew | You own the place or vessel and you're their employer. The captain also knows your last orders and whether you've taken the helm. |
| **Your hired bodyguards** (directly serving you) | Their own deal: their tier, fee, daily wage and weapon. You're their client and not their friend. Your companions are your friends, not their colleagues. |
| **Police holding a closed cross street** | What you paid the department. The road is yours until you arrive because you paid for that privilege, so they wave you through. |
| **Other police nearby during a bribe** | The bribe and its amount, and how long is left. They leave you alone. |

Friends who aren't with you hear about big purchases (over $250,000) by word of mouth, with no price. Police and
employees never hear about your drug operations.

## NPC actions
ViceNet runs these itself, and each one is only offered to the right people:

| Action | Who | What happens |
|---|---|---|
| `PandaMart_WaveThrough` | Police you paid | Turns to you and waves you through |
| `PandaMart_HonorPayoff` | Police you paid | Stands down and calms down |
| `PandaMart_HoldCrossStreet` | Police holding a closed street | Stays at the post |
| `PandaMart_GuardCheckIn` | Your hired guards | Turns to you for instructions |
| `PandaMart_GuardStepUp` | Your hired guards | Steps up to someone crowding you |
| `PandaMart_GreetOwner` | Your employees, staff, captain and crew | Comes over to greet you |

Other mods can listen for these mod events: `PandaMart_Purchase`, `PandaMart_GuardHired`, `PandaMart_GuardLost`,
`PandaMart_Bribe`, `PandaMart_RoadOpen`, `PandaMart_TakingsCollected` and `PandaMart_DrugSale`.

## Limits
- **PandaMart v5.2.1's new places:** all 15 homes (Star Point House, Little Cuba Upstairs, Gellhorn Motor Lodge, East Grace House, Vice Seven Sky Loft and the rest), all 14 businesses, and all 7 Empire operations, including Westline Warehouse and Northwood Sawmill, are known by name and location.
- **Free purchases:** a vehicle bought with PandaMart's "free" price switch isn't in its log, so the mod can't see it.
- **Things bought before you installed the mod:** PandaMart's save brings back businesses, operations, guards, the ship and the parking lot. Homes and cars bought before the install aren't known.
- **How people are recognised:** by outfit and position. Someone unrelated in the same uniform standing at a staff post could be taken for staff.

## Building
Run `build.sh` with clang and lld. `tests/run_test.py` runs the plugin's logic, built for Linux, against a fake
ViceNet:

```
g++ -std=c++17 -DPMVN_TEST -o pmtest test_main.cpp    # Linux build of the same code
python3 tests/run_test.py ./pmtest
```
