# Career Garage

A BakkesMod plugin: the game's side of the live preset editor in the [Career Mode Modifier](https://github.com/r1nnit/Career-Mode-Modifier)
for RL Career Hub. While that editor is open and you are in free play, a camera stands beside your car and the car wears what you point at
in the hub: items, paints, colours, another body, a picture of your own as its skin. Only in free play, never online, and only you see it.
Closing the editor gives your car, your camera and your BakkesMod item mod back as they were.

The Modifier installs it. On its own it does nothing.

- How the two talk is described at the top of `src/CareerGarage.cpp`.
- F6 console: `garage_info` writes your car's materials to `bakkesmod\data\rlcareermode\garage\info.txt`; `log.txt` beside it says what the plugin did.
- `test/run.cpp` runs the logic without the game.
