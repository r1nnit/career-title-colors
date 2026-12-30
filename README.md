# Career Garage (test version)

A BakkesMod plugin for a live car editor in free play: the car on a turntable, items that change on it at once, and your own
pictures as skins. Only in free play and offline, and only you see it. This version is a test of the three hard parts.

- F6 console: `garage_test` runs everything in about half a minute, with a line on screen for each step, and puts your own car back at the end.
- `garage_turn` turns the camera on or off, `garage_item <slot> <id>` changes an item, `garage_skin <picture.png>` puts on a
  picture from `bakkesmod\data\rlcareermode\garage` (`garage_skin off` takes it off).
- What it found is in `garage\log.txt` and `garage\info.txt`.

`test/run.cpp` runs the logic without the game.
