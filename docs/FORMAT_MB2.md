# File format `.mb2` (node names)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). New in Strawberry: the names of the `.ins` nodes. Parser:
`tools/mb2parse.py`. **All 16 files are read byte-exact to EOF, and every check below passes** (2026-12-03).

## 1. Layout and loader

Read by the model library ctor `0x41e500` (global `0x4efd80`) before the `.ins` (`0x41e594`). It is read through
`0x447140` (a read with no `fread` count).

```
'BNAM'
u32 size                  file size − 8; used for the string pool allocation (size − 4·count − 4)
u32 count                 → lib+0xf0
count × { u32 len, len bytes }   → lib+0xf4[i] (pointers into one pool)
```

Each name ends with its NUL, which `len` counts. Name 0 is empty. The names are not checked.

## 2. Meaning

The `.ins` node `id` (`node+0x24`, FORMAT_INS.md §2.1) is an index into this table. **On all 16 levels the node ids
are exactly `1 … count − 1`**: every name except the empty name 0 is used, and no id falls outside the table. Several
nodes can share a name (and so an id). The names are most likely those of the 3ds Max scene. Their first character gives the
kind of node, and the match is exact over the 17,018 nodes of all levels:

| Prefix | Nodes | `.ins` kind | Example | Meaning |
|---|---|---|---|---|
| `~1:` | 4,305 | 0 only | `~1:R_UpperLeg` | the parent-offset node above each bone (a Max "nub" or pivot helper) |
| none | 7,697 / 525 / 1,007 / 64 | 0 / press 1 / marker 0x20 / volume 8 | `Pelvis`, `Root`, `Charlotte` | bones, model roots, markers, volumes |
| `@` | 2,689 | hull 4, all of them | `@R_UpperLeg` | the collision hulls of a bone. Several hulls of one bone share the name (Garden `@R_Ankle` × 4) |
| `¤` (0xA4) | 731 | bbox 2, all of them | `¤OptiObjet` | the bounding-box node: one name per level, shared by every model |

So the "duplicate ids" of FORMAT_INS.md open point 1 are several hulls on one bone, not alternative meshes.

## 3. Readers

All readers go through `0x4efd80 → +0xf4[node+0x24]`:

- **Whole name, `0x43f800`** (model method, only caller `0x435900`): for each node of the model (`+0x60` nodes, stride
  0x90), `strcmp` its name with each string of a list (`list+0x10` count, `list+0x14` pointers). It sets
  `node+0x28` = the index of the match, or −1. `0x435900(inst, list)` (9 callers) stores the list at instance `+0x94`
  first. This binds a model's bones by name to the tracks of a `Mocap*.ani` (the list is the `.ani` object: `+0x10` track
  count, `+0x14` names; confirmed in [FORMAT_ANI.md](FORMAT_ANI.md) §4);
- first character `'~'` (`0x7e`): `0x436381`, `0x436bd1` (in `0x436260`), `0x43e228`, `0x43e769` (in `0x43e1c0`),
  `0x443d9a`, `0x443f70`. This is the animation/pose code, which skips or handles the offset nodes separately;
- first character `'¤'` (`0xa4`): `0x43e2ee` (in `0x43e1c0`): the bbox node.

## 4. Checks (`python tools/mb2parse.py`, all 16 levels)

- tag `BNAM`, size field = file size − 8, every byte read;
- every name is one NUL-terminated string, and name 0 is empty;
- the `.ins` node ids of the level are exactly `1 … count − 1`.

`--dump FILE` lists the names with the `.ins` nodes (model, node, kind) that use them.
