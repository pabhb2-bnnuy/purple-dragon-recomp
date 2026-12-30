# How AI is used here

This project exists to try out **vibe coding**: describing what you want to an AI, in plain
language, and steering what it builds. The tool is
[Claude Code](https://claude.com/claude-code). It writes most of the code, tests, documentation
and commit messages. Commits made with it say so in a `Co-Authored-By` line.

## Who does what

| The person | The AI |
|---|---|
| Decides what the project is and what matters | Researches, and proposes options with their costs |
| Chooses between options | Writes the code, tests and documentation |
| Tries the result and says what feels wrong | Runs, measures and reports, including failures |
| Approves installs, publishing and releases | Asks before doing any of those |

## Rules we work by

1. **Run it, don't assume it.** Something is done when it has been run and checked, not when it
   compiles.
2. **Measure claims.** "It runs at 180 fps" comes with the number and how it was measured.
3. **Say what isn't verified.** Guesses are labelled as guesses, in the code and in the docs.
4. **One meaningful step per commit,** building and passing its tests.
5. **No game data.** Not in the repository, the tests, the issues or the documentation.
6. **Credit sources.** Work we learn from is linked and its licence respected.

## What to keep in mind

AI-written code can look right and be wrong. That is why the tests matter, and why reviews from
people are especially welcome. The [devlog](docs/devlog.md) keeps an honest record so others can
judge how well this way of working holds up.
