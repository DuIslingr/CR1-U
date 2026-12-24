# CR1-U 0.8.1: every fix

Every fix since v0.8.0. Each line links its pull request and the player's report where there is one. The
release notes are in [packaging/release-notes.md](../packaging/release-notes.md). All of these were this
port's own bugs; the original game (iOS 2.2.0) has none of them.

## Animation

- **Turns between frames:** drawn faster than the game's 20 frames a second, a pose between two frames
  blended each of a joint's three angles on its own. One turn can be written as two different sets of
  angles, and the motions switch between them from one frame to the next, so the moment between was
  neither frame's turn: a joint swung most of the way round and back. Over the iPad data, 71 of the 140
  character and monster models had such moments, all eight party characters among them (Escher's victory pose,
  and his head in one motion: frames 31 degrees apart, 169 degrees off between them). On the Manta, a wingtip
  swung up to 174 degrees off twice per wing beat. Now the two frames' turns are blended as turns
  (slerp), the short way: no moment between frames leaves the shortest turn between them, in a plain
  pose, across a battle loop's wrap and under a motion blend alike. Whole frames are as before.
  ([#26](https://github.com/DuIslingr/CR1-U/pull/26); reports
  [#24](https://github.com/DuIslingr/CR1-U/issues/24), [#27](https://github.com/DuIslingr/CR1-U/issues/27))

## Battle

- **The Break badge's label:** when a side took the Break (Even to Player, Even or Player to Enemy), the
  label that pops in large for a few frames was read from the wrong part of the menu sheet: three eggs
  for Player, a corner of the parchment for Enemy, in every copy and language. It now pops in as the
  label itself, as the original does. ([#26](https://github.com/DuIslingr/CR1-U/pull/26); report
  [#25](https://github.com/DuIslingr/CR1-U/issues/25))

## Setup

- **Windows renames:** Windows refuses to rename a folder while another program has a file in it open,
  for as long as that program holds it (an antivirus scanning freshly copied files, the search indexer, a
  backup). A setup's renames now try again for about a second before giving up, and one that
  still fails is logged in `chaosrings.log` with Windows' own reason. Found as a one-off failure of the
  Vita shared-folder test on Windows CI. ([#26](https://github.com/DuIslingr/CR1-U/pull/26))

## Tests

- The Vita shared-folder test prints each refused setup with its reason, and it and the atomic-file and
  audio-lifecycle tests use a folder named for the run, so an earlier run's leftovers can't get in the
  way. ([#26](https://github.com/DuIslingr/CR1-U/pull/26))
