# Frame Window Counter (Geode, GD 2.2081)

Shows the current physics frame in a level. Pick a `.gdr2` macro in the mod settings
("GDR2 macro") and the label also shows `Frame / Total` and the next input with a frame window
(turns green/red when a press/release is within N frames).

## Build (.geode)
Push this folder to a GitHub repo -> Actions -> "Build Geode Mod" -> download artifact "Build Output"
(contains the .geode). Or locally: install Geode CLI + SDK, then `geode build`.
Before releasing, change `id` and `developer` in mod.json.
