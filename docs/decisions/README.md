# Decision records

One file per decision. Written once, never edited; a reversal is a new record that supersedes the old one. Template and rules: PLAN.md §4.

| # | Decision | Status |
|---|---|---|
| [0001](0001-hybrid-sound-identity.md) | Hybrid sound identity | accepted |
| [0002](0002-cpp20-and-sdl3.md) | C++20 and SDL3 | accepted |
| [0003](0003-eight-tracks.md) | Eight monophonic tracks | accepted |
| [0004](0004-torrent-font-and-layout.md) | Torrent font and 39×25 centre panel | accepted |
| [0005](0005-renoise-style-commands.md) | Renoise‑style CMD column | accepted |
| [0006](0006-phrase-row-and-rack.md) | Phrase row with FX column and per‑track rack | accepted |
| [0007](0007-model-mirroring.md) | Model mirroring with edit ops | accepted |
| [0008](0008-mit-licence.md) | MIT licence | accepted |
| [0009](0009-screen-structure.md) | Screen structure, informed by the Dirtywave M8 | accepted |
| [0010](0010-common-layer.md) | A header-only common layer for shared plain types | accepted |
| [0011](0011-empty-marker-and-step-encoding.md) | FF means empty; 255 chains and phrases; volume presence flag | accepted |
| [0012](0012-edit-ops-as-byte-patches.md) | Edit ops are byte patches with before/after | accepted |
| [0013](0013-sequencing-rules.md) | Sequencing rules | accepted |
| [0014](0014-sample-instrument.md) | Sample instrument: settings, pitch, volume curve, sample lifetime | accepted |
| [0015](0015-voices-and-mixing.md) | Voices, channel strip and master bus | accepted |
| [0016](0016-starter-kit.md) | A built-in starter kit in every new project | accepted |
| [0017](0017-project-file-format.md) | Project file format, version 1 | accepted |
| [0018](0018-project-slots-and-saving.md) | Project slots, saving and loading | accepted |
| [0019](0019-command-table-v1.md) | Command table, version 1 | accepted |
| [0020](0020-tables.md) | Tables | accepted |
| [0021](0021-groove-screen.md) | Groove screen | accepted |
| [0022](0022-selection-and-clone.md) | Selection, copy, paste and clone | accepted |
| [0023](0023-undo.md) | Undo and redo | accepted |
| [0024](0024-play-modes.md) | Play modes | accepted |
| [0025](0025-file-screen-and-sample-import.md) | File screen and sample import | accepted |
| [0026](0026-chip-instruments-and-envelope.md) | Chip instruments and the shared envelope | accepted |
| [0027](0027-rack-framework.md) | Rack framework | accepted |
| [0028](0028-v1-effects.md) | The v1 rack effects | accepted |
| [0029](0029-rack-screen-and-fx-decode.md) | Rack screen and FX decode | accepted |
| [0030](0030-send-busses-master-and-mixer.md) | Send busses, master and Mixer screen | accepted |
| [0031](0031-windowed-sinc-resampler.md) | Windowed-sinc resampler option | accepted |
| [0032](0032-wave-and-sample-screens.md) | Wave and Sample screens | accepted |
| [0033](0033-export-and-deterministic-play.md) | Export, and play that starts the same way every time | accepted |
| [0034](0034-midi-clock.md) | MIDI clock in and out | accepted |
| [0035](0035-midi-out-instrument.md) | The MIDI out instrument | accepted |
| [0036](0036-live-mode.md) | Live mode: per-track chain queueing | accepted |
| [0037](0037-autosave-and-recovery.md) | Autosave, backups and crash recovery | accepted |
| [0038](0038-settings.md) | Settings: the file, the screen, and applying changes live | accepted |
| [0039](0039-sinc-cutoff-blend.md) | Sinc cutoff blended between tables (amends 0031's cutoff steps) | accepted |
| [0040](0040-b-with-a-held-direction.md) | B held with a direction or a shoulder is a chord | accepted |
| [0041](0041-release-time-from-current-level.md) | Envelope release is timed from the level reached (amends 0026's release) | accepted |
| [0042](0042-instrument-table.md) | The instrument table | accepted |
| [0043](0043-live-change-at-phrase.md) | Live mode: change at the next phrase | accepted |
| [0044](0044-table-rate.md) | Table rate | accepted |
| [0045](0045-export-formats.md) | Export formats: 24- and 16-bit WAV, and the mix alone | accepted |
| [0046](0046-envelope-repeat.md) | Envelope repeat | accepted |
| [0047](0047-midi-program-command.md) | ZP: MIDI program change | accepted |
| [0048](0048-name-glyph-box.md) | The app is named Glyph-Box | superseded in spelling by 0069 |
| [0049](0049-portable-folders.md) | Portable folders and the export location | accepted |
| [0050](0050-typing-names.md) | Typing names with the pad | accepted |
| [0051](0051-one-bit-crush.md) | 1-bit crush is two levels | accepted |
| [0052](0052-ceph-macro-synth.md) | CEPH, a multi-model macro synth instrument | accepted |
| [0053](0053-crush-f-two-levels.md) | CRUSH F is two levels, for chip and CEPH instruments | accepted |
| [0054](0054-file-above-sample-instrument.md) | The File screen sits above a Sample instrument | accepted |
| [0055](0055-wave-screen-is-the-wave-instruments-page.md) | The Wave screen is the WAVE instrument's own page | accepted |
| [0056](0056-slice-starts.md) | Slices can start anywhere | accepted |
| [0057](0057-side-panels-swapped-on-the-grid.md) | The side panels swap sides, on the screen grid | accepted |
| [0058](0058-screenshot-menu.md) | Screenshots: SELECT+B+A, Share or F12, then SAVE or COPY | accepted |
| [0059](0059-top-row-and-path-map.md) | A top row from Song, Mixer below Song, and a mini-map of the path back | accepted |
| [0060](0060-phrase-functions-and-icon.md) | Phrase Functions above Phrase (length, beats, a phrase CMD, transpose); the app icon | accepted |
| [0061](0061-song-sub-rows.md) | Song's rows as sub-menus: the Rack beside the Mixer, straight back to Song, Song remembers; sends named DELAY and REVERB | accepted |
| [0062](0062-groove-below-phrase.md) | Groove moves below Phrase | accepted |
| [0063](0063-bounce-phrase-to-kit.md) | BOUNCE on Phrase Functions: a phrase to a sliced kit; WAV markers slice on import | accepted |
| [0064](0064-duck-effect.md) | DUCK: a rack effect that ducks its track while another track sounds | accepted |
| [0065](0065-wav-audition.md) | START auditions a WAV on the File screen, in a slot no song can name | accepted |
| [0066](0066-linux-build.md) | Linux and Steam Deck build: ALSA MIDI, a Linux package, Linux CI | accepted |
| [0067](0067-rack-effects-and-beat-repeat.md) | TREM, GATE, RESO and PHASER in the rack; 0B beat repeat; the command list runs bottom to top | accepted |
| [0068](0068-second-font-local-only.md) | A FONT setting, with District Digital as a local-only second font | accepted |
| [0069](0069-glyphbox-0.5-beta.md) | GlyphBox, without the hyphen; version 0.5, ready for beta | accepted |
| [0070](0070-design-stands-alone.md) | DESIGN.md stands on its own: no open decisions, no other applications | accepted |
| 0071 | The R36S and other RK3326 handhelds (record removed; see 0074) | withdrawn |
| [0072](0072-voice-screen.md) | A VOICE screen above each synth: filter, LFO, pitch envelope, pan; four more NOISE types | accepted |
| [0073](0073-shark.md) | SHARK, the supersaw, spun out of CEPH; CEPH's SUPER loads as a SHARK | accepted |
| [0074](0074-no-r36s.md) | No R36S build: decision 0071 withdrawn | accepted |
| [0076](0076-fade-in-from-silence.md) | 0I on a new note fades it in from silence | accepted |
