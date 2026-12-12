# Castle Danger Mix System

One plugin per track, one on the master bus. **Mix Bus** listens to the whole mix, compares it with songs you pick, and sets every track plugin over Castle Danger Link, so a mix needs nothing else.

| Where | Plugin | What it is |
|---|---|---|
| Master bus | **Mix Bus** | The listening and planning brain, a clipper, and the glue / saturation / width / ceiling stage, in one |
| Guitar tracks | **Guitar** | Clean-up, resonance and harshness control, sculpt EQ, glue. Right after the amp sim |
| Vocal tracks | **Vocals** | Clean-up, plosives, de-mud, de-ess, leveler, sculpt, heat. First on the track |
| Drum tracks | **Drums** | Gate, ring control, transients, harshness, sculpt, glue + smash, clip. Set SOURCE: Kit Bus, Kick, Snare, Toms, Overheads |
| Bass tracks | **Bass** | Noise, split, grit, resonance, leveler, sculpt, kick space (kick on the sidechain), harmonics |
| Keys, synths, drones, FX | **Keys** (coming) | |
| Optional send | Afterlife | Reverb and delay, separate |

Every track plugin also has **The Oracle**: advice for the next recording session.

**Overlord** (in `overlord/`) runs the whole system from Claude: it drives Studio Pro's mixer and menus, bounces the
song, measures it against your references, and drives Mix Bus and the track plugins over Castle Danger Link
(gain staging, PRESCRIBE, APPLY, REFINE, POLISH). The link protocol is in [docs/link-protocol.md](docs/link-protocol.md).

## Layout

```
shared/          code every plugin shares: the link, the track measurements and MIX FIT, the MIX BUS strip,
                 the update check, and the link host for end-to-end tests
overlord/        Overlord, the MCP server Claude uses (Python; moved here from etoney/overlord with its history)
docs/            the link protocol
plugins/guitar   from Kraken
plugins/vocals   from Siren
plugins/drums    from Makara
plugins/bass     from Leviathan
plugins/mix-bus   from The Master + Dominatrix + Cutthroat
plugins/keys     (coming)
```

The standalone plugins (Kraken, Siren, Makara, Leviathan, The Master, Dominatrix, Cutthroat) stay in their own repos and are not changed by this one.

## Build

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Guitar_VST3 Vocals_VST3 Drums_VST3 Bass_VST3
```

Pass `-DJUCE_LOCAL_DIR=/path/to/JUCE` (8.0.15) to build against a local JUCE. Every plugin has `<name>_dsp_test` (DSP and Oracle checks, no JUCE) and `<Name>Snapshot` (plugin checks + a GUI render).
