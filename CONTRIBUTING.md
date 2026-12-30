# Contributing

Help is welcome, whether or not you use AI. You can write in English or Spanish.

1. Look at the [roadmap](docs/roadmap.md) for what comes next, and at
   [architecture](docs/architecture.md) for where things go.
2. For anything big, open an issue first so we can agree on the approach.
3. Build and test with `tools\build.ps1` before you send a pull request.

## Rules

- **No game data, ever.** No disc images, extracted files, textures (upscaled ones included) or
  code from the game's executable. `.gitignore` and CI catch the common cases, but please check.
- **Behaviour comes with a test.** Tests build their input in memory, so anyone can run them.
- **Mark guesses.** If you worked out a file format by looking at it, say which parts are certain.
- **Say if you used AI,** and make sure you understand and have run what you send.
- **Commits** say what changed and why, one step at a time.

## Style

C++20, four spaces, and names that explain themselves. Warnings are errors. Comments are for
reasons and surprises, not for repeating the code. Input from a disc or archive is untrusted:
check it, and throw `FormatError` if it is wrong.
